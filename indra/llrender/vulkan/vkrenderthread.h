// Command queue and worker thread for the threaded renderer (see doc/vulkan/render-thread-design.md).
// The main thread appends small records to a batch; the worker runs them in order. Records are trivially copyable
// callables stored inline, so a post costs a memcpy and no allocation. Nothing in here knows about Vulkan.
#pragma once

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <exception>
#include <memory>
#include <mutex>
#include <thread>
#include <type_traits>
#include <utility>
#include <vector>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

namespace rt
{

class Thread
{
public:
    struct Stats
    {
        uint64_t posts = 0, bytes = 0, syncs = 0, flushes = 0;
        double syncMs = 0, throttleMs = 0;
    };

    explicit Thread(const char* name = "VulkanRender")
    {
        mWorker = std::thread([this, name] { run(name); });
    }
    ~Thread() { stop(); }
    Thread(const Thread&) = delete;
    Thread& operator=(const Thread&) = delete;

    // Run f() on the worker. F must be trivially copyable (pointers and plain values only).
    template<class F> void post(F f)
    {
        static_assert(std::is_trivially_copyable_v<F> && std::is_trivially_destructible_v<F>, "records must be plain data");
        static_assert(alignof(F) <= 16, "record alignment");
        void* p = append(sizeof(F), 0, [](void* q) { (*static_cast<F*>(q))(); });
        new (p) F(f);
    }
    // Same, with `bytes` of caller memory copied into the record; f receives a pointer to the copy.
    template<class F> void postData(const void* src, size_t bytes, F f)
    {
        static_assert(std::is_trivially_copyable_v<F> && std::is_trivially_destructible_v<F>, "records must be plain data");
        static_assert(alignof(F) <= 16, "record alignment");
        void* p = append(sizeof(F), bytes, [](void* q) {
            (*static_cast<F*>(q))(static_cast<const uint8_t*>(q) + align16(sizeof(F)));
        });
        new (p) F(f);
        if (bytes) memcpy(static_cast<uint8_t*>(p) + align16(sizeof(F)), src, bytes);
    }

    // Hand the current batch to the worker.
    void flush()
    {
        if (mCur.empty()) return;
        {
            std::unique_lock<std::mutex> lock(mMutex);
            // bound the memory held by queued batches
            mCvDone.wait(lock, [&] { return mPending.size() < kMaxPending; });
            mPending.push_back(std::move(mCur));
            ++mPosted;
            mCur.clear();
            if (!mFree.empty())
            {
                mCur = std::move(mFree.back());
                mFree.pop_back();
            }
        }
        ++mStats.flushes;
        mCvWork.notify_one();
    }
    // Wait until everything posted so far has run. After this returns the worker is idle and stays idle until the next
    // post, so the caller may use the real backends directly.
    void sync()
    {
        const auto start = std::chrono::steady_clock::now();
        flush();
        {
            std::unique_lock<std::mutex> lock(mMutex);
            mCvDone.wait(lock, [&] { return mExecuted >= mPosted; });
        }
        ++mStats.syncs;
        mStats.syncMs += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
        rethrow();
    }
    // Frames: the main thread calls frameQueued() after posting a frame's last record, and the record itself calls frameDone().
    void frameQueued()
    {
        std::lock_guard<std::mutex> lock(mMutex);
        ++mFramesQueued;
    }
    void frameDone()
    {
        {
            std::lock_guard<std::mutex> lock(mMutex);
            --mFramesQueued;
        }
        mCvDone.notify_all();
    }
    // Flush and wait until at most `limit` frames are still queued: keeps the main thread from running further ahead.
    void throttle(int limit)
    {
        const auto start = std::chrono::steady_clock::now();
        flush();
        {
            std::unique_lock<std::mutex> lock(mMutex);
            mCvDone.wait(lock, [&] { return mFramesQueued <= limit; });
        }
        mStats.throttleMs += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
        rethrow();
    }
    // Rethrow the first exception a record threw since the last call (the worker keeps going, as a direct call chain would).
    void rethrow()
    {
        std::exception_ptr e;
        {
            std::lock_guard<std::mutex> lock(mMutex);
            e = mFailure;
            mFailure = nullptr;
        }
        if (e) std::rethrow_exception(e);
    }
    Stats& stats() { return mStats; }
    // Records that ran over 4 ms, by thunk address. Worker thread only: read and clear it from a record.
    // Off by default (two clock reads per record were about 2.6 ms per frame); FS_VK_SLOW_RECORDS=1 enables.
    struct SlowRecord { void (*run)(void*); double ms; };
    std::vector<SlowRecord>& slowRecords() { return mSlowRecords; }
    bool onWorker() const { return std::this_thread::get_id() == mWorker.get_id(); }

private:
    using Thunk = void (*)(void*);
    struct Header
    {
        Thunk run;
        uint32_t total;
        uint32_t pad;
    };
    static_assert(sizeof(Header) == 16, "header size");
    static constexpr size_t align16(size_t n) { return (n + 15) & ~size_t(15); }
    static constexpr size_t kBatchLimit = 128 << 10;
    static constexpr size_t kMaxPending = 64;

    // Byte buffer that leaves new space uninitialised. std::vector::resize zero-filled every record before it was written.
    class Batch
    {
    public:
        Batch() = default;
        Batch(Batch&& o) noexcept : mData(std::move(o.mData)), mSize(std::exchange(o.mSize, 0)), mCapacity(std::exchange(o.mCapacity, 0)) {}
        Batch& operator=(Batch&& o) noexcept
        {
            mData = std::move(o.mData);
            mSize = std::exchange(o.mSize, 0);
            mCapacity = std::exchange(o.mCapacity, 0);
            return *this;
        }
        uint8_t* data() { return mData.get(); }
        size_t size() const { return mSize; }
        bool empty() const { return mSize == 0; }
        void clear() { mSize = 0; }
        // Adds `bytes` at the end and returns where they start.
        uint8_t* grow(size_t bytes)
        {
            const size_t need = mSize + bytes;
            if (need > mCapacity)
            {
                size_t capacity = mCapacity ? mCapacity * 2 : kBatchLimit + 4096;
                if (capacity < need) capacity = need;
                std::unique_ptr<uint8_t[]> data(new uint8_t[capacity]);
                if (mSize) memcpy(data.get(), mData.get(), mSize);
                mData = std::move(data);
                mCapacity = capacity;
            }
            uint8_t* at = mData.get() + mSize;
            mSize = need;
            return at;
        }

    private:
        std::unique_ptr<uint8_t[]> mData;
        size_t mSize = 0, mCapacity = 0;
    };

    void* append(size_t fixed, size_t extra, Thunk run)
    {
        if (std::this_thread::get_id() != mOwner)
        {
            fprintf(stderr, "FATAL: threaded renderer: a graphics call came from a thread other than the one that created the renderer\n");
            abort();
        }
        if (mCur.size() >= kBatchLimit) flush();
        const size_t total = sizeof(Header) + align16(fixed) + align16(extra);
        uint8_t* at = mCur.grow(total);
        auto* h = reinterpret_cast<Header*>(at);
        h->run = run;
        h->total = static_cast<uint32_t>(total);
        h->pad = 0;
        ++mStats.posts;
        mStats.bytes += total;
        return at + sizeof(Header);
    }

    void execute(Batch& batch)
    {
        for (size_t offset = 0; offset < batch.size();)
        {
            auto* h = reinterpret_cast<Header*>(batch.data() + offset);
            try
            {
                void* record = batch.data() + offset + sizeof(Header);
                if (mTimeRecords)
                {
                    const auto start = std::chrono::steady_clock::now();
                    h->run(record);
                    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
                    if (ms > 4.0 && mSlowRecords.size() < 64) mSlowRecords.push_back({h->run, ms});
                }
                else
                {
                    h->run(record);
                }
            }
            catch (const std::exception& e)
            {
                fprintf(stderr, "render thread: %s\n", e.what());
                std::lock_guard<std::mutex> lock(mMutex);
                if (!mFailure) mFailure = std::current_exception();
            }
            catch (...)
            {
                fprintf(stderr, "render thread: unknown exception\n");
                std::lock_guard<std::mutex> lock(mMutex);
                if (!mFailure) mFailure = std::current_exception();
            }
            offset += h->total;
        }
    }

    void run(const char* name)
    {
#ifdef _WIN32
        wchar_t wide[64] = {};
        for (int i = 0; name[i] && i < 63; ++i) wide[i] = static_cast<wchar_t>(name[i]);
        SetThreadDescription(GetCurrentThread(), wide);
        // The main thread waits on this one every frame; at normal priority, image decode and avatar workers took its time slices.
        SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_ABOVE_NORMAL);
#else
        (void) name;
#endif
        std::unique_lock<std::mutex> lock(mMutex);
        for (;;)
        {
            mCvWork.wait(lock, [&] { return mQuit || !mPending.empty(); });
            if (mPending.empty())
            {
                if (mQuit) return;
                continue;
            }
            Batch batch = std::move(mPending.front());
            mPending.pop_front();
            lock.unlock();
            execute(batch);
            batch.clear();
            lock.lock();
            mFree.push_back(std::move(batch));
            ++mExecuted;
            mCvDone.notify_all();
        }
    }

    void stop()
    {
        if (!mWorker.joinable()) return;
        flush();
        {
            std::lock_guard<std::mutex> lock(mMutex);
            mQuit = true;
        }
        mCvWork.notify_all();
        mWorker.join();
    }

    const std::thread::id mOwner = std::this_thread::get_id();     // the only thread that may post
    Batch mCur;                                   // main thread only
    Stats mStats;                                 // written by the main thread
    std::mutex mMutex;
    std::condition_variable mCvWork, mCvDone;
    std::deque<Batch> mPending;
    std::vector<Batch> mFree;
    uint64_t mPosted = 0, mExecuted = 0;
    int mFramesQueued = 0;
    bool mQuit = false;
    std::exception_ptr mFailure;
    std::vector<SlowRecord> mSlowRecords;         // worker thread only
    const bool mTimeRecords = std::getenv("FS_VK_SLOW_RECORDS") && *std::getenv("FS_VK_SLOW_RECORDS") != '0';
    std::thread mWorker;
};

} // namespace rt
