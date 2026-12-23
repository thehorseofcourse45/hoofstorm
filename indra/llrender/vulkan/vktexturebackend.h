// Vulkan implementation of LLTextureBackend (lltexturebackend.h) for the skeleton. See doc/vulkan/texture-layer-design.md.
//
// The GL model is kept: units, a texture bound to each unit, sampler state that belongs to the texture, and edit calls that act
// on the texture bound to the active unit. Underneath:
//   - a texture is a VkImage with a full mip chain, created when level 0 is defined (the chain is allocated up front, which is
//     how GL's "define the levels you want" maps to Vulkan); uploads go through a staging buffer; mip generation is a blit chain
//   - the GL sampler state (wrap, filters, anisotropy, compare) becomes a VkSampler from a cache, and base/max level plus the
//     swizzle become a VkImageView from a cache, both resolved when a draw needs the texture (VkProgram::prepareDraw)
//   - source pixels are converted to the Vulkan format on the CPU (RGB to RGBA, float to half, ...); driver-side compression
//     requests (GL_COMPRESSED_RGBA) are stored uncompressed, pre-compressed S3TC data is uploaded as BC1 / BC2 / BC3
// Skeleton limits: edits are blocking one-time submits; edits during a frame submit the pending recording first.
// Framebuffer copies record into the active frame. No true 3D textures or multisampling; cube arrays are 2D image arrays.
#pragma once

#include "lltexturebackend.h"
#include "vkcontext.h"

#include <array>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

class VulkanTextureBackend final : public LLTextureBackend
{
public:
    // bytes convertForUpload reads from a source of this layout (0 if the format or type is not supported)
    static size_t sourceBytes(U32 format, U32 type, uint32_t w, uint32_t h, uint32_t count, S32 rowLength);
    explicit VulkanTextureBackend(VkContext* ctx);
    ~VulkanTextureBackend() override;

    // What a draw needs for the sampler that reads texture unit 'unit'. 'samplerType' is the GLSL type ("sampler2D", "samplerCube",
    // "samplerCubeArray", ...). An unbound unit, or one holding a texture of the wrong kind, gets a white fallback texture.
    void unitDescriptor(uint32_t unit, const std::string& samplerType, VkDescriptorImageInfo& info);
    // Same, with the sampler kind already decoded by the caller (0 = 2D, 1 = cube, 2 = cube array): no string work per draw.
    static int samplerKind(const std::string& samplerType) { return samplerType == "samplerCubeArray" ? 2 : samplerType == "samplerCube" ? 1 : 0; }
    void unitDescriptor(uint32_t unit, int kind, const std::string& samplerType, VkDescriptorImageInfo& info);
    // Layout transitions between these two calls go out as one vkCmdPipelineBarrier, so the GPU drains once, not per image.
    // Nothing else may be recorded into the command buffer in between that touches those images.
    void beginBarrierBatch() { ++mBatchDepth; }
    void flushBarriers(VkCommandBuffer cmd);
    // Records the transitions an open batch still holds now, so a caller may record other work that touches those images.
    void emitPendingBarriers(VkCommandBuffer cmd);

    // A texture's image, for passes that record their own commands on it (the FSR 2 upscaler). False: unknown name or no image.
    struct ImageInfo
    {
        VkImage image = VK_NULL_HANDLE;
        VkFormat format = VK_FORMAT_UNDEFINED;
        uint32_t width = 0, height = 0, levels = 0, layers = 0;
        VkImageLayout layout = VK_IMAGE_LAYOUT_UNDEFINED;   // as tracked by this backend
        bool storage = false;                               // created with VK_IMAGE_USAGE_STORAGE_BIT
    };
    bool imageInfo(U32 name, ImageInfo& out) const;
    bool descriptorForTexture(U32 name, VkCommandBuffer cmd, VkDescriptorImageInfo& out);
    // Such a pass left the whole image in `layout`; later transitions start from there.
    void setTrackedLayout(U32 name, VkImageLayout layout);
    // Opt-in, per texture, before its storage is defined: one mip level, plus VK_IMAGE_USAGE_STORAGE_BIT when the device supports
    // storage images of its format (sRGB and depth formats usually do not). Every image defined for this name from then on is made
    // that way. Other textures keep their full mip chain and usage.
    void setStorageImage(U32 name);
    // Texture LOD bias added to the samplers of sampled 2D textures that filter through mips (not render targets, cube maps or
    // depth-compare samplers), for the temporal upscaler: the scene renders below display size but textures should keep display
    // detail. Rounded to 1/8 and clamped to the device limit; 0 gives the plain samplers back. Read per draw (the sampler is
    // picked when a draw resolves its textures), so setting it around a group of draws biases only those draws.
    void setLodBias(F32 bias);
    F32 lodBias() const { return mLodBias; }
    uint64_t stateGeneration = 1;   // incremented when any unit binding, sampler parameter, image, or layout changes

    // statistics for the tests
    uint32_t imagesCreated = 0;
    uint32_t samplersCreated = 0;
    uint32_t viewsCreated = 0;
    uint32_t kindMismatches = 0;    // a sampler read a unit holding the wrong kind of texture

    void initContextState() override {}
    void activateUnit(U32 unit) override { mActive = unit < kUnits ? unit : 0; }
    void bind(U32 target, U32 texture) override;
    void setWrap(U32 target, S32 wrapS, S32 wrapT, S32 wrapR) override;
    void setFilter(U32 target, S32 magFilter, S32 minFilter) override;
    void setMaxAnisotropy(U32 target, F32 maxAnisotropy) override;
    void setMagFilter(U32 target, S32 magFilter) override;
    void setCompare(U32 target, bool enabled, U32 func) override;
    void setLevelRange(U32 target, S32 baseLevel, S32 maxLevel) override;
    void setSwizzle(U32 target, const S32* rgba) override;
    void setLegacyMipmapGeneration(U32 target, bool enabled) override;
    void generate(S32 count, U32* names) override;
    void destroy(S32 count, const U32* names) override;
    void setUnpackRowLength(S32 pixels) override { mRowLength = pixels; }
    void setUnpackSwapBytes(bool swap) override { mSwapBytes = swap; }
    void image2D(U32 target, S32 level, S32 internalFormat, S32 width, S32 height, U32 format, U32 type, const void* pixels) override;
    void compressedImage2D(U32 target, S32 level, U32 internalFormat, S32 width, S32 height, S32 imageSize, const void* data) override;
    void subImage2D(U32 target, S32 level, S32 x, S32 y, S32 width, S32 height, U32 format, U32 type, const void* pixels) override;
    void image3D(U32 target, S32 level, S32 internalFormat, S32 width, S32 height, S32 depth, U32 format, U32 type,
                 const void* pixels) override;
    void subImage3D(U32 target, S32 level, S32 x, S32 y, S32 z, S32 width, S32 height, S32 depth, U32 format, U32 type,
                    const void* pixels) override;
    void generateMipmaps(U32 target) override;
    void copyFromFramebuffer2D(U32 target, S32 level, S32 xo, S32 yo, S32 x, S32 y, S32 w, S32 h) override;
    void copyFromFramebuffer3D(U32 target, S32 level, S32 xo, S32 yo, S32 zo, S32 x, S32 y, S32 w, S32 h) override;
    void copyImageFromFramebuffer2D(U32 target, S32 level, S32 internal, S32 x, S32 y, S32 w, S32 h) override;
    void replaceWithMipLevel(U32 target, S32 mip, S32 internalFormat, S32 width, S32 height, U32 format, U32 type, U64 bytes) override;
    S32 getLevelParameter(U32 target, S32 level, U32 pname) override;
    void readImage(U32 target, S32 level, U32 format, U32 type, void* out) override;
    void readCompressedImage(U32 target, S32 level, void* out) override;
    bool isResident(U32) override { return true; }
    void shutdown() override {}

private:
    friend class VulkanFramebufferBackend;
    static constexpr U32 kUnits = VkContext::kTextureUnits;

    struct SamplerState
    {
        S32 wrapS = 0x2901, wrapT = 0x2901, wrapR = 0x2901;     // GL_REPEAT
        S32 mag = 0x2601, min = 0x2702;                         // GL_LINEAR, GL_NEAREST_MIPMAP_LINEAR
        F32 anisotropy = 1.f;
        bool compare = false;
        U32 compareFunc = 0x0203;                               // GL_LEQUAL
        bool operator==(const SamplerState& o) const
        {
            return wrapS == o.wrapS && wrapT == o.wrapT && wrapR == o.wrapR && mag == o.mag && min == o.min && anisotropy == o.anisotropy &&
                   compare == o.compare && compareFunc == o.compareFunc;
        }
    };

    // how a GL internal format is stored
    enum class Kind { RGBA16, RGB10A2, RGBA8, RG8, R8, RGBA16F, RG16F, R16F, RGBA32F, RG32F, R32F, B10G11R11, D32, BC };
    struct FormatInfo
    {
        VkFormat format = VK_FORMAT_UNDEFINED;
        Kind kind = Kind::RGBA8;
        uint32_t texelBytes = 4;        // bytes per texel, or per 4x4 block for Kind::BC
        bool compressed = false;
    };

    struct ImageSlabs
    {
        static constexpr VkDeviceSize kBlock = 32u << 20, kMinSlot = 4096, kMaxSlot = 4u << 20;
        struct Block
        {
            VkDeviceMemory memory = VK_NULL_HANDLE;
            VkDeviceSize slotSize = 0;
            uint32_t memoryType = 0;
            std::vector<uint32_t> free;
        };
        ~ImageSlabs();
        VkDevice device = VK_NULL_HANDLE;
        std::atomic<int64_t>* liveBytes = nullptr;
        std::mutex mutex;
        std::vector<Block> blocks;
    };
    std::shared_ptr<ImageSlabs> mImageSlabs = std::make_shared<ImageSlabs>();

    struct ImagePoolKey
    {
        uint32_t width = 0, height = 0, layers = 0, levels = 0;
        VkFormat format = VK_FORMAT_UNDEFINED;
        VkImageCreateFlags flags = 0;
        VkImageUsageFlags usage = 0;
        bool operator<(const ImagePoolKey& o) const
        {
            if (width != o.width) return width < o.width;
            if (height != o.height) return height < o.height;
            if (layers != o.layers) return layers < o.layers;
            if (levels != o.levels) return levels < o.levels;
            if (format != o.format) return format < o.format;
            if (flags != o.flags) return flags < o.flags;
            return usage < o.usage;
        }
    };
    struct PooledImage
    {
        VkImage image = VK_NULL_HANDLE;
        VkDeviceMemory memory = VK_NULL_HANDLE;
        VkDeviceSize memBytes = 0;
        int32_t block = -1;
        uint32_t slot = 0;
        bool attachmentCapable = false;
        bool storage = false;
    };
    static constexpr VkDeviceSize kImagePoolCap = 256u << 20;
    VkDeviceSize mImagePoolBytes = 0;
    std::multimap<ImagePoolKey, PooledImage> mImagePool;
    void flushImagePool();   // free every pooled image, used when the device is out of memory
    VkResult allocateStagingMemory(const VkMemoryRequirements& req, VkDeviceMemory& outMem);
    std::unordered_map<uint32_t, VkFormatProperties> mFormatPropsCache;
    VkFormatProperties formatProperties(VkFormat format);
    void recycleImage(const ImagePoolKey& key, const PooledImage& img);
    static void freePooledImage(VkDevice device, ImageSlabs& slabs, std::atomic<int64_t>* counter, const PooledImage& img);

    struct Tex
    {
        U32 glTarget = 0;               // object target: GL_TEXTURE_2D, _CUBE_MAP, _CUBE_MAP_ARRAY ...
        VkImage image = VK_NULL_HANDLE;
        VkDeviceMemory memory = VK_NULL_HANDLE;
        int32_t block = -1;
        uint32_t slot = 0;
        VkImageLayout layout = VK_IMAGE_LAYOUT_UNDEFINED;
        VkImageCreateFlags imageFlags = 0;
        VkImageUsageFlags imageUsage = 0;
        bool attachmentCapable = false;
        bool storageImage = false;      // setStorageImage: images get one level and storage usage where the format allows
        bool storage = false;           // the current image has VK_IMAGE_USAGE_STORAGE_BIT
        bool asTarget = false;          // attached to a framebuffer at least once; memBytes moves to targetMemBytes
        VkDeviceSize memBytes = 0;      // counted in textureMemBytes, or targetMemBytes once asTarget
        FormatInfo info;
        U32 glInternal = 0;
        uint32_t width = 0, height = 0, layers = 1, levels = 1;
        bool cube = false, cubeArray = false;
        SamplerState ss;
        S32 swizzle[4] = {0x1903, 0x1904, 0x1905, 0x1906};      // GL_RED, GREEN, BLUE, ALPHA
        S32 baseLevel = 0, maxLevel = 1000;
        bool autoMips = false;
        std::map<std::string, VkImageView> views;
        // Last handles handed to a draw, with what they were made from, so a repeat draw skips the string-keyed lookups.
        // cView must be reset wherever 'views' is cleared or moved out.
        SamplerState cSs;
        F32 cBias = 0.f;                // LOD bias cSampler was made with
        VkSampler cSampler = VK_NULL_HANDLE;
        VkImageView cView = VK_NULL_HANDLE;
        VkImage cImage = VK_NULL_HANDLE;
        uint32_t cLevels = 0;
        VkImageView aView = VK_NULL_HANDLE;     // framebuffer attachment view of level 0, layer 0; reset with cView
        S32 cBase = 0, cMax = 0, cSwizzle[4] = {};
    };

    [[noreturn]] void unsupported(const char* what);
    Tex* bound(U32 target);                                     // texture bound to the active unit (target is only checked loosely)
    FormatInfo formatOf(U32 glInternal);
    void ensureImage(Tex& t, uint32_t w, uint32_t h, uint32_t layers, U32 glInternal, bool cube, bool cubeArray, bool rect);
    void destroyImage(Tex& t);
    void transition(Tex& t, VkCommandBuffer cmd, VkImageLayout layout);
    std::vector<VkImageMemoryBarrier> mPendingBarriers;
    VkPipelineStageFlags mPendingSrc = 0, mPendingDst = 0;
    int mBatchDepth = 0;
    void submitNow(const std::function<void(VkCommandBuffer)>& record, bool waitForReadback = false);
    void upload(Tex& t, uint32_t level, uint32_t layer, uint32_t layerCount, int32_t x, int32_t y, uint32_t w, uint32_t h,
                const void* texels, size_t byteCount);
    const void* convertForUpload(const Tex& t, U32 format, U32 type, uint32_t w, uint32_t h, uint32_t count, const void* src,
                                 size_t& outBytes);
    std::vector<uint8_t> mConvertScratch;
    void convertForReadback(const Tex& t, const uint8_t* texels, U32 format, U32 type, uint32_t w, uint32_t h, uint32_t count, void* out);
    void image2DFace(U32 target, S32 level, S32 internalFormat, S32 width, S32 height, S32 layers, U32 format, U32 type,
                     const void* pixels, bool cubeArray3D);
    VkImageView viewOf(Tex& t);
    VkSampler samplerOf(const Tex& t, F32 bias);
    F32 biasFor(const Tex& t) const;    // mLodBias for the textures setLodBias covers, else 0
    Tex& fallback(const std::string& samplerType);

    VkContext* mCtx;
    std::unordered_map<U32, Tex> mTextures;       // node based: references stay valid across inserts
    std::vector<Tex*> mByName;                    // mTextures entries by generated name; null: ask mTextures (deleted, or a made-up name)
    Tex* findTexture(U32 name)
    {
        if (name < mByName.size() && mByName[name]) return mByName[name];
        auto it = mTextures.find(name);
        return it == mTextures.end() ? nullptr : &it->second;
    }
    U32 mNext = 1;
    std::array<U32, kUnits> mUnitTex{};
    std::array<Tex*, kUnits> mUnitPtr{};          // mTextures entry for mUnitTex, null if none; cleared when the texture is deleted
    U32 mActive = 0;
    S32 mRowLength = 0;
    bool mSwapBytes = false;
    F32 mLodBias = 0.f;
    std::map<std::string, VkSampler> mSamplers;
    std::map<std::string, Tex> mFallbacks;
};
