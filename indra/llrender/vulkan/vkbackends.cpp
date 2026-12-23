#include "vkbackends.h"
#include "vkprogram.h"
#include "vkframebufferbackend.h"
#include "vkquerybackend.h"

#include <GL/gl.h> // GL constants only: the viewer's state vocabulary is GL values, so a backend has to know them
#include <cstring>
#include <algorithm>
#include <intrin.h>

// Mirrors LLVertexBuffer (llvertexbuffer.h / llvertexbuffer.cpp). The attribute vocabulary lives inside the
// LLVertexBuffer class today, so a backend that does not link the viewer has to repeat it. See the report.
namespace
{
enum AttributeType
{
    TYPE_VERTEX = 0, TYPE_NORMAL, TYPE_TEXCOORD0, TYPE_TEXCOORD1, TYPE_TEXCOORD2, TYPE_TEXCOORD3, TYPE_COLOR,
    TYPE_EMISSIVE, TYPE_TANGENT, TYPE_WEIGHT, TYPE_WEIGHT4, TYPE_CLOTHWEIGHT, TYPE_JOINT, TYPE_TEXTURE_INDEX, TYPE_MAX
};

// LLVertexBuffer::sTypeSize
const U32 kTypeSize[TYPE_MAX] = {16, 16, 8, 8, 8, 8, 4, 4, 16, 4, 16, 16, 8, 16};

// What LLVertexBuffer::setupVertexBuffer() told glVertexAttribPointer, as Vulkan formats.
VkFormat attribute_format(int type)
{
    switch (type)
    {
    case TYPE_VERTEX:
    case TYPE_NORMAL:        return VK_FORMAT_R32G32B32_SFLOAT;
    case TYPE_TEXCOORD0:
    case TYPE_TEXCOORD1:
    case TYPE_TEXCOORD2:
    case TYPE_TEXCOORD3:     return VK_FORMAT_R32G32_SFLOAT;
    case TYPE_COLOR:
    case TYPE_EMISSIVE:      return VK_FORMAT_R8G8B8A8_UNORM;
    case TYPE_TANGENT:
    case TYPE_WEIGHT4:
    case TYPE_CLOTHWEIGHT:   return VK_FORMAT_R32G32B32A32_SFLOAT;
    case TYPE_WEIGHT:        return VK_FORMAT_R32_SFLOAT;
    case TYPE_JOINT:         return VK_FORMAT_R16G16B16A16_UINT;
    case TYPE_TEXTURE_INDEX: return VK_FORMAT_R32_UINT; // lives in position.w
    }
    return VK_FORMAT_UNDEFINED;
}

// LLRender::eBlendFactor order
VkBlendFactor blend_factor(U32 f)
{
    static const VkBlendFactor table[] = {
        VK_BLEND_FACTOR_ONE,                 VK_BLEND_FACTOR_ZERO,
        VK_BLEND_FACTOR_DST_COLOR,           VK_BLEND_FACTOR_SRC_COLOR,
        VK_BLEND_FACTOR_ONE_MINUS_DST_COLOR, VK_BLEND_FACTOR_ONE_MINUS_SRC_COLOR,
        VK_BLEND_FACTOR_DST_ALPHA,           VK_BLEND_FACTOR_SRC_ALPHA,
        VK_BLEND_FACTOR_ONE_MINUS_DST_ALPHA, VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA,
    };
    return f < 10 ? table[f] : VK_BLEND_FACTOR_ZERO;
}

} // namespace

// ----------------------------------------------------------------------------------------------------------------
// State backend

void VulkanRenderStateBackend::setCapability(U32 cap, bool enabled)
{
    ++calls;
    switch (cap)
    {
    case GL_BLEND:               s.blend = enabled; break;
    case GL_CULL_FACE:           s.cull = enabled; break;
    case 0x864F:                 s.depthClamp = enabled; break;
    case GL_DEPTH_TEST:          s.depthTest = enabled; break;
    case GL_SCISSOR_TEST:        s.scissorTest = enabled; break;
    case GL_STENCIL_TEST:        s.stencilTest = enabled; break;
    case GL_POLYGON_OFFSET_FILL: s.offsetFill = enabled; break;
    case GL_POLYGON_OFFSET_LINE: s.offsetLine = enabled; break;
    default:                     ignoredCaps.insert(cap); break;
    }
}

bool VulkanRenderStateBackend::isCapabilityEnabled(U32 cap) const
{
    switch (cap)
    {
    case GL_BLEND:               return s.blend;
    case GL_CULL_FACE:           return s.cull;
    case 0x864F:                 return s.depthClamp;
    case GL_DEPTH_TEST:          return s.depthTest;
    case GL_SCISSOR_TEST:        return s.scissorTest;
    case GL_STENCIL_TEST:        return s.stencilTest;
    case GL_POLYGON_OFFSET_FILL: return s.offsetFill;
    case GL_POLYGON_OFFSET_LINE: return s.offsetLine;
    }
    return false;
}

void VulkanRenderStateBackend::setBlendFunc(U32 colorSrc, U32 colorDst, U32 alphaSrc, U32 alphaDst)
{
    ++calls;
    s.blendFactors[0] = (U8) colorSrc;
    s.blendFactors[1] = (U8) colorDst;
    s.blendFactors[2] = (U8) alphaSrc;
    s.blendFactors[3] = (U8) alphaDst;
}

void VulkanRenderStateBackend::setColorMask(bool r, bool g, bool b, bool a)
{
    ++calls;
    s.colorMask[0] = r;
    s.colorMask[1] = g;
    s.colorMask[2] = b;
    s.colorMask[3] = a;
}

void VulkanRenderStateBackend::setViewport(S32 x, S32 y, S32 w, S32 h)
{
    ++calls;
    s.viewport[0] = x; s.viewport[1] = y; s.viewport[2] = w; s.viewport[3] = h;
}

void VulkanRenderStateBackend::setScissor(S32 x, S32 y, S32 w, S32 h)
{
    ++calls;
    s.scissor[0] = x; s.scissor[1] = y; s.scissor[2] = w; s.scissor[3] = h;
}

// ----------------------------------------------------------------------------------------------------------------
// Vertex buffer backend: storage

VulkanVertexBufferBackend::~VulkanVertexBufferBackend()
{
    stopPipelineWorkers();
    drainCompiledPipelines();
    vkDeviceWaitIdle(mCtx->device);
    mCtx->collectReleasedResources(); // drain callbacks that recycle storage into this backend
    mLastPipeline = VK_NULL_HANDLE;
    for (auto& p : mPipelines)
    {
        vkDestroyPipeline(mCtx->device, p.second, nullptr);
    }
    if (mCtx->exiting) return;      // buffer memory goes with the process (see VkContext::exiting)
    for (size_t i = 0; i < VkContext::kMaxFramesInFlight; ++i)
    {
        mIndirectBuf[i].destroy(*mCtx);
    }
    for (const auto& entry : mStoragePool) destroyStorage(mCtx->device, *mSlabs, entry.second);
    for (const auto& entry : mDeviceStoragePool) destroyStorage(mCtx->device, *mDeviceSlabs, entry.second);
    for (auto& kv : mBuffers)
    {
        destroyStorage(mCtx->device, *mSlabs, kv.second);
        for (const auto& retired : kv.second.retired) destroyStorage(mCtx->device, *mSlabs, retired);
        if (kv.second.deviceCopy.buffer) destroyStorage(mCtx->device, *mDeviceSlabs, kv.second.deviceCopy);
    }
}

VulkanVertexBufferBackend::StorageSlabs::~StorageSlabs()
{
    for (const auto& b : blocks)
    {
        if (b.memory == VK_NULL_HANDLE) continue;
        if (b.mapped) vkUnmapMemory(device, b.memory);
        vkFreeMemory(device, b.memory, nullptr);
    }
}

void VulkanVertexBufferBackend::destroyStorage(VkDevice device, StorageSlabs& slabs, const BufferStorage& storage)
{
    vkDestroyBuffer(device, storage.buffer, nullptr);
    if (storage.block >= 0)
    {
        std::lock_guard<std::mutex> lock(slabs.mutex);
        auto& blocks = slabs.blocks;
        auto& block = blocks[storage.block];
        block.free.push_back(storage.slot);
        if (block.free.size() == StorageSlabs::kBlock / block.slotSize)
        {
            // Wholly idle: give the memory back unless it is the class's only spare, so a burst does not pin its peak forever.
            // The index stays in `blocks` (storage.block values are indices); createStorage reuses the emptied entry.
            const bool otherSpare = std::any_of(blocks.begin(), blocks.end(), [&](const StorageSlabs::Block& o)
                { return &o != &block && o.slotSize == block.slotSize && o.memoryType == block.memoryType && !o.free.empty(); });
            if (otherSpare)
            {
                if (block.mapped) vkUnmapMemory(device, block.memory);
                vkFreeMemory(device, block.memory, nullptr);
                if (slabs.liveBytes) *slabs.liveBytes -= (int64_t) StorageSlabs::kBlock;
                block = StorageSlabs::Block();
            }
        }
        return;
    }
    if (storage.mapped) vkUnmapMemory(device, storage.memory);
    vkFreeMemory(device, storage.memory, nullptr);
    if (slabs.liveBytes) *slabs.liveBytes -= (int64_t) storage.allocationBytes;
}

void VulkanVertexBufferBackend::recycleStorage(BufferKind kind, const BufferStorage& storage)
{
    if (!storage.buffer) return;    // an allocation that failed (see failedStorage) has nothing to pool or free
    // Retain only completed buffers, with a separate 64 MiB cap from in-flight renamed storage.
    // Idle pooled storage is released after kPoolIdleFrames so a quiet scene does not keep a busy scene's memory.
    if (mCtx->frameCounter >= mLastPoolTrim + 300)
    {
        mLastPoolTrim = mCtx->frameCounter;
        for (auto it = mStoragePool.begin(); it != mStoragePool.end();)
        {
            if (it->second.usedFrame + kPoolIdleFrames < mCtx->frameCounter)
            {
                mPooledBytes -= it->second.allocationBytes;
                mCtx->reap([device = mCtx->device, slabs = mSlabs, storage = it->second] { destroyStorage(device, *slabs, storage); });
                it = mStoragePool.erase(it);
            }
            else ++it;
        }
    }
    if (storage.allocationBytes <= kPoolCap - std::min<U64>(mPooledBytes, kPoolCap))
    {
        BufferStorage pooled = storage;
        pooled.usedFrame = mCtx->frameCounter;   // when it went idle, for trimming
        mStoragePool.emplace(std::make_pair(kind, storage.capacity), pooled);
        mPooledBytes += storage.allocationBytes;
    }
    else
    {
        // on the reaper: thousands of these ran inline during teardown (5 s of the exit), and on the render thread at runtime
        mCtx->reap([device = mCtx->device, slabs = mSlabs, storage] { destroyStorage(device, *slabs, storage); });
        ++mCtx->bufferPoolEvictions;
    }
}

void VulkanVertexBufferBackend::flushStoragePools()
{
    for (const auto& entry : mStoragePool) destroyStorage(mCtx->device, *mSlabs, entry.second);
    mStoragePool.clear();
    mPooledBytes = 0;
    for (const auto& entry : mDeviceStoragePool) destroyStorage(mCtx->device, *mDeviceSlabs, entry.second);
    mDeviceStoragePool.clear();
    mDevicePooledBytes = 0;
}

VkResult VulkanVertexBufferBackend::allocateHostMemory(const VkMemoryRequirements& req, uint32_t preferredType, VkDeviceMemory& outMem, uint32_t& outType)
{
    const VkMemoryPropertyFlags want = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
    auto tryAlloc = [&]() {
        VkMemoryAllocateInfo mai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
        mai.allocationSize = req.size;
        mai.memoryTypeIndex = preferredType;
        outType = preferredType;
        VkResult allocated = (mCtx->failMemoryTypes >> preferredType) & 1 ? VK_ERROR_OUT_OF_DEVICE_MEMORY : vkAllocateMemory(mCtx->device, &mai, nullptr, &outMem);
        if (allocated == VK_SUCCESS) return allocated;
        // VRAM peak (e.g. teleport overlap): spill to another host-visible type (system RAM) before giving up
        for (uint32_t i = 0; allocated != VK_SUCCESS && i < mCtx->memProps.memoryTypeCount; ++i)
        {
            if (i == preferredType || !(req.memoryTypeBits & (1u << i))) continue;
            if ((mCtx->memProps.memoryTypes[i].propertyFlags & want) != want || ((mCtx->failMemoryTypes >> i) & 1)) continue;
            mai.memoryTypeIndex = i;
            allocated = vkAllocateMemory(mCtx->device, &mai, nullptr, &outMem);
            if (allocated == VK_SUCCESS) outType = i;
        }
        return allocated;
    };
    VkResult allocated = tryAlloc();
    if (allocated != VK_SUCCESS && (!mStoragePool.empty() || !mDeviceStoragePool.empty()))
    {
        flushStoragePools();
        allocated = tryAlloc();
    }
    if (allocated != VK_SUCCESS && mCtx->failMemoryTypes == 0)
    {
        // Last-resort OOM recovery: wait for GPU idle, drain retired releases, and drop optional VRAM deviceCopy mirrors (~400+ MB).
        vkDeviceWaitIdle(mCtx->device);
        // Not collectReleasedResources(): the recording slot's releases belong to the unsubmitted command buffer, which still uses them.
        mCtx->collectFencedBatches(true);
        for (size_t i = 0; i < mCtx->slotCount; ++i)
            if (!mCtx->recording || i != mCtx->currentSlot) mCtx->collectSlot(i);
        for (auto& kv : mBuffers)
        {
            if (kv.second.deviceCopy.buffer && (!mCtx->recording || kv.second.usedFrame != mCtx->frameCounter))
            {
                destroyStorage(mCtx->device, *mDeviceSlabs, kv.second.deviceCopy);
                kv.second.deviceCopy = BufferStorage{};
                ++kv.second.demotions;
                mDeviceBytes -= kv.second.size;
                ++mCtx->bufferDemotions;
            }
        }
        mCtx->bufferVramBytes = mDeviceBytes;
        flushStoragePools();
        allocated = tryAlloc();
    }
    return allocated;
}

// Out of memory after every recovery step: hand back storage without a buffer. Uploads to it are dropped and draws that use it are
// skipped (the geometry is missing until the buffer is rebuilt), which beats aborting the viewer mid-session.
VulkanVertexBufferBackend::BufferStorage VulkanVertexBufferBackend::failedStorage(BufferStorage& b, VkDeviceSize bytes, VkResult result)
{
    fprintf(stderr, "WARNING: vertex/index buffer (%llu bytes) not allocated, VkResult %d\n", (unsigned long long) bytes, (int) result);
    vkDestroyBuffer(mCtx->device, b.buffer, nullptr);
    ++mCtx->bufferAllocationFailures;
    return BufferStorage{};
}

VulkanVertexBufferBackend::BufferStorage VulkanVertexBufferBackend::createStorage(BufferKind kind, U32 size)
{
    const VkDeviceSize capacity = (VkDeviceSize(size) + 4095) & ~VkDeviceSize(4095);
    auto available = mStoragePool.lower_bound(std::make_pair(kind, capacity));
    if (available != mStoragePool.end() && available->first.first == kind && available->first.second <= capacity * 2)
    {
        BufferStorage b = available->second;
        mPooledBytes -= b.allocationBytes;
        mStoragePool.erase(available);
        b.usedFrame = 0;
        ++mCtx->bufferPoolHits;
        return b;
    }
    BufferStorage b;
    b.capacity = capacity;

    VkBufferCreateInfo bci{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
    bci.size = capacity;
    bci.usage = (kind == BufferKind::Vertex ? (VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | VK_BUFFER_USAGE_STORAGE_BUFFER_BIT) : VK_BUFFER_USAGE_INDEX_BUFFER_BIT) | VK_BUFFER_USAGE_TRANSFER_SRC_BIT;
    VK_CHECK(vkCreateBuffer(mCtx->device, &bci, nullptr, &b.buffer));
    ++mCtx->bufferAllocations;
    VkMemoryRequirements req;
    vkGetBufferMemoryRequirements(mCtx->device, b.buffer, &req);
    const uint32_t memoryType = mCtx->findMemoryType(req.memoryTypeBits, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
    mSlabs->liveBytes = &mCtx->hostBufferMemBytes;
    if (req.size <= StorageSlabs::kMaxSlot && req.alignment <= StorageSlabs::kMaxSlot)
    {
        VkDeviceSize slotSize = StorageSlabs::kMinSlot;
        while (slotSize < req.size || slotSize < req.alignment) slotSize *= 2;
        std::unique_lock<std::mutex> lock(mSlabs->mutex);
        auto& blocks = mSlabs->blocks;
        size_t index = 0;
        while (index < blocks.size() && (blocks[index].slotSize != slotSize || !(req.memoryTypeBits & (1u << blocks[index].memoryType)) || (mCtx->memProps.memoryTypes[blocks[index].memoryType].propertyFlags & (VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT)) != (VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT) || blocks[index].free.empty())) ++index;
        if (index == blocks.size())
        {
            lock.unlock();
            StorageSlabs::Block block;
            block.slotSize = slotSize;
            VkMemoryRequirements slabReq = req;
            slabReq.size = StorageSlabs::kBlock;
            VkResult allocated = allocateHostMemory(slabReq, memoryType, block.memory, block.memoryType);
            if (allocated != VK_SUCCESS) return failedStorage(b, req.size, allocated);
            mSlabs->device = mCtx->device;
            ++mCtx->bufferMemoryAllocations;
            mCtx->hostBufferMemBytes += (int64_t) StorageSlabs::kBlock;
            VK_CHECK(vkMapMemory(mCtx->device, block.memory, 0, VK_WHOLE_SIZE, 0, (void**) &block.mapped));
            for (uint32_t slot = (uint32_t) (StorageSlabs::kBlock / slotSize); slot-- > 0;) block.free.push_back(slot);
            lock.lock();
            size_t released = 0;
            while (released < blocks.size() && blocks[released].memory != VK_NULL_HANDLE) ++released;
            if (released < blocks.size()) { blocks[released] = std::move(block); index = released; }
            else { index = blocks.size(); blocks.push_back(std::move(block)); }
        }
        auto& block = blocks[index];
        b.block = (int32_t) index;
        b.slot = block.free.back();
        block.free.pop_back();
        b.memory = block.memory;
        b.mapped = block.mapped + b.slot * slotSize;
        b.allocationBytes = slotSize;
        VK_CHECK(vkBindBufferMemory(mCtx->device, b.buffer, b.memory, b.slot * slotSize));
        return b;
    }
    b.allocationBytes = req.size;
    uint32_t actualType = memoryType;
    VkResult allocated = allocateHostMemory(req, memoryType, b.memory, actualType);
    if (allocated != VK_SUCCESS) return failedStorage(b, req.size, allocated);
    ++mCtx->bufferMemoryAllocations;
    mCtx->hostBufferMemBytes += (int64_t) req.size;
    VK_CHECK(vkBindBufferMemory(mCtx->device, b.buffer, b.memory, 0));
    VK_CHECK(vkMapMemory(mCtx->device, b.memory, 0, VK_WHOLE_SIZE, 0, (void**) &b.mapped));

    return b;
}

void VulkanVertexBufferBackend::allocateWithId(BufferKind kind, U32 size, U64 id)
{
    Buf b;
    static_cast<BufferStorage&>(b) = createStorage(kind, size);
    b.size = size;
    b.kind = kind;
    b.uploadFrame = mCtx->frameCounter;
    mNextId = id + 1;
    mBytes += b.allocationBytes;
    Buf& stored = mBuffers[id] = std::move(b);
    if (mById.size() <= id) mById.resize(id + 1024, nullptr);
    mById[id] = &stored;
}

void VulkanVertexBufferBackend::allocate(BufferKind kind, U32 size, BufferHandle& handle, U8*& data)
{
    handle.id = mNextId;
    allocateWithId(kind, size, handle.id);

    // the CPU shadow copy LLVertexBuffer writes through its striders (ll_aligned_malloc_16 in the viewer)
    data = (U8*) _aligned_malloc(size, 16);
    memset(data, 0, size);
}

void VulkanVertexBufferBackend::free(BufferKind, U32 size, BufferHandle handle, U8* data)
{
    if (data)
    {
        _aligned_free(data);
    }
    auto it = mBuffers.find(handle.id);
    if (it == mBuffers.end())
    {
        return;
    }
    dropDeviceCopy(it->second);
    const BufferStorage storage = it->second;
    auto retired = std::move(it->second.retired);
    mBytes -= storage.allocationBytes;
    for (const auto& version : retired)
    {
        mRetiredBytes -= version.allocationBytes;
        mBytes -= version.allocationBytes;
    }
    const auto kind = it->second.kind;
    if (!mCtx->batch.cmd && mCtx->fencedBatches.empty() && (!storage.usedFrame || storage.usedFrame <= mCtx->completedFrame) &&
        std::all_of(retired.begin(), retired.end(), [&](const BufferStorage& v) { return !v.usedFrame || v.usedFrame <= mCtx->completedFrame; }))
    {
        recycleStorage(kind, storage);
        for (const auto& version : retired) recycleStorage(kind, version);
    }
    else
    {
        mCtx->deferRelease([this, kind, storage, retired=std::move(retired)] {
            recycleStorage(kind, storage);
            for (const auto& version : retired) recycleStorage(kind, version);
        });
    }
    if (mCurVBp == &it->second) mCurVBp = nullptr;
    if (mCurIBp == &it->second) mCurIBp = nullptr;
    mById[handle.id] = nullptr;
    mBuffers.erase(it);
    (void)size;
    if (mBoundVB == handle) mBoundVB = {};
    if (mBoundIB == handle) mBoundIB = {};
}

void VulkanVertexBufferBackend::createStatic(BufferKind, BufferHandle&, U32, const void*)
{
    fprintf(stderr, "FATAL: createStatic() is the deferred-upload (Apple) path; usesDeferredUpload() is false\n");
    abort();
}

void VulkanVertexBufferBackend::bind(BufferKind kind, BufferHandle handle)
{
    (kind == BufferKind::Vertex ? mBoundVB : mBoundIB) = handle;
}

bool VulkanVertexBufferBackend::isBound(BufferKind kind, BufferHandle handle) const
{
    return (kind == BufferKind::Vertex ? mBoundVB : mBoundIB) == handle;
}

void VulkanVertexBufferBackend::upload(BufferKind kind, BufferHandle handle, U32 start, U32 end, const void* data)
{
    if (!isBound(kind, handle))
    {
        ++uploadsWithoutBind; // GL would have written into whatever was bound; Vulkan does not care
    }
    auto it = mBuffers.find(handle.id);
    if (it == mBuffers.end() || end >= it->second.size)
    {
        fprintf(stderr, "FATAL: upload outside the buffer\n");
        abort();
    }
    auto& buffer = it->second;
    if (!buffer.buffer) return;     // its allocation failed (see failedStorage)
    dropDeviceCopy(buffer);
    buffer.uploadFrame = mCtx->frameCounter;
    const size_t len = (size_t) end - start + 1;
    if (buffer.shadow.size() != buffer.size) buffer.shadow.assign(buffer.size, 0);
    if (buffer.usedFrame > mCtx->completedFrame) mCtx->refreshCompleted();
    auto safe = [&](const BufferStorage& storage) {
        return !storage.usedFrame || storage.usedFrame <= mCtx->completedFrame;
    };
    if (!safe(buffer))
    {
        auto available = std::find_if(buffer.retired.begin(), buffer.retired.end(), safe);
        // shortcut: extra backing storage is capped at 64 MiB; suballocate streaming storage if this fallback is frequent.
        if (available == buffer.retired.end() && mRetiredBytes + buffer.allocationBytes > kRetiredCap)
        {
            if (mCtx->recording) mCtx->flushCommands(VkContext::Stall::BufferReuse);
            else
            {
                const auto start=std::chrono::steady_clock::now();
                mCtx->waitForFrame(mCtx->submittedFrame);
                mCtx->recordStall(VkContext::Stall::BufferReuse,start);
            }
            for (auto& entry : mBuffers)
            {
                entry.second.usedFrame = 0;
                for (auto& retired : entry.second.retired) retired.usedFrame = 0;
            }
        }
        else
        {
            BufferStorage replacement;
            if (available != buffer.retired.end())
            {
                replacement = *available;
                buffer.retired.erase(available);
            }
            else
            {
                replacement = createStorage(buffer.kind, buffer.size);
                if (!replacement.buffer) return;   // keep the current storage; this update is lost
                mBytes += replacement.allocationBytes;
                mRetiredBytes += replacement.allocationBytes;
            }
            // Partial uploads must preserve every byte not included in this update.
            if (start > 0) memcpy(replacement.mapped, buffer.shadow.data(), start);
            if (end + 1 < buffer.size) memcpy(replacement.mapped + end + 1, buffer.shadow.data() + end + 1, buffer.size - (end + 1));
            buffer.retired.push_back(buffer);
            static_cast<BufferStorage&>(buffer) = replacement;
            ++mCtx->bufferRenames;
        }
    }
    memcpy(buffer.shadow.data() + start, data, len);
    buffer.usedFrame = 0;
    memcpy(buffer.mapped + start, data, len);
}

// ----------------------------------------------------------------------------------------------------------------
// Vertex buffer backend: vertex input and draws

void VulkanVertexBufferBackend::setBuffers(BufferHandle vb, BufferHandle ib, U32 attribMask, const U32* offsets)
{
    if (!(vb == mCurVB)) mCurVBp = nullptr;
    if (!(ib == mCurIB)) mCurIBp = nullptr;
    mCurVB = vb;
    mCurIB = ib;
    mAttribMask = attribMask;
    memcpy(mOffsets, offsets, sizeof(mOffsets));
    mBoundVB = vb;
    mBoundIB = ib;
}

// Everything vkCreateGraphicsPipelines reads lives in the job, which is never moved: its create-info structures point into itself.
struct VulkanVertexBufferBackend::PipelineJob
{
    PipelineKey keyData{};
    std::shared_ptr<std::atomic<int>> refs;
    std::vector<VkVertexInputBindingDescription> bindings;
    std::vector<VkVertexInputAttributeDescription> attribs;
    VkPipelineShaderStageCreateInfo stages[3]{};
    VkPipelineVertexInputStateCreateInfo vi{VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
    VkPipelineInputAssemblyStateCreateInfo ia{VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};
    VkPipelineViewportStateCreateInfo vp{VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};
    VkPipelineViewportDepthClipControlCreateInfoEXT clip{VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_DEPTH_CLIP_CONTROL_CREATE_INFO_EXT};
    VkPipelineRasterizationStateCreateInfo rs{VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
    VkPipelineMultisampleStateCreateInfo ms{VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
    VkPipelineColorBlendAttachmentState blendAttachments[4]{};
    VkPipelineColorBlendStateCreateInfo cb{VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
    VkDynamicState dyn[7] = {
        VK_DYNAMIC_STATE_VIEWPORT,
        VK_DYNAMIC_STATE_SCISSOR,
        VK_DYNAMIC_STATE_CULL_MODE,
        VK_DYNAMIC_STATE_FRONT_FACE,
        VK_DYNAMIC_STATE_DEPTH_TEST_ENABLE,
        VK_DYNAMIC_STATE_DEPTH_WRITE_ENABLE,
        VK_DYNAMIC_STATE_DEPTH_COMPARE_OP
    };
    VkPipelineDynamicStateCreateInfo ds{VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO};
    VkPipelineDepthStencilStateCreateInfo dss{VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO};
    VkPipelineRenderingCreateInfo ri{VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO};
    VkPipelineCreationFeedback feedback{};
    VkPipelineCreationFeedbackCreateInfo feedbackInfo{VK_STRUCTURE_TYPE_PIPELINE_CREATION_FEEDBACK_CREATE_INFO};
    VkGraphicsPipelineCreateInfo gp{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO};
    VkPipeline pipeline = VK_NULL_HANDLE;
    double ms_taken = 0;
    bool cacheHit = false;
};

void VulkanVertexBufferBackend::runPipelineJob(PipelineJob& job)
{
    const auto start = std::chrono::steady_clock::now();
    VK_CHECK(vkCreateGraphicsPipelines(mCtx->device, mCtx->pipelineCache, 1, &job.gp, nullptr, &job.pipeline));
    job.ms_taken = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
    job.cacheHit = (job.feedback.flags & VK_PIPELINE_CREATION_FEEDBACK_VALID_BIT) &&
                   (job.feedback.flags & VK_PIPELINE_CREATION_FEEDBACK_APPLICATION_PIPELINE_CACHE_HIT_BIT);
}

void VulkanVertexBufferBackend::drainCompiledPipelines()
{
    if (!mJobDoneCount.load()) return;
    std::vector<PipelineJob*> done;
    {
        std::lock_guard<std::mutex> lock(mJobMutex);
        done.swap(mJobDone);
        mJobDoneCount = 0;
    }
    for (PipelineJob* job : done)
    {
        mPipelines[job->keyData] = job->pipeline;
        mPending.erase(job->keyData);
        mCtx->pipelineCreationMs += job->ms_taken;
        ++mCtx->pipelinesCreated;
        if (job->cacheHit) ++mCtx->pipelineCacheHits;
        delete job;
    }
}

void VulkanVertexBufferBackend::waitForPipelineJobs()
{
    std::unique_lock<std::mutex> lock(mJobMutex);
    mJobIdle.wait(lock, [this] { return mJobsInFlight == 0; });
}

void VulkanVertexBufferBackend::startPipelineWorkers()
{
    if (!mJobThreads.empty()) return;
    const unsigned count = std::clamp(std::thread::hardware_concurrency() / 4, 1u, 3u);
    for (unsigned i = 0; i < count; ++i)
    {
        mJobThreads.emplace_back([this] {
            for (;;)
            {
                PipelineJob* job = nullptr;
                {
                    std::unique_lock<std::mutex> lock(mJobMutex);
                    mJobWake.wait(lock, [this] { return mJobStop || !mJobQueue.empty(); });
                    if (mJobQueue.empty()) return;   // stopping, and nothing left
                    job = mJobQueue.front();
                    mJobQueue.pop_front();
                }
                runPipelineJob(*job);
                job->refs->fetch_sub(1);
                {
                    std::lock_guard<std::mutex> lock(mJobMutex);
                    mJobDone.push_back(job);
                    mJobDoneCount = mJobDone.size();
                    --mJobsInFlight;
                }
                mJobIdle.notify_all();
            }
        });
    }
}

void VulkanVertexBufferBackend::stopPipelineWorkers()
{
    {
        std::lock_guard<std::mutex> lock(mJobMutex);
        mJobStop = true;
    }
    mJobWake.notify_all();
    for (auto& thread : mJobThreads) thread.join();
    mJobThreads.clear();
}

VkPipeline VulkanVertexBufferBackend::getPipeline(U32 mode, bool vertexInput)
{
    const RecordedState& st = mState->s;

    PipelineKey key;
    memset(&key, 0, sizeof(key));
    key.attribMask = vertexInput ? mAttribMask : 0;
    key.vertexInput = vertexInput;
    key.topology = (U8) mode;
    key.polygonMode = (U8) (st.polygonMode & 0xFF);
    key.blendEnable = st.blend;
    memcpy(key.factors, st.blendFactors, 4);
    key.colorMask = (U8) ((st.colorMask[0] ? 1u : 0u) | (st.colorMask[1] ? 2u : 0u) |
                         (st.colorMask[2] ? 4u : 0u) | (st.colorMask[3] ? 8u : 0u));
    key.depthClamp = st.depthClamp && mCtx->depthClamp;
    key.program = mCtx->program ? mCtx->program->id : 0;
    auto formats = mCtx->framebuffers->colorFormats();
    memcpy(key.colors, formats.data(), sizeof(key.colors));
    key.depth = mCtx->framebuffers->depthFormat();
    key.colorCount = mCtx->framebuffers->colorCount();

    if (mLastPipeline && mHasLastKey && mLastKey == key)
    {
        return mLastPipeline;
    }
    drainCompiledPipelines();
    const bool async = mCtx->asyncPipelines && mCtx->syncPipelineScopes == 0;
    auto it = mPipelines.find(key);
    if (it == mPipelines.end() && !async && mPending.count(key))
    {
        waitForPipelineJobs();   // a synchronous caller needs the pipeline a worker is building
        drainCompiledPipelines();
        it = mPipelines.find(key);
    }
    if (it != mPipelines.end())
    {
        mLastKey = key;
        mHasLastKey = true;
        mLastPipeline = it->second;
        return it->second;
    }
    if (mPending.count(key))
    {
        return VK_NULL_HANDLE;
    }

    if (!mCtx->program)
    {
        fprintf(stderr, "FATAL: no current program (LLShaderBackend::use() sets it in the viewer)\n");
        abort();
    }

    PipelineJob* jobPtr = new PipelineJob;
    PipelineJob& j = *jobPtr;
    j.keyData = key;
    j.refs = mCtx->program->compileRefs;
    VkProgram& program = *mCtx->program;

    j.stages[0].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    j.stages[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
    j.stages[0].module = program.vs;
    j.stages[0].pName = "main";
    j.stages[1].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    j.stages[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
    j.stages[1].module = program.fs;
    j.stages[1].pName = "main";
    j.stages[2].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    j.stages[2].stage = VK_SHADER_STAGE_GEOMETRY_BIT;
    j.stages[2].module = program.gs;
    j.stages[2].pName = "main";

    // vertex input from the attribute mask: one binding per attribute array (LLVertexBuffer stores each
    // attribute as its own array inside the buffer), binding index = attribute location = AttributeType.
    if (vertexInput)
    {
        for (int t = 0; t < TYPE_MAX; ++t)
        {
            if (!(mAttribMask & (1u << t)))
            {
                continue;
            }
            j.bindings.push_back({(uint32_t) t, kTypeSize[t], VK_VERTEX_INPUT_RATE_VERTEX});
            j.attribs.push_back({(uint32_t) t, (uint32_t) t, attribute_format(t), t == TYPE_TEXTURE_INDEX ? 12u : 0u});
        }
    }
    j.vi.vertexBindingDescriptionCount = (uint32_t) j.bindings.size();
    j.vi.pVertexBindingDescriptions = j.bindings.data();
    j.vi.vertexAttributeDescriptionCount = (uint32_t) j.attribs.size();
    j.vi.pVertexAttributeDescriptions = j.attribs.data();

    VkPrimitiveTopology topo;
    switch (mode) // LLRender::eGeomModes
    {
    case 0: topo = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST; break;
    case 1: topo = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP; break;
    case 2: topo = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_FAN; break;
    case 3: topo = VK_PRIMITIVE_TOPOLOGY_POINT_LIST; break;
    case 4: topo = VK_PRIMITIVE_TOPOLOGY_LINE_LIST; break;
    case 5: topo = VK_PRIMITIVE_TOPOLOGY_LINE_STRIP; break;
    default:
        fprintf(stderr, "FATAL: LLRender::LINE_LOOP has no Vulkan topology (needs an index rewrite)\n");
        abort();
    }
    j.ia.topology = topo;

    j.vp.viewportCount = 1;
    j.vp.scissorCount = 1;
    // GL's clip depth range is -1..1; without this Vulkan clips everything with z < 0
    j.clip.negativeOneToOne = VK_TRUE;
    if (mCtx->depthClipControl)
    {
        j.vp.pNext = &j.clip;
    }

    j.rs.polygonMode = st.polygonMode == GL_LINE ? VK_POLYGON_MODE_LINE : st.polygonMode == GL_POINT ? VK_POLYGON_MODE_POINT : VK_POLYGON_MODE_FILL;
    j.rs.cullMode = VK_CULL_MODE_NONE;
    j.rs.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE;
    j.rs.lineWidth = 1.0f;
    j.rs.depthClampEnable = key.depthClamp;

    j.ms.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;

    VkPipelineColorBlendAttachmentState cba{};
    cba.blendEnable = st.blend ? VK_TRUE : VK_FALSE;
    cba.srcColorBlendFactor = blend_factor(st.blendFactors[0]);
    cba.dstColorBlendFactor = blend_factor(st.blendFactors[1]);
    cba.colorBlendOp = VK_BLEND_OP_ADD;
    cba.srcAlphaBlendFactor = blend_factor(st.blendFactors[2]);
    cba.dstAlphaBlendFactor = blend_factor(st.blendFactors[3]);
    cba.alphaBlendOp = VK_BLEND_OP_ADD;
    cba.colorWriteMask = (st.colorMask[0] ? VK_COLOR_COMPONENT_R_BIT : 0) | (st.colorMask[1] ? VK_COLOR_COMPONENT_G_BIT : 0) |
                         (st.colorMask[2] ? VK_COLOR_COMPONENT_B_BIT : 0) | (st.colorMask[3] ? VK_COLOR_COMPONENT_A_BIT : 0);
    for (auto& attachment : j.blendAttachments) attachment = cba;
    j.cb.attachmentCount = key.colorCount;
    j.cb.pAttachments = j.blendAttachments;

    // Viewport, scissor, cull mode, front face, and depth test/write/compare are Vulkan 1.3 core dynamic state.
    j.ds.dynamicStateCount = 7;
    j.ds.pDynamicStates = j.dyn;

    // GL depth functions (GL_NEVER .. GL_ALWAYS = 0x200 .. 0x207) are in the same order as VkCompareOp.
    j.dss.depthTestEnable = VK_FALSE;
    j.dss.depthWriteEnable = VK_FALSE;
    j.dss.depthCompareOp = VK_COMPARE_OP_LESS;

    j.ri.colorAttachmentCount = key.colorCount;
    j.ri.pColorAttachmentFormats = j.keyData.colors;
    j.ri.depthAttachmentFormat = key.depth;

    j.gp.pNext = &j.ri;
    j.gp.stageCount = program.gs ? 3 : 2;
    j.gp.pStages = j.stages;
    j.gp.pVertexInputState = &j.vi;
    j.gp.pInputAssemblyState = &j.ia;
    j.gp.pViewportState = &j.vp;
    j.gp.pRasterizationState = &j.rs;
    j.gp.pMultisampleState = &j.ms;
    j.gp.pDepthStencilState = &j.dss;
    j.gp.pColorBlendState = &j.cb;
    j.gp.pDynamicState = &j.ds;
    j.gp.layout = program.pipelineLayout;

    j.feedbackInfo.pPipelineCreationFeedback = &j.feedback;
    j.ri.pNext = &j.feedbackInfo;

    if (async)
    {
        startPipelineWorkers();
        j.refs->fetch_add(1);
        mPending.insert(j.keyData);
        {
            std::lock_guard<std::mutex> lock(mJobMutex);
            mJobQueue.push_back(jobPtr);
            ++mJobsInFlight;
        }
        mJobWake.notify_one();
        return VK_NULL_HANDLE;
    }

    runPipelineJob(j);
    mCtx->pipelineCreationMs += j.ms_taken;
    ++mCtx->pipelinesCreated;
    if (j.cacheHit) ++mCtx->pipelineCacheHits;
    const VkPipeline pipeline = j.pipeline;
    mPipelines[j.keyData] = pipeline;
    mLastKey = key;
    mHasLastKey = true;
    mLastPipeline = pipeline;
    delete jobPtr;
    return pipeline;
}

VulkanVertexBufferBackend::Buf& VulkanVertexBufferBackend::resolve(BufferHandle h, Buf*& cache)
{
    if (!cache)
    {
        cache = h.id < mById.size() ? mById[h.id] : nullptr;
        if (!cache)
        {
            fprintf(stderr, "FATAL: draw with a buffer that was freed or never allocated\n");
            abort();
        }
    }
    cache->usedFrame = mCtx->frameCounter;
    // Size-based VRAM promotion policy:
    // - Small buffers (< 32 KiB): promote once after 240 untouched frames (never re-promote after demotion).
    // - Large buffers (>= 32 KiB): promote after 120 untouched frames, or after a long 1800-frame cooldown if demoted once.
    const bool largeBuf = cache->size >= 32768u;
    const bool eligible = largeBuf
        ? ((cache->demotions == 0 && cache->uploadFrame + 120ull < mCtx->frameCounter) ||
           (cache->demotions == 1 && cache->uploadFrame + 1800ull < mCtx->frameCounter))
        : (cache->demotions == 0 && cache->uploadFrame + 240ull < mCtx->frameCounter);
    if (cache->buffer && !cache->deviceCopy.buffer && cache->size && eligible && mDeviceBytes + cache->size <= kDeviceCap)
    {
        if (mPromotionFrame != mCtx->frameCounter) { mPromotionFrame = mCtx->frameCounter; mPromotionsThisFrame = 0; }
        if (mPromotionsThisFrame < kPromotionsPerFrame) { ++mPromotionsThisFrame; promote(*cache); }
    }
    return *cache;
}

VulkanVertexBufferBackend::BufferStorage VulkanVertexBufferBackend::createDeviceStorage(BufferKind kind, U32 size)
{
    const VkDeviceSize capacity = (VkDeviceSize(size) + 4095) & ~VkDeviceSize(4095);
    auto available = mDeviceStoragePool.lower_bound(std::make_pair(kind, capacity));
    if (available != mDeviceStoragePool.end() && available->first.first == kind && available->first.second <= capacity * 2)
    {
        BufferStorage b = available->second;
        mDevicePooledBytes -= b.allocationBytes;
        mDeviceStoragePool.erase(available);
        b.usedFrame = 0;
        return b;
    }
    BufferStorage b;
    b.capacity = capacity;
    VkBufferCreateInfo bci{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
    bci.size = capacity;
    bci.usage = (kind == BufferKind::Vertex ? (VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | VK_BUFFER_USAGE_STORAGE_BUFFER_BIT) : VK_BUFFER_USAGE_INDEX_BUFFER_BIT) | VK_BUFFER_USAGE_TRANSFER_DST_BIT;
    VK_CHECK(vkCreateBuffer(mCtx->device, &bci, nullptr, &b.buffer));
    VkMemoryRequirements req;
    vkGetBufferMemoryRequirements(mCtx->device, b.buffer, &req);
    const uint32_t memoryType = mCtx->findMemoryType(req.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
    mDeviceSlabs->device = mCtx->device;
    if (req.size <= StorageSlabs::kMaxSlot && req.alignment <= StorageSlabs::kMaxSlot)
    {
        VkDeviceSize slotSize = StorageSlabs::kMinSlot;
        while (slotSize < req.size || slotSize < req.alignment) slotSize *= 2;
        std::lock_guard<std::mutex> lock(mDeviceSlabs->mutex);
        auto& blocks = mDeviceSlabs->blocks;
        size_t index = 0;
        while (index < blocks.size() && (blocks[index].slotSize != slotSize || blocks[index].memoryType != memoryType || blocks[index].free.empty())) ++index;
        if (index == blocks.size())
        {
            size_t released = 0;
            while (released < blocks.size() && blocks[released].memory != VK_NULL_HANDLE) ++released;
            StorageSlabs::Block block;
            block.slotSize = slotSize;
            block.memoryType = memoryType;
            VkMemoryAllocateInfo mai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
            mai.allocationSize = StorageSlabs::kBlock;
            mai.memoryTypeIndex = memoryType;
            if (vkAllocateMemory(mCtx->device, &mai, nullptr, &block.memory) != VK_SUCCESS)
            {
                vkDestroyBuffer(mCtx->device, b.buffer, nullptr);
                b.buffer = VK_NULL_HANDLE;
                return b;
            }
            for (uint32_t slot = (uint32_t) (StorageSlabs::kBlock / slotSize); slot-- > 0;) block.free.push_back(slot);
            if (released < blocks.size()) { blocks[released] = std::move(block); index = released; }
            else blocks.push_back(std::move(block));
        }
        auto& block = blocks[index];
        b.block = (int32_t) index;
        b.slot = block.free.back();
        block.free.pop_back();
        b.memory = block.memory;
        b.allocationBytes = slotSize;
        VK_CHECK(vkBindBufferMemory(mCtx->device, b.buffer, b.memory, b.slot * slotSize));
        return b;
    }
    VkMemoryAllocateInfo mai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
    mai.allocationSize = req.size;
    b.allocationBytes = req.size;
    mai.memoryTypeIndex = memoryType;
    if (vkAllocateMemory(mCtx->device, &mai, nullptr, &b.memory) != VK_SUCCESS)
    {
        vkDestroyBuffer(mCtx->device, b.buffer, nullptr);
        b.buffer = VK_NULL_HANDLE;
        return b;
    }
    VK_CHECK(vkBindBufferMemory(mCtx->device, b.buffer, b.memory, 0));
    return b;
}

void VulkanVertexBufferBackend::recycleDeviceStorage(BufferKind kind, const BufferStorage& storage)
{
    if (mCtx->frameCounter >= mLastDevicePoolTrim + 300)
    {
        mLastDevicePoolTrim = mCtx->frameCounter;
        for (auto it = mDeviceStoragePool.begin(); it != mDeviceStoragePool.end();)
        {
            if (it->second.usedFrame + kPoolIdleFrames < mCtx->frameCounter)
            {
                mDevicePooledBytes -= it->second.allocationBytes;
                mCtx->reap([device = mCtx->device, slabs = mDeviceSlabs, storage = it->second] { destroyStorage(device, *slabs, storage); });
                it = mDeviceStoragePool.erase(it);
            }
            else ++it;
        }
    }
    if (storage.allocationBytes <= kDevicePoolCap - std::min<U64>(mDevicePooledBytes, kDevicePoolCap))
    {
        BufferStorage pooled = storage;
        pooled.usedFrame = mCtx->frameCounter;
        mDeviceStoragePool.emplace(std::make_pair(kind, storage.capacity), pooled);
        mDevicePooledBytes += storage.allocationBytes;
    }
    else
    {
        mCtx->reap([device = mCtx->device, slabs = mDeviceSlabs, storage] { destroyStorage(device, *slabs, storage); });
    }
}

void VulkanVertexBufferBackend::promote(Buf& b)
{
    BufferStorage dev = createDeviceStorage(b.kind, b.size);
    if (!dev.buffer)
    {
        b.uploadFrame = mCtx->frameCounter;                 // VRAM full: keep drawing from host memory and do not retry every draw
        return;
    }
    b.deviceCopy = dev;
    mDeviceBytes += b.size;
    ++mCtx->bufferPromotions;
    mCtx->bufferVramBytes = mDeviceBytes;
    // The batch is submitted ahead of the frame commands that hold this draw, and the barrier orders the copy before their reads.
    VkCommandBuffer cmd = mCtx->batchCommands();
    const VkBufferCopy region{0, 0, b.size};
    vkCmdCopyBuffer(cmd, b.buffer, b.deviceCopy.buffer, 1, &region);
    VkBufferMemoryBarrier barrier{VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER};
    barrier.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
    barrier.dstAccessMask = b.kind == BufferKind::Vertex ? VK_ACCESS_VERTEX_ATTRIBUTE_READ_BIT : VK_ACCESS_INDEX_READ_BIT;
    barrier.srcQueueFamilyIndex = barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    barrier.buffer = b.deviceCopy.buffer;
    barrier.size = VK_WHOLE_SIZE;
    vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_VERTEX_INPUT_BIT, 0, 0, nullptr, 1, &barrier, 0, nullptr);
}

void VulkanVertexBufferBackend::dropDeviceCopy(Buf& b)
{
    if (!b.deviceCopy.buffer) return;
    ++b.demotions;
    const auto kind = b.kind;
    const BufferStorage dev = b.deviceCopy;
    b.deviceCopy = BufferStorage{};
    mCtx->deferRelease([this, kind, dev] { recycleDeviceStorage(kind, dev); });
    mDeviceBytes -= b.size;
    ++mCtx->bufferDemotions;
    mCtx->bufferVramBytes = mDeviceBytes;
}

bool VulkanVertexBufferBackend::recordCommon(U32 mode, bool indexed, bool vertexInput)
{
    if (!mCtx->framebuffers->ensureFrame()) throw std::runtime_error("Draw attempted while Vulkan window is minimized");
    if (!mCtx->framebuffers->drawable()) { ++mCtx->pipelineDrawsSkipped; return false; }    // render target without memory
    if (!mCtx->program) throw std::runtime_error("Vulkan draw requires a bound shader");
    const RecordedState& st = mState->s;
    VkCommandBuffer cmd = mCtx->slot().cmd;
    const auto renderExtent = mCtx->framebuffers->extent();
    const bool offscreen = mCtx->framebuffers->getBound() != 0;
    const float fbH = (float) renderExtent.height;

    // Resolving a missing texture can submit pending commands; bind pipeline state afterwards.
    mCtx->framebuffers->prepareDraw();
    mCtx->program->prepareDraw();
    mCtx->framebuffers->beginRendering();
    const VkPipeline pipeline = getPipeline(mode, vertexInput);
    if (!pipeline)
    {
        ++mCtx->pipelineDrawsSkipped;   // still compiling; the draw is dropped and appears once the worker finishes
        return false;
    }
    auto& dc = mCtx->cache();
    if (dc.pipeline != pipeline)
    {
        vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline);
        dc.pipeline = pipeline;
    }   // uniform block snapshot and descriptor sets of the current program

    // GL's window origin is bottom-left, Vulkan's is top-left. A negative viewport height flips Y so that GL
    // clip space, GL winding and GL viewport rectangles keep working unchanged (core since Vulkan 1.1).
    int vx = st.viewport[2] ? st.viewport[0] : 0, vy = st.viewport[2] ? st.viewport[1] : 0;
    int vw = st.viewport[2] ? st.viewport[2] : (int) renderExtent.width, vh = st.viewport[2] ? st.viewport[3] : (int) renderExtent.height;
    // Offscreen row zero is GL's texture bottom; the window needs a Y flip for presentation.
    VkViewport viewport{(float) vx, offscreen ? (float) vy : fbH - (float) vy, (float) vw,
                         offscreen ? (float) vh : -(float) vh, 0.0f, 1.0f};
    if (!dc.viewportSet || memcmp(&dc.viewport, &viewport, sizeof(viewport)) != 0)
    {
        vkCmdSetViewport(cmd, 0, 1, &viewport);
        dc.viewport = viewport;
    }

    VkRect2D scissor{{0, 0}, renderExtent};
    if (st.scissorTest)
    {
        int x0 = std::clamp(st.scissor[0], 0, (int) renderExtent.width);
        int y0 = std::clamp(st.scissor[1], 0, (int) renderExtent.height);
        int x1 = std::clamp(st.scissor[0] + std::max(0, st.scissor[2]), x0, (int) renderExtent.width);
        int y1 = std::clamp(st.scissor[1] + std::max(0, st.scissor[3]), y0, (int) renderExtent.height);
        scissor.offset = {x0, offscreen ? y0 : (int) renderExtent.height - y1};
        scissor.extent = {(uint32_t) (x1 - x0), (uint32_t) (y1 - y0)};
    }
    if (!dc.viewportSet || memcmp(&dc.scissor, &scissor, sizeof(scissor)) != 0)
    {
        vkCmdSetScissor(cmd, 0, 1, &scissor);
        dc.scissor = scissor;
    }
    dc.viewportSet = true;

    const VkCullModeFlags cullMode = !st.cull ? VK_CULL_MODE_NONE : st.cullFace == GL_FRONT ? VK_CULL_MODE_FRONT_BIT : VK_CULL_MODE_BACK_BIT;
    const VkFrontFace frontFace = offscreen ? VK_FRONT_FACE_CLOCKWISE : VK_FRONT_FACE_COUNTER_CLOCKWISE;
    const VkBool32 depthTestEnable = st.depthTest ? VK_TRUE : VK_FALSE;
    const VkBool32 depthWriteEnable = (st.depthTest && st.depthWrite) ? VK_TRUE : VK_FALSE;
    const VkCompareOp depthCompareOp = (VkCompareOp) (st.depthFunc - GL_NEVER);
    if (!dc.dynStateSet || dc.cullMode != cullMode)
    {
        vkCmdSetCullMode(cmd, cullMode);
        dc.cullMode = cullMode;
    }
    if (!dc.dynStateSet || dc.frontFace != frontFace)
    {
        vkCmdSetFrontFace(cmd, frontFace);
        dc.frontFace = frontFace;
    }
    if (!dc.dynStateSet || dc.depthTestEnable != depthTestEnable)
    {
        vkCmdSetDepthTestEnable(cmd, depthTestEnable);
        dc.depthTestEnable = depthTestEnable;
    }
    if (!dc.dynStateSet || dc.depthWriteEnable != depthWriteEnable)
    {
        vkCmdSetDepthWriteEnable(cmd, depthWriteEnable);
        dc.depthWriteEnable = depthWriteEnable;
    }
    if (!dc.dynStateSet || dc.depthCompareOp != depthCompareOp)
    {
        vkCmdSetDepthCompareOp(cmd, depthCompareOp);
        dc.depthCompareOp = depthCompareOp;
    }
    dc.dynStateSet = true;

    ++mCtx->statDraws;
    if (mCtx->queries) mCtx->queries->passDraw(mCtx->programHandle);
    const std::array<uint32_t, 4> passKey{mCtx->framebuffers->getBound(), renderExtent.width, renderExtent.height, mCtx->framebuffers->colorCount()};
    if (!mCtx->statPassEntry || mCtx->statPassKey != passKey)
    {
        mCtx->statPassKey = passKey;
        mCtx->statPassEntry = &mCtx->statPassDraws[passKey];
    }
    ++mCtx->statPassEntry->first;
    if (!vertexInput) { ++drawCalls; return true; }
    VkBuffer vb = resolve(mCurVB, mCurVBp).drawBuffer();
    if (!vb) { ++mCtx->pipelineDrawsSkipped; return false; }   // allocation failed (see failedStorage)
    U32 mask = mAttribMask & ((1u << TYPE_MAX) - 1u);
    while (mask)
    {
        unsigned long bit = 0;
        _BitScanForward(&bit, mask);
        mask &= mask - 1;
        const uint32_t t = (uint32_t) bit;
        const VkDeviceSize offset = mOffsets[t == TYPE_TEXTURE_INDEX ? TYPE_VERTEX : t];
        if (dc.vertexBuffer[t] == vb && dc.vertexOffset[t] == offset) continue;
        VkBuffer vbs[TYPE_MAX] = {vb};
        VkDeviceSize offs[TYPE_MAX] = {offset};
        dc.vertexBuffer[t] = vb;
        dc.vertexOffset[t] = offset;
        uint32_t count = 1;
        while (mask & (1u << (t + count)))
        {
            const uint32_t nt = t + count;
            const VkDeviceSize noff = mOffsets[nt == TYPE_TEXTURE_INDEX ? TYPE_VERTEX : nt];
            if (dc.vertexBuffer[nt] == vb && dc.vertexOffset[nt] == noff) break;
            mask &= ~(1u << nt);
            vbs[count] = vb;
            offs[count] = noff;
            dc.vertexBuffer[nt] = vb;
            dc.vertexOffset[nt] = noff;
            ++count;
        }
        vkCmdBindVertexBuffers(cmd, t, count, vbs, offs);
    }
    (void) indexed;
    ++drawCalls;
    return true;
}

void VulkanVertexBufferBackend::drawIndexed(U32 mode, U32 start, U32 end, U32 count, IndexType type, U32 indexByteOffset)
{
    (void) start; // glDrawRangeElements start/end are optimisation hints in GL; Vulkan has no use for them
    (void) end;
    const bool loop = mode == 6;
    if (!recordCommon(loop ? 5 : mode, true)) return;

    const U32 indexSize = type == IndexType::U32 ? 4 : 2;
    Buf& ib = resolve(mCurIB, mCurIBp);
    if (!ib.drawBuffer()) return;   // allocation failed (see failedStorage)
    const VkIndexType indexType = type == IndexType::U32 ? VK_INDEX_TYPE_UINT32 : VK_INDEX_TYPE_UINT16;
    auto& dc = mCtx->drawCache;
    if (dc.indexBuffer != ib.drawBuffer() || dc.indexType != indexType)
    {
        vkCmdBindIndexBuffer(mCtx->slot().cmd, ib.drawBuffer(), 0, indexType);
        dc.indexBuffer = ib.drawBuffer();
        dc.indexType = indexType;
    }
    vkCmdDrawIndexed(mCtx->slot().cmd, count, 1, indexByteOffset / indexSize, 0, 0);
    if(loop && count>1)
    {
        if(indexByteOffset + uint64_t(count)*indexSize > ib.size) throw std::runtime_error("Line loop indices outside buffer");
        U32 first=0,last=0;
        memcpy(&first,ib.mapped+indexByteOffset,indexSize);
        memcpy(&last,ib.mapped+indexByteOffset+(count-1)*indexSize,indexSize);
        closeLoop(last,first);
    }
}

void VulkanVertexBufferBackend::drawMultiIndexed(U32 mode, IndexType type, const DrawRangeCmd* cmds, U32 cmdCount)
{
    if (!cmds || cmdCount == 0) return;
    if (mode == 6 || cmdCount == 1)
    {
        const U32 indexSize = type == IndexType::U32 ? 4 : 2;
        for (U32 i = 0; i < cmdCount; ++i)
        {
            drawIndexed(mode, 0, 0, cmds[i].count, type, cmds[i].firstIndex * indexSize);
        }
        return;
    }
    if (!recordCommon(mode, true)) return;

    Buf& ib = resolve(mCurIB, mCurIBp);
    if (!ib.drawBuffer()) return;
    const VkIndexType indexType = type == IndexType::U32 ? VK_INDEX_TYPE_UINT32 : VK_INDEX_TYPE_UINT16;
    auto& dc = mCtx->drawCache;
    VkCommandBuffer cmd = mCtx->slot().cmd;
    if (dc.indexBuffer != ib.drawBuffer() || dc.indexType != indexType)
    {
        vkCmdBindIndexBuffer(cmd, ib.drawBuffer(), 0, indexType);
        dc.indexBuffer = ib.drawBuffer();
        dc.indexType = indexType;
    }

    const size_t slot = mCtx->currentSlot;
    if (mIndirectFrame[slot] != mCtx->frameCounter)
    {
        mIndirectOffset[slot] = 0;
        mIndirectFrame[slot] = mCtx->frameCounter;
    }
    constexpr VkDeviceSize kIndirectRingBytes = 256u * 1024u;
    const VkDeviceSize bytes = VkDeviceSize(cmdCount) * sizeof(VkDrawIndexedIndirectCommand);
    if (mCtx->multiDrawIndirect && bytes <= kIndirectRingBytes)
    {
        if (mIndirectBuf[slot].buffer == VK_NULL_HANDLE)
        {
            mIndirectBuf[slot] = VkStorageBuffer::create(
                *mCtx, kIndirectRingBytes, VK_BUFFER_USAGE_INDIRECT_BUFFER_BIT, true);
        }
        if (mIndirectBuf[slot].buffer != VK_NULL_HANDLE && mIndirectBuf[slot].mapped &&
            mIndirectOffset[slot] + bytes <= mIndirectBuf[slot].size)
        {
            const VkDeviceSize offset = mIndirectOffset[slot];
            auto* dst = reinterpret_cast<VkDrawIndexedIndirectCommand*>(
                static_cast<uint8_t*>(mIndirectBuf[slot].mapped) + offset);
            for (U32 i = 0; i < cmdCount; ++i)
            {
                dst[i].indexCount = cmds[i].count;
                dst[i].instanceCount = 1;
                dst[i].firstIndex = cmds[i].firstIndex;
                dst[i].vertexOffset = cmds[i].vertexOffset;
                dst[i].firstInstance = 0;
            }
            mIndirectOffset[slot] += bytes;
            vkCmdDrawIndexedIndirect(cmd, mIndirectBuf[slot].buffer, offset, cmdCount, sizeof(VkDrawIndexedIndirectCommand));
            return;
        }
    }

    for (U32 i = 0; i < cmdCount; ++i)
    {
        vkCmdDrawIndexed(cmd, cmds[i].count, 1, cmds[i].firstIndex, cmds[i].vertexOffset, 0);
    }
}

void VulkanVertexBufferBackend::drawArrays(U32 mode, U32 first, U32 count)
{
    const bool loop = mode == 6;
    if (!recordCommon(loop ? 5 : mode, false)) return;
    // GL's drawArrays has first as a vertex index; the per-attribute buffer offsets already cover the array start
    vkCmdDraw(mCtx->slot().cmd, count, 1, first, 0);
    if(loop && count>1) closeLoop(first+count-1,first);
}

void VulkanVertexBufferBackend::closeLoop(U32 last, U32 first)
{
    const U32 indices[2]={last,first};
    BufferHandle handle; U8* shadow=nullptr;
    allocate(BufferKind::Index,sizeof indices,handle,shadow);
    upload(BufferKind::Index,handle,0,sizeof indices-1,indices);
    vkCmdBindIndexBuffer(mCtx->slot().cmd,mBuffers.at(handle.id).buffer,0,VK_INDEX_TYPE_UINT32);
    mCtx->drawCache.indexBuffer = VK_NULL_HANDLE;     // the cache no longer matches what is bound
    vkCmdDrawIndexed(mCtx->slot().cmd,2,1,0,0,0);
    free(BufferKind::Index,sizeof indices,handle,shadow);
}
void VulkanVertexBufferBackend::drawArraysNoInput(U32 mode, U32 first, U32 count)
{
    const bool loop=mode==6;
    // The viewer downscale caller has already configured its screen-triangle arrays.
    if (!recordCommon(loop?5:mode,false,mBoundVB.id != 0 && mAttribMask != 0)) return;
    vkCmdDraw(mCtx->slot().cmd,count,1,first,0);
    if(loop && count>1) closeLoop(first+count-1,first);
}
