// Vulkan compute shader compilation, storage buffers (SSBO), compute pipeline dispatch, and indirect draw helpers.
#pragma once

#include "vkcontext.h"

#include <cstdint>
#include <string>
#include <vector>

struct VkStorageBuffer
{
    VkBuffer buffer = VK_NULL_HANDLE;
    VkDeviceMemory memory = VK_NULL_HANDLE;
    VkDeviceSize size = 0;
    void* mapped = nullptr;
    bool hostVisible = false;

    static VkStorageBuffer create(VkContext& ctx,
                                  VkDeviceSize bytes,
                                  VkBufferUsageFlags extraUsage = 0,
                                  bool hostVisible = false);
    void destroy(VkContext& ctx);

    // Record an upload into `cmd` (<= 64 KiB uses vkCmdUpdateBuffer; larger uses hostVisible memcpy or staging).
    bool upload(VkContext& ctx, VkCommandBuffer cmd, const void* data, VkDeviceSize bytes, VkDeviceSize dstOffset = 0);
};

struct VkComputePipeline
{
    VkContext* ctx = nullptr;
    VkShaderModule shader = VK_NULL_HANDLE;
    VkDescriptorSetLayout setLayout = VK_NULL_HANDLE;
    VkPipelineLayout pipelineLayout = VK_NULL_HANDLE;
    VkPipeline pipeline = VK_NULL_HANDLE;
    uint32_t storageBufferCount = 0;
    uint32_t sampledImageCount = 0;
    uint32_t storageImageCount = 0;
    uint32_t pushConstantBytes = 0;

    static bool compileSpirv(const std::string& glslSource, std::vector<uint32_t>& outSpirv, std::string& outError);

    static VkComputePipeline create(VkContext& ctx,
                                    const std::vector<uint32_t>& spirv,
                                    uint32_t storageBufferCount,
                                    uint32_t sampledImageCount = 0,
                                    uint32_t storageImageCount = 0,
                                    uint32_t pushConstantBytes = 0);

    void destroy();

    void dispatch(VkCommandBuffer cmd,
                  const VkDescriptorBufferInfo* storageBuffers,
                  const VkDescriptorImageInfo* sampledImages,
                  const VkDescriptorImageInfo* storageImages,
                  const void* pushData,
                  uint32_t pushBytes,
                  uint32_t groupCountX,
                  uint32_t groupCountY = 1,
                  uint32_t groupCountZ = 1);
};

namespace vkcompute
{
void barrierComputeToCompute(VkCommandBuffer cmd);
void barrierComputeToDraw(VkCommandBuffer cmd);
void barrierTransferToCompute(VkCommandBuffer cmd);
void barrierComputeToTransfer(VkCommandBuffer cmd);
void drawIndexedIndirect(VkCommandBuffer cmd, VkBuffer buffer, VkDeviceSize offset, uint32_t drawCount, uint32_t stride);
void drawIndirect(VkCommandBuffer cmd, VkBuffer buffer, VkDeviceSize offset, uint32_t drawCount, uint32_t stride);
} // namespace vkcompute
