#pragma once
#if defined(__ANDROID__) || defined(GT2_WARP_AUDIT)
#include "gt2view/warp_frame.h"
#endif
#include <map>
#include "gt2view/model_texture_atlas.h"
#include "gt2view/generated_mip_atlas.h"
#include <array>
#include <cstdint>
#include <map>
#include <string>
#include <vector>
#include <unordered_set>
#include <map>

#include "gt2view/scene_types.h"
#include "gt2view/vk_context.h"
#include "gt2view/draw_culling.h"
#include "gt2view/decoded_texture_cache.h"
#include "gt2view/vk_capabilities.h"

namespace gt2view {

// The composite pass's push block (the `Post` of shaders/composite.frag): the window's texel size, the FXAA
// blend switch, the CAS sharpness (0 when the scene target is not upsampled), the bloom strength (0 when
// the bloom option is off, 0.425 when on) and the depth of field mix (0 off, 1 on). Mirrors the GLSL std430
// layout exactly.
struct PostParams {
    float texel[2];
    float fxaa;
    float sharpen;
    float bloomStrength;
    float dofStrength;
};
static_assert(sizeof(PostParams) == 24 && sizeof(PostParams) <= 128, "The Post push block mirrors composite.frag");

// The bloom chain's push block (the `BloomPass` of shaders/bloom.frag): the half-res texel size, the pass
// selector (0 = bright-pass + downsample, 1 = horizontal Gaussian, 2 = vertical Gaussian) and the bright-pass
// threshold (the 0.10 soft knee lives in the shader). Mirrors the GLSL std430 layout exactly.
struct BloomPassParams {
    float texel[2];
    float mode;
    float threshold;
};
static_assert(sizeof(BloomPassParams) == 16 && sizeof(BloomPassParams) <= 128, "The BloomPass push block mirrors bloom.frag");

// The depth of field pass's push block (the `Dof` of shaders/dof.frag): the half-res texel size, the focus
// distance in metres and the near plane the frame projected with. Mirrors the GLSL std430 layout exactly.
struct DofParams {
    float texel[2];
    float focus;
    float zNear;
};
static_assert(sizeof(DofParams) == 16 && sizeof(DofParams) <= 128, "The Dof push block mirrors dof.frag");

// Depth: reversed Z (clear 0, GREATER_OR_EQUAL, z_ndc = zNear / distance with an infinite far plane) - projections
// must put zNear into the clip z row (see ReversedZ in the callers); 2D layers use z = 1 (always in front, later
// quads over earlier ones).
//
// Minimal Vulkan renderer: dynamic rendering on 1.3, the same passes through render passes on 1.1/1.2; one packed
// vertex arena (see vertexRuns_), one PS1-VRAM buffer, N draws.
// One frame in flight.
//
// The instance / surface / device belong to the VkContext handed in (gt2view/vk_context.h): this class owns the
// window's swapchain and records the frame into a RenderTarget. The XR path (M1 / M2) will build a context from the
// runtime's instance and device and supply the RenderTargets of an XrSwapchain (colour, optional depth, two array
// layers) instead of the swapchain, which is the only piece of this class tied to a window.
class VkSceneRenderer : public SceneRendererState {
public:
    static constexpr VkFormat kSceneDepthFormat = VK_FORMAT_D32_SFLOAT;
    explicit VkSceneRenderer(VkContext& context);
    // Offscreen (the XR path, M1): no window swapchain - every frame is recorded into one image of `extent` and
    // `format` (a *_UNORM format: the frame's bytes are the window path's, see SaveScreenshot), which Draw leaves in
    // VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL for the caller to copy into an XrSwapchain image. Present does not exist
    // here; the caller submits the frame to the compositor.
    VkSceneRenderer(VkContext& context, VkExtent2D extent, VkFormat format);
    ~VkSceneRenderer();
    VkSceneRenderer(const VkSceneRenderer&) = delete;
    VkSceneRenderer& operator=(const VkSceneRenderer&) = delete;

    // Replaces vertices [first, first + count).
    void IndexCourse(uint32_t first,const std::vector<SceneVertex>& vertices) override;
    void SetVertices(uint32_t first, const std::vector<SceneVertex>& vertices);
    void UploadCourseTexture(uint32_t first,uint32_t count,const uint32_t* rgba) { UploadExternalTexture(first,count,rgba); modelSourcePixels_[first].assign(rgba,rgba+count); }
    void SetCourseVertices(const std::vector<SceneVertex>& vertices) { WaitFrame(); PromoteModelTextures(0,vertices); }
    // Build the next XR frame on the CPU while the previous GPU submission finishes.
    // Draw/DrawStereo commit these writes after the frame fence, before recording.
    void BeginFrameUploads() { deferUploads_ = true; }
    // Native hands have fixed UV/materials and do not use PS1 atlas rectangles.
    void SetHandVertices(uint32_t offset, const std::vector<SceneVertex>& vertices);
    void UploadHandTexture(uint32_t width, uint32_t height, const uint32_t* rgba);
    // Copies `rowCount` rows of 1024 16-bit words into the VRAM buffer starting at `firstRow`.
    void UploadVram(uint32_t firstRow, uint32_t rowCount, const uint16_t* words);
    // Copies `count` RGBA8 texels (R in the low byte) into the external texture store at `firstTexel`
    // (kExternalTexture vertices address it; see scene_assets.h UseExternalCar).
    void UploadExternalTexture(uint32_t firstTexel, uint32_t count, const uint32_t* rgba) override;
    void UploadCompactCourseTexture(uint32_t first,uint32_t width,uint32_t height,const uint32_t* rgba);
    void BeginGeneratedTextures(const std::string& cacheDirectory = {});
    void UploadGeneratedTexture(uint32_t firstTexel,uint32_t width,uint32_t height,const uint32_t* rgba);
    void BakePaintEnvironment(const std::array<std::vector<DrawItem>,6>& faces) override;
    void BeginModelTextures() override;
    void ClearPaintProbes() override;
    void CachePaintProbe(int key,const std::array<std::vector<DrawItem>,6>& faces) override;
    void SelectPaintProbe(int key) override;
    void QueueNativeEnvironment(const std::array<std::vector<DrawItem>,3>& faces,
        const std::array<std::array<float,16>,3>& cameras, unsigned mask = 7) override;
    void SetNativeModelVertices(uint32_t first,const std::vector<NativeModelVertex>& vertices,const std::vector<SceneVertex>* mesh=nullptr) override;
    void SetNativeModelMaterials(uint32_t first,const std::vector<NativeModelMaterial>& materials) override;
    void SetNativeSceneLighting(const NativeSceneLighting& light) override;
    void SetCourseLighting(const std::array<float,4>& direction,const std::array<float,4>& specular,const std::array<float,4>& glare) override;
    const std::vector<uint8_t>& PaintProbeForAudit(int key) const {return paintProbes_.at(key);}
    std::vector<uint8_t> NativeEnvironmentForAudit();
    // The mirror target of the last Draw/DrawStereo (the VR mirror pass uses the
    // same one), for hue and coverage audits.
    std::vector<uint8_t> MirrorForAudit();
    // The offscreen image of the last Draw (RGBA bytes of the whole frame), for pixel tests.
    std::vector<uint8_t> SceneForAudit();
    const auto& NativeEnvironmentItemsForAudit() const {return nativeEnvironmentFaces_;}

    // If screenshotPath is not empty the presented image is also saved as PNG. items[0, sceneItems) are the scene
    // (RenderOptions apply to them: an offscreen target at the scene scale with MSAA, resolved and scaled into the
    // window, then the remaining items at the window's resolution); sceneItems = 0: every item as a 2D / native layer.
    void Draw(const std::vector<DrawItem>& items, const std::string& screenshotPath = {}, size_t sceneItems = 0);

    // Takes effect from the next Draw (a changed MSAA / scale recreates the scene targets, vsync the swapchain).
    void SetOptions(const RenderOptions& options);
    // The depth of field target exists only while the option is on and the device's depth is sampleable.
    bool DepthOfFieldTargetForAudit() const { return dofBlur_.image != VK_NULL_HANDLE; }
    // Whether the last scene pass stored depth for the depth of field read (only while the pass runs).
    bool SceneDepthStoreForAudit() const { return sceneDepthStore_; }
    // The depth of field focus: the distance to the followed car's drawn centre in metres and the near plane
    // the frame's projection used. A distance <= 0 disables the pass (modes without a followed car / stereo).
    // The value is sticky until the next call, so re-presented frames keep it.
    void SetDepthOfFieldFocus(float metres, float zNear);
    const RenderOptions& Options() const { return options_; }
    // The MSAA sample count actually used (the request clamped to the device's colour / depth limits).
    size_t CachedPipelineVariantsForAudit() const { return pipelineVariants_.size(); }
    uint32_t EffectiveMsaa() const { return uint32_t(ClampSamples(options_.msaa)); }
    // The present mode in use (VK_PRESENT_MODE_*), for the frame-rate log.
    VkPresentModeKHR PresentMode() const { return presentMode_; }

    // Offscreen mode (the XR path): the image the last Draw recorded, in VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, and
    // a wait for its queue submission to have completed (before copying it into a compositor swapchain image).
    bool Offscreen() const { return offscreen_; }
    VkImage OffscreenImage() const { return images_.empty() ? VK_NULL_HANDLE : images_[0]; }
    VkExtent2D Extent() const { return extent_; }
    void WaitFrame();
    uint64_t CachedWorldDrawsForAudit() const { return cachedWorldDraws_; }
    void SetFoveation(int level);
    int Foveation() const { return rateImage_.image ? foveation_ : 0; }
    // Test / diagnostic override. The default is adaptive: the cache is sized from the video memory the frame left
    // over the first time it is used (0 layers = off), like the original's own texture budget scales with the disc.
    void EnableDecodedTextures(bool enabled) { decodedLayers_ = int(enabled ? int(DecodedTextureCache::kLayers) : 0); }
    // The decoded cache size in layers actually used (0 = off), for the log and the audits.
    int DecodedTextureLayers() const { return decodedLayers_; }
    bool MenuCarMsaaTarget() const override { return true; }
    uint32_t CachedMaterials() const { return decoded_.hits; }
    uint32_t UncachedMaterials() const { return decoded_.misses; }
    // Device memory this renderer has allocated so far (buffers, images, swapchain images excluded), for the log and
    // the memory audits.
    uint64_t AllocatedBytes() const { return uint64_t(allocatedBytes_); }
    // Peaks since construction, for the log and memory reports: this renderer's buffers and images, and the
    // device-local memory the process has in use (VK_EXT_memory_budget: swapchain and driver included).
    uint64_t PeakAllocatedBytes() const { return peakAllocatedBytes_; }
    uint64_t PeakDeviceBytes() const { return peakDeviceBytes_; }
    uint64_t DeviceBudgetBytes() const { return deviceBudgetBytes_; }
    bool FoveationActive() const { return foveation_>0 && rateImage_.image!=VK_NULL_HANDLE && context_.ShadingRate(); }
    bool UsesDynamicRendering() const { return context_.DynamicRendering(); }
    double MirrorGpuMilliseconds() const { return mirrorGpuMs_; }
    double EnvironmentGpuMilliseconds() const {return environmentGpuMs_;}
    uint32_t CourseDrawsMergedForAudit() const {return courseDrawsMerged_;}
    double GpuMilliseconds() const { return gpuMs_; } // -1 when queue timestamps are unavailable
    // Corpus tools replace all model slots between cars. Give each independent
    // capture the same empty atlas as a fresh renderer, without rebuilding Vulkan.
    void ResetModelAtlasForAudit();
    void SaveCapture(const std::string& path, const std::vector<DrawItem>& items, size_t sceneItems);
    void LoadCapture(const std::string& path, std::vector<DrawItem>& items, size_t& sceneItems);

    // ---- stereo (docs/research/vr_port_plan.md, M2) ----
    // Creates the two-layer colour and depth images the race is rendered into in VR, of `extent` per eye and
    // `format` (the *_UNORM twin of the compositor's swapchain format, as in offscreen mode). `multiview` = one pass
    // with VkRenderingInfo::viewMask 0b11 instead of one pass per eye. Call once (it recreates on a change).
    void CreateStereoTarget(VkExtent2D extent, VkFormat format, bool multiview);
    bool StereoReady() const { return stereoReady_; }
    bool StereoMultiview() const { return stereoMultiview_; }
    VkExtent2D StereoExtent() const { return stereoExtent_; }
    // The two-layer images the last DrawStereo recorded, both left in VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL.
    VkImage StereoImage() const { return externalStereoImage_ ? externalStereoImage_ : stereoColor_.image; }
    void SetExternalStereoImage(VkImage image);
    VkImage StereoDepthImage() const { return stereoDepth_.image; }
    VkFormat StereoDepthFormat() const { return kSceneDepthFormat; }
    // The per-eye matrices of the frame about to be recorded (vr_rig.h View::worldVP / skyVP).
#if defined(__ANDROID__) || defined(GT2_WARP_AUDIT)
    warp::Frame warpFrame{};
    bool EnableWarp(bool on);
    void SetWarp(const warp::Target& target,const warp::Uniform& data) { warpTarget_=target; warpData_=data; }
#endif
    void SetStereoViews(const StereoViews& views) { stereoViews_ = views; }
    StereoViews StereoViewsForAudit() const { return stereoViews_; }
    // Records `items` into the stereo target, once for both eyes. `screenshotPath` saves the left eye as PNG.
    void CapturePauseStrip(const std::vector<DrawItem>& items,size_t sceneItems,uint16_t* strip,bool stereo=true);
    std::vector<uint8_t> CaptureStereoForAudit(const std::vector<DrawItem>& items,size_t sceneItems);
    std::vector<float> CaptureStereoDepthForAudit(const std::vector<DrawItem>& items,size_t sceneItems);
    std::vector<SceneVertex> VerticesForAudit(const DrawItem& item) const;
    // Restore/tag already-promoted vertices without remapping atlas coordinates.
    void SetVerticesForAudit(uint32_t first,const std::vector<SceneVertex>& vertices) { WaitFrame();SetVerticesRaw(first,vertices); }
    void DrawStereo(const std::vector<DrawItem>& items, const std::string& screenshotPath = {}, size_t sceneItems = 0);

    struct CullingStats { uint32_t tested = 0, culled = 0; };
    const CullingStats& LastCulling() const { return culling_; }

    float clearColor[3] = {0.227f, 0.243f, 0.275f};

    float AspectRatio() const { return extent_.height ? float(extent_.width) / float(extent_.height) : 1.0f; }

private:
    struct Buffer {
        VkBuffer buffer = VK_NULL_HANDLE;
        VkDeviceMemory memory = VK_NULL_HANDLE;
        void* mapped = nullptr;
        VkDeviceSize size = 0;
    };

    struct PendingWrite { Buffer* buffer = nullptr; size_t offset = 0; std::vector<uint8_t> bytes;
                          size_t elementSize = 0; uint32_t first = 0, count = 0; }; // elementSize: a vertex range
    std::vector<PendingWrite> pendingWrites_;
    size_t pendingWriteCount_ = 0;
    bool deferUploads_ = false;
    std::vector<float> rectScratch_;
    std::vector<bool> vramKnown_;
    void WriteBuffer(Buffer& buffer, size_t offset, const void* data, size_t bytes);
    // The distance fade UBO (fadeBuffer_) from clearColor and options_, once per frame before recording.
    void UploadSceneFade();
    // Writes `count` vertices of `elementSize` bytes at the virtual index `first` (see vertexRuns_).
    void WriteVertices(Buffer& buffer, uint32_t first, uint32_t count, size_t elementSize, const void* data);
    void FlushFrameUploads(); // caller has waited for the frame fence
    void CreateSwapchain();
    void CreateOffscreen(VkExtent2D extent, VkFormat format); // the XR path's single target, instead of a swapchain
    void DestroySwapchain();
    static constexpr uint32_t kPipelineCount = 22;
    void CreatePipeline();
    // `stereo` = the stereo vertex shader (scene_stereo.vert); `viewMask` != 0 = its multiview variant.
    void CreatePipelineSet(VkSampleCountFlagBits samples, VkPipeline out[kPipelineCount], bool stereo = false, uint32_t viewMask = 0, bool cachedOnly = false, bool cachedHud = false, bool modelOnly = false, bool uiOnly = false, bool backCull = false, bool environmentOnly = false, bool worldOnly = false, bool courseOnly = false, bool authoredOnly = false, bool controlsOnly = false);
    void DestroyPipelineSet(VkPipeline set[kPipelineCount]);
    struct Image {
        VkImage image = VK_NULL_HANDLE;
        VkDeviceMemory memory = VK_NULL_HANDLE;
        VkImageView view = VK_NULL_HANDLE;   // the whole image (2D, or 2D_ARRAY when layers > 1)
        VkImageView layer[6] = {};           // individual stereo eyes or environment cube faces
        uint32_t layers = 1, mipLevels = 1;
        bool ownsImage = true;
        VkDeviceSize allocated = 0;          // memory size of this image's allocation
    };
    Image CreateImage(VkExtent2D extent, VkFormat format, VkImageUsageFlags usage, VkSampleCountFlagBits samples, VkImageAspectFlags aspect,
                      uint32_t layers = 1, uint32_t mipLevels = 1,bool cube = false);
    void DestroyImage(Image& image);
    void EnsureCourseGlare(bool stereo);
    void RecordCourseGlare(const std::vector<DrawItem>& items,size_t sceneItems,bool stereo);
    Image courseGlareImage_,courseGlareDepth_;
    VkExtent2D courseGlareExtent_{64,64},courseGlareRequested_{64,64};
    VkFormat courseGlareFormat_=VK_FORMAT_UNDEFINED;
    VkPipeline courseGlareStereoPipelines_[kPipelineCount]={};
    bool recordCourseGlare_=false,courseGlareInitialized_=false;
    uint32_t courseGlareBlurCount_=0;
    void DestroyStereoTarget();
    void CommitDecodedUploads();
    void PrepareDecodedTextures(const std::vector<DrawItem>& items, size_t sceneItems);
    void UploadDecodedTextures();
    void PrepareFrameTextures(const std::vector<DrawItem>& items,size_t sceneItems);
    // Records `items` once per eye into the stereo target (`layer` < 0 = one multiview pass).
    void RecordStereoPass(const std::vector<DrawItem>& items, size_t sceneItems, int layer, bool hudPass = false);
    void RecordMirrorPass(const std::vector<DrawItem>& items, size_t sceneItems);
    void CreateSceneTargets();  // the offscreen scene target for options_ at the window's extent
    void DestroySceneTargets();
    VkSampleCountFlagBits ClampSamples(uint32_t requested) const;
    // Records items[first, last) into the current dynamic rendering (target of `extent`), with `pipelines` (sample count
    // of the target); items below `sceneItems` get the scene's option bits.
    void RecordItems(const std::vector<DrawItem>& items, size_t first, size_t last, VkExtent2D extent, const VkPipeline pipelines[kPipelineCount], size_t sceneItems);
    // The swapchain image `imageIndex` with the window's depth buffer, as a target for BeginTargetRendering.
    RenderTarget WindowTarget(uint32_t imageIndex) const;
    // ---- vertex arena ----
    // The vertex index space is virtual and sparse: SceneRendererState assigns stable ranges (k*VertexBase), and
    // SceneAssets and DrawItem::firstVertex speak those numbers. Only the ranges that are written are stored,
    // packed into vertexBuffer_ / rectBuffer_ / environmentCodes_; a draw starts at its range's physical index and
    // FrameParams::vertexBias maps gl_VertexIndex back to the virtual index (the shaders' native-model lookup).
    // GPU memory then follows the content instead of the reserved layout (95 + 34 + 9 MiB fixed before).
    struct VertexRun { uint32_t first, end, physical, capacity; }; // capacity: vertices reserved from `physical`
    std::map<uint32_t, VertexRun> vertexRuns_;
    // shortcut: freed blocks are reused but never compacted, so fragmentation is bounded by the largest range a
    // scene rewrites at a new size; if that ever fills the arena, add compaction or per-range sizing.
    std::map<uint32_t, uint32_t> vertexFree_; // physical start -> free vertices; reused before the high-water
    uint32_t vertexUsed_ = 0, vertexCapacity_ = 0;
    // Physical index of virtual `first`, allocating (and relocating overlapping runs) when the range is new.
    // Callers must have waited for the frame fence when it can grow the buffers.
    uint32_t ResolveVertex(uint32_t first, uint32_t count);
    void GrowVertexArena(uint32_t vertices);
    // The physical first vertex and the bias back to the virtual index (gl_VertexIndex + bias) for a draw of
    // [first, first+count). False when the range was never uploaded or is not physically contiguous.
    bool VertexRange(uint32_t first, uint32_t count, uint32_t& physicalFirst, int32_t& bias) const;
    const SceneVertex* VertexAt(uint32_t index,uint32_t count=1) const; // nullptr when the index was never uploaded
    std::unordered_set<uint64_t> missingVertexRanges_; // warned once each, not every frame
    // What a recorded pass needs beyond the target: resolve attachment, a colour-only MSAA pass, clear value,
    // stereo foveation, and the single-sample stereo depth OpenXR copies to the compositor.
    // The 1.3 path maps this to VkRenderingAttachmentInfo, the fallback to a render pass.
    struct PassOptions {
        VkAttachmentLoadOp colorLoad = VK_ATTACHMENT_LOAD_OP_CLEAR;
        VkImageView resolveView = VK_NULL_HANDLE;
        bool discardColor = false;    // the MSAA colour is only the resolve source
        bool transparentClear = false;
        bool shadingRate = false;     // stereo: per-eye foveation attachment
        bool storeDepth = false;      // single-sample stereo depth is read after the pass (OpenXR depth layer)
    };
    // Begins dynamic rendering or, on Vulkan 1.1/1.2, an equivalent render pass into `target`.
    void BeginTargetRendering(const RenderTarget& target, const PassOptions& options);
    void EndTargetRendering();
    void BeginRenderPassTarget(const RenderTarget& target, const PassOptions& options);
    VkRenderPass GetRenderPass(VkFormat colorFormat, VkSampleCountFlagBits samples, bool resolve, uint32_t viewMask,
                               VkAttachmentLoadOp colorLoad, bool discardColor, bool storeDepth,
                               VkImageView rateView = VK_NULL_HANDLE, bool withDepth = true);
    void DestroyFramebuffers();
    bool useDynamicRendering_ = false;
    // Render passes are shared by every pipeline/framebuffer of the same attachment set; framebuffers are rebuilt
    // whenever an image view is destroyed.
    std::map<std::array<uint64_t, 9>, VkRenderPass> renderPasses_;
    std::map<std::array<uint64_t, 5>, VkFramebuffer> framebuffers_;
    void DrawScenePass(const std::vector<DrawItem>& items, size_t sceneItems, uint32_t imageIndex);
    void FinishFrame(uint32_t imageIndex, const std::string& screenshotPath); // capture, present
    Buffer CreateBuffer(VkDeviceSize size, VkBufferUsageFlags usage);
    void DestroyBuffer(Buffer& b);
    // The external texture store grows to the highest texel a model / HD asset uses; a PS1-only install never pays
    // its full 116 MiB.
    void EnsureExternalCapacity(uint32_t texels);
    // The native-model storage grows to the slots the content uses: a PS1-only install never pays its 12 + 1.5 MiB.
    void EnsureNativeCapacity(Buffer& buffer, uint32_t& capacity, uint32_t need, uint32_t limit, size_t elementSize,
                              uint32_t chunk, uint32_t binding);
    uint32_t nativeVertexCapacity_ = 1, nativeMaterialCapacity_ = 1;
    void ReportAllocation();
    VkDeviceSize allocatedBytes_ = 0, reportedBytes_ = 0;
    uint64_t peakAllocatedBytes_ = 0, peakDeviceBytes_ = 0, deviceBudgetBytes_ = 0;
    uint32_t frames_ = 0;
    // VK_EXT_memory_budget: the device-local memory in use, sampled about once a second (one driver query per 64
    // frames) so the log reports the peak a race really needed, driver and swapchain included.
    PFN_vkGetPhysicalDeviceMemoryProperties2 getMemoryProperties2_ = nullptr;
    bool memoryBudget_ = false;
    bool memoryPressure_ = false;
    bool DeviceMemory(uint64_t& used, uint64_t& budget) const;
    void SampleDeviceMemory();
    // Layers of the decoded texture cache for the video memory left now (0 = cache off); see
    // RecommendedDecodedCacheMiB.
    uint32_t AdaptiveDecodedLayers() const;
    uint32_t externalCapacity_ = 0;
    uint32_t FindMemoryType(uint32_t typeBits, VkMemoryPropertyFlags flags) const;
    void SaveScreenshot(const std::string& path);
    void SaveReadback(const std::string& path, VkExtent2D extent, VkFormat format);

    VkContext& context_;
    // Copies of the context's handles (it owns them and outlives the renderer).
    VkSurfaceKHR surface_ = VK_NULL_HANDLE;
    VkPhysicalDevice physical_ = VK_NULL_HANDLE;
    VkDevice device_ = VK_NULL_HANDLE;
    PFN_vkCmdBeginRendering cmdBeginRendering_ = nullptr;
    PFN_vkCmdEndRendering cmdEndRendering_ = nullptr;
    PFN_vkCmdSetFragmentShadingRateKHR cmdSetShadingRate_ = nullptr;
    PFN_vkCreateRenderPass2 createRenderPass2_ = nullptr; // foveation on the render-pass path (1.2 core / 1.1 extension)
    VkSampleCountFlags softParticleRateSamples_ = 0;
    uint32_t queueFamily_ = 0;
    VkQueue queue_ = VK_NULL_HANDLE;

    VkSwapchainKHR swapchain_ = VK_NULL_HANDLE;
    VkFormat colorFormat_ = VK_FORMAT_B8G8R8A8_UNORM;
    VkExtent2D extent_{};
    VkExtent2D surfaceExtent_{}; // the window's size; extent_ may be smaller when a fixed output height is set
    bool extentFromWindow_ = false; // surface leaves the size to us (Wayland): track window resizes ourselves
    std::vector<VkImage> images_;
    std::vector<VkImageView> views_;
    VkImage depthImage_ = VK_NULL_HANDLE;
    VkDeviceMemory depthMemory_ = VK_NULL_HANDLE;
    VkImageView depthView_ = VK_NULL_HANDLE;

    VkCommandPool pool_ = VK_NULL_HANDLE;
    VkCommandBuffer cmd_ = VK_NULL_HANDLE, spareCmd_ = VK_NULL_HANDLE;
    Buffer spareIndices_;
    bool overlapRecording_=false;
    bool PrepareOverlap();
    mutable std::vector<SceneVertex> stagedRange_;
    std::vector<size_t> stagedVertices_;
    VkFence fence_ = VK_NULL_HANDLE;
    VkQueryPool gpuQueries_ = VK_NULL_HANDLE;
    uint32_t timestampBits_ = 0;
    double timestampNs_ = 0, gpuMs_ = -1,environmentGpuMs_=-1,mirrorGpuMs_=-1;
    bool gpuQueryPending_ = false;
    VkSemaphore acquired_ = VK_NULL_HANDLE;
    std::vector<VkSemaphore> rendered_;

    VkDescriptorSetLayout setLayout_ = VK_NULL_HANDLE;
    VkDescriptorPool descPool_ = VK_NULL_HANDLE;
    VkDescriptorSet descSet_ = VK_NULL_HANDLE;
    VkDescriptorSet mirrorSourceSet_ = VK_NULL_HANDLE;
    VkPipelineLayout pipelineLayout_ = VK_NULL_HANDLE;
    VkPipeline pipelines_[kPipelineCount] = {}; // [0..3] PS1 blend modes, [4] opaque, [5] UI coverage
    VkPipeline environmentPipelines_[kPipelineCount] = {};
    Buffer environmentCodes_;
    std::unordered_map<uint64_t,bool> environmentCodedRanges_;
    VkPipeline cachedMenuPipelines_[kPipelineCount] = {}; // Mono menu cars: the texture-only fragment path.
    VkPipeline msaaModelPipelines_[kPipelineCount] = {}, msaaModelCullPipelines_[kPipelineCount] = {};
    VkPipeline msaaPipelines_[kPipelineCount] = {}; // the same for the scene target's sample count (msaaSamples_ > 1)
    VkSampleCountFlagBits msaaSamples_ = VK_SAMPLE_COUNT_1_BIT;


    VkPresentModeKHR presentMode_ = VK_PRESENT_MODE_FIFO_KHR;
    bool blitLinear_ = false;       // the colour format supports linear-filtered blits
    // The scene target (only when the options need it): colour at the scene scale (resolve target of the MSAA colour),
    // the MSAA colour, the scene's depth.
    VkExtent2D sceneExtent_{};
    Image sceneColor_, sceneMsaa_, sceneDepth_;
    // The edge-smoothing composite (composite.frag) replaces the scene -> window blit: its own descriptor set
    // layout (scene colour + bloom source) and pipeline layout with the Post push block, written lazily when
    // sceneColor_ is recreated (the BindRearView pattern).
    VkDescriptorSetLayout compositeSetLayout_ = VK_NULL_HANDLE;
    VkPipelineLayout compositePipelineLayout_ = VK_NULL_HANDLE;
    VkPipeline compositePipeline_ = VK_NULL_HANDLE;
    VkDescriptorSet compositeSet_ = VK_NULL_HANDLE;
    VkImageView compositeSceneView_ = VK_NULL_HANDLE;
    Image compositeBlack_; // the 1x1 black bloom source bound while the bloom option is off
    Buffer compositeBlackUpload_;
    bool compositeBlackPending_ = false;
    void CreateCompositePipeline();
    void EnsureCompositeSceneBinding();
    void UploadCompositeBlack();
    // The bloom chain feeding the composite (bloom.frag): two half-res images ping-ponged by three fullscreen
    // draws between the scene resolve and the composite (bright-pass + downsample into bloomB_, the horizontal
    // Gaussian over it into bloomA_, the vertical Gaussian over that into bloomB_, whose view the composite's
    // bloom sampler binds when the option is on). Its own pipeline in the composite's shape (two samplers +
    // the BloomPass push block), with one descriptor set per pass pinning that pass's source view.
    Image bloomA_, bloomB_;
    VkExtent2D bloomExtent_{};
    VkDescriptorSetLayout bloomSetLayout_ = VK_NULL_HANDLE;
    VkPipelineLayout bloomPipelineLayout_ = VK_NULL_HANDLE;
    VkPipeline bloomPipeline_ = VK_NULL_HANDLE;
    VkDescriptorSet bloomSets_[3] = {};
    void CreateBloomPipeline();
    void WriteBloomBindings();
    void RecordBloomPass();
    // The depth of field pass (dof.frag): the scene colour and depth blurred at half resolution against the
    // followed car's focus distance, mixed into the composite. Two pipelines read the depth through sampler2D or
    // sampler2DMS; the option off binds the 1x1 black to the composite's third sampler and pushes strength 0.
    Image dofBlur_;
    VkSampler depthSampler_ = VK_NULL_HANDLE;
    VkPipeline dofPipeline_ = VK_NULL_HANDLE, dofMsPipeline_ = VK_NULL_HANDLE;
    VkPipelineLayout dofPipelineLayout_ = VK_NULL_HANDLE;
    VkDescriptorSetLayout dofSetLayout_ = VK_NULL_HANDLE;
    VkDescriptorSet dofSet_ = VK_NULL_HANDLE;
    VkImageView compositeDofView_ = VK_NULL_HANDLE;
    float dofFocus_ = 0.0f, dofNear_ = 0.0f;
    bool dofAvailable_ = false;
    bool sceneDepthStore_ = false; // the last scene pass's PassOptions::storeDepth, for the audit
    void CreateDofPipeline();
    void WriteDofBindings();
    void RecordDofPass();
    bool SampleableDepth(VkSampleCountFlagBits samples) const;
    static constexpr VkExtent2D kMirrorExtent{480, 128};
    Image mirrorColor_, mirrorMsaa_, mirrorMsaaDepth_, mirrorDepth_;
    bool mirrorInitialized_ = false, recordMirror_ = false;
    // The menu/showroom 3D car: rendered into its own MSAA target and composited at its 2D position.
    VkExtent2D menuCarExtent_{};
    VkSampleCountFlagBits menuCarSamples_ = VK_SAMPLE_COUNT_1_BIT;
    Image menuCarColor_, menuCarMsaa_, menuCarDepth_;
    VkPipeline menuCarPipelines_[kPipelineCount] = {};
    bool menuCarActive_ = false, menuCarInitialized_ = false, recordMenuCar_ = false;
    bool rearViewIsMenuCar_ = false;
    void EnsureMenuCarTarget(VkExtent2D extent);
    void RecordMenuCarPass(const std::vector<DrawItem>& items);
    void BindRearView(VkImageView view, bool menuCar);
    Image paintStudio_,paintCourse_;
    Image nativeEnvironment_,nativeEnvironmentDepth_;
    Buffer nativeEnvironmentViews_;
    std::array<std::vector<DrawItem>,3> nativeEnvironmentFaces_;
    std::array<std::vector<uint8_t>,3> nativeEnvironmentCached_;
    bool recordNativeEnvironment_=false;
    bool pauseStrip_=false, pauseCaptured_=false;
    bool auditStereoReadback_=false;
    bool auditStereoDepthReadback_=false;
    std::array<std::array<float,16>,3> nativeCameraShadow_{};
    bool nativeCameraKnown_=false,nativeCameraActive_=false;
    unsigned nativeEnvironmentMask_ = 7;
    bool nativeEnvironmentPending_=false,nativeEnvironmentInitialized_=false;
    void RecordNativeEnvironment();
    bool captureEnvironmentReplay_=false;
    Buffer paintUpload_;
    Buffer paintProbeUpload_;
    std::unordered_map<int,std::vector<uint8_t>> paintProbes_;
    int paintProbeSelected_=-1;
    bool paintProbePending_=false;
    void UploadPaintProbe();
    bool paintPending_=true,paintCourseInitialized_=false;
    void UploadPaintEnvironment();
    bool sceneTargets_ = false;
    // Offscreen mode (the XR path): the one colour image the frames are recorded into (also images_[0] / views_[0]).
    bool offscreen_ = false;
    Image offscreenTarget_;
    // Stereo (M2): the two-layer colour / depth the race is rendered into in VR, plus the multisampled colour when
    // the graphics options ask for MSAA (resolved into stereoColor_ in the pass).
    bool stereoReady_ = false, stereoMultiview_ = true;
    VkExtent2D stereoExtent_{};
    VkFormat stereoFormat_ = VK_FORMAT_UNDEFINED;
    VkSampleCountFlagBits stereoSamples_ = VK_SAMPLE_COUNT_1_BIT;
    Image stereoColor_, stereoMsaa_, stereoDepth_;
    Image stereoDepth2D_; // 1x depth for the stereo HUD/menu pass (the scene's depth may be needed by the compositor)
    Image rateImage_; Buffer rateUpload_;
    VkExtent2D rateExtent_{}, rateTexel_{};
    int foveation_ = 0; bool rateUploaded_ = false;
    void CreateRateImage();
    void FillRateMap();
    void UploadRateImage();
    VkImage externalStereoImage_ = VK_NULL_HANDLE;
    std::unordered_map<VkImage, Image> externalStereoViews_;
    VkPipeline cachedPipelines_[kPipelineCount] = {};
    VkPipeline modelPipelines_[kPipelineCount] = {};
    VkPipeline authoredPipelines_[kPipelineCount] = {}, msaaAuthoredPipelines_[kPipelineCount] = {}, stereoAuthoredPipelines_[kPipelineCount] = {};
    VkPipeline stereoWorldPipelines_[kPipelineCount] = {};
    VkPipeline stereoCoursePipelines_[kPipelineCount] = {};
    VkPipeline mirrorCoursePipelines_[kPipelineCount] = {};
    VkPipeline environmentCoursePipelines_[kPipelineCount] = {};
    Buffer courseBatchIndices_;
    std::array<Buffer,kRaceCarSlots> carIndices_{};
    std::array<uint32_t,kRaceCarSlots> carIndexCount_{};
    uint32_t courseIndexBase_=0;
    std::vector<uint32_t> courseIndexMap_;
    Buffer localVertices_;
    static constexpr size_t kVertexPage = 4096;
    std::vector<uint8_t> dirtyVertexPages_;
    VkDeviceSize attemptedVertexSize_ = 0;
    void MarkVertexWrite(size_t offset, size_t bytes);
    void UploadLocalVertices(bool allowAllocation);
    uint32_t courseBatchCursor_=0,courseDrawsMerged_=0;
    void PrepareCourseBatchIndices(const std::vector<DrawItem>& items);
    VkPipeline stereoModelPipelines_[kPipelineCount] = {};
    VkPipeline modelCullPipelines_[kPipelineCount] = {},stereoModelCullPipelines_[kPipelineCount] = {};
    struct ModelRasterRun {uint32_t first,count;bool cull,compact,depthWrite;};
    std::unordered_map<uint64_t,std::vector<ModelRasterRun>> modelRasterRuns_;
    std::unordered_map<uint64_t,uint8_t> modelRanges_;
    std::unordered_map<uint64_t,bool> generatedWorldRanges_;
    std::vector<uint32_t> vertexFlags_; // CPU copy; never scan mapped GPU memory for draw classification.
    VkPipeline uiPipelines_[kPipelineCount] = {};
    VkPipeline stereoUiPipelines_[kPipelineCount] = {};
    VkPipeline cachedHudPipelines_[kPipelineCount] = {}; // Cached 2D materials keep full-rate shading and HUD clipping.
    std::vector<uint8_t> cachedDraws_;
    VkPipeline stereoPipelines_[kPipelineCount] = {}; // the stereo shader at the stereo target's sample count
    VkPipeline stereo2dPipelines_[kPipelineCount] = {}; // 2D after the stereo scene: always 1x
    VkPipeline stereo2dCachedHudPipelines_[kPipelineCount] = {};
    VkPipeline stereoCachedWorldPipelines_[kPipelineCount] = {};
    uint64_t cachedWorldDraws_ = 0;
    VkPipeline stereoControlsPipelines_[kPipelineCount] = {};
    std::unordered_map<uint64_t,bool> controlsRanges_;
    bool recordStereo_ = false;
    bool recordStereo2D_ = false;        // the 1x stereo pass after the scene (HUD/menus)
    uint32_t recordEye_ = 0;             // the eye index RecordItems pushes (the two-pass path)
    uint32_t recordLayers_ = 1;          // array layers of the target being recorded (vkCmdClearAttachments)
    StereoViews stereoViews_;
#if defined(__ANDROID__) || defined(GT2_WARP_AUDIT)
    Image warpDepth_{};
    Buffer warpBuffer_{};
    VkSampler warpSampler_{};
    VkDescriptorPool warpPool_{};
    VkDescriptorSetLayout warpSetLayout_{};
    VkDescriptorSet warpSet_{};
    VkPipelineLayout warpLayout_{};
    VkPipeline warpPipeline_{};
    bool warpFailed_=false;
    warp::Target warpTarget_{};
    warp::Uniform warpData_{};
    friend struct WarpAudit;
    void DestroyWarp();
    void RecordWarp();
#endif
    bool WarpActive() const {
#if defined(__ANDROID__) || defined(GT2_WARP_AUDIT)
        return warpTarget_.image[0]!=VK_NULL_HANDLE;
#else
        return false;
#endif
    }
    Image& SceneDepth() {
#if defined(__ANDROID__) || defined(GT2_WARP_AUDIT)
        if (WarpActive()) return warpDepth_;
#endif
        return stereoDepth_;
    }
    int decodedLayers_ = -1; // -1: sized from the video memory on first use; 0: off
    bool cacheMenuTextures_ = false; // Metal also decodes palette textures outside the race scene.
    bool cachedMenuShader_ = false;
    DecodedTextureCache decoded_;
    std::unordered_map<uint64_t, std::vector<uint64_t>> materialRanges_;
    Image decodedImage_, handImage_;
    Image modelImage_;
    Buffer modelUpload_;
    bool modelPending_=true, modelFullSize_=false;
    ModelTextureAtlas modelAtlas_;
    GeneratedMipAtlas generatedAtlas_;
    struct CompactCourseImage { uint32_t width=0,height=0;std::vector<uint32_t> rgba; };
    std::map<uint32_t,CompactCourseImage> compactCourseImages_;
    Image generatedImage_;
    Buffer generatedUpload_;
    bool generatedPending_=true,generatedFullSize_=false;
    bool generatedCompressed_=false;
    std::string generatedCacheDirectory_;
    void UploadGeneratedImage();
    std::unordered_map<uint32_t,std::vector<uint32_t>> modelSourcePixels_;
    std::unordered_map<uint32_t,uint32_t> modelSourceSizes_;
    std::unordered_set<uint32_t> nativeTextureSources_;
    void UploadModelImage();
    void PromoteModelTextures(uint32_t first,const std::vector<SceneVertex>& vertices);
    void SetVerticesRaw(uint32_t first,const std::vector<SceneVertex>& vertices);
    // Own all immutable pipeline variants until renderer shutdown. Active sets borrow handles.
    std::map<uint64_t, std::array<VkPipeline,kPipelineCount>> pipelineVariants_;
    VkPipelineCache pipelineCache_ = VK_NULL_HANDLE;
    Buffer handUpload_;
    bool handPending_ = false;
    VkExtent2D handExtent_{1,1};
    void UploadHandImage();
    Buffer decodedUpload_, decodedTable_;
    VkSampler decodedSampler_ = VK_NULL_HANDLE;
    bool decodedInitialized_ = false;
    Buffer viewBuffer_; // the uniform buffer the stereo shader reads (set 0, binding 2)
    Buffer fadeBuffer_; // the distance fade uniform (set 0, binding 17)
    Buffer nativeVertexBuffer_,nativeMaterialBuffer_;

    // Per-vertex UV rectangle of each vertex's triangle (min u, min v, max u, max v; texel units), filled by SetVertices
    // for the smooth texture filter (vertex binding 1).
    DrawBoundsCache boundsCache_;
    CullingStats culling_;
    Buffer vertexBuffer_, rectBuffer_, textureBuffer_, externalBuffer_, readback_;
};

} // namespace gt2view
