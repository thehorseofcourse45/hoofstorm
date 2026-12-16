/**
 * @file llshadowriglod.h
 * @brief Background meshoptimizer decimation for rigged shadow-caster LODs.
 */

#pragma once

#include "llpointer.h"
#include "llvertexbuffer.h"

#include <condition_variable>
#include <deque>
#include <mutex>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <vector>

class LLVolumeFace;

class LLShadowRigLod
{
public:
    static LLShadowRigLod& instance();

    // Look up a ready shadow-LOD buffer for a rigged volume face, or queue background decimation.
    // Must be called on the main thread.
    bool getOrRequest(const LLVolumeFace& vf,
                      U64 skin_hash,
                      LLPointer<LLVertexBuffer>& out_vb,
                      U32& out_count,
                      U32& out_verts);

    // Upload completed background decimations into LLVertexBuffers on the main thread.
    void pump();

    // Stop the background worker thread cleanly at shutdown.
    void stop();

private:
    LLShadowRigLod();
    ~LLShadowRigLod();

    struct Job
    {
        U64 key = 0;
        std::vector<LLVector4a> positions;
        std::vector<LLVector4a> weights;
        std::vector<U16> indices;
        std::vector<U16> out_indices;
    };

    struct CacheEntry
    {
        LLPointer<LLVertexBuffer> vb;
        U32 count = 0;
        U32 verts = 0;
        U64 last_use = 0;
    };

    static U64 hashFace(const LLVolumeFace& vf, U64 skin_hash);
    void workerMain();

    static constexpr size_t kMaxPending = 64;
    static constexpr size_t kMaxCacheEntries = 512;
    static constexpr size_t kMaxUploadsPerFrame = 8;
    static constexpr S32 kMinIndices = 3000;

    std::unordered_map<U64, CacheEntry> mCache;
    std::unordered_set<U64> mInFlight;
    U64 mUseCounter = 0;

    std::mutex mMutex;
    std::condition_variable mCv;
    std::deque<Job> mPending;
    std::deque<Job> mDone;
    bool mStop = false;
    std::thread mWorker;
};
