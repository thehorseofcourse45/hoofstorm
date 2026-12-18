// GPU compute pre-skinning kernel (matches SL objectSkinV.glsl weight4 + mat3x4 palette).
#pragma once

#include "vkcompute.h"

class VkPreSkin
{
public:
    bool init(VkContext& ctx);
    void shutdown(VkContext& ctx);

    // Dispatch compute skinning for `vertCount` vertices.
    // Buffers: inPos (vec4[]), inNorm (vec4[]), inWeight4 (vec4[]), palette (mat3x4[]), outPos (vec4[]), outNorm (vec4[]).
    void dispatch(VkCommandBuffer cmd,
                  VkBuffer inPos, VkDeviceSize inPosBytes,
                  VkBuffer inNorm, VkDeviceSize inNormBytes,
                  VkBuffer inWeight4, VkDeviceSize inWeight4Bytes,
                  VkBuffer palette, VkDeviceSize paletteBytes,
                  VkBuffer outPos, VkDeviceSize outPosBytes,
                  VkBuffer outNorm, VkDeviceSize outNormBytes,
                  uint32_t vertCount,
                  uint32_t maxJoints,
                  uint32_t posVec4Offset = 0,
                  uint32_t normVec4Offset = 0,
                  uint32_t w4Vec4Offset = 0,
                  uint32_t outPosVec4Offset = 0,
                  uint32_t outNormVec4Offset = 0);

    bool isReady() const { return mPipe.pipeline != VK_NULL_HANDLE; }

private:
    VkComputePipeline mPipe;
};
