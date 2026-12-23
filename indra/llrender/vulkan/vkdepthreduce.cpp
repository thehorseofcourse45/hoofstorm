#include "vkdepthreduce.h"

namespace
{
struct DepthReducePush
{
    uint32_t width;
    uint32_t height;
};
} // namespace

bool VkDepthReduce::init(VkContext& ctx)
{
    if (isReady())
    {
        return true;
    }

    const std::string glsl = R"(
#version 450
layout(local_size_x = 8, local_size_y = 8) in;

layout(std430, set = 0, binding = 0) buffer OutBounds { uint minDepthBits; uint maxDepthBits; };
layout(set = 0, binding = 1) uniform sampler2D uDepth;

layout(push_constant) uniform Push { uint width; uint height; } pc;

shared uint sMin;
shared uint sMax;

void main()
{
    if (gl_LocalInvocationIndex == 0u)
    {
        sMin = floatBitsToUint(1.0);
        sMax = 0u;
    }
    if (gl_GlobalInvocationID.x == 0u && gl_GlobalInvocationID.y == 0u)
    {
        minDepthBits = floatBitsToUint(1.0);
        maxDepthBits = 0u;
    }
    barrier();
    memoryBarrierBuffer();

    uint x = gl_GlobalInvocationID.x * 2u;
    uint y = gl_GlobalInvocationID.y * 2u;
    if (x < pc.width && y < pc.height)
    {
        vec2 uv = (vec2(x, y) + 1.0) / vec2(pc.width, pc.height);
        float d = textureLod(uDepth, uv, 0.0).r;
        if (d > 0.0 && d < 0.9999)
        {
            uint bits = floatBitsToUint(d);
            atomicMin(sMin, bits);
            atomicMax(sMax, bits);
        }
    }
    barrier();

    if (gl_LocalInvocationIndex == 0u)
    {
        atomicMin(minDepthBits, sMin);
        atomicMax(maxDepthBits, sMax);
    }
}
)";

    std::vector<uint32_t> spirv;
    std::string err;
    if (!VkComputePipeline::compileSpirv(glsl, spirv, err))
    {
        return false;
    }

    mPipe = VkComputePipeline::create(ctx, spirv, 1, 1, 0, sizeof(DepthReducePush));
    return isReady();
}

void VkDepthReduce::shutdown(VkContext& ctx)
{
    (void)ctx;
    mPipe.destroy();
}

void VkDepthReduce::dispatch(VkCommandBuffer cmd,
                             VkImageView depthView, VkSampler depthSampler,
                             VkBuffer outMinMaxBuf, VkDeviceSize outBytes,
                             uint32_t width, uint32_t height)
{
    if (!isReady() || width == 0 || height == 0)
    {
        return;
    }

    VkDescriptorBufferInfo buf{outMinMaxBuf, 0, outBytes};
    VkDescriptorImageInfo img{depthSampler, depthView, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
    const DepthReducePush pc{width, height};
    const uint32_t gx = (width + 15) / 16;
    const uint32_t gy = (height + 15) / 16;
    mPipe.dispatch(cmd, &buf, &img, nullptr, &pc, sizeof(pc), gx, gy, 1);
}
