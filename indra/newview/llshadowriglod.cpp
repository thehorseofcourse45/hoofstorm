/**
 * @file llshadowriglod.cpp
 * @brief Background meshoptimizer decimation for rigged shadow-caster LODs.
 */

#include "llviewerprecompiledheaders.h"
#include "llshadowriglod.h"

#include "llmeshoptimizer.h"
#include "llvolume.h"

#include <cstring>

LLShadowRigLod& LLShadowRigLod::instance()
{
    static LLShadowRigLod sInstance;
    return sInstance;
}

LLShadowRigLod::LLShadowRigLod()
{
    mWorker = std::thread(&LLShadowRigLod::workerMain, this);
}

LLShadowRigLod::~LLShadowRigLod()
{
    stop();
}

void LLShadowRigLod::stop()
{
    {
        std::lock_guard<std::mutex> lock(mMutex);
        if (mStop)
        {
            return;
        }
        mStop = true;
        mPending.clear();
    }
    mCv.notify_all();
    if (mWorker.joinable())
    {
        mWorker.join();
    }
    mCache.clear();
    mInFlight.clear();
}

static inline U64 mix64(U64 h, U64 v)
{
    h ^= v + 0x9e3779b97f4a7c15ULL + (h << 6) + (h >> 2);
    return h;
}

U64 LLShadowRigLod::hashFace(const LLVolumeFace& vf, U64 skin_hash)
{
    U64 h = 0x517cc1b727220a95ULL;
    h = mix64(h, (U64)vf.mNumVertices);
    h = mix64(h, (U64)vf.mNumIndices);
    h = mix64(h, skin_hash);
    if (vf.mNumVertices > 0 && vf.mPositions)
    {
        const S32 samples[3] = { 0, vf.mNumVertices / 2, vf.mNumVertices - 1 };
        for (S32 idx : samples)
        {
            U32 x = 0, y = 0, z = 0;
            const F32* p = vf.mPositions[idx].getF32ptr();
            std::memcpy(&x, &p[0], sizeof(U32));
            std::memcpy(&y, &p[1], sizeof(U32));
            std::memcpy(&z, &p[2], sizeof(U32));
            h = mix64(h, ((U64)x << 32) | y);
            h = mix64(h, (U64)z);
        }
    }
    return h;
}

bool LLShadowRigLod::getOrRequest(const LLVolumeFace& vf,
                                  U64 skin_hash,
                                  LLPointer<LLVertexBuffer>& out_vb,
                                  U32& out_count,
                                  U32& out_verts)
{
    if (vf.mNumIndices < kMinIndices || vf.mNumVertices < 3 || !vf.mPositions || !vf.mWeights || !vf.mIndices)
    {
        return false;
    }

    const U64 key = hashFace(vf, skin_hash);
    auto it = mCache.find(key);
    if (it != mCache.end())
    {
        it->second.last_use = ++mUseCounter;
        if (it->second.vb.notNull() && it->second.count >= 3)
        {
            out_vb = it->second.vb;
            out_count = it->second.count;
            out_verts = it->second.verts;
            return true;
        }
        return false;
    }

    if (mInFlight.find(key) != mInFlight.end())
    {
        return false;
    }

    std::lock_guard<std::mutex> lock(mMutex);
    if (mStop || mPending.size() >= kMaxPending)
    {
        return false;
    }

    Job job;
    job.key = key;
    job.positions.assign(vf.mPositions, vf.mPositions + vf.mNumVertices);
    job.weights.assign(vf.mWeights, vf.mWeights + vf.mNumVertices);
    job.indices.assign(vf.mIndices, vf.mIndices + vf.mNumIndices);

    mInFlight.insert(key);
    mPending.push_back(std::move(job));
    mCv.notify_one();
    return false;
}

void LLShadowRigLod::workerMain()
{
    for (;;)
    {
        Job job;
        {
            std::unique_lock<std::mutex> lock(mMutex);
            mCv.wait(lock, [this]() { return mStop || !mPending.empty(); });
            if (mStop)
            {
                return;
            }
            job = std::move(mPending.front());
            mPending.pop_front();
        }

        const U64 src_count = (U64)job.indices.size();
        const U64 target_count = std::max<U64>((src_count / 4) / 3 * 3, 300);
        job.out_indices.resize(src_count);
        F32 result_error = 0.f;
        const U64 out_count = LLMeshOptimizer::simplify(
            job.out_indices.data(),
            job.indices.data(),
            src_count,
            job.positions.data(),
            (U64)job.positions.size(),
            sizeof(LLVector4a),
            target_count,
            0.02f,
            false,
            &result_error);

        if (out_count >= 3 && out_count <= (src_count * 6) / 10)
        {
            job.out_indices.resize((size_t)out_count);
        }
        else
        {
            job.out_indices.clear();
        }

        {
            std::lock_guard<std::mutex> lock(mMutex);
            if (!mStop)
            {
                mDone.push_back(std::move(job));
            }
        }
    }
}

void LLShadowRigLod::pump()
{
    std::deque<Job> ready;
    {
        std::lock_guard<std::mutex> lock(mMutex);
        while (!mDone.empty() && ready.size() < kMaxUploadsPerFrame)
        {
            ready.push_back(std::move(mDone.front()));
            mDone.pop_front();
        }
    }

    for (Job& job : ready)
    {
        mInFlight.erase(job.key);

        if (job.out_indices.size() < 3)
        {
            // Negative cache entry so we don't keep retrying unsimplifiable meshes.
            mCache[job.key] = CacheEntry{ nullptr, 0, 0, ++mUseCounter };
            continue;
        }

        LLPointer<LLVertexBuffer> vb = new LLVertexBuffer(LLVertexBuffer::MAP_VERTEX | LLVertexBuffer::MAP_WEIGHT4);
        const U32 nverts = (U32)job.positions.size();
        const U32 nindices = (U32)job.out_indices.size();
        if (!vb->allocateBuffer(nverts, nindices))
        {
            continue;
        }

        LLStrider<LLVector4a> pos_strider;
        LLStrider<LLVector4a> weight_strider;
        LLStrider<U16> idx_strider;
        if (vb->getVertexStrider(pos_strider) && vb->getWeight4Strider(weight_strider) && vb->getIndexStrider(idx_strider))
        {
            for (U32 i = 0; i < nverts; ++i)
            {
                pos_strider[i] = job.positions[i];
                weight_strider[i] = job.weights[i];
            }
            for (U32 i = 0; i < nindices; ++i)
            {
                idx_strider[i] = job.out_indices[i];
            }
            vb->unmapBuffer();
            mCache[job.key] = CacheEntry{ vb, nindices, nverts, ++mUseCounter };
        }
        else
        {
            vb->unmapBuffer();
        }
    }

    while (mCache.size() > kMaxCacheEntries)
    {
        auto oldest = mCache.begin();
        for (auto it = mCache.begin(); it != mCache.end(); ++it)
        {
            if (it->second.last_use < oldest->second.last_use)
            {
                oldest = it;
            }
        }
        mCache.erase(oldest);
    }
}
