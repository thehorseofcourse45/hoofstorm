// Runs the bounced light shaders (doc/vulkan/bounced-light-design.md) on a made-up view: a lit red wall on the left of a grey
// floor, open sky above. Links the viewer's own deferredUtil.glsl, globalF.glsl and srgbF.glsl.
#include "vkcontext.h"
#include "vkbackends.h"
#include "vkshaderbackend.h"
#include "vktexturebackend.h"
#include "vkframebufferbackend.h"
#include "glconsts.h"
#include <cmath>
#include <cstring>
#include <fstream>
#include <sstream>

static std::string readShader(const std::string& name)
{
    std::ifstream in(std::string(LL_VIEWER_DEFERRED_SHADERS) + "/" + name, std::ios::binary);
    if (!in) throw std::runtime_error("cannot read " + name);
    std::stringstream buffer; buffer << in.rdbuf();
    return buffer.str();
}

int main()
{
    constexpr int W = 480, H = 270, HW = W / 2, HH = H / 2;
    constexpr float NEAR_Z = 0.1f, FAR_Z = 128.f, TAN_Y = 0.5f, TAN_X = TAN_Y * W / H;
    constexpr float WALL_X = -1.5f, FLOOR_Y = -1.f, WALL_TOP = 1.f, END_Z = 40.f;
    VkContext ctx;
    unsigned checks = 0;
    auto check = [&](bool ok, const char* label) { if (!ok) throw std::runtime_error(label); ++checks; printf("PASS %s\n", label); };
    try
    {
        check(ctx.init(GetModuleHandle(nullptr), nullptr, true) && ctx.validation, "validated GPU initialized");
        {
            VulkanRenderStateBackend state; VulkanVertexBufferBackend vb(&ctx, &state); VulkanShaderBackend shaders(&ctx);
            VulkanTextureBackend textures(&ctx); VulkanFramebufferBackend fb(&ctx, &state);

            // the defines LLShaderMgr::loadShaderFile puts in front of every fragment shader
            const std::string head = "#version 400\n#define FRAGMENT_SHADER 1\n#define GBUFFER_FLAG_SKIP_ATMOS 0.0\n#define GBUFFER_FLAG_HAS_ATMOS 0.34\n"
                "#define GBUFFER_FLAG_HAS_PBR 0.67\n#define GBUFFER_FLAG_HAS_HDRI 1.0\n#define GET_GBUFFER_FLAG(data, flag) (abs(data-flag)< 0.1)\n";
            const std::string vertex = "#version 400\nin vec4 position;\nout vec2 vary_fragcoord;\nvoid main(){gl_Position=position;vary_fragcoord=position.xy*0.5+0.5;}\n";
            auto build = [&](const char* name)
            {
                const std::string sources[] = {vertex, head + readShader(name), head + readShader("globalF.glsl"), head + readShader("deferredUtil.glsl"),
                    head + readShader("../environment/srgbF.glsl"), head + "vec3 atmosFragLightingLinear(vec3 light, vec3 additive, vec3 atten){return light*atten+additive;}\n"};
                U32 program = shaders.createProgram(); std::string log;
                for (const std::string& source : sources)
                {
                    const char* text = source.c_str();
                    U32 object = shaders.createObject(&source == sources ? 0x8B31 : 0x8B30);
                    if (!shaders.compileObject(object, 1, &text, log)) throw std::runtime_error(std::string(name) + ": " + log);
                    shaders.attachObject(program, object);
                }
                shaders.bindAttribLocation(program, 0, "position");
                check(shaders.link(program), name);
                return program;
            };
            const U32 prepare = build("bouncePrepareF.glsl"), search = build("bounceSearchF.glsl"), temporal = build("bounceTemporalF.glsl"),
                blur = build("bounceBlurF.glsl"), combine = build("bounceCombineF.glsl");

            // inverse of a symmetric perspective projection, column by column
            const float invProj[16] = {TAN_X, 0, 0, 0,  0, TAN_Y, 0, 0,  0, 0, 0, (NEAR_Z - FAR_Z) / (2 * FAR_Z * NEAR_Z),  0, 0, -1, (FAR_Z + NEAR_Z) / (2 * FAR_Z * NEAR_Z)};
            enum { Lit, Albedo, Specular, Normal, Depth, Source, Light, HistoryA, HistoryB, Out, Count };
            const char* samplers[] = {"", "diffuseRect", "specularRect", "normalMap", "depthMap"};
            for (U32 program : {prepare, search, temporal, blur, combine})
            {
                shaders.use(program);
                shaders.uniform1i(program, shaders.getUniformLocation(program, "diffuseMap"), 0);
                for (int i = 1; i < 5; ++i)
                    if (S32 l = shaders.getUniformLocation(program, samplers[i]); l >= 0) shaders.uniform1i(program, l, i);
                if (S32 l = shaders.getUniformLocation(program, "bumpMap"); l >= 0) shaders.uniform1i(program, l, 5);
                if (S32 l = shaders.getUniformLocation(program, "screen_res"); l >= 0) shaders.uniform2f(program, l, W, H);
                if (S32 l = shaders.getUniformLocation(program, "bounce_res"); l >= 0) shaders.uniform2f(program, l, HW, HH);
                if (S32 l = shaders.getUniformLocation(program, "inv_proj"); l >= 0) shaders.uniformMatrix4fv(program, l, 1, false, invProj);
                if (S32 l = shaders.getUniformLocation(program, "bounce_strength"); l >= 0) shaders.uniform1f(program, l, 1.f);
            }
            state.setDepthTest(false); state.setCapability(0x0B44, false);

            U32 tex[Count], target[Count]{};
            textures.generate(Count, tex);
            for (int i = 0; i < Count; ++i)
            {
                const bool half = i >= Source && i < Out;
                textures.activateUnit(0); textures.bind(glc::TEXTURE_2D, tex[i]);
                textures.image2D(glc::TEXTURE_2D, 0, glc::RGBA32F, half ? HW : W, half ? HH : H, glc::RGBA, glc::FLOAT, nullptr);
                textures.setFilter(glc::TEXTURE_2D, glc::NEAREST, glc::NEAREST);
                textures.setWrap(glc::TEXTURE_2D, glc::CLAMP_TO_EDGE, glc::CLAMP_TO_EDGE, glc::CLAMP_TO_EDGE);
                if (i < Source) continue;
                target[i] = fb.createFramebuffer(); fb.bind(target[i]); fb.attach(target[i], 0x8CE0, glc::TEXTURE_2D, tex[i], 0); fb.bind(0);
            }
            const float positions[] = {-1,-1,.5f,1, 3,-1,.5f,1, -1,3,.5f,1};
            BufferHandle vertices; U8* shadow = nullptr; vb.allocate(BufferKind::Vertex, sizeof(positions), vertices, shadow);
            U32 offsets[14]{}; vb.setBuffers(vertices, {}, 1, offsets);
            vb.upload(BufferKind::Vertex, vertices, 0, sizeof(positions) - 1, positions);

            std::vector<float> image[Depth + 1], out(W * H * 4);
            std::vector<int> kind(W * H);               // 0 sky, 1 floor, 2 wall
            std::vector<float> floorX(W * H), viewZ(W * H);
            enum Stage { Searched, Averaged, Full };     // after the search, after averaging over frames, after the blur
            int brokenNormal = -1;      // half size pixel whose surface direction is not valid
            int historyIndex = 0; float lastCamera = 0.f, moveScale = 1.f;     // moveScale: 1 is right, anything else follows the camera wrongly
            // frame: moves the noise, history: use the last frame, camera: metres to the right, slices: directions searched, stage: what is shown
            // wallNormal -1: the wall shows its unlit back, metal: the floor is bare metal
            auto render = [&](float wallNormal, bool metal, int frame = 0, bool history = false, float camera = 0.f, int slices = 2, Stage stage = Full)
            {
                for (auto& i : image) i.assign(W * H * 4, 0.f);
                for (int y = 0; y < H; ++y) for (int x = 0; x < W; ++x)
                {
                    const int p = y * W + x;
                    const float dx = ((x + .5f) / W * 2 - 1) * TAN_X, dy = ((y + .5f) / H * 2 - 1) * TAN_Y;
                    float z = 1e9f; kind[p] = 0;
                    if (dy < 0 && FLOOR_Y / dy < END_Z) { z = FLOOR_Y / dy; kind[p] = 1; }
                    const float wallX = WALL_X - camera;
                    if (dx < 0 && wallX / dx < std::min(z, END_Z) && dy * wallX / dx < WALL_TOP) { z = wallX / dx; kind[p] = 2; }
                    float* px[Depth + 1]; for (int i = 0; i <= Depth; ++i) px[i] = &image[i][p * 4];
                    px[Depth][0] = 1.f; floorX[p] = dx * z + camera; viewZ[p] = z;
                    if (!kind[p]) { px[Lit][0] = px[Lit][1] = px[Lit][2] = 5.f; continue; }
                    px[Depth][0] = .5f * ((FAR_Z + NEAR_Z) / (FAR_Z - NEAR_Z) - 2 * FAR_Z * NEAR_Z / ((FAR_Z - NEAR_Z) * z)) + .5f;
                    const float lit[3] = {kind[p] == 2 ? 1.f : .5f, kind[p] == 2 ? 0.f : .5f, kind[p] == 2 ? 0.f : .5f};
                    memcpy(px[Lit], lit, sizeof(lit));
                    px[Albedo][0] = px[Albedo][1] = px[Albedo][2] = 1.f;
                    px[Specular][2] = (metal && kind[p] == 1) ? 1.f : 0.f;
                    const float n[3] = {kind[p] == 2 ? wallNormal : 0.f, kind[p] == 1 ? 1.f : 0.f, 0.f}, f = std::sqrt(8 * n[2] + 8);   // encodeNormal()
                    px[Normal][0] = n[0] / f + .5f; px[Normal][1] = n[1] / f + .5f; px[Normal][3] = (metal && kind[p] == 1) ? .67f : .34f;
                    // what a NaN leaves in the 16 bit buffer; no encoded direction is that far out
                    if (y / 2 * HW + x / 2 == brokenNormal) px[Normal][0] = px[Normal][1] = 0.f;
                }
                const float clear[4] = {0, 0, 0, 1};
                check(ctx.beginFrame(clear), "frame acquired");
                for (int i = 0; i <= Depth; ++i)
                {
                    textures.activateUnit(i); textures.bind(glc::TEXTURE_2D, tex[i]);
                    textures.subImage2D(glc::TEXTURE_2D, 0, 0, 0, W, H, glc::RGBA, glc::FLOAT, image[i].data());
                }
                const struct { U32 program; int source, dest, w, h; } passes[] = {{prepare, Lit, Source, HW, HH}, {search, Source, Light, HW, HH},
                    {temporal, Light, HistoryA + historyIndex, HW, HH}, {blur, HistoryA + historyIndex, Source, HW, HH}, {combine, stage == Full ? Source : stage == Averaged ? HistoryA + historyIndex : Light, Out, W, H}};
                // clip space of the last frame from the view space of this one: the camera moved right, so things were further right before
                const float move = moveScale * (camera - lastCamera), a = -(FAR_Z + NEAR_Z) / (FAR_Z - NEAR_Z), b = -2 * FAR_Z * NEAR_Z / (FAR_Z - NEAR_Z);
                const float prev[16] = {1 / TAN_X, 0, 0, 0,  0, 1 / TAN_Y, 0, 0,  0, 0, a, -1,  move / TAN_X, 0, b, 0};
                shaders.use(search); shaders.uniform1i(search, shaders.getUniformLocation(search, "bounce_slices"), slices);
                shaders.uniform1f(search, shaders.getUniformLocation(search, "bounce_noise"), 5.588238f * (frame % 64));
                shaders.use(temporal); shaders.uniform1i(temporal, shaders.getUniformLocation(temporal, "bounce_history"), history);
                shaders.uniformMatrix4fv(temporal, shaders.getUniformLocation(temporal, "bounce_prev"), 1, false, prev);
                textures.activateUnit(5); textures.bind(glc::TEXTURE_2D, tex[HistoryA + 1 - historyIndex]);
                historyIndex = 1 - historyIndex; lastCamera = camera;
                for (const auto& pass : passes)
                {
                    shaders.use(pass.program); textures.activateUnit(0); textures.bind(glc::TEXTURE_2D, tex[pass.source]);
                    fb.bind(target[pass.dest]); state.setViewport(0, 0, pass.w, pass.h); fb.setClearColor(9, 9, 9, 9); fb.clear(0x4000);
                    vb.drawArrays(0, 0, 3);
                }
                fb.readPixels(0, 0, W, H, glc::RGBA, glc::FLOAT, out.data());
                fb.bind(0); ctx.endFrame(false);
                VK_CHECK(vkDeviceWaitIdle(ctx.device));
            };
            // average colour of the pixels of one kind inside a range of x, 3 to 6 m from the camera
            struct Mean { double c[3]{}; int n = 0; };
            auto mean = [&](int which, float x0, float x1)
            {
                Mean m;
                for (int p = 0; p < W * H; ++p)
                    if (kind[p] == which && floorX[p] >= x0 && floorX[p] <= x1 && viewZ[p] > 3 && viewZ[p] < 6) { for (int i = 0; i < 3; ++i) m.c[i] += out[p * 4 + i]; ++m.n; }
                for (double& c : m.c) c /= std::max(m.n, 1);
                printf("  kind %d x %.1f..%.1f: %.4f %.4f %.4f (%d pixels)\n", which, x0, x1, m.c[0], m.c[1], m.c[2], m.n);
                return m;
            };

            render(1.f, false);
            bool finite = true, skyBlack = true, alphaZero = true;
            for (int p = 0; p < W * H; ++p)
            {
                for (int i = 0; i < 3; ++i) { finite &= std::isfinite(out[p * 4 + i]) && out[p * 4 + i] >= 0; if (!kind[p]) skyBlack &= out[p * 4 + i] == 0; }
                alphaZero &= out[p * 4 + 3] == 0;
            }
            check(finite, "no invalid or negative values"); check(skyBlack, "the sky stays black"); check(alphaZero, "alpha stays 0");
            const Mean close = mean(1, -1.45f, -1.1f), mid = mean(1, -.7f, -.3f), away = mean(1, 2.6f, 3.4f), wall = mean(2, -1.6f, -1.4f);
            check(close.n > 50 && mid.n > 50 && away.n > 50 && wall.n > 50, "every measured area is in view");
            // next to an endless wall half of the floor's hemisphere is wall; this one is 2 m high and partly out of view
            check(close.c[0] > .15 && close.c[0] < .5, "floor beside the wall gets a plausible share of its light");
            check(mid.c[0] < close.c[0] * .8 && mid.c[0] > .01, "the light falls off with distance");
            check(away.c[0] < .001, "floor out of reach gets nothing");
            check(close.c[1] < .02, "a flat floor does not light itself");
            check(wall.c[1] > .02 && std::abs(wall.c[1] - wall.c[2]) < 1e-3, "the wall gets grey light from the floor");


            // grain: average error of the floor near the wall against the same view searched in 32 directions, relative to its brightness
            std::vector<float> exact;
            auto reference = [&](float camera) { render(1.f, false, 0, false, camera, 32); exact = out; };
            auto grain = [&]()
            {
                double sum = 0, diff = 0;
                for (int p = 0; p < W * H; ++p)
                    if (kind[p] == 1 && floorX[p] > -1.3f && floorX[p] < 0.f && viewZ[p] > 3 && viewZ[p] < 6) { sum += exact[p * 4]; diff += std::abs(out[p * 4] - exact[p * 4]); }
                return diff / sum;
            };
            const Mean exactStill = (reference(0.f), mean(1, -1.3f, 0.f));
            render(1.f, false, 5, false, 0.f, 2, Searched); const double rawGrain = grain(); const Mean raw = mean(1, -1.3f, 0.f);
            render(1.f, false, 5, false, 0.f, 2, Averaged); const double firstAveraged = grain();
            for (int i = 0; i < 40; ++i) render(1.f, false, i, i > 0, 0.f, 2, Averaged);
            const double stillAveraged = grain();
            render(1.f, false, 40, true); const double stillGrain = grain(); const Mean still = mean(1, -1.3f, 0.f); const std::vector<float> before = out;
            render(1.f, false, 41, true);
            double change = 0, bright = 0;
            for (int p = 0; p < W * H; ++p) if (kind[p] == 1) { change += std::abs(out[p * 4] - before[p * 4]); bright += out[p * 4]; }
            render(1.f, false, 0, false, 0.f, 8); const double snapshotGrain = grain(); const Mean snapshot = mean(1, -1.3f, 0.f);
            const Mean exactMoved = (reference(.4f), mean(1, -1.3f, 0.f));
            render(1.f, false, 5, false, .4f, 2, Averaged); const double firstMoved = grain();
            auto walk = [&](float scale)
            {
                moveScale = scale;
                for (int i = 0; i <= 40; ++i) render(1.f, false, i, i > 0, .4f + .03f * (i - 40), 2, Averaged);
                return grain();
            };
            const double wrongWay = walk(-1.f), notFollowed = walk(0.f), movedAveraged = walk(1.f);
            printf("  moving 3 cm a frame: first frame %.4f, followed %.4f, not followed %.4f, wrong way %.4f\n", firstMoved, movedAveraged, notFollowed, wrongWay);
            render(1.f, false, 41, true, .4f); const double movedGrain = grain(); const Mean moved = mean(1, -1.3f, 0.f);
            printf("  error: searched %.4f; averaged first %.4f, still %.4f, moving %.4f; full still %.4f, moving %.4f, snapshot %.4f; change per frame %.4f\n",
                   rawGrain, firstAveraged, stillAveraged, movedAveraged, stillGrain, movedGrain, snapshotGrain, change / bright);
            check(stillAveraged < firstAveraged * .7, "earlier frames remove grain in a still picture");
            check(movedAveraged < firstMoved * .9 && movedAveraged < notFollowed * .25 && movedAveraged < wrongWay * .25, "earlier frames are found again while the camera moves");
            check(stillGrain < .03 && movedGrain < .03 && snapshotGrain < .03, "the finished light is smooth, still, moving and in a snapshot");
            check(change / bright < .03, "a still picture settles");
            check(std::abs(still.c[0] / exactStill.c[0] - 1) < .1 && std::abs(raw.c[0] / exactStill.c[0] - 1) < .1 &&
                  std::abs(snapshot.c[0] / exactStill.c[0] - 1) < .1 && std::abs(moved.c[0] / exactMoved.c[0] - 1) < .1, "smoothing keeps the brightness");

            render(-1.f, false);
            const Mean back = mean(1, -1.45f, -1.1f); check(back.c[0] < .01 && back.c[0] - back.c[1] < .001, "the back of a lit wall gives no light");
            render(1.f, true);
            check(mean(1, -1.45f, -1.1f).c[0] < .001, "bare metal gets no diffuse light");

            // a grass blade without a valid direction must not leave a black box
            const int brokenX = W / 2, brokenY = (int) ((FLOOR_Y / 4.5f / TAN_Y + 1) / 2 * H);
            check(kind[brokenY * W + brokenX] == 1, "the broken pixel is on the floor");
            brokenNormal = brokenY / 2 * HW + brokenX / 2;
            render(1.f, false);
            int invalid = 0, left = W, right = -1, bottom = H, top = -1;
            for (int y = 0; y < H; ++y) for (int x = 0; x < W; ++x)
            {
                const float* o = &out[(y * W + x) * 4];
                if (std::isfinite(o[0]) && std::isfinite(o[1]) && std::isfinite(o[2])) continue;
                ++invalid; left = std::min(left, x); right = std::max(right, x); bottom = std::min(bottom, y); top = std::max(top, y);
            }
            printf("  broken direction: %d invalid pixels, %d x %d\n", invalid, std::max(right - left + 1, 0), std::max(top - bottom + 1, 0));
            check(invalid == 0, "a surface without a valid direction gives no invalid values");
            check(ctx.validationErrors == 0 && ctx.validationWarnings == 0, "zero Vulkan validation messages");
        }
        printf("BOUNCE_LIGHT_CHECKS=%u PASS\n", checks);
        return 0;
    }
    catch (const std::exception& e)
    {
        printf("FAIL: %s\n", e.what());
        return 1;
    }
}
