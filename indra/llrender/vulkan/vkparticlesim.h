// GPU compute particle simulation + indirect draw command generation.
#pragma once

#include "vkcompute.h"

struct VkGpuParticle
{
    float pos[4];   // xyz = position, w = age
    float vel[4];   // xyz = velocity, w = maxAge
    float accel[4]; // xyz = acceleration, w = size
    float color[4]; // rgba
};

class VkParticleSim
{
public:
    bool init(VkContext& ctx);
    void shutdown(VkContext& ctx);

    // Simulates `particleCount` particles in `particleBuf` and writes an indirect draw command into `indirectBuf`.
    // `indirectBuf` must be at least sizeof(VkDrawIndexedIndirectCommand) bytes with VK_BUFFER_USAGE_INDIRECT_BUFFER_BIT.
    void dispatch(VkCommandBuffer cmd,
                  VkBuffer particleBuf, VkDeviceSize particleBytes,
                  VkBuffer indirectBuf, VkDeviceSize indirectBytes,
                  uint32_t particleCount,
                  float dt);

    bool isReady() const { return mSimPipe.pipeline != VK_NULL_HANDLE; }

private:
    VkComputePipeline mSimPipe;
};
