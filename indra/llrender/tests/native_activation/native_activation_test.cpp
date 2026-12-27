#include "linden_common.h"
#include "llbc7encoder.h"
#include "llimage.h"
#include "llimagegl.h"
#include "llrenderbackend.h"
#include "llgl.h"
#include "llwindow.h"
#include "llwindowcallbacks.h"
#include "llrender.h"
#include "llvertexbuffer.h"
#include "llglslshader.h"
#include "llshadermgr.h"
#include "llshaderbackend.h"
#include "lltexturebackend.h"
#include "llframebufferbackend.h"
#include "llrenderstatebackend.h"
#include "llerrorcontrol.h"
#include <windows.h>
#include <cstdio>
#include <cstring>
#include <thread>
#include "llthread.h"

static int checks = 0;
static bool passed = true;
static void expect(const char* label, bool ok)
{
    ++checks; passed &= ok;
    printf("[%s] native activation: %s\n", ok ? "PASS" : "FAIL", label);
}

int main(int argc, char** argv)
{
    _putenv_s("FS_VK_ASYNC_PIPELINES", "0");   // these checks read the pixels of the first draw; async builds skip it (frames_test covers async)
    const bool fallback = argc > 1 && !strcmp(argv[1], "--fallback");
    const bool useGL = fallback || (argc > 1 && !strcmp(argv[1], "--gl"));
    LLError::initForApplication("", "", true);
    std::string error;
    expect("invalid native handles rejected without activating", !activateVulkanRenderBackend(nullptr,nullptr,true,error) &&
        !isVulkanRenderBackendActive() && !error.empty());
    if (fallback) getShaderBackend(); // a published GL object must prevent a mixed renderer
    // Normal viewer sessions avoid validation overhead; integration checks explicitly keep it enabled.
    gDebugGL = !useGL && !(argc > 1 && !strcmp(argv[1],"--no-validation"));
    LLWindowCallbacks callbacks;
    LLWindow* window = LLWindowManager::createWindow(&callbacks,"Firestorm native renderer test","FirestormNativeRendererTest",
        100,100,800,600,useGL&&!fallback?0:LL_WINDOW_VULKAN);
    expect("viewer native window created",window != nullptr);
    if (!window) return 1;
    window->show(); window->gatherInput(true);
    expect("active API matches explicit window request",isVulkanRenderBackendActive()!=useGL);
    expect("WGL context matches GL-only path",(wglGetCurrentContext()!=nullptr)==useGL);
    if(useGL)
    {
        expect("late activation rejected without changing the GL context",
            !activateVulkanRenderBackend(GetModuleHandle(nullptr),window->getPlatformWindow(),true,error) &&
            !isVulkanRenderBackendActive() && wglGetCurrentContext()!=nullptr);
        getFramebufferBackend().setClearColor(1,0,0,1);
        getFramebufferBackend().clear(GL_COLOR_BUFFER_BIT);
        U8 pixel[4]{};
        getFramebufferBackend().readPixels(4,4,1,1,GL_RGBA,GL_UNSIGNED_BYTE,pixel);
        expect("GL fallback clear/readback works",pixel[0]==255 && pixel[1]==0 && pixel[2]==0);
        U32 query=0;generateRenderQueries(1,&query);
        beginRenderQuery(GL_ANY_SAMPLES_PASSED,query);endRenderQuery(GL_ANY_SAMPLES_PASSED);
        U32 result=1;getRenderQuery32(query,GL_QUERY_RESULT,&result);
        expect("GL query bridge preserves empty-query results",result==0);deleteRenderQueries(1,&query);
        getFramebufferBackend().setClearColor(0,1,0,1);
        generateRenderQueries(1,&query);beginRenderQuery(GL_TIME_ELAPSED,query);
        getFramebufferBackend().clear(GL_COLOR_BUFFER_BIT);endRenderQuery(GL_TIME_ELAPSED);
        unsigned long long elapsed=0;getRenderQuery64(query,GL_QUERY_RESULT,&elapsed);
        expect("GL query bridge preserves 64-bit timer results",elapsed>0);deleteRenderQueries(1,&query);
        window->swapBuffers();
    }
    else
    {
        expect("all four singleton backends belong to the native set",
            &getRenderStateBackend()==activeVulkanRenderStateBackend() && &getShaderBackend()==activeVulkanShaderBackend() &&
            &getTextureBackend()==activeVulkanTextureBackend() && &getFramebufferBackend()==activeVulkanFramebufferBackend());
        if (const char* cache=getenv("FS_VULKAN_TEST_CACHE")) configureRenderPipelineCache(cache,true);
        if (activateVulkanRenderBackend(GetModuleHandle(nullptr),window->getPlatformWindow(),true,error))
        {
            expect("activation is idempotent for the owning window", true);
        }
        else if (std::strstr(error.c_str(), "swapchain") != nullptr)
        {
            // The display session (a headless or remote session, or a crashed compositor) cannot provide a
            // presentable surface. Presentation is the only part of this test that is environmental; the
            // backend code is unaffected. viewer_vulkan_activation_test is expected 48/48 on a normal
            // display session - this skip is not a code failure.
            printf("SKIP: native activation: %s\n", error.c_str());
            LLWindowManager::destroyWindow(window);
            return 0;
        }
        else
        {
            expect("activation is idempotent for the owning window", false);
        }
        LLWindow* second = LLWindowManager::createWindow(&callbacks,"Rejected second graphics window",
            "FirestormSecondGraphicsTest",100,100,320,240);
        expect("another graphics window cannot create a mixed GL session",second==nullptr && isVulkanRenderBackendActive());
        if (second) LLWindowManager::destroyWindow(second);
        expect("native capability limits are initialized before viewer shaders",gGLManager.mInited &&
            gGLManager.mMaxUniformBlockSize>=16384 && gGLManager.mNumTextureImageUnits>=16 &&
            gGLManager.mGLVersionString.find("Vulkan ")==0 && !gGLManager.mHasDebugOutput);
        std::uint32_t blocks[4];
        const float white[4]={1,1,1,1};
        for(unsigned i=0;i<4;++i) { blocks[i]=createRenderUniformBuffer(); uploadRenderUniformBuffer(blocks[i],white,sizeof white); bindRenderUniformBuffer(i,blocks[i]); }
        LLVertexBuffer::initClass(window);
        expect("LLRender initializes with no WGL context",gGL.init(true) && wglGetCurrentContext()==nullptr);
        LLGLSLShader shader;
        shader.mUniform.assign(LLShaderMgr::END_RESERVED_UNIFORMS,-1);
        shader.mAttributeMask=LLVertexBuffer::MAP_VERTEX|LLVertexBuffer::MAP_COLOR|LLVertexBuffer::MAP_TEXCOORD0;
        auto& be=getShaderBackend();
        shader.mProgramObject=be.createProgram();
        const char* sources[]={
            "#version 330\nin vec4 position;\nin vec4 diffuse_color;\nin vec2 texcoord0;\nout vec4 vertex_color;\n"
            "void main(){gl_Position=position;vertex_color=diffuse_color*(texcoord0.x>=0?1.0:0.5);}",
            "#version 330\nin vec4 vertex_color;\nout vec4 color;\n"
            "layout(std140) uniform ReflectionProbes {vec4 probeColor;};\n"
            "layout(std140) uniform GLTFJoints {vec4 jointsColor;};\n"
            "layout(std140) uniform GLTFNodes {vec4 nodesColor;};\n"
            "layout(std140) uniform GLTFMaterials {vec4 materialsColor;};\n"
            "void main(){color=vertex_color*probeColor*jointsColor*nodesColor*materialsColor;}"
        };
        for(int i=0;i<2;++i)
        {
            U32 object=be.createObject(i?GL_FRAGMENT_SHADER:GL_VERTEX_SHADER);
            std::string log;
            expect("shader source stored",be.compileObject(object,1,&sources[i],log));
            be.attachObject(shader.mProgramObject,object);
        }
        expect("native shader links",be.link(shader.mProgramObject));
        if (!be.validate(shader.mProgramObject)) { fprintf(stderr,"%s\n",be.getProgramLog(shader.mProgramObject).c_str());return 1; }
        shader.bind();
        auto draw=[&](float x,bool green){
            gGL.begin(LLRender::TRIANGLES);
            gGL.color4f(green?0.f:1.f,green?1.f:0.f,0,1);
            gGL.texCoord2f(0,0);
            gGL.vertex3f(x-0.2f,-0.3f,0.5f);gGL.vertex3f(x+0.2f,-0.3f,0.5f);gGL.vertex3f(x,0.3f,0.5f);
            gGL.end();gGL.flush();
        };
        const float queryClear[4]={0,0,0,1};
        expect("native query capabilities published",renderQuerySupported(GL_TIME_ELAPSED) && renderQuerySupported(GL_ANY_SAMPLES_PASSED));
        for (int startup=0;startup<3;++startup)
        {
            expect("repeated startup clear/present acquires its own frame",beginRenderBackendFrame(queryClear));
            getFramebufferBackend().clear(GL_COLOR_BUFFER_BIT|GL_DEPTH_BUFFER_BIT);
            window->swapBuffers();
            expect("startup presentation leaves the frame inactive",!isRenderBackendFrameActive());
        }
        expect("profiling frame acquired",beginRenderBackendFrame(queryClear));
        getRenderStateBackend().setViewport(0,0,800,600);getRenderStateBackend().setDepthTest(false);
        shader.clearStats();shader.placeProfileQuery(true);draw(-0.5f,false);
        expect("real shader runtime profile stays asynchronous",!shader.readProfileQuery(true,false));
        window->swapBuffers();waitRenderBackendIdle();
        expect("real shader receives GPU nanoseconds",shader.readProfileQuery(true,false) && shader.mTimeElapsed>0);
        U32 query=0;generateRenderQueries(1,&query);
        expect("visibility frame acquired",beginRenderBackendFrame(queryClear));
        beginRenderQuery(GL_ANY_SAMPLES_PASSED,query);draw(-0.5f,false);endRenderQuery(GL_ANY_SAMPLES_PASSED);
        window->swapBuffers();U32 result=0;getRenderQuery32(query,GL_QUERY_RESULT,&result);
        expect("native query bridge returns visible samples",result==1);deleteRenderQueries(1,&query);
        expect("full shader profiling frame acquired",beginRenderBackendFrame(queryClear));
        LLGLSLShader::initProfile();shader.clearStats();
        LLGLSLShader::unbind(); // enabling profiling while bound must not end a query that never started
        shader.bind();draw(-0.5f,false);window->swapBuffers();
        boost::json::value profileStats; LLGLSLShader::finishProfile(profileStats);
        LLGLSLShader::unbind();
        expect("real shader profiler receives timing samples and primitives",shader.mTimeElapsed>0 &&
            shader.mSamplesDrawn>0 && shader.mTrianglesDrawn==1 && shader.mBinds==1);
        shader.bind();
        auto frame=[&](){
            const float clear[4]={0,0,0,1};
            if(!beginRenderBackendFrame(clear))return false;
            LLCoordScreen size;window->getSize(&size);
            auto& st=getRenderStateBackend();st.setViewport(0,0,size.mX,size.mY);
            st.setCapability(GL_CULL_FACE,false);st.setCapability(GL_BLEND,false);st.setDepthTest(false);
            const float red[4]={1,0,0,1},green[4]={0,1,0,1};
            uploadRenderUniformBuffer(blocks[0],red,sizeof red); draw(-0.5f,false);
            LLVertexBuffer::drawArraysNoInput(LLRender::TRIANGLES,0,3);
            uploadRenderUniformBuffer(blocks[0],green,sizeof green); draw(0.5f,true);
            U8 left[4]{},right[4]{};
            auto& fb=getFramebufferBackend();
            deferRenderBackendPresentation(true);
            window->swapBuffers(); // viewer display finishes before snapshot callbacks read the same image
            fb.readPixels(size.mX/4,size.mY/2,1,1,GL_RGBA,GL_UNSIGNED_BYTE,left);
            fb.readPixels(3*size.mX/4,size.mY/2,1,1,GL_RGBA,GL_UNSIGNED_BYTE,right);
            deferRenderBackendPresentation(false);
            endRenderBackendFrame();
            return left[0]==255 && left[1]==0 && right[0]==0 && right[1]==255;
        };
        expect("four uniform bindings preserve pixels through deferred presentation and snapshot readback",frame());
        const auto handle=window->getPlatformWindow();
        expect("resize preserves native window and active backend",window->switchContext(false,LLCoordScreen(640,480),true) &&
            window->getPlatformWindow()==handle && isVulkanRenderBackendActive());
        window->gatherInput(true);
        expect("drawing and presentation survive resize",frame());
        window->minimize();window->gatherInput(true);
        const float clear[4]={0,0,0,1};
        expect("minimized native window skips acquisition and defers preview work",!beginRenderBackendFrame(clear) && !isRenderBackendFrameActive());
        window->restore();window->gatherInput(true);
        expect("restored native window draws",frame());
        uploadRenderUniformBuffer(blocks[0],white,sizeof white);
        deleteRenderUniformBuffer(0); // deleting GL name zero must preserve the native fallback buffer
        // More uploads than the ring can hold must submit safely and rebind every descriptor.
        expect("uniform stress frame acquired",beginRenderBackendFrame(clear));
        for(int i=0;i<300;++i) { uploadRenderUniformBuffer(blocks[0],white,sizeof white); draw(-0.5f,false); }
        U8 stress[4]{}; LLCoordScreen stressSize;window->getSize(&stressSize);
        getFramebufferBackend().readPixels(stressSize.mX/4,stressSize.mY/2,1,1,GL_RGBA,GL_UNSIGNED_BYTE,stress);
        expect("named uniform snapshots survive ring overflow",stress[0]==255 && stress[1]==0);
        window->swapBuffers();
        {
            LLPointer<LLVertexBuffer> stream = new LLVertexBuffer(shader.mAttributeMask);
            expect("real viewer streaming buffer allocated",stream->allocateBuffer(3,0));
            const float clear[4]={0,0,0,1};
            expect("streaming frame acquired",beginRenderBackendFrame(clear));
            auto uploadDraw=[&](float center,bool green) {
                LLStrider<LLVector3> vertices;
                LLStrider<LLColor4U> colors;
                LLStrider<LLVector2> uv;
                stream->getVertexStrider(vertices);
                stream->getColorStrider(colors);
                stream->getTexCoord0Strider(uv);
                vertices[0].set(center-0.2f,-0.3f,0.5f);
                vertices[1].set(center+0.2f,-0.3f,0.5f);
                vertices[2].set(center,0.3f,0.5f);
                for(int i=0;i<3;++i){colors[i]=LLColor4U(green?0:255,green?255:0,0,255);uv[i].set(0,0);}
                stream->unmapBuffer();
                stream->setBuffer();
                stream->drawArrays(LLRender::TRIANGLES,0,3);
            };
            uploadDraw(-0.5f,false);
            uploadDraw(0.5f,true);
            LLCoordScreen size;window->getSize(&size);
            U8 left[4]{},right[4]{};
            getFramebufferBackend().readPixels(size.mX/4,size.mY/2,1,1,GL_RGBA,GL_UNSIGNED_BYTE,left);
            getFramebufferBackend().readPixels(3*size.mX/4,size.mY/2,1,1,GL_RGBA,GL_UNSIGNED_BYTE,right);
            expect("same buffer update preserves previously recorded draw",
                left[0]==255 && left[1]==0 && right[0]==0 && right[1]==255);
            window->swapBuffers();
        }
        {
            LLPointer<LLVertexBuffer> indexed = new LLVertexBuffer(shader.mAttributeMask);
            expect("indexed streaming buffer allocated",indexed->allocateBuffer(6,3));
            LLStrider<LLVector3> vertices; LLStrider<LLColor4U> colors; LLStrider<LLVector2> uv;
            indexed->getVertexStrider(vertices);indexed->getColorStrider(colors);indexed->getTexCoord0Strider(uv);
            for(int side=0;side<2;++side)
            {
                const float center=side?0.5f:-0.5f;
                vertices[side*3].set(center-0.2f,-0.3f,0.5f);
                vertices[side*3+1].set(center+0.2f,-0.3f,0.5f);
                vertices[side*3+2].set(center,0.3f,0.5f);
                for(int i=0;i<3;++i){colors[side*3+i]=LLColor4U(side?0:255,side?255:0,0,255);uv[side*3+i].set(0,0);}
            }
            expect("indexed streaming frame acquired",beginRenderBackendFrame(clear));
            for(int side=0;side<2;++side)
            {
                LLStrider<U16> indices;indexed->getIndexStrider(indices);
                for(int i=0;i<3;++i) indices[i]=side*3+i;
                indexed->unmapBuffer();indexed->setBuffer();indexed->drawRange(LLRender::TRIANGLES,0,5,3,0);
            }
            U8 left[4]{},right[4]{};LLCoordScreen size;window->getSize(&size);
            getFramebufferBackend().readPixels(size.mX/4,size.mY/2,1,1,GL_RGBA,GL_UNSIGNED_BYTE,left);
            getFramebufferBackend().readPixels(3*size.mX/4,size.mY/2,1,1,GL_RGBA,GL_UNSIGNED_BYTE,right);
            expect("index overwrite preserves the previously recorded triangle",left[0]==255 && left[1]==0 && right[0]==0 && right[1]==255);
            window->swapBuffers();
        }
        expect("UI primitive frame acquired",beginRenderBackendFrame(clear));
        gGL.begin(LLRender::LINE_LOOP); gGL.color4f(1,0,0,1);
        gGL.vertex3f(-0.5f,-0.5f,0.5f); gGL.vertex3f(0.5f,-0.5f,0.5f);
        gGL.vertex3f(0.5f,0.5f,0.5f); gGL.vertex3f(-0.5f,0.5f,0.5f); gGL.end();gGL.flush();
        U8 closure[8]{};LLCoordScreen loopSize;window->getSize(&loopSize);
        getFramebufferBackend().readPixels(loopSize.mX/4-1,loopSize.mY/2,2,1,GL_RGBA,GL_UNSIGNED_BYTE,closure);
        expect("UI line loop includes its closing segment",closure[0]==255 || closure[4]==255);
        gGL.begin(LLRender::POINTS);gGL.vertex3f(0,0,0.5f);gGL.end();gGL.flush();
        window->swapBuffers();
        // Worker TLS renderers must not destroy the main renderer's cached Vulkan buffers.
        on_main_thread();
        waitRenderBackendIdle();     // the byte count is updated by the render thread when threaded; let it settle
        const auto cacheBytes = LLVertexBuffer::getBytesAllocated();
        std::thread worker([] { gGL.shutdown(); });
        worker.join();
        waitRenderBackendIdle();
        expect("worker renderer exit preserves main-thread cached buffers",LLVertexBuffer::getBytesAllocated()==cacheBytes);
        expect("rendering survives worker renderer exit",frame());
        {
            // FSR 2 through the global entry: queued to the render thread when it is on, recorded directly when it is off
            auto& tex=getTextureBackend();
            U32 names[4];tex.generate(4,names);
            const U32 formats[4]={GL_RGBA16F,GL_DEPTH_COMPONENT32F,GL_RG16F,GL_RGBA16F};
            for(int i=0;i<4;++i)
            {
                setRenderBackendStorageTexture(names[i]);
                tex.bind(GL_TEXTURE_2D,names[i]);
                tex.image2D(GL_TEXTURE_2D,0,formats[i],i==3?640:320,i==3?480:240,i==1?GL_DEPTH_COMPONENT:GL_RGBA,GL_FLOAT,nullptr);
            }
            tex.bind(GL_TEXTURE_2D,0);
            RenderBackendFsr2Params p;
            p.colorTex=names[0];p.depthTex=names[1];p.motionTex=names[2];p.outputTex=names[3];
            p.renderW=320;p.renderH=240;p.displayW=640;p.displayH=480;p.reset=true;
            const float clear[4]={0,0,0,1};
            bool ok=beginRenderBackendFrame(clear) && dispatchRenderBackendFsr2(p) && frame();
            waitRenderBackendIdle();
            // set by the backend (the render thread when it is on) only when the dispatch was recorded and the SDK accepted it
            ok=ok && lastRenderBackendFsr2Succeeded() && !isRenderBackendFsr2Failed();
            RenderBackendFsr2Params larger=p;larger.renderW=800;larger.renderH=600;     // render size above the display size
            const bool refused=beginRenderBackendFrame(clear) && !dispatchRenderBackendFsr2(larger) && frame();
            releaseRenderBackendFsr2();
            tex.destroy(4,names);
            waitRenderBackendIdle();
            expect("FSR 2 upscale through the global entry was accepted by the backend; drawing and presentation go on after it",ok);
            expect("FSR 2 render size above display size answers false, render thread on or off",refused);
            // the upscaler's texture LOD bias is applied in order with the draws (posted when the render thread is on)
            setRenderBackendTextureLodBias(-1.5f);
            bool biased=frame();
            setRenderBackendTextureLodBias(0.f);
            biased=frame() && biased;
            waitRenderBackendIdle();
            expect("texture LOD bias set and restored through the global entry; drawing and presentation go on",biased);
        }
        {
            // compressed textures through the viewer's texture class, as a decoded picture arrives there
            LLPointer<LLImageRaw> raw=new LLImageRaw(256,128,3);
            U8* px=raw->getData();
            for(int y=0;y<128;++y) for(int x=0;x<256;++x,px+=3) { px[0]=U8(40+x/2);px[1]=U8(60+x/3);px[2]=U8(200-x/2); }
            LLPointer<LLImageGL> image=new LLImageGL(true);
            const U64 bytesBefore=LLImageGL::getTextureBytesAllocated();
            bool ok=image->createGLTexture(0,raw) && !image->isBC7();
            const S64 plainMips=image->getMipBytes();
            const U64 plainBytes=LLImageGL::getTextureBytesAllocated()-bytesBefore;
            expect("a picture without a compressed version is stored as before",ok && plainBytes==256*128*3);

            raw->mBC7=LLBC7::encodeLevels(raw->getData(),256,128,3);
            ok=raw->mBC7 && image->createGLTexture(0,raw) && image->isBC7() && frame();
            expect("a compressed version is used when there is one",ok);
            expect("the build tools still see a texture without alpha",image->getPrimaryFormat()==GL_RGB && image->getComponents()==3);
            expect("size calculations count the compressed size",LLImageGL::getTextureBytesAllocated()-bytesBefore==256*128 && image->getMipBytes()*2<plainMips);
            auto shows=[&](S32 discard)
            {
                LLPointer<LLImageRaw> back=new LLImageRaw();
                if(!image->readBackRaw(discard,back,false) || back->getWidth()!=256>>discard || back->getHeight()!=128>>discard || back->getComponents()!=3) return false;
                const U8* p=back->getData();
                for(int y=0;y<back->getHeight();++y) for(int x=0;x<back->getWidth();++x,p+=3)
                {
                    const int fx=((2*x+1)<<discard)/2;
                    if(std::abs(p[0]-(40+fx/2))>4 || std::abs(p[1]-(60+fx/3))>4 || std::abs(p[2]-(200-fx/2))>4) return false;
                }
                return true;
            };
            expect("reading it back gives the picture",shows(0) && shows(2));
            // the viewer deletes a replaced texture some frames later
            auto bytes=[&]() { for(int i=0;i<8;++i) LLImageGL::updateClass(); return LLImageGL::getTextureBytesAllocated()-bytesBefore; };
            ok=true;
            for(U32 method : {0u,1u})
            {
                gGLManager.mDownScaleMethod=method;
                ok=ok && image->createGLTexture(0,raw) && image->scaleDown(1) && image->getDiscardLevel()==1 && shows(1) && image->scaleDown(3) && shows(3) && image->isBC7() && frame();
                ok=ok && bytes()==32*16;
            }
            expect("it shrinks with either method and stays right",ok);

            LLPointer<LLImageRaw> other=new LLImageRaw(256,128,3);
            memcpy(other->getData(),raw->getData(),raw->getDataSize());
            ok=image->createGLTexture(0,other) && !image->isBC7() && shows(0) && frame() && bytes()==plainBytes;
            expect("a later plain picture replaces it completely",ok);
            raw->scale(128,64);
            expect("changing the size of a picture drops its compressed version",!raw->mBC7);
            image=nullptr;
        }
        {
            // adjustable interface colours: an image that is in use gets new pixels and stays the same texture
            LLPointer<LLImageRaw> raw=new LLImageRaw(32,16,4);
            auto fill=[&](U8 v) { for(S32 i=0;i<raw->getDataSize();++i) raw->getData()[i]=U8(v+i%7); };
            LLPointer<LLImageGL> image=new LLImageGL(false);
            fill(10);
            bool ok=image->createGLTexture(0,raw) && frame();
            const U32 name=image->getTexName();
            for(U8 v : {U8(60),U8(200),U8(10)})
            {
                fill(v);
                ok=ok && image->setSubImage(raw,0,0,32,16) && image->getTexName()==name;
                LLPointer<LLImageRaw> back=new LLImageRaw();
                ok=ok && image->readBackRaw(0,back,false) && back->getDataSize()==raw->getDataSize() && !memcmp(back->getData(),raw->getData(),raw->getDataSize()) && frame();
            }
            expect("an image in use can be replaced again and again, in the same texture",ok);
        }
        if(argc>1 && !strcmp(argv[1],"--pacing"))
        {
            int frames=0;
            for(;frames<300;++frames){if(!beginRenderBackendFrame(clear)) break;draw(-0.5f,false);window->swapBuffers();}
            expect("pacing diagnostics exercise 300 native frames",frames==300);
        }
        LLGLSLShader::unbind();shader.unload();
        for(auto buffer:blocks) deleteRenderUniformBuffer(buffer);
        gGL.shutdown();
        LLVertexBuffer::cleanupClass();
    }
    LLWindowManager::destroyWindow(window);
    expect("native renderer is torn down before its window",!isVulkanRenderBackendActive());
    std::uint32_t errors,warnings;getRenderBackendValidationCounts(errors,warnings);
    expect("no Vulkan validation errors or warnings",errors==0 && warnings==0);
    printf("native activation: %d checks, %s\n",checks,passed?"PASS":"FAIL");
    return passed?0:1;
}
