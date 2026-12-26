// BC7 encoder (llimage/llbc7encoder.cpp) and compressed textures in the Vulkan backend: what the graphics card decodes must be what
// the encoder calculated, and scaling down must keep every smaller level byte for byte.
// usage: llvulkan_bc7_test [file]   file: pictures to measure, each three uint32 (width, height, channels) and RGBA pixels
#include "vkcontext.h"
#include "vkbackends.h"
#include "vkshaderbackend.h"
#include "vktexturebackend.h"
#include "vkframebufferbackend.h"
#include "glconsts.h"
#include "llbc7encoder.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <functional>

using Pixels = std::vector<uint8_t>;

// written from the format description, on purpose without any code of the encoder
static bool decodeMode6(const uint8_t* block, uint8_t (&out)[16][4])
{
    int position = 0;
    auto take = [&](int bits) { int v = 0; for (int b = 0; b < bits; ++b, ++position) v |= ((block[position >> 3] >> (position & 7)) & 1) << b; return v; };
    if (take(7) != 64) return false;
    int ends[2][4];
    for (int c = 0; c < 4; ++c) for (int e = 0; e < 2; ++e) ends[e][c] = take(7) << 1;
    for (int e = 0; e < 2; ++e) { const int p = take(1); for (int c = 0; c < 4; ++c) ends[e][c] |= p; }
    static const int weights[16] = {0, 4, 9, 13, 17, 21, 26, 30, 34, 38, 43, 47, 51, 55, 60, 64};
    for (int i = 0; i < 16; ++i)
    {
        const int w = weights[take(i ? 4 : 3)];
        for (int c = 0; c < 4; ++c) out[i][c] = (uint8_t) (((64 - w) * ends[0][c] + w * ends[1][c] + 32) >> 6);
    }
    return position == 128;
}

static Pixels decode(const Pixels& blocks, int w, int h)
{
    Pixels out(size_t(w) * h * 4);
    const uint8_t* block = blocks.data();
    for (int by = 0; by < h; by += 4) for (int bx = 0; bx < w; bx += 4, block += 16)
    {
        uint8_t texels[16][4];
        if (!decodeMode6(block, texels)) throw std::runtime_error("not a mode 6 block");
        for (int i = 0; i < 16; ++i)
            if (bx + (i & 3) < w && by + (i >> 2) < h) memcpy(&out[(size_t(by + (i >> 2)) * w + bx + (i & 3)) * 4], texels[i], 4);
    }
    return out;
}

static int measure(const char* path)
{
    FILE* file = fopen(path, "rb"); if (!file) { printf("cannot read %s\n", path); return 1; }
    std::vector<LLBC7::Error> errors; std::vector<double> sizes; double seconds = 0, total = 0; uint32_t head[3];
    while (fread(head, 4, 3, file) == 3)
    {
        Pixels rgba(size_t(head[0]) * head[1] * 4), out(LLBC7::encodedSize(head[0], head[1]));
        if (fread(rgba.data(), 1, rgba.size(), file) != rgba.size()) break;
        const auto start = std::chrono::steady_clock::now();
        errors.push_back(LLBC7::encode(rgba.data(), head[0], head[1], 4, out.data()));
        seconds += std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
        sizes.push_back(double(head[0]) * head[1]); total += sizes.back();
    }
    fclose(file);
    printf("%zu pictures, %.1f megapixels, %.1f a second on one thread\n", errors.size(), total / 1e6, total / 1e6 / seconds);
    printf("kept compressed, %% of pixels (pictures). 42 dB is a colour error of 2.02\n   worst block limit:       4      6      8     10     12     16   none\n");
    for (float limit : {1.61f, 2.02f, 2.55f})
    {
        printf("   colour error %.2f:", limit);
        for (float worst : {4.f, 6.f, 8.f, 10.f, 12.f, 16.f, 999.f})
        {
            double kept = 0; int n = 0;
            for (size_t i = 0; i < errors.size(); ++i)
                if (errors[i].mColor <= limit && errors[i].mWorstColor <= worst && errors[i].mAlpha <= limit && errors[i].mWorstAlpha <= worst) { kept += sizes[i]; ++n; }
            printf(" %5.1f%%", 100 * kept / total); if (worst > 100) printf(" (%d)", n);
        }
        printf("\n");
    }
    return 0;
}

int main(int argc, char** argv)
{
    if (argc > 1) return measure(argv[1]);
    VkContext ctx;
    unsigned checks = 0;
    auto check = [&](bool ok, const char* label) { if (!ok) throw std::runtime_error(label); ++checks; printf("PASS %s\n", label); };
    try
    {
        // ---- encoder alone
        auto paint = [](int w, int h, const std::function<void(int, int, uint8_t*)>& f) { Pixels p(size_t(w) * h * 4); for (int y = 0; y < h; ++y) for (int x = 0; x < w; ++x) f(x, y, &p[(size_t(y) * w + x) * 4]); return p; };
        auto noise = [](int x, int y, int c) { uint32_t n = x * 374761393u + y * 668265263u + c * 2147483647u; n = (n ^ (n >> 13)) * 1274126177u; return uint8_t(n >> 24); };
        auto set = [](uint8_t* p, int r, int g, int b, int a) { p[0] = uint8_t(r); p[1] = uint8_t(g); p[2] = uint8_t(b); p[3] = uint8_t(a); };
        struct Case { const char* name; int w, h; bool opaque; float limit; Pixels pixels; };
        std::vector<Case> cases;
        cases.push_back({"flat colours", 256, 256, true, 0.f, paint(256, 256, [&](int x, int y, uint8_t* p) { x /= 4; y /= 4; set(p, 1 + x * 4, 2 + y * 4 - (x & 1), 2 + x + y * 3, 255); })});
        cases.push_back({"smooth gradient", 128, 128, true, 1.6f, paint(128, 128, [&](int x, int y, uint8_t* p) { set(p, x * 2, y * 2, 128, 255); })});
        cases.push_back({"black and white stripes", 64, 64, true, .8f, paint(64, 64, [&](int x, int, uint8_t* p) { set(p, x & 1 ? 255 : 0, x & 1 ? 255 : 0, x & 1 ? 255 : 0, 255); })});
        cases.push_back({"solid black", 64, 64, true, 1.f, paint(64, 64, [&](int, int, uint8_t* p) { set(p, 0, 0, 0, 255); })});
        cases.push_back({"nothing at all", 64, 64, false, 0.f, paint(64, 64, [&](int, int, uint8_t* p) { set(p, 0, 0, 0, 0); })});
        cases.push_back({"soft transparency", 128, 64, false, 1.f, paint(128, 64, [&](int x, int y, uint8_t* p) { set(p, 200, 100 + y, 40, x * 2); })});
        cases.push_back({"cut-out", 64, 64, false, 1.5f, paint(64, 64, [&](int x, int y, uint8_t* p) { const bool in = (x - 32) * (x - 32) + (y - 32) * (y - 32) < 500; set(p, 80, 160, 40, in ? 255 : 0); })});
        cases.push_back({"noise, opaque", 64, 64, true, 90.f, paint(64, 64, [&](int x, int y, uint8_t* p) { set(p, noise(x, y, 0), noise(x, y, 1), noise(x, y, 2), 255); })});
        cases.push_back({"noise, transparent", 64, 64, false, 90.f, paint(64, 64, [&](int x, int y, uint8_t* p) { set(p, noise(x, y, 0), noise(x, y, 1), noise(x, y, 2), noise(x, y, 3)); })});
        for (const auto& [w, h] : {std::pair{1, 1}, {2, 1}, {2, 2}, {1, 4}, {8, 2}, {16, 1}})
            cases.push_back({"tiny level", w, h, true, 6.f, paint(w, h, [&](int x, int y, uint8_t* p) { set(p, 10 + x * 9, 20 + y * 5, 30 + x * 4, 255); })});
        std::vector<Pixels> encoded, decoded;
        for (const Case& c : cases)
        {
            Pixels blocks(LLBC7::encodedSize(c.w, c.h));
            const LLBC7::Error e = LLBC7::encode(c.pixels.data(), c.w, c.h, 4, blocks.data());
            const Pixels back = decode(blocks, c.w, c.h);
            double color = 0, alpha = 0; bool solid = true;
            for (size_t i = 0; i < back.size(); ++i) { const double d = double(back[i]) - c.pixels[i]; (i % 4 == 3 ? alpha : color) += d * d; if (i % 4 == 3) solid &= back[i] == 255; }
            color = std::sqrt(color / (back.size() / 4 * 3)); alpha = std::sqrt(alpha / (back.size() / 4));
            printf("  %s %dx%d: colour %.3f alpha %.3f worst %.3f %.3f\n", c.name, c.w, c.h, e.mColor, e.mAlpha, e.mWorstColor, e.mWorstAlpha);
            check(color <= c.limit && alpha <= c.limit, "decoded picture is close enough");
            if (c.opaque) check(solid, "opaque stays exactly opaque");
            if (c.w >= 4 && c.h >= 4) check(std::abs(color - e.mColor) < .01 && std::abs(alpha - e.mAlpha) < .01, "reported error is the real one");
            if (c.opaque)
            {
                Pixels rgb; for (size_t i = 0; i < c.pixels.size(); i += 4) rgb.insert(rgb.end(), &c.pixels[i], &c.pixels[i] + 3);
                Pixels same(blocks.size()); LLBC7::encode(rgb.data(), c.w, c.h, 3, same.data());
                check(same == blocks, "three channels give the same blocks as four opaque ones");
            }
            encoded.push_back(blocks); decoded.push_back(back);
        }

        // ---- all levels in one go, with the quality check
        auto photo = [&](int x, int y, uint8_t* p) { const double v = 60 * std::sin(x * .05) + 50 * std::cos(y * .07); set(p, int(128 + v), int(110 + v * .8), int(90 + v * .5), 255); };
        const Pixels scene = paint(256, 128, photo);
        const auto levels = LLBC7::encodeLevels(scene.data(), 256, 128, 4);
        check(levels && levels->mWidth == 256 && levels->mHeight == 128, "a normal picture is kept");
        {
            size_t offset = 0; Pixels expected = scene; int w = 256, h = 128, count = 0; bool close = true, same = true;
            for (;; ++count)
            {
                const size_t bytes = LLBC7::encodedSize(w, h); check(offset + bytes <= levels->mData.size(), "level is inside the data");
                const Pixels blocks(levels->mData.begin() + offset, levels->mData.begin() + offset + bytes), back = decode(blocks, w, h);
                Pixels own(size_t(w) * h * 4); LLBC7::decode(blocks.data(), w, h, 4, own.data()); same &= own == back;
                for (size_t i = 0; i < back.size(); ++i) close &= std::abs(int(back[i]) - expected[i]) <= 12;
                offset += bytes; if (w == 1 && h == 1) break;
                const int nw = std::max(1, w / 2), nh = std::max(1, h / 2); Pixels half(size_t(nw) * nh * 4);
                for (int y = 0; y < nh; ++y) for (int x = 0; x < nw; ++x) for (int c = 0; c < 4; ++c)
                {
                    auto at = [&](int px, int py) { return int(expected[(size_t(std::min(py, h - 1)) * w + std::min(px, w - 1)) * 4 + c]); };
                    half[(size_t(y) * nw + x) * 4 + c] = uint8_t((at(x * 2, y * 2) + at(x * 2 + 1, y * 2) + at(x * 2, y * 2 + 1) + at(x * 2 + 1, y * 2 + 1) + 2) / 4);
                }
                expected.swap(half); w = nw; h = nh;
            }
            check(count == 8 && offset == levels->mData.size(), "nine levels fill the data exactly");
            check(close, "every level shows the averaged picture"); check(same, "decode() agrees with this test's own decoder");
        }
        const Pixels rough = paint(256, 256, [&](int x, int y, uint8_t* p) { set(p, noise(x, y, 0), noise(x, y, 1), noise(x, y, 2), 255); });
        check(!LLBC7::encodeLevels(rough.data(), 256, 256, 4), "a picture that would suffer is left alone");
        Pixels spot = paint(256, 256, photo); for (int y = 0; y < 256; ++y) for (int x = 0; x < 32; ++x) set(&spot[(y * 256 + x) * 4], noise(x, y, 0), noise(x, y, 1), noise(x, y, 2), 255);
        check(!LLBC7::encodeLevels(spot.data(), 256, 256, 4), "and one with a bad part");
        check(!LLBC7::encodeLevels(scene.data(), 64, 64, 4) && !LLBC7::encodeLevels(scene.data(), 200, 128, 4), "small and odd sizes are left alone");

        // ---- the same blocks on the graphics card
        check(ctx.init(GetModuleHandle(nullptr), nullptr, true) && ctx.validation, "validated GPU initialized");
        {
            VulkanRenderStateBackend state; VulkanVertexBufferBackend vb(&ctx, &state); VulkanShaderBackend shaders(&ctx);
            VulkanTextureBackend textures(&ctx); VulkanFramebufferBackend fb(&ctx, &state);
            const char* sources[] = {"#version 330\nin vec4 position;void main(){gl_Position=position;}",
                "#version 330\nuniform sampler2D diffuseMap;\nuniform int level;\nout vec4 color;void main(){color=texelFetch(diffuseMap,ivec2(gl_FragCoord.xy),level);}"};
            const U32 program = shaders.createProgram();
            for (int i = 0; i < 2; ++i)
            {
                const U32 object = shaders.createObject(i ? 0x8B30 : 0x8B31); std::string log;
                if (!shaders.compileObject(object, 1, &sources[i], log)) throw std::runtime_error(log);
                shaders.attachObject(program, object);
            }
            shaders.bindAttribLocation(program, 0, "position"); check(shaders.link(program), "shader links"); shaders.use(program);
            shaders.uniform1i(program, shaders.getUniformLocation(program, "diffuseMap"), 0);
            const S32 levelUniform = shaders.getUniformLocation(program, "level");
            state.setDepthTest(false); state.setCapability(0x0B44, false);
            const float positions[] = {-1,-1,.5f,1, 3,-1,.5f,1, -1,3,.5f,1};
            BufferHandle vertices; U8* shadow = nullptr; vb.allocate(BufferKind::Vertex, sizeof(positions), vertices, shadow);
            U32 offsets[14]{}; vb.setBuffers(vertices, {}, 1, offsets); vb.upload(BufferKind::Vertex, vertices, 0, sizeof(positions) - 1, positions);
            U32 targetTexture; textures.generate(1, &targetTexture); textures.activateUnit(0); textures.bind(glc::TEXTURE_2D, targetTexture);
            textures.image2D(glc::TEXTURE_2D, 0, glc::RGBA8, 256, 256, glc::RGBA, glc::UNSIGNED_BYTE, nullptr);
            const U32 target = fb.createFramebuffer(); fb.bind(target); fb.attach(target, 0x8CE0, glc::TEXTURE_2D, targetTexture, 0); fb.bind(0);
            auto drawn = [&](U32 texture, int level, int w, int h)
            {
                const float clear[4] = {0, 0, 0, 0};
                if (!ctx.beginFrame(clear)) throw std::runtime_error("no frame");
                shaders.use(program); shaders.uniform1i(program, levelUniform, level);
                textures.activateUnit(0); textures.bind(glc::TEXTURE_2D, texture);
                fb.bind(target); state.setViewport(0, 0, w, h); vb.drawArrays(0, 0, 3);
                Pixels out(size_t(w) * h * 4); fb.readPixels(0, 0, w, h, glc::RGBA, glc::UNSIGNED_BYTE, out.data());
                fb.bind(0); ctx.endFrame(false); return out;
            };

            // a texture with all its levels, one per case with a side of at least 64
            int uploaded = 0;
            for (size_t i = 0; i < cases.size(); ++i)
            {
                const Case& c = cases[i]; if (c.w < 64 || c.h < 64) continue;
                U32 texture; textures.generate(1, &texture); textures.bind(glc::TEXTURE_2D, texture);
                textures.setFilter(glc::TEXTURE_2D, glc::NEAREST, 0x2700);
                std::vector<Pixels> levels; Pixels pixels = c.pixels; int w = c.w, h = c.h;
                std::vector<std::pair<int, int>> sides;
                for (int l = 0;; ++l)
                {
                    levels.emplace_back(LLBC7::encodedSize(w, h)); sides.push_back({w, h}); LLBC7::encode(pixels.data(), w, h, 4, levels.back().data());
                    textures.compressedImage2D(glc::TEXTURE_2D, l, glc::COMPRESSED_RGBA_BPTC_UNORM, w, h, (S32) levels.back().size(), levels.back().data());
                    if (w == 1 && h == 1) break;
                    const int nw = std::max(1, w / 2), nh = std::max(1, h / 2); Pixels half(size_t(nw) * nh * 4);
                    for (int y = 0; y < nh; ++y) for (int x = 0; x < nw; ++x) memcpy(&half[(size_t(y) * nw + x) * 4], &pixels[(size_t(std::min(y * 2, h - 1)) * w + std::min(x * 2, w - 1)) * 4], 4);
                    pixels.swap(half); w = nw; h = nh;
                }
                check(drawn(texture, 0, c.w, c.h) == decoded[i], "the graphics card decodes the first level as calculated");
                const int middle = 3;
                check(drawn(texture, middle, sides[middle].first, sides[middle].second) == decode(levels[middle], sides[middle].first, sides[middle].second), "and a smaller level");

                // twice, as the viewer does when memory gets short
                size_t base = 0;
                for (int mip : {1, 2})
                {
                    base += mip; const auto [sw, sh] = sides[base];
                    textures.activateUnit(0); textures.bind(glc::TEXTURE_2D, texture);
                    textures.replaceWithMipLevel(glc::TEXTURE_2D, mip, glc::COMPRESSED_RGBA_BPTC_UNORM, sw, sh, glc::RGBA, glc::UNSIGNED_BYTE, 0);
                    check(textures.getLevelParameter(glc::TEXTURE_2D, 0, glc::TEXTURE_WIDTH) == sw, "scaled down to the wanted size");
                    bool same = true;
                    for (size_t l = base; l < levels.size(); ++l)
                    {
                        Pixels back(levels[l].size()); textures.bind(glc::TEXTURE_2D, texture); textures.readCompressedImage(glc::TEXTURE_2D, S32(l - base), back.data());
                        same &= back == levels[l];
                    }
                    check(same, "every smaller level is kept byte for byte");
                }
                check(drawn(texture, 0, sides[base].first, sides[base].second) == decode(levels[base], sides[base].first, sides[base].second), "and still draws correctly");
                textures.destroy(1, &texture); ++uploaded;
            }
            check(uploaded >= 6, "enough pictures reached the graphics card");

            // an uncompressed texture scales down as before: one level is copied, the rest is generated
            Pixels plain = cases[1].pixels; U32 texture; textures.generate(1, &texture); textures.activateUnit(0); textures.bind(glc::TEXTURE_2D, texture);
            textures.image2D(glc::TEXTURE_2D, 0, glc::RGBA8, 128, 128, glc::RGBA, glc::UNSIGNED_BYTE, plain.data()); textures.generateMipmaps(glc::TEXTURE_2D);
            Pixels before = drawn(texture, 1, 64, 64); textures.activateUnit(0); textures.bind(glc::TEXTURE_2D, texture);
            textures.replaceWithMipLevel(glc::TEXTURE_2D, 1, glc::RGBA8, 64, 64, glc::RGBA, glc::UNSIGNED_BYTE, 0); textures.generateMipmaps(glc::TEXTURE_2D);
            check(drawn(texture, 0, 64, 64) == before, "uncompressed textures still scale down");
            VK_CHECK(vkDeviceWaitIdle(ctx.device));
            check(ctx.validationErrors == 0 && ctx.validationWarnings == 0, "zero Vulkan validation messages");
        }
        printf("BC7_CHECKS=%u PASS\n", checks);
        return 0;
    }
    catch (const std::exception& e)
    {
        printf("FAIL: %s\n", e.what());
        return 1;
    }
}
