#include "vkpreskin.h"

namespace
{
struct PreSkinPush
{
    uint32_t vertCount;
    uint32_t maxJoints;
    uint32_t posVec4Offset;
    uint32_t normVec4Offset;
    uint32_t w4Vec4Offset;
    uint32_t outPosVec4Offset;
    uint32_t outNormVec4Offset;
};
} // namespace

bool VkPreSkin::init(VkContext& ctx)
{
    if (isReady())
    {
        return true;
    }

    const std::string glsl = R"(
#version 450
layout(local_size_x = 64) in;

layout(std430, set = 0, binding = 0) readonly  buffer InPos     { vec4 inPos[]; };
layout(std430, set = 0, binding = 1) readonly  buffer InNorm    { vec4 inNorm[]; };
layout(std430, set = 0, binding = 2) readonly  buffer InWeight4 { vec4 inWeight4[]; };
layout(std430, set = 0, binding = 3) readonly  buffer Palette   { vec4 paletteRows[]; }; // 3 vec4 rows per mat3x4
layout(std430, set = 0, binding = 4) writeonly buffer OutPos    { vec4 outPos[]; };
layout(std430, set = 0, binding = 5) writeonly buffer OutNorm   { vec4 outNorm[]; };

layout(push_constant) uniform Push
{
    uint vertCount;
    uint maxJoints;
    uint posVec4Offset;
    uint normVec4Offset;
    uint w4Vec4Offset;
    uint outPosVec4Offset;
    uint outNormVec4Offset;
} pc;

void loadJoint(int idx, out mat3 m, out vec3 t)
{
    int base = idx * 3;
    vec4 r0 = paletteRows[base + 0];
    vec4 r1 = paletteRows[base + 1];
    vec4 r2 = paletteRows[base + 2];
    m = mat3(vec3(r0.x, r1.x, r2.x),
             vec3(r0.y, r1.y, r2.y),
             vec3(r0.z, r1.z, r2.z));
    t = vec3(r0.w, r1.w, r2.w);
}

void main()
{
    uint v = gl_GlobalInvocationID.x;
    if (v >= pc.vertCount) return;

    vec4 w4 = inWeight4[pc.w4Vec4Offset + v];
    vec4 w = fract(w4);
    float wsum = w.x + w.y + w.z + w.w;
    if (wsum > 1e-6) w /= wsum;

    ivec4 idx = clamp(ivec4(floor(w4)), ivec4(0), ivec4(int(pc.maxJoints) - 1));

    mat3 m0, m1, m2, m3;
    vec3 t0, t1, t2, t3;
    loadJoint(idx.x, m0, t0);
    loadJoint(idx.y, m1, t1);
    loadJoint(idx.z, m2, t2);
    loadJoint(idx.w, m3, t3);

    mat3 M = m0 * w.x + m1 * w.y + m2 * w.z + m3 * w.w;
    vec3 T = t0 * w.x + t1 * w.y + t2 * w.z + t3 * w.w;

    vec3 p = inPos[pc.posVec4Offset + v].xyz;
    vec3 n = inNorm[pc.normVec4Offset + v].xyz;
    outPos[pc.outPosVec4Offset + v] = vec4(M * p + T, inPos[pc.posVec4Offset + v].w);
    vec3 sn = M * n;
    float nl = length(sn);
    outNorm[pc.outNormVec4Offset + v] = vec4(nl > 1e-6 ? sn / nl : n, inNorm[pc.normVec4Offset + v].w);
}
)";

    std::vector<uint32_t> spirv;
    std::string err;
    if (!VkComputePipeline::compileSpirv(glsl, spirv, err))
    {
        return false;
    }

    mPipe = VkComputePipeline::create(ctx, spirv, 6, 0, 0, sizeof(PreSkinPush));
    return isReady();
}

void VkPreSkin::shutdown(VkContext& ctx)
{
    (void)ctx;
    mPipe.destroy();
}

void VkPreSkin::dispatch(VkCommandBuffer cmd,
                         VkBuffer inPos, VkDeviceSize inPosBytes,
                         VkBuffer inNorm, VkDeviceSize inNormBytes,
                         VkBuffer inWeight4, VkDeviceSize inWeight4Bytes,
                         VkBuffer palette, VkDeviceSize paletteBytes,
                         VkBuffer outPos, VkDeviceSize outPosBytes,
                         VkBuffer outNorm, VkDeviceSize outNormBytes,
                         uint32_t vertCount,
                         uint32_t maxJoints,
                         uint32_t posVec4Offset,
                         uint32_t normVec4Offset,
                         uint32_t w4Vec4Offset,
                         uint32_t outPosVec4Offset,
                         uint32_t outNormVec4Offset)
{
    if (!isReady() || vertCount == 0 || maxJoints == 0)
    {
        return;
    }

    VkDescriptorBufferInfo bufs[6] = {
        {inPos, 0, inPosBytes},
        {inNorm, 0, inNormBytes},
        {inWeight4, 0, inWeight4Bytes},
        {palette, 0, paletteBytes},
        {outPos, 0, outPosBytes},
        {outNorm, 0, outNormBytes}
    };
    const PreSkinPush pc{vertCount, maxJoints, posVec4Offset, normVec4Offset, w4Vec4Offset, outPosVec4Offset, outNormVec4Offset};
    mPipe.dispatch(cmd, bufs, nullptr, nullptr, &pc, sizeof(pc), (vertCount + 63) / 64);
}
