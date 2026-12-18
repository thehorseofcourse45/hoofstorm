// GPU compute depth min/max reduction for tight shadow cascade bounds.
#pragma once

#include "vkcompute.h"

class VkDepthReduce
{
public:
    bool init(VkContext& ctx);
    void shutdown(VkContext& ctx);

    // Reduces `depthImage` (sampler2D) into `outMinMaxBuf` (uint32_t[2]: floatBitsToUint min, max).
    // `outMinMaxBuf` must be at least 8 bytes.
    void dispatch(VkCommandBuffer cmd,
                  VkImageView depthView, VkSampler depthSampler,
                  VkBuffer outMinMaxBuf, VkDeviceSize outBytes,
                  uint32_t width, uint32_t height);

    bool isReady() const { return mPipe.pipeline != VK_NULL_HANDLE; }

private:
    VkComputePipeline mPipe;
};
