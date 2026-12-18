// GPU frustum culling compute pass -> VkDrawIndexedIndirectCommand output.
#pragma once

#include "vkcompute.h"

struct VkCullItem
{
    float centerRadius[4]; // xyz = world/local sphere center, w = radius
    uint32_t indexCount;
    uint32_t instanceCount;
    uint32_t firstIndex;
    int32_t vertexOffset;
};

class VkCull
{
public:
    bool init(VkContext& ctx);
    void shutdown(VkContext& ctx);

    // Tests `itemCount` bounding spheres against 6 frustum planes (nx, ny, nz, d) and writes
    // `VkDrawIndexedIndirectCommand` entries into `outIndirectBuf`. Culled items get instanceCount = 0.
    void dispatch(VkCommandBuffer cmd,
                  VkBuffer itemBuf, VkDeviceSize itemBytes,
                  VkBuffer outIndirectBuf, VkDeviceSize outIndirectBytes,
                  uint32_t itemCount,
                  const float planes6x4[24]);

    bool isReady() const { return mPipe.pipeline != VK_NULL_HANDLE; }

private:
    VkComputePipeline mPipe;
};
