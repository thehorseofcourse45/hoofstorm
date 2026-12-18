#include "vkparticlesim.h"

namespace
{
struct ParticlePush
{
    uint32_t count;
    float dt;
};
} // namespace

bool VkParticleSim::init(VkContext& ctx)
{
    if (isReady())
    {
        return true;
    }

    const std::string glsl = R"(
#version 450
layout(local_size_x = 64) in;

struct Particle
{
    vec4 pos;   // xyz = pos, w = age
    vec4 vel;   // xyz = vel, w = maxAge
    vec4 accel; // xyz = accel, w = size
    vec4 color; // rgba
};

layout(std430, set = 0, binding = 0) buffer Particles { Particle particles[]; };
layout(std430, set = 0, binding = 1) buffer IndirectCmd
{
    uint indexCount;
    uint instanceCount;
    uint firstIndex;
    int  vertexOffset;
    uint firstInstance;
};

layout(push_constant) uniform Push { uint count; float dt; } pc;

shared uint sAliveCount;

void main()
{
    if (gl_LocalInvocationIndex == 0u)
    {
        sAliveCount = 0u;
    }
    if (gl_GlobalInvocationID.x == 0u)
    {
        indexCount = 0u;
        instanceCount = 1u;
        firstIndex = 0u;
        vertexOffset = 0;
        firstInstance = 0u;
    }
    barrier();
    memoryBarrierBuffer();

    uint idx = gl_GlobalInvocationID.x;
    bool alive = false;
    if (idx < pc.count)
    {
        Particle p = particles[idx];
        p.pos.w += pc.dt;
        if (p.pos.w < p.vel.w)
        {
            p.vel.xyz += p.accel.xyz * pc.dt;
            p.pos.xyz += p.vel.xyz * pc.dt;
            alive = true;
        }
        particles[idx] = p;
    }

    if (alive)
    {
        atomicAdd(sAliveCount, 1u);
    }
    barrier();

    if (gl_LocalInvocationIndex == 0u && sAliveCount > 0u)
    {
        atomicAdd(indexCount, sAliveCount * 6u);
    }
}
)";

    std::vector<uint32_t> spirv;
    std::string err;
    if (!VkComputePipeline::compileSpirv(glsl, spirv, err))
    {
        return false;
    }

    mSimPipe = VkComputePipeline::create(ctx, spirv, 2, 0, 0, sizeof(ParticlePush));
    return isReady();
}

void VkParticleSim::shutdown(VkContext& ctx)
{
    (void)ctx;
    mSimPipe.destroy();
}

void VkParticleSim::dispatch(VkCommandBuffer cmd,
                             VkBuffer particleBuf, VkDeviceSize particleBytes,
                             VkBuffer indirectBuf, VkDeviceSize indirectBytes,
                             uint32_t particleCount,
                             float dt)
{
    if (!isReady() || particleCount == 0)
    {
        return;
    }

    VkDescriptorBufferInfo bufs[2] = {
        {particleBuf, 0, particleBytes},
        {indirectBuf, 0, indirectBytes}
    };
    const ParticlePush pc{particleCount, dt};
    mSimPipe.dispatch(cmd, bufs, nullptr, nullptr, &pc, sizeof(pc), (particleCount + 63) / 64);
}
