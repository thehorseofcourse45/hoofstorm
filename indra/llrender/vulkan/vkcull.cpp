#include "vkcull.h"
#include <cstring>

namespace
{
struct CullPush
{
    float planes[24];
    uint32_t itemCount;
    uint32_t pad[3];
};
} // namespace

bool VkCull::init(VkContext& ctx)
{
    if (isReady())
    {
        return true;
    }

    const std::string glsl = R"(
#version 450
layout(local_size_x = 64) in;

struct CullItem
{
    vec4 centerRadius;
    uint indexCount;
    uint instanceCount;
    uint firstIndex;
    int vertexOffset;
};

struct DrawIndexedIndirectCmd
{
    uint indexCount;
    uint instanceCount;
    uint firstIndex;
    int vertexOffset;
    uint firstInstance;
};

layout(std430, set = 0, binding = 0) readonly buffer InItems { CullItem items[]; };
layout(std430, set = 0, binding = 1) writeonly buffer OutCmds { DrawIndexedIndirectCmd cmds[]; };

layout(push_constant) uniform Push
{
    vec4 planes[6];
    uint itemCount;
} pc;

void main()
{
    uint i = gl_GlobalInvocationID.x;
    if (i >= pc.itemCount) return;

    CullItem it = items[i];
    vec3 c = it.centerRadius.xyz;
    float r = it.centerRadius.w;
    bool visible = true;
    for (int p = 0; p < 6; ++p)
    {
        if (dot(pc.planes[p].xyz, c) + pc.planes[p].w < -r)
        {
            visible = false;
            break;
        }
    }

    DrawIndexedIndirectCmd cmd;
    cmd.indexCount = it.indexCount;
    cmd.instanceCount = visible ? it.instanceCount : 0u;
    cmd.firstIndex = it.firstIndex;
    cmd.vertexOffset = it.vertexOffset;
    cmd.firstInstance = 0u;
    cmds[i] = cmd;
}
)";

    std::vector<uint32_t> spirv;
    std::string err;
    if (!VkComputePipeline::compileSpirv(glsl, spirv, err))
    {
        return false;
    }

    mPipe = VkComputePipeline::create(ctx, spirv, 2, 0, 0, sizeof(CullPush));
    return isReady();
}

void VkCull::shutdown(VkContext& ctx)
{
    (void)ctx;
    mPipe.destroy();
}

void VkCull::dispatch(VkCommandBuffer cmd,
                      VkBuffer itemBuf, VkDeviceSize itemBytes,
                      VkBuffer outIndirectBuf, VkDeviceSize outIndirectBytes,
                      uint32_t itemCount,
                      const float planes6x4[24])
{
    if (!isReady() || itemCount == 0 || !planes6x4)
    {
        return;
    }

    VkDescriptorBufferInfo bufs[2] = {
        {itemBuf, 0, itemBytes},
        {outIndirectBuf, 0, outIndirectBytes}
    };
    CullPush pc{};
    std::memcpy(pc.planes, planes6x4, sizeof(pc.planes));
    pc.itemCount = itemCount;
    mPipe.dispatch(cmd, bufs, nullptr, nullptr, &pc, sizeof(pc), (itemCount + 63) / 64);
}
