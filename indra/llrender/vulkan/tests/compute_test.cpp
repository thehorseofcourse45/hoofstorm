#include "vkcontext.h"
#include "vkcompute.h"
#include "vkpreskin.h"
#include "vkparticlesim.h"
#include "vkdepthreduce.h"
#include "vkcull.h"
#include "vkbackends.h"
#include "vktexturebackend.h"
#include "vkframebufferbackend.h"

#include <cstdio>
#include <cstring>
#include <stdexcept>
#include <vector>

int main()
{
    VkContext ctx;
    unsigned checks = 0;
    auto check = [&](bool ok, const char* label) {
        if (!ok) throw std::runtime_error(label);
        ++checks;
        printf("PASS %s\n", label);
    };

    try
    {
        check(ctx.init(GetModuleHandle(nullptr), nullptr, true) && ctx.validation, "validated GPU initialized");
        {
        VulkanRenderStateBackend state;
        VulkanTextureBackend textures(&ctx);
        VulkanFramebufferBackend fb(&ctx, &state);

        const std::string glsl = R"(
#version 450
layout(local_size_x = 64) in;
layout(std430, set = 0, binding = 0) readonly buffer InBuf { float inData[]; };
layout(std430, set = 0, binding = 1) writeonly buffer OutBuf { float outData[]; };
layout(push_constant) uniform Push { uint count; float scale; float bias; } pc;
void main()
{
    uint idx = gl_GlobalInvocationID.x;
    if (idx < pc.count)
    {
        outData[idx] = inData[idx] * pc.scale + pc.bias;
    }
}
)";
        std::vector<uint32_t> spirv;
        std::string err;
        check(VkComputePipeline::compileSpirv(glsl, spirv, err), "compute GLSL compiles to SPIR-V");

        struct Push { uint32_t count; float scale; float bias; };
        VkComputePipeline pipe = VkComputePipeline::create(ctx, spirv, 2, 0, 0, sizeof(Push));
        check(pipe.pipeline != VK_NULL_HANDLE, "compute pipeline created");

        constexpr uint32_t kCount = 256;
        const VkDeviceSize bytes = kCount * sizeof(float);
        VkStorageBuffer inBuf = VkStorageBuffer::create(ctx, bytes, 0, false);
        VkStorageBuffer outBuf = VkStorageBuffer::create(ctx, bytes, 0, false);
        VkStorageBuffer readback = VkStorageBuffer::create(ctx, bytes, 0, true);
        check(inBuf.buffer != VK_NULL_HANDLE && outBuf.buffer != VK_NULL_HANDLE && readback.buffer != VK_NULL_HANDLE,
              "storage buffers created");

        std::vector<float> src(kCount);
        for (uint32_t i = 0; i < kCount; ++i)
        {
            src[i] = static_cast<float>(i) * 0.5f;
        }

        const float clear[4] = {0, 0, 0, 1};
        check(ctx.beginFrame(clear), "frame acquired");
        check(inBuf.upload(ctx, ctx.slot().cmd, src.data(), bytes), "input SSBO uploaded");

        VkDescriptorBufferInfo bufs[2] = {
            {inBuf.buffer, 0, bytes},
            {outBuf.buffer, 0, bytes}
        };
        const Push pc{kCount, 2.0f, 3.0f};
        pipe.dispatch(ctx.slot().cmd, bufs, nullptr, nullptr, &pc, sizeof(pc), (kCount + 63) / 64);

        vkcompute::barrierComputeToTransfer(ctx.slot().cmd);
        VkBufferCopy copyRegion{0, 0, bytes};
        vkCmdCopyBuffer(ctx.slot().cmd, outBuf.buffer, readback.buffer, 1, &copyRegion);

        ctx.endFrame(false);
        vkDeviceWaitIdle(ctx.device);

        const float* dst = static_cast<const float*>(readback.mapped);
        bool match = (dst != nullptr);
        for (uint32_t i = 0; i < kCount && match; ++i)
        {
            const float expected = src[i] * 2.0f + 3.0f;
            if (std::abs(dst[i] - expected) > 1e-5f)
            {
                match = false;
            }
        }
        check(match, "compute SSBO output matches expected values");

        // Test 2: VkPreSkin compute pre-skinning kernel
        {
            VkPreSkin preskin;
            check(preskin.init(ctx), "VkPreSkin initialized");

            constexpr uint32_t kVerts = 4;
            constexpr uint32_t kJoints = 2;
            const float posData[kVerts * 4] = {
                1, 0, 0, 1,
                0, 1, 0, 1,
                0, 0, 1, 1,
                1, 1, 1, 1
            };
            const float normData[kVerts * 4] = {
                1, 0, 0, 0,
                0, 1, 0, 0,
                0, 0, 1, 0,
                1, 0, 0, 0
            };
            // Joint 0 with weight 0.5 (0 + 0.5) and Joint 1 with weight 0.5 (1 + 0.5)
            const float weightData[kVerts * 4] = {
                0.5f, 1.5f, 0.0f, 0.0f,
                0.5f, 1.5f, 0.0f, 0.0f,
                0.5f, 1.5f, 0.0f, 0.0f,
                0.5f, 1.5f, 0.0f, 0.0f
            };
            // Joint 0: identity, Joint 1: translate (+10, +20, +30)
            const float paletteData[kJoints * 12] = {
                1, 0, 0, 0,   0, 1, 0, 0,   0, 0, 1, 0,
                1, 0, 0, 10,  0, 1, 0, 20,  0, 0, 1, 30
            };

            VkStorageBuffer vPos = VkStorageBuffer::create(ctx, sizeof(posData));
            VkStorageBuffer vNorm = VkStorageBuffer::create(ctx, sizeof(normData));
            VkStorageBuffer vW4 = VkStorageBuffer::create(ctx, sizeof(weightData));
            VkStorageBuffer vPal = VkStorageBuffer::create(ctx, sizeof(paletteData));
            VkStorageBuffer vOutPos = VkStorageBuffer::create(ctx, sizeof(posData));
            VkStorageBuffer vOutNorm = VkStorageBuffer::create(ctx, sizeof(normData));
            VkStorageBuffer vReadPos = VkStorageBuffer::create(ctx, sizeof(posData), 0, true);

            check(ctx.beginFrame(clear), "preskin frame acquired");
            vPos.upload(ctx, ctx.slot().cmd, posData, sizeof(posData));
            vNorm.upload(ctx, ctx.slot().cmd, normData, sizeof(normData));
            vW4.upload(ctx, ctx.slot().cmd, weightData, sizeof(weightData));
            vPal.upload(ctx, ctx.slot().cmd, paletteData, sizeof(paletteData));

            preskin.dispatch(ctx.slot().cmd,
                             vPos.buffer, sizeof(posData),
                             vNorm.buffer, sizeof(normData),
                             vW4.buffer, sizeof(weightData),
                             vPal.buffer, sizeof(paletteData),
                             vOutPos.buffer, sizeof(posData),
                             vOutNorm.buffer, sizeof(normData),
                             kVerts, kJoints);

            vkcompute::barrierComputeToTransfer(ctx.slot().cmd);
            VkBufferCopy cp{0, 0, sizeof(posData)};
            vkCmdCopyBuffer(ctx.slot().cmd, vOutPos.buffer, vReadPos.buffer, 1, &cp);
            ctx.endFrame(false);
            vkDeviceWaitIdle(ctx.device);

            const float* outP = static_cast<const float*>(vReadPos.mapped);
            bool skinOk = (outP != nullptr);
            for (uint32_t i = 0; i < kVerts && skinOk; ++i)
            {
                if (std::abs(outP[i * 4 + 0] - (posData[i * 4 + 0] + 5.0f)) > 1e-4f ||
                    std::abs(outP[i * 4 + 1] - (posData[i * 4 + 1] + 10.0f)) > 1e-4f ||
                    std::abs(outP[i * 4 + 2] - (posData[i * 4 + 2] + 15.0f)) > 1e-4f)
                {
                    skinOk = false;
                }
            }
            check(skinOk, "VkPreSkin output positions match expected blended transform");

            vPos.destroy(ctx); vNorm.destroy(ctx); vW4.destroy(ctx); vPal.destroy(ctx);
            vOutPos.destroy(ctx); vOutNorm.destroy(ctx); vReadPos.destroy(ctx);
            preskin.shutdown(ctx);
        }

        // Test 3: VkParticleSim compute particle integration + indirect draw command
        {
            VkParticleSim partSim;
            check(partSim.init(ctx), "VkParticleSim initialized");

            constexpr uint32_t kParts = 4;
            VkGpuParticle initP[kParts]{};
            for (uint32_t i = 0; i < kParts; ++i)
            {
                initP[i].pos[0] = 0.0f; initP[i].pos[3] = (i < 3) ? 0.0f : 5.0f; // 3 alive, 1 expired
                initP[i].vel[0] = 2.0f; initP[i].vel[3] = 2.0f; // maxAge = 2.0
                initP[i].accel[1] = -9.8f;
            }

            VkStorageBuffer pBuf = VkStorageBuffer::create(ctx, sizeof(initP));
            VkStorageBuffer iBuf = VkStorageBuffer::create(ctx, sizeof(VkDrawIndexedIndirectCommand), VK_BUFFER_USAGE_INDIRECT_BUFFER_BIT);
            VkStorageBuffer iRead = VkStorageBuffer::create(ctx, sizeof(VkDrawIndexedIndirectCommand), 0, true);

            check(ctx.beginFrame(clear), "particle frame acquired");
            pBuf.upload(ctx, ctx.slot().cmd, initP, sizeof(initP));
            partSim.dispatch(ctx.slot().cmd, pBuf.buffer, sizeof(initP), iBuf.buffer, sizeof(VkDrawIndexedIndirectCommand), kParts, 0.5f);
            vkcompute::barrierComputeToTransfer(ctx.slot().cmd);
            VkBufferCopy cp{0, 0, sizeof(VkDrawIndexedIndirectCommand)};
            vkCmdCopyBuffer(ctx.slot().cmd, iBuf.buffer, iRead.buffer, 1, &cp);
            ctx.endFrame(false);
            vkDeviceWaitIdle(ctx.device);

            const auto* cmd = static_cast<const VkDrawIndexedIndirectCommand*>(iRead.mapped);
            check(cmd && cmd->indexCount == 18 && cmd->instanceCount == 1, "VkParticleSim indirect draw command counts 3 alive particles (18 indices)");

            pBuf.destroy(ctx); iBuf.destroy(ctx); iRead.destroy(ctx);
            partSim.shutdown(ctx);
        }

        // Test 4: VkDepthReduce pipeline compilation
        {
            VkDepthReduce dr;
            check(dr.init(ctx), "VkDepthReduce initialized");
            dr.shutdown(ctx);
        }

        // Test 5: VkCull GPU frustum culling -> VkDrawIndexedIndirectCommand
        {
            VkCull cull;
            check(cull.init(ctx), "VkCull initialized");

            constexpr uint32_t kItems = 4;
            const VkCullItem items[kItems] = {
                {{0.f, 0.f, -5.f, 1.f}, 36, 1, 0, 0},    // inside
                {{10.f, 0.f, -5.f, 0.5f}, 36, 1, 36, 0}, // outside (+x)
                {{-10.f, 0.f, -5.f, 0.5f}, 36, 1, 72, 0}, // outside (-x)
                {{0.f, 1.f, -8.f, 2.f}, 24, 1, 108, 0},  // inside
            };
            // Simple frustum box: x in [-2,2], y in [-2,2], z in [-20,0]
            const float planes[24] = {
                 1.f,  0.f,  0.f,  2.f, // x >= -2
                -1.f,  0.f,  0.f,  2.f, // x <=  2
                 0.f,  1.f,  0.f,  2.f, // y >= -2
                 0.f, -1.f,  0.f,  2.f, // y <=  2
                 0.f,  0.f, -1.f,  0.f, // z <=  0
                 0.f,  0.f,  1.f, 20.f, // z >= -20
            };

            VkStorageBuffer itemBuf = VkStorageBuffer::create(ctx, sizeof(items), 0, true);
            VkStorageBuffer outBuf = VkStorageBuffer::create(ctx, kItems * sizeof(VkDrawIndexedIndirectCommand), VK_BUFFER_USAGE_INDIRECT_BUFFER_BIT, false);
            VkStorageBuffer readBuf = VkStorageBuffer::create(ctx, kItems * sizeof(VkDrawIndexedIndirectCommand), 0, true);

            check(ctx.beginFrame(clear), "cull frame acquired");
            itemBuf.upload(ctx, ctx.slot().cmd, items, sizeof(items));
            cull.dispatch(ctx.slot().cmd, itemBuf.buffer, sizeof(items), outBuf.buffer, kItems * sizeof(VkDrawIndexedIndirectCommand), kItems, planes);
            vkcompute::barrierComputeToTransfer(ctx.slot().cmd);
            VkBufferCopy cp{0, 0, kItems * sizeof(VkDrawIndexedIndirectCommand)};
            vkCmdCopyBuffer(ctx.slot().cmd, outBuf.buffer, readBuf.buffer, 1, &cp);
            ctx.endFrame(false);
            vkDeviceWaitIdle(ctx.device);

            const auto* cmds = static_cast<const VkDrawIndexedIndirectCommand*>(readBuf.mapped);
            check(cmds && cmds[0].instanceCount == 1 && cmds[1].instanceCount == 0 &&
                  cmds[2].instanceCount == 0 && cmds[3].instanceCount == 1,
                  "VkCull culls 2 outside spheres and keeps 2 inside spheres");

            itemBuf.destroy(ctx); outBuf.destroy(ctx); readBuf.destroy(ctx);
            cull.shutdown(ctx);
        }

        inBuf.destroy(ctx);
        outBuf.destroy(ctx);
        readback.destroy(ctx);
        pipe.destroy();
        vkDeviceWaitIdle(ctx.device);

        check(ctx.validationErrors == 0 && ctx.validationWarnings == 0, "zero validation errors and warnings");
        check(!ctx.descriptorIndexing || ctx.bindlessSet != VK_NULL_HANDLE, "bindless descriptor indexing set initialized when supported");
        }
        ctx.shutdown();
        printf("ALL %u CHECKS PASSED\n", checks);
        return 0;
    }
    catch (const std::exception& e)
    {
        fprintf(stderr, "FAIL: %s\n", e.what());
        return 1;
    }
}
