#include "vkcompute.h"

#include <glslang/Public/ResourceLimits.h>
#include <glslang/Public/ShaderLang.h>
#include <glslang/SPIRV/GlslangToSpv.h>

#include <cstring>

namespace
{
void initGlslangCompute()
{
    static const bool once = (glslang::InitializeProcess(), true);
    (void)once;
}
} // namespace

VkStorageBuffer VkStorageBuffer::create(VkContext& ctx, VkDeviceSize bytes, VkBufferUsageFlags extraUsage, bool hostVisible)
{
    VkStorageBuffer out;
    if (bytes == 0)
    {
        return out;
    }

    VkBufferCreateInfo bci{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
    bci.size = bytes;
    bci.usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT | extraUsage;
    bci.sharingMode = VK_SHARING_MODE_EXCLUSIVE;

    if (vkCreateBuffer(ctx.device, &bci, nullptr, &out.buffer) != VK_SUCCESS)
    {
        return {};
    }

    VkMemoryRequirements req{};
    vkGetBufferMemoryRequirements(ctx.device, out.buffer, &req);

    const VkMemoryPropertyFlags props = hostVisible
        ? (VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT)
        : VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT;
    VkMemoryAllocateInfo mai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
    mai.allocationSize = req.size;
    mai.memoryTypeIndex = ctx.findMemoryType(req.memoryTypeBits, props);
    if (vkAllocateMemory(ctx.device, &mai, nullptr, &out.memory) != VK_SUCCESS)
    {
        vkDestroyBuffer(ctx.device, out.buffer, nullptr);
        return {};
    }

    VK_CHECK(vkBindBufferMemory(ctx.device, out.buffer, out.memory, 0));
    out.size = bytes;
    out.hostVisible = hostVisible;
    if (hostVisible)
    {
        VK_CHECK(vkMapMemory(ctx.device, out.memory, 0, bytes, 0, &out.mapped));
    }
    return out;
}

void VkStorageBuffer::destroy(VkContext& ctx)
{
    VkBuffer buf = buffer;
    VkDeviceMemory mem = memory;
    const bool mappedFlag = (mapped != nullptr);
    buffer = VK_NULL_HANDLE;
    memory = VK_NULL_HANDLE;
    mapped = nullptr;
    size = 0;

    if (buf == VK_NULL_HANDLE && mem == VK_NULL_HANDLE)
    {
        return;
    }

    ctx.deferRelease([dev = ctx.device, buf, mem, mappedFlag]() {
        if (mappedFlag && mem != VK_NULL_HANDLE)
        {
            vkUnmapMemory(dev, mem);
        }
        if (buf != VK_NULL_HANDLE)
        {
            vkDestroyBuffer(dev, buf, nullptr);
        }
        if (mem != VK_NULL_HANDLE)
        {
            vkFreeMemory(dev, mem, nullptr);
        }
    });
}

bool VkStorageBuffer::upload(VkContext& ctx, VkCommandBuffer cmd, const void* data, VkDeviceSize bytes, VkDeviceSize dstOffset)
{
    if (!data || bytes == 0 || dstOffset + bytes > size || buffer == VK_NULL_HANDLE)
    {
        return false;
    }
    if (hostVisible && mapped)
    {
        std::memcpy(static_cast<uint8_t*>(mapped) + dstOffset, data, static_cast<size_t>(bytes));
        return true;
    }
    if (bytes <= 65536 && (dstOffset % 4) == 0 && (bytes % 4) == 0)
    {
        vkCmdUpdateBuffer(cmd, buffer, dstOffset, bytes, data);
        vkcompute::barrierTransferToCompute(cmd);
        return true;
    }

    // Large device-local upload via staging buffer
    VkStorageBuffer staging = create(ctx, bytes, 0, true);
    if (staging.buffer == VK_NULL_HANDLE || !staging.mapped)
    {
        return false;
    }
    std::memcpy(staging.mapped, data, static_cast<size_t>(bytes));
    VkBufferCopy region{0, dstOffset, bytes};
    vkCmdCopyBuffer(cmd, staging.buffer, buffer, 1, &region);
    vkcompute::barrierTransferToCompute(cmd);
    staging.destroy(ctx);
    return true;
}

bool VkComputePipeline::compileSpirv(const std::string& glslSource, std::vector<uint32_t>& outSpirv, std::string& outError)
{
    initGlslangCompute();
    outSpirv.clear();
    outError.clear();

    glslang::TShader shader(EShLangCompute);
    const char* src = glslSource.c_str();
    shader.setStrings(&src, 1);
    shader.setEnvInput(glslang::EShSourceGlsl, EShLangCompute, glslang::EShClientVulkan, 100);
    shader.setEnvClient(glslang::EShClientVulkan, glslang::EShTargetVulkan_1_1);
    shader.setEnvTarget(glslang::EShTargetSpv, glslang::EShTargetSpv_1_3);

    if (!shader.parse(GetDefaultResources(), 450, false, EShMsgDefault))
    {
        outError = shader.getInfoLog();
        return false;
    }

    glslang::TProgram program;
    program.addShader(&shader);
    if (!program.link(EShMsgDefault))
    {
        outError = program.getInfoLog();
        return false;
    }

    glslang::GlslangToSpv(*program.getIntermediate(EShLangCompute), outSpirv);
    return !outSpirv.empty();
}

VkComputePipeline VkComputePipeline::create(VkContext& ctx,
                                            const std::vector<uint32_t>& spirv,
                                            uint32_t storageBufferCount,
                                            uint32_t sampledImageCount,
                                            uint32_t storageImageCount,
                                            uint32_t pushConstantBytes)
{
    VkComputePipeline out;
    if (spirv.empty())
    {
        return out;
    }
    out.ctx = &ctx;
    out.storageBufferCount = storageBufferCount;
    out.sampledImageCount = sampledImageCount;
    out.storageImageCount = storageImageCount;
    out.pushConstantBytes = pushConstantBytes;

    VkShaderModuleCreateInfo smci{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
    smci.codeSize = spirv.size() * sizeof(uint32_t);
    smci.pCode = spirv.data();
    if (vkCreateShaderModule(ctx.device, &smci, nullptr, &out.shader) != VK_SUCCESS)
    {
        return {};
    }

    std::vector<VkDescriptorSetLayoutBinding> bindings;
    uint32_t b = 0;
    for (uint32_t i = 0; i < storageBufferCount; ++i)
    {
        bindings.push_back({b++, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_COMPUTE_BIT, nullptr});
    }
    for (uint32_t i = 0; i < sampledImageCount; ++i)
    {
        bindings.push_back({b++, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_COMPUTE_BIT, nullptr});
    }
    for (uint32_t i = 0; i < storageImageCount; ++i)
    {
        bindings.push_back({b++, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 1, VK_SHADER_STAGE_COMPUTE_BIT, nullptr});
    }

    VkDescriptorSetLayoutCreateInfo dslci{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
    dslci.bindingCount = static_cast<uint32_t>(bindings.size());
    dslci.pBindings = bindings.data();
    VK_CHECK(vkCreateDescriptorSetLayout(ctx.device, &dslci, nullptr, &out.setLayout));

    VkPushConstantRange pcr{VK_SHADER_STAGE_COMPUTE_BIT, 0, pushConstantBytes};
    VkPipelineLayoutCreateInfo plci{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
    plci.setLayoutCount = 1;
    plci.pSetLayouts = &out.setLayout;
    if (pushConstantBytes > 0)
    {
        plci.pushConstantRangeCount = 1;
        plci.pPushConstantRanges = &pcr;
    }
    VK_CHECK(vkCreatePipelineLayout(ctx.device, &plci, nullptr, &out.pipelineLayout));

    VkComputePipelineCreateInfo cpci{VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO};
    cpci.stage = {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO};
    cpci.stage.stage = VK_SHADER_STAGE_COMPUTE_BIT;
    cpci.stage.module = out.shader;
    cpci.stage.pName = "main";
    cpci.layout = out.pipelineLayout;

    if (vkCreateComputePipelines(ctx.device, ctx.pipelineCache, 1, &cpci, nullptr, &out.pipeline) != VK_SUCCESS)
    {
        out.destroy();
        return {};
    }
    return out;
}

void VkComputePipeline::destroy()
{
    if (!ctx)
    {
        return;
    }
    VkDevice dev = ctx->device;
    VkPipeline pipe = pipeline;
    VkPipelineLayout layout = pipelineLayout;
    VkDescriptorSetLayout dsl = setLayout;
    VkShaderModule mod = shader;

    pipeline = VK_NULL_HANDLE;
    pipelineLayout = VK_NULL_HANDLE;
    setLayout = VK_NULL_HANDLE;
    shader = VK_NULL_HANDLE;
    ctx = nullptr;

    if (pipe != VK_NULL_HANDLE) vkDestroyPipeline(dev, pipe, nullptr);
    if (layout != VK_NULL_HANDLE) vkDestroyPipelineLayout(dev, layout, nullptr);
    if (dsl != VK_NULL_HANDLE) vkDestroyDescriptorSetLayout(dev, dsl, nullptr);
    if (mod != VK_NULL_HANDLE) vkDestroyShaderModule(dev, mod, nullptr);
}

void VkComputePipeline::dispatch(VkCommandBuffer cmd,
                                 const VkDescriptorBufferInfo* storageBuffers,
                                 const VkDescriptorImageInfo* sampledImages,
                                 const VkDescriptorImageInfo* storageImages,
                                 const void* pushData,
                                 uint32_t pushBytes,
                                 uint32_t groupCountX,
                                 uint32_t groupCountY,
                                 uint32_t groupCountZ)
{
    if (pipeline == VK_NULL_HANDLE || !ctx)
    {
        return;
    }

    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, pipeline);

    const uint32_t totalBindings = storageBufferCount + sampledImageCount + storageImageCount;
    if (totalBindings > 0)
    {
        VkDescriptorSet set = VK_NULL_HANDLE;
        VkDescriptorSetAllocateInfo ai{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
        ai.descriptorPool = ctx->slot().samplerPool;
        ai.descriptorSetCount = 1;
        ai.pSetLayouts = &setLayout;
        VK_CHECK(vkAllocateDescriptorSets(ctx->device, &ai, &set));

        std::vector<VkWriteDescriptorSet> writes;
        writes.reserve(totalBindings);
        uint32_t b = 0;
        for (uint32_t i = 0; i < storageBufferCount; ++i)
        {
            VkWriteDescriptorSet w{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
            w.dstSet = set;
            w.dstBinding = b++;
            w.descriptorCount = 1;
            w.descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
            w.pBufferInfo = &storageBuffers[i];
            writes.push_back(w);
        }
        for (uint32_t i = 0; i < sampledImageCount; ++i)
        {
            VkWriteDescriptorSet w{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
            w.dstSet = set;
            w.dstBinding = b++;
            w.descriptorCount = 1;
            w.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
            w.pImageInfo = &sampledImages[i];
            writes.push_back(w);
        }
        for (uint32_t i = 0; i < storageImageCount; ++i)
        {
            VkWriteDescriptorSet w{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
            w.dstSet = set;
            w.dstBinding = b++;
            w.descriptorCount = 1;
            w.descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_IMAGE;
            w.pImageInfo = &storageImages[i];
            writes.push_back(w);
        }

        vkUpdateDescriptorSets(ctx->device, static_cast<uint32_t>(writes.size()), writes.data(), 0, nullptr);
        vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, pipelineLayout, 0, 1, &set, 0, nullptr);
    }

    if (pushData && pushBytes > 0 && pushConstantBytes > 0)
    {
        vkCmdPushConstants(cmd, pipelineLayout, VK_SHADER_STAGE_COMPUTE_BIT, 0, pushBytes, pushData);
    }

    vkCmdDispatch(cmd, groupCountX, groupCountY, groupCountZ);
}

namespace vkcompute
{
void barrierComputeToCompute(VkCommandBuffer cmd)
{
    VkMemoryBarrier mb{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
    mb.srcAccessMask = VK_ACCESS_SHADER_WRITE_BIT;
    mb.dstAccessMask = VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_SHADER_WRITE_BIT;
    vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, 0, 1, &mb, 0, nullptr, 0, nullptr);
}

void barrierComputeToDraw(VkCommandBuffer cmd)
{
    VkMemoryBarrier mb{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
    mb.srcAccessMask = VK_ACCESS_SHADER_WRITE_BIT;
    mb.dstAccessMask = VK_ACCESS_INDIRECT_COMMAND_READ_BIT | VK_ACCESS_VERTEX_ATTRIBUTE_READ_BIT | VK_ACCESS_INDEX_READ_BIT | VK_ACCESS_SHADER_READ_BIT;
    vkCmdPipelineBarrier(cmd,
                         VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
                         VK_PIPELINE_STAGE_DRAW_INDIRECT_BIT | VK_PIPELINE_STAGE_VERTEX_INPUT_BIT | VK_PIPELINE_STAGE_VERTEX_SHADER_BIT,
                         0, 1, &mb, 0, nullptr, 0, nullptr);
}

void barrierTransferToCompute(VkCommandBuffer cmd)
{
    VkMemoryBarrier mb{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
    mb.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
    mb.dstAccessMask = VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_SHADER_WRITE_BIT;
    vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, 0, 1, &mb, 0, nullptr, 0, nullptr);
}

void barrierComputeToTransfer(VkCommandBuffer cmd)
{
    VkMemoryBarrier mb{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
    mb.srcAccessMask = VK_ACCESS_SHADER_WRITE_BIT;
    mb.dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
    vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 1, &mb, 0, nullptr, 0, nullptr);
}

void drawIndexedIndirect(VkCommandBuffer cmd, VkBuffer buffer, VkDeviceSize offset, uint32_t drawCount, uint32_t stride)
{
    vkCmdDrawIndexedIndirect(cmd, buffer, offset, drawCount, stride);
}

void drawIndirect(VkCommandBuffer cmd, VkBuffer buffer, VkDeviceSize offset, uint32_t drawCount, uint32_t stride)
{
    vkCmdDrawIndirect(cmd, buffer, offset, drawCount, stride);
}
} // namespace vkcompute
