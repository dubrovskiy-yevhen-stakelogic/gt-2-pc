#include "gt2view/vk_scene_renderer.h"
#include "gt2view/vk_render_pass.h"
#include "gt2view/shading_rate.h"
#include "gt2view/surface_format.h"
#include "gt2view/paint_environment.h"
#include "gt2view/title_view.h"
#include "gt2view/menu_shader.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <cstdlib>
#include <cstdio>
#include <numeric>
#include <stdexcept>

#include "gt2export/png_writer.h"

namespace gt2view {
namespace {

const uint32_t kEnvironmentVertSpv[] =
#include "scene_environment.vert.inc"
    ;
const uint32_t kCourseFragSpv[] =
#include "scene_course.frag.inc"
    ;
const uint32_t kVertSpv[] =
#include "scene.vert.inc"
    ;
const uint32_t kCachedBlendFragSpv[] =
#include "scene_cached_blend.frag.inc"
    ;
const uint32_t kCachedFragSpv[] =
#include "scene_cached.frag.inc"
    ;
const uint32_t kFragSpv[] =
#include "scene.frag.inc"
    ;
const uint32_t kModelFragSpv[] =
#include "scene_model.frag.inc"
    ;
const uint32_t kModelDiffuseFragSpv[] =
#include "scene_model_diffuse.frag.inc"
    ;
const uint32_t kModelGlassFragSpv[] =
#include "scene_model_glass.frag.inc"
    ;
const uint32_t kControlsFragSpv[] =
#include "scene_controls.frag.inc"
    ;
const uint32_t kUiFragSpv[] =
#include "scene_ui.frag.inc"
    ;
// The edge-smoothing composite (composite.vert/.frag): a fullscreen triangle with no vertex input.
const uint32_t kCompositeVertSpv[] =
#include "composite.vert.inc"
    ;
const uint32_t kCompositeFragSpv[] =
#include "composite.frag.inc"
    ;
// The bloom chain (bloom.frag): the same fullscreen triangle, three draws selected by the mode push.
const uint32_t kBloomFragSpv[] =
#include "bloom.frag.inc"
    ;
// The depth of field pass (dof.frag), compiled twice: sampler2DMS reads the multisampled scene depth.
const uint32_t kDofFragSpv[] =
#include "dof.frag.inc"
    ;
const uint32_t kDofMsFragSpv[] =
#include "dof_ms.frag.inc"
    ;
// The stereo variants of the vertex shader (docs/research/vr_port_plan.md): the eye from gl_ViewIndex (one
// multiview pass) or from the eye push constant (one pass per array layer).
const uint32_t kStereoVertSpv[] =
#include "scene_stereo.vert.inc"
    ;
const uint32_t kStereoMultiviewVertSpv[] =
#include "scene_stereo_mv.vert.inc"
    ;

const uint32_t kCachedStereoVertSpv[] =
#include "scene_stereo_cached.vert.inc"
    ;
const uint32_t kCachedStereoMultiviewVertSpv[] =
#include "scene_stereo_cached_mv.vert.inc"
    ;

void Check(VkResult r, const char* what) {
    if (r != VK_SUCCESS) throw std::runtime_error(std::string("Vulkan: ") + what + " failed (" + std::to_string(r) + ")");
}

constexpr VkFormat kDepthFormat = VkSceneRenderer::kSceneDepthFormat;

void Transition(VkCommandBuffer cmd, VkImage image, VkImageAspectFlags aspect, VkImageLayout from, VkImageLayout to,
                VkAccessFlags srcAccess, VkAccessFlags dstAccess, VkPipelineStageFlags srcStage,
                VkPipelineStageFlags dstStage, uint32_t layers = 1) {
    VkImageMemoryBarrier b{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
    b.srcAccessMask = srcAccess;
    b.dstAccessMask = dstAccess;
    b.oldLayout = from;
    b.newLayout = to;
    b.srcQueueFamilyIndex = b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    b.image = image;
    b.subresourceRange = {aspect, 0, 1, 0, layers};
    vkCmdPipelineBarrier(cmd, srcStage, dstStage, 0, 0, nullptr, 0, nullptr, 1, &b);
}

uint64_t HandleBits(VkImageView view) { return uint64_t(reinterpret_cast<uintptr_t>(view)); }
uint64_t HandleBits(VkRenderPass pass) { return uint64_t(reinterpret_cast<uintptr_t>(pass)); }

} // namespace

VkSceneRenderer::VkSceneRenderer(VkContext& context) : VkSceneRenderer(context, VkExtent2D{0, 0}, VK_FORMAT_UNDEFINED) {}

VkSceneRenderer::VkSceneRenderer(VkContext& context, VkExtent2D offscreenExtent, VkFormat offscreenFormat)
    : context_(context), surface_(context.Surface()), physical_(context.PhysicalDevice()), device_(context.Device()), queueFamily_(context.QueueFamily()),
      queue_(context.Queue()) {
    useDynamicRendering_ = context_.DynamicRendering();
    if (useDynamicRendering_) {
        cmdBeginRendering_ = reinterpret_cast<PFN_vkCmdBeginRendering>(vkGetDeviceProcAddr(device_, "vkCmdBeginRendering"));
        cmdEndRendering_ = reinterpret_cast<PFN_vkCmdEndRendering>(vkGetDeviceProcAddr(device_, "vkCmdEndRendering"));
        if (!cmdBeginRendering_) cmdBeginRendering_ = reinterpret_cast<PFN_vkCmdBeginRendering>(vkGetDeviceProcAddr(device_, "vkCmdBeginRenderingKHR"));
        if (!cmdEndRendering_) cmdEndRendering_ = reinterpret_cast<PFN_vkCmdEndRendering>(vkGetDeviceProcAddr(device_, "vkCmdEndRenderingKHR"));
        if (!cmdBeginRendering_ || !cmdEndRendering_) throw std::runtime_error("Vulkan dynamic rendering entry points unavailable");
    }
    if (context_.ShadingRate()) {
        cmdSetShadingRate_ = reinterpret_cast<PFN_vkCmdSetFragmentShadingRateKHR>(vkGetDeviceProcAddr(device_, "vkCmdSetFragmentShadingRateKHR"));
        // The render-pass path declares the rate map as an attachment, which needs VkSubpassDescription2. On a 1.1
        // device that is the KHR entry point (the session enables the extension); on 1.2+ the core name.
        createRenderPass2_ = reinterpret_cast<PFN_vkCreateRenderPass2>(vkGetDeviceProcAddr(device_, "vkCreateRenderPass2KHR"));
        if (!createRenderPass2_) createRenderPass2_ = reinterpret_cast<PFN_vkCreateRenderPass2>(vkGetDeviceProcAddr(device_, "vkCreateRenderPass2"));
        const auto rates = reinterpret_cast<PFN_vkGetPhysicalDeviceFragmentShadingRatesKHR>(vkGetInstanceProcAddr(context_.Instance(), "vkGetPhysicalDeviceFragmentShadingRatesKHR"));
        if (rates) {
            uint32_t count = 0;
            if (rates(physical_, &count, nullptr) == VK_SUCCESS) {
                std::vector<VkPhysicalDeviceFragmentShadingRateKHR> supported(count, {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FRAGMENT_SHADING_RATE_KHR});
                if (rates(physical_, &count, supported.data()) == VK_SUCCESS)
                    for (const auto& rate : supported)
                        if (rate.fragmentSize.width == 2 && rate.fragmentSize.height == 2) softParticleRateSamples_ |= rate.sampleCounts;
            }
        }
        std::printf("soft-particle 2x2 shading sample mask: %u\n", unsigned(softParticleRateSamples_));
    }
    offscreen_ = offscreenExtent.width != 0 && offscreenExtent.height != 0;
    VkCommandPoolCreateInfo pci{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
    pci.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
    pci.queueFamilyIndex = queueFamily_;
    Check(vkCreateCommandPool(device_, &pci, nullptr, &pool_), "vkCreateCommandPool");
    VkCommandBufferAllocateInfo cai{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
    cai.commandPool = pool_;
    cai.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
    cai.commandBufferCount = 1;
    Check(vkAllocateCommandBuffers(device_, &cai, &cmd_), "vkAllocateCommandBuffers");
    Check(vkAllocateCommandBuffers(device_, &cai, &spareCmd_), "vkAllocateCommandBuffers(spare)");

    VkFenceCreateInfo fci{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
    fci.flags = VK_FENCE_CREATE_SIGNALED_BIT;
    Check(vkCreateFence(device_, &fci, nullptr, &fence_), "vkCreateFence");
    VkPhysicalDeviceProperties properties;
    vkGetPhysicalDeviceProperties(physical_, &properties);
    // The budget query is only valid when the driver has the extension; without it the log keeps the renderer's own
    // peak and says nothing about the device.
    uint32_t extensionCount = 0;
    if (vkEnumerateDeviceExtensionProperties(physical_, nullptr, &extensionCount, nullptr) == VK_SUCCESS && extensionCount) {
        std::vector<VkExtensionProperties> extensions(extensionCount);
        if (vkEnumerateDeviceExtensionProperties(physical_, nullptr, &extensionCount, extensions.data()) == VK_SUCCESS) {
            memoryBudget_ = std::any_of(extensions.begin(), extensions.end(), [](const VkExtensionProperties& e) {
                return std::strcmp(e.extensionName, VK_EXT_MEMORY_BUDGET_EXTENSION_NAME) == 0; });
        }
    }
    getMemoryProperties2_ = reinterpret_cast<PFN_vkGetPhysicalDeviceMemoryProperties2>(
        vkGetInstanceProcAddr(context_.Instance(), "vkGetPhysicalDeviceMemoryProperties2"));
    cacheMenuTextures_ = properties.vendorID == 0x106bu; // Apple: avoid dependent VRAM-buffer reads in menu fragments.
    if (const char* cache = std::getenv("GT2_CACHE_MENU_TEXTURES")) cacheMenuTextures_ = std::strcmp(cache, "1") == 0;
    if (cacheMenuTextures_) std::printf("graphics: hardware palette textures enabled for menus\n");
    cachedMenuShader_ = cacheMenuTextures_;
    if (const char* shader = std::getenv("GT2_CACHE_MENU_SHADER")) cachedMenuShader_ = cacheMenuTextures_ && std::strcmp(shader, "1") == 0;
    if (cachedMenuShader_) std::printf("graphics: texture-only shader enabled for mono menu cars\n");
    uint32_t queueCount = 0;
    vkGetPhysicalDeviceQueueFamilyProperties(physical_, &queueCount, nullptr);
    std::vector<VkQueueFamilyProperties> queues(queueCount);
    vkGetPhysicalDeviceQueueFamilyProperties(physical_, &queueCount, queues.data());
    timestampBits_ = queues.at(queueFamily_).timestampValidBits;
    timestampNs_ = properties.limits.timestampPeriod;
    if (timestampBits_) {
        VkQueryPoolCreateInfo query{VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO};
        query.queryType = VK_QUERY_TYPE_TIMESTAMP; query.queryCount = 6;
        Check(vkCreateQueryPool(device_, &query, nullptr, &gpuQueries_), "vkCreateQueryPool");
    }
    VkSemaphoreCreateInfo sci{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
    Check(vkCreateSemaphore(device_, &sci, nullptr, &acquired_), "vkCreateSemaphore");

    // The vertex arena starts small and follows the content (ResolveVertex walks vertexUsed_ up, never the
    // reserved virtual layout).
    vertexCapacity_ = 32768;
    vertexBuffer_ = CreateBuffer(sizeof(SceneVertex) * vertexCapacity_, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT);
    rectBuffer_ = CreateBuffer(sizeof(float) * 4 * vertexCapacity_, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT);
    std::memset(rectBuffer_.mapped, 0, static_cast<size_t>(rectBuffer_.size));
    environmentCodes_ = CreateBuffer(sizeof(uint32_t) * vertexCapacity_, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT);
    std::memset(environmentCodes_.mapped, 0, static_cast<size_t>(environmentCodes_.size));
    textureBuffer_ = CreateBuffer(sizeof(uint32_t) * kVramWidth * kVramRows, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT);
    std::memset(textureBuffer_.mapped, 0, static_cast<size_t>(textureBuffer_.size));
    vramShadow_.resize(size_t(kVramRows) * kVramWidth);
    decodedTable_ = CreateBuffer(sizeof(decoded_.table), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT);
    std::memset(decodedTable_.mapped, 0, sizeof(decoded_.table));
    // A tiny valid array descriptor until the first cached stereo scene needs storage.
    decodedImage_ = CreateImage({1, 1}, VK_FORMAT_R8G8B8A8_UNORM, VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT,
        VK_SAMPLE_COUNT_1_BIT, VK_IMAGE_ASPECT_COLOR_BIT, 2);
    VkSamplerCreateInfo sampler{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
    sampler.magFilter = sampler.minFilter = VK_FILTER_LINEAR;
    sampler.mipmapMode = VK_SAMPLER_MIPMAP_MODE_LINEAR; sampler.maxLod = 8.0f;
    sampler.addressModeU = sampler.addressModeV = sampler.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    Check(vkCreateSampler(device_, &sampler, nullptr, &decodedSampler_), "vkCreateSampler(decoded)");
    // The depth of field pass's depth sampler: nearest, clamp-to-edge, no mips (the depth texels decode directly).
    VkSamplerCreateInfo depthSampler{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
    depthSampler.magFilter = depthSampler.minFilter = VK_FILTER_NEAREST;
    depthSampler.mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST;
    depthSampler.addressModeU = depthSampler.addressModeV = depthSampler.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    Check(vkCreateSampler(device_, &depthSampler, nullptr, &depthSampler_), "vkCreateSampler(depth)");
    handImage_ = CreateImage({1, 1}, VK_FORMAT_R8G8B8A8_UNORM, VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT, VK_SAMPLE_COUNT_1_BIT, VK_IMAGE_ASPECT_COLOR_BIT);
    handUpload_ = CreateBuffer(4, VK_BUFFER_USAGE_TRANSFER_SRC_BIT);
    // The composite's 1x1 black bloom source, bound to the bloom sampler while the bloom option is off.
    compositeBlack_ = CreateImage({1, 1}, VK_FORMAT_R8G8B8A8_UNORM, VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT, VK_SAMPLE_COUNT_1_BIT, VK_IMAGE_ASPECT_COLOR_BIT);
    compositeBlackUpload_ = CreateBuffer(4, VK_BUFFER_USAGE_TRANSFER_SRC_BIT);
    *static_cast<uint32_t*>(compositeBlackUpload_.mapped) = 0xff000000u;
    compositeBlackPending_ = true;
    modelImage_ = CreateImage({1,1}, VK_FORMAT_R8G8B8A8_UNORM, VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT, VK_SAMPLE_COUNT_1_BIT, VK_IMAGE_ASPECT_COLOR_BIT);
    modelUpload_=CreateBuffer(4,VK_BUFFER_USAGE_TRANSFER_SRC_BIT);
    generatedImage_=CreateImage({1,1},VK_FORMAT_R8G8B8A8_UNORM,VK_IMAGE_USAGE_SAMPLED_BIT|VK_IMAGE_USAGE_TRANSFER_DST_BIT,VK_SAMPLE_COUNT_1_BIT,VK_IMAGE_ASPECT_COLOR_BIT);
    generatedUpload_=CreateBuffer(4,VK_BUFFER_USAGE_TRANSFER_SRC_BIT);
    *static_cast<uint32_t*>(generatedUpload_.mapped)=0xffffffffu;
    *static_cast<uint32_t*>(modelUpload_.mapped)=0xffffffffu;
    *static_cast<uint32_t*>(handUpload_.mapped) = 0xffffffffu; handPending_ = true;
    externalBuffer_ = CreateBuffer(sizeof(uint32_t), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT); // grows to the used texels
    externalCapacity_ = 1;
    std::memset(externalBuffer_.mapped, 0, static_cast<size_t>(externalBuffer_.size));
    viewBuffer_ = CreateBuffer(sizeof(StereoViews), VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT); // the stereo eyes
    std::memset(viewBuffer_.mapped, 0, static_cast<size_t>(viewBuffer_.size));
    fadeBuffer_ = CreateBuffer(sizeof(SceneFadeUniform), VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT); // the distance fade
    std::memset(fadeBuffer_.mapped, 0, static_cast<size_t>(fadeBuffer_.size));
    nativeVertexBuffer_=CreateBuffer(sizeof(NativeModelVertex),VK_BUFFER_USAGE_STORAGE_BUFFER_BIT);
    nativeMaterialBuffer_=CreateBuffer(sizeof(NativeModelMaterial),VK_BUFFER_USAGE_STORAGE_BUFFER_BIT);
    *static_cast<NativeModelVertex*>(nativeVertexBuffer_.mapped)=NativeModelVertex{};
    *static_cast<NativeModelMaterial*>(nativeMaterialBuffer_.mapped)=NativeModelMaterial{};

    if (offscreen_) CreateOffscreen(offscreenExtent, offscreenFormat);
    else CreateSwapchain();
    mirrorColor_ = CreateImage(kMirrorExtent, colorFormat_, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
        VK_SAMPLE_COUNT_1_BIT, VK_IMAGE_ASPECT_COLOR_BIT);
    mirrorDepth_ = CreateImage(kMirrorExtent, kDepthFormat, VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSIENT_ATTACHMENT_BIT,
        VK_SAMPLE_COUNT_1_BIT, VK_IMAGE_ASPECT_DEPTH_BIT);
    const auto cubeUsage=VK_IMAGE_USAGE_SAMPLED_BIT|VK_IMAGE_USAGE_TRANSFER_DST_BIT|VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
    paintStudio_=CreateImage({kPaintEnvironmentSize,kPaintEnvironmentSize},VK_FORMAT_R8G8B8A8_UNORM,cubeUsage,VK_SAMPLE_COUNT_1_BIT,VK_IMAGE_ASPECT_COLOR_BIT,6,kPaintEnvironmentMips,true);
    paintCourse_=CreateImage({kPaintEnvironmentSize,kPaintEnvironmentSize},colorFormat_,cubeUsage|VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT,VK_SAMPLE_COUNT_1_BIT,VK_IMAGE_ASPECT_COLOR_BIT,6,kPaintEnvironmentMips,true);
    nativeEnvironment_=CreateImage({kNativeEnvironmentWidth,kNativeEnvironmentHeight},colorFormat_,VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT|VK_IMAGE_USAGE_SAMPLED_BIT|VK_IMAGE_USAGE_TRANSFER_SRC_BIT,VK_SAMPLE_COUNT_1_BIT,VK_IMAGE_ASPECT_COLOR_BIT,3);
    nativeEnvironmentDepth_=CreateImage({kNativeEnvironmentWidth,kNativeEnvironmentHeight},kDepthFormat,VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT,VK_SAMPLE_COUNT_1_BIT,VK_IMAGE_ASPECT_DEPTH_BIT);
    nativeEnvironmentViews_=CreateBuffer(3*64+16+sizeof(NativeSceneLighting)+48,VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT);
    std::memset(nativeEnvironmentViews_.mapped,0,size_t(nativeEnvironmentViews_.size));
    SetNativeSceneLighting(NativeSceneLighting{});
    SetCourseLighting({0,1,0,0},{0,0,0,0},{0,0,0,0});
    courseGlareFormat_=colorFormat_;
    courseGlareImage_=CreateImage({64,64},colorFormat_,VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT|VK_IMAGE_USAGE_SAMPLED_BIT,VK_SAMPLE_COUNT_1_BIT,VK_IMAGE_ASPECT_COLOR_BIT,2);
    courseGlareDepth_=CreateImage({64,64},kDepthFormat,VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT,VK_SAMPLE_COUNT_1_BIT,VK_IMAGE_ASPECT_DEPTH_BIT,2);
    const auto studio=PaintStudioCube();paintUpload_=CreateBuffer(studio.size()*4,VK_BUFFER_USAGE_TRANSFER_SRC_BIT);
    std::memcpy(paintUpload_.mapped,studio.data(),studio.size()*4);
    CreatePipeline();
}

VkSceneRenderer::~VkSceneRenderer() {
    if (!device_) return;
    // What the frames this renderer drew really needed: our buffers and images, and the device-local usage the
    // driver reports (swapchain, driver internals and the compositor included). Low-memory reports get both.
    SampleDeviceMemory();
    std::printf("graphics: memory peak: %.1f MiB renderer buffers, %.1f MiB device-local used",
                double(peakAllocatedBytes_) / (1024 * 1024), double(peakDeviceBytes_) / (1024 * 1024));
    if (deviceBudgetBytes_) std::printf(" (budget %.0f MiB)", double(deviceBudgetBytes_) / (1024 * 1024));
    std::printf("\n");
    vkDeviceWaitIdle(device_);
    DestroyPipelineSet(courseGlareStereoPipelines_);DestroyImage(courseGlareImage_);DestroyImage(courseGlareDepth_);
    DestroyPipelineSet(pipelines_);
    DestroyPipelineSet(modelPipelines_);
    DestroyPipelineSet(authoredPipelines_);
    DestroyPipelineSet(msaaAuthoredPipelines_);
    DestroyPipelineSet(stereoAuthoredPipelines_);
    DestroyPipelineSet(modelCullPipelines_);
    DestroyPipelineSet(stereoModelPipelines_);
    DestroyPipelineSet(stereoModelCullPipelines_);
    DestroyPipelineSet(cachedMenuPipelines_);
    DestroyPipelineSet(environmentPipelines_);
    DestroyPipelineSet(stereoControlsPipelines_);
    DestroyPipelineSet(uiPipelines_);
    DestroyPipelineSet(stereoUiPipelines_);
    DestroyPipelineSet(msaaPipelines_);
    DestroyPipelineSet(msaaModelPipelines_);DestroyPipelineSet(msaaModelCullPipelines_);
    DestroyPipelineSet(stereoPipelines_);
    DestroyPipelineSet(stereo2dPipelines_);
    DestroyPipelineSet(stereo2dCachedHudPipelines_);
    DestroyPipelineSet(cachedPipelines_);
    DestroyPipelineSet(stereoCachedWorldPipelines_);
    DestroyPipelineSet(cachedHudPipelines_);
    DestroyStereoTarget();
    DestroyImage(mirrorColor_); DestroyImage(mirrorMsaa_); DestroyImage(mirrorMsaaDepth_); DestroyImage(mirrorDepth_);
    DestroyImage(menuCarColor_); DestroyImage(menuCarMsaa_); DestroyImage(menuCarDepth_);
    DestroyPipelineSet(menuCarPipelines_);
    DestroyImage(paintStudio_);DestroyImage(paintCourse_);DestroyBuffer(paintUpload_);DestroyBuffer(paintProbeUpload_);
    DestroyImage(nativeEnvironment_);DestroyImage(nativeEnvironmentDepth_);DestroyBuffer(nativeEnvironmentViews_);
    for (const auto& [key, variants] : pipelineVariants_) {
        (void)key; for (auto pipeline : variants) if (pipeline) vkDestroyPipeline(device_, pipeline, nullptr);
    }
    if (pipelineCache_) vkDestroyPipelineCache(device_, pipelineCache_, nullptr);
    if (compositePipeline_) vkDestroyPipeline(device_, compositePipeline_, nullptr);
    if (compositePipelineLayout_) vkDestroyPipelineLayout(device_, compositePipelineLayout_, nullptr);
    if (compositeSetLayout_) vkDestroyDescriptorSetLayout(device_, compositeSetLayout_, nullptr);
    if (bloomPipeline_) vkDestroyPipeline(device_, bloomPipeline_, nullptr);
    if (bloomPipelineLayout_) vkDestroyPipelineLayout(device_, bloomPipelineLayout_, nullptr);
    if (bloomSetLayout_) vkDestroyDescriptorSetLayout(device_, bloomSetLayout_, nullptr);
    if (dofPipeline_) vkDestroyPipeline(device_, dofPipeline_, nullptr);
    if (dofMsPipeline_) vkDestroyPipeline(device_, dofMsPipeline_, nullptr);
    if (dofPipelineLayout_) vkDestroyPipelineLayout(device_, dofPipelineLayout_, nullptr);
    if (dofSetLayout_) vkDestroyDescriptorSetLayout(device_, dofSetLayout_, nullptr);
    if (depthSampler_) vkDestroySampler(device_, depthSampler_, nullptr);
    vkDestroyPipelineLayout(device_, pipelineLayout_, nullptr);
    vkDestroyDescriptorPool(device_, descPool_, nullptr);
    vkDestroyDescriptorSetLayout(device_, setLayout_, nullptr);
    DestroySwapchain();
    DestroyBuffer(spareIndices_);
    DestroyBuffer(courseBatchIndices_);
    for(auto& buffer:carIndices_)DestroyBuffer(buffer);
    DestroyBuffer(localVertices_);
    DestroyBuffer(vertexBuffer_);
    DestroyBuffer(environmentCodes_);
    DestroyBuffer(rectBuffer_);
    DestroyBuffer(decodedUpload_); DestroyBuffer(decodedTable_);
    if (decodedSampler_) vkDestroySampler(device_, decodedSampler_, nullptr);
    DestroyImage(decodedImage_); DestroyImage(handImage_); DestroyBuffer(handUpload_);
    DestroyImage(compositeBlack_); DestroyBuffer(compositeBlackUpload_);
    DestroyImage(modelImage_); DestroyBuffer(modelUpload_);
    DestroyImage(generatedImage_);DestroyBuffer(generatedUpload_);
    DestroyBuffer(textureBuffer_);
    DestroyBuffer(externalBuffer_);
    DestroyBuffer(viewBuffer_);
    DestroyBuffer(fadeBuffer_);
    DestroyBuffer(nativeVertexBuffer_);DestroyBuffer(nativeMaterialBuffer_);
    DestroyBuffer(readback_);
    DestroyFramebuffers();
    for (auto& entry : renderPasses_) vkDestroyRenderPass(device_, entry.second, nullptr);
    renderPasses_.clear();
    vkDestroySemaphore(device_, acquired_, nullptr);
    if (gpuQueries_) vkDestroyQueryPool(device_, gpuQueries_, nullptr);
    vkDestroyFence(device_, fence_, nullptr);
    vkDestroyCommandPool(device_, pool_, nullptr);
    // The instance, the surface and the device belong to the VkContext.
}

uint32_t VkSceneRenderer::FindMemoryType(uint32_t typeBits, VkMemoryPropertyFlags flags) const {
    VkPhysicalDeviceMemoryProperties mp;
    vkGetPhysicalDeviceMemoryProperties(physical_, &mp);
    for (uint32_t i = 0; i < mp.memoryTypeCount; i++)
        if ((typeBits & (1u << i)) && (mp.memoryTypes[i].propertyFlags & flags) == flags) return i;
    throw std::runtime_error("no suitable Vulkan memory type");
}

VkSceneRenderer::Buffer VkSceneRenderer::CreateBuffer(VkDeviceSize size, VkBufferUsageFlags usage) {
    Buffer b;
    b.size = size;
    VkBufferCreateInfo bci{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
    bci.size = size;
    bci.usage = usage;
    if (usage & VK_BUFFER_USAGE_VERTEX_BUFFER_BIT) bci.usage |= VK_BUFFER_USAGE_TRANSFER_SRC_BIT;
    Check(vkCreateBuffer(device_, &bci, nullptr, &b.buffer), "vkCreateBuffer");
    VkMemoryRequirements req;
    vkGetBufferMemoryRequirements(device_, b.buffer, &req);
    VkMemoryAllocateInfo mai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
    mai.allocationSize = req.size;
    mai.memoryTypeIndex = FindMemoryType(req.memoryTypeBits, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
    Check(vkAllocateMemory(device_, &mai, nullptr, &b.memory), "vkAllocateMemory");
    Check(vkBindBufferMemory(device_, b.buffer, b.memory, 0), "vkBindBufferMemory");
    Check(vkMapMemory(device_, b.memory, 0, VK_WHOLE_SIZE, 0, &b.mapped), "vkMapMemory");
    allocatedBytes_ += b.size;
    ReportAllocation();
    return b;
}

void VkSceneRenderer::DestroyBuffer(Buffer& b) {
    if (b.buffer) vkDestroyBuffer(device_, b.buffer, nullptr);
    if (b.memory) { allocatedBytes_ -= b.size; vkFreeMemory(device_, b.memory, nullptr); }
    b = {};
}

void VkSceneRenderer::ReportAllocation() {
    peakAllocatedBytes_ = std::max<uint64_t>(peakAllocatedBytes_, uint64_t(allocatedBytes_));
    constexpr VkDeviceSize step = 64ull << 20;
    if (allocatedBytes_ / step <= reportedBytes_ / step) return;
    reportedBytes_ = allocatedBytes_;
    std::printf("graphics: %llu MiB GPU memory allocated\n", static_cast<unsigned long long>(allocatedBytes_ / (1024 * 1024)));
}

bool VkSceneRenderer::DeviceMemory(uint64_t& used, uint64_t& budget) const {
    // The same dev/support switch as the probe (GT2_FAKE_VIDEO_MIB): pretend an empty device with that much free, so
    // the adaptive cache can be tried on a big machine.
    if (const char* fake = std::getenv("GT2_FAKE_VIDEO_MIB")) {
        used = 0;
        budget = std::strtoull(fake, nullptr, 10) << 20;
        return budget != 0;
    }
    if (!memoryBudget_ || !getMemoryProperties2_) return false;
    VkPhysicalDeviceMemoryBudgetPropertiesEXT heap{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MEMORY_BUDGET_PROPERTIES_EXT};
    VkPhysicalDeviceMemoryProperties2 memory{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MEMORY_PROPERTIES_2};
    memory.pNext = &heap;
    getMemoryProperties2_(physical_, &memory);
    used = budget = 0;
    for (uint32_t i = 0; i < memory.memoryProperties.memoryHeapCount; ++i)
        if (memory.memoryProperties.memoryHeaps[i].flags & VK_MEMORY_HEAP_DEVICE_LOCAL_BIT) {
            used += heap.heapUsage[i];
            budget += heap.heapBudget[i];
        }
    return true;
}

uint32_t VkSceneRenderer::AdaptiveDecodedLayers() const {
    // Dev/support override, like GT2_VK_RENDERPASS: try a smaller cache (MiB) on real hardware without changing the
    // settings; 0 keeps the cache off.
    if (const char* forced = std::getenv("GT2_DECODED_CACHE_MIB")) {
        const int mib = std::max(0, std::atoi(forced));
        return std::min<uint32_t>(uint32_t(mib) * 8 / 5, DecodedTextureCache::kLayers); // 0.625 MiB per layer
    }
    uint64_t used = 0, budget = 0;
    if (!DeviceMemory(used, budget) || !budget) return DecodedTextureCache::kLayers; // no budget: keep the full cache
    const uint64_t available = budget > used ? budget - used : 0;
    return available ? gt2view::RecommendedDecodedCacheLayers(available, extent_.height) : 0;
}

void VkSceneRenderer::SampleDeviceMemory() {
    uint64_t used = 0, budget = 0;
    if (!DeviceMemory(used, budget)) return;
    peakDeviceBytes_ = std::max(peakDeviceBytes_, used);
    deviceBudgetBytes_ = budget ? budget : deviceBudgetBytes_;
    // A device can start above the floor and still be pushed past its budget by MSAA, resolution, HD media or GT4
    // models. Say so in the log before the allocation fails, with the settings that move the number.
    if (deviceBudgetBytes_ && !memoryPressure_ && peakDeviceBytes_ * 4 > deviceBudgetBytes_ * 3) {
        memoryPressure_ = true;
        std::printf("graphics: memory pressure: %.0f MiB of %.0f MiB budget used at peak; lower MSAA, Resolution, "
                    "HD media or GT4 models if it stutters or fails\n",
                    double(peakDeviceBytes_) / (1024 * 1024), double(deviceBudgetBytes_) / (1024 * 1024));
    }
}

// Grows the external RGBA8 store to cover `texels`. The store's addresses are absolute, so the first GT4/native model
// upload reaches its range's base and the buffer grows to there; a PS1-only install never allocates the full size.
void VkSceneRenderer::EnsureExternalCapacity(uint32_t texels) {
    if (texels <= externalCapacity_) return;
    constexpr uint32_t chunk = 1u << 20; // 1 M texels = 4 MiB
    uint32_t capacity = (texels + chunk - 1) & ~(chunk - 1);
    if (capacity > kExternalTexels) capacity = kExternalTexels;
    vkDeviceWaitIdle(device_);
    Buffer grown = CreateBuffer(size_t(capacity) * sizeof(uint32_t), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT);
    if (externalBuffer_.mapped && externalBuffer_.size)
        std::memcpy(grown.mapped, externalBuffer_.mapped, static_cast<size_t>(externalBuffer_.size));
    const VkDeviceSize bankBytes = VkDeviceSize(kExternalBankTexels) * sizeof(uint32_t);
    const VkDescriptorBufferInfo ranges[2] = {
        {grown.buffer, 0, std::min(grown.size, bankBytes)},
        {grown.buffer, grown.size > bankBytes ? bankBytes : 0,
         grown.size > bankBytes ? grown.size - bankBytes : grown.size}};
    VkWriteDescriptorSet writes[2]{};
    for (uint32_t i = 0; i < 2; ++i) {
        writes[i].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        writes[i].dstBinding = i == 0 ? 1 : 16;
        writes[i].descriptorCount = 1;
        writes[i].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
        writes[i].pBufferInfo = &ranges[i];
    }
    for (VkDescriptorSet set : {descSet_, mirrorSourceSet_}) {
        for (auto& write : writes) write.dstSet = set;
        vkUpdateDescriptorSets(device_, 2, writes, 0, nullptr);
    }
    DestroyBuffer(externalBuffer_);
    externalBuffer_ = grown;
    externalCapacity_ = capacity;
    std::printf("graphics: external texture store %u MiB\n", capacity * 4 / (1024 * 1024));
}

void VkSceneRenderer::CreateSwapchain() {
    VkSurfaceCapabilitiesKHR caps;
    Check(vkGetPhysicalDeviceSurfaceCapabilitiesKHR(physical_, surface_, &caps), "surface capabilities");
    surfaceExtent_ = caps.currentExtent;
    extentFromWindow_ = surfaceExtent_.width == 0xFFFFFFFFu;
    if (extentFromWindow_) context_.WindowExtent(surfaceExtent_);
    if (surfaceExtent_.width == 0 || surfaceExtent_.height == 0) return; // minimized
    // A fixed output renders the swapchain (and so the whole frame) below the window; Vulkan 1.1 scales it up in the
    // presentation engine, like a TV compositor scaling a 720p buffer to the panel. No display-mode switch.
    extent_ = surfaceExtent_;
    if (options_.outputHeight && options_.outputHeight < surfaceExtent_.height) {
        uint32_t height = std::clamp(options_.outputHeight, caps.minImageExtent.height, caps.maxImageExtent.height);
        height = std::min(height, surfaceExtent_.height);
        uint32_t width = uint32_t((uint64_t(surfaceExtent_.width) * height + surfaceExtent_.height / 2) / surfaceExtent_.height);
        width = std::clamp(width, caps.minImageExtent.width, caps.maxImageExtent.width);
        extent_ = {width, height};
    }

    uint32_t fn = 0;
    Check(vkGetPhysicalDeviceSurfaceFormatsKHR(physical_, surface_, &fn, nullptr), "surface formats");
    std::vector<VkSurfaceFormatKHR> formats(fn);
    Check(vkGetPhysicalDeviceSurfaceFormatsKHR(physical_, surface_, &fn, formats.data()), "surface formats");
    formats.resize(fn);
    const VkSurfaceFormatKHR chosen = ChooseDisplaySurfaceFormat(formats);
    colorFormat_ = chosen.format;

    VkSwapchainCreateInfoKHR sci{VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR};
    sci.surface = surface_;
    VkPhysicalDeviceProperties properties;
    vkGetPhysicalDeviceProperties(physical_, &properties);
    const uint32_t preferredImages = properties.vendorID == 0x106bu ? 3u : 2u;
    sci.minImageCount = std::max(caps.minImageCount, preferredImages);
    if (caps.maxImageCount) sci.minImageCount = std::min(sci.minImageCount, caps.maxImageCount);
    sci.imageFormat = chosen.format;
    sci.imageColorSpace = chosen.colorSpace;
    sci.imageExtent = extent_;
    sci.imageArrayLayers = 1;
    sci.imageUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
    // The scene target is blitted into the swapchain image (RenderOptions); harmless for the direct path.
    if (caps.supportedUsageFlags & VK_IMAGE_USAGE_TRANSFER_DST_BIT) sci.imageUsage |= VK_IMAGE_USAGE_TRANSFER_DST_BIT;
    sci.imageSharingMode = VK_SHARING_MODE_EXCLUSIVE;
    sci.preTransform = caps.currentTransform;
    sci.compositeAlpha = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR;
    // vsync: FIFO (the display's refresh); off: IMMEDIATE (no wait for the compositor; may tear) or MAILBOX.
    presentMode_ = VK_PRESENT_MODE_FIFO_KHR;
    if (!options_.vsync) {
        uint32_t pn = 0;
        vkGetPhysicalDeviceSurfacePresentModesKHR(physical_, surface_, &pn, nullptr);
        std::vector<VkPresentModeKHR> modes(pn);
        vkGetPhysicalDeviceSurfacePresentModesKHR(physical_, surface_, &pn, modes.data());
        for (VkPresentModeKHR m : {VK_PRESENT_MODE_IMMEDIATE_KHR, VK_PRESENT_MODE_MAILBOX_KHR})
            if (presentMode_ == VK_PRESENT_MODE_FIFO_KHR && std::find(modes.begin(), modes.end(), m) != modes.end()) presentMode_ = m;
    }
    sci.presentMode = presentMode_;
    // Without vsync the compositor may hold two images (shown + queued): more images keep the acquire from waiting for it.
    if (presentMode_ != VK_PRESENT_MODE_FIFO_KHR) sci.minImageCount = std::max(sci.minImageCount, std::min(4u, caps.maxImageCount ? caps.maxImageCount : 4u));
    {
        VkFormatProperties fp;
        vkGetPhysicalDeviceFormatProperties(physical_, colorFormat_, &fp);
        const VkFormatFeatureFlags need = VK_FORMAT_FEATURE_BLIT_SRC_BIT | VK_FORMAT_FEATURE_BLIT_DST_BIT | VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT;
        blitLinear_ = (fp.optimalTilingFeatures & need) == need;
    }
    sci.clipped = VK_TRUE;
    VkResult created = vkCreateSwapchainKHR(device_, &sci, nullptr, &swapchain_);
    if (created != VK_SUCCESS && (extent_.width != surfaceExtent_.width || extent_.height != surfaceExtent_.height)) {
        // Some WSI implementations refuse an extent different from the surface: keep the game running at full size.
        std::printf("graphics: the driver rejected a %ux%u output, using the surface %ux%u\n",
                    extent_.width, extent_.height, surfaceExtent_.width, surfaceExtent_.height);
        extent_ = surfaceExtent_;
        sci.imageExtent = extent_;
        created = vkCreateSwapchainKHR(device_, &sci, nullptr, &swapchain_);
    }
    Check(created, "vkCreateSwapchainKHR");
    std::printf("graphics: swapchain %ux%u (surface %ux%u), format %d, colorspace %d, present %d, requested images %u\n",
        extent_.width, extent_.height, surfaceExtent_.width, surfaceExtent_.height, int(chosen.format), int(chosen.colorSpace), int(presentMode_), sci.minImageCount);

    uint32_t n = 0;
    vkGetSwapchainImagesKHR(device_, swapchain_, &n, nullptr);
    images_.resize(n);
    // Reacquiring this image guarantees that presentation consumed its previous signal.
    rendered_.resize(n, VK_NULL_HANDLE);
    VkSemaphoreCreateInfo semaphoreInfo{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
    for (auto& semaphore : rendered_)
        Check(vkCreateSemaphore(device_, &semaphoreInfo, nullptr, &semaphore), "vkCreateSemaphore(present)");
    vkGetSwapchainImagesKHR(device_, swapchain_, &n, images_.data());
    views_.resize(n);
    for (uint32_t i = 0; i < n; i++) {
        VkImageViewCreateInfo vci{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
        vci.image = images_[i];
        vci.viewType = VK_IMAGE_VIEW_TYPE_2D;
        vci.format = colorFormat_;
        vci.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
        Check(vkCreateImageView(device_, &vci, nullptr, &views_[i]), "vkCreateImageView");
    }

    VkImageCreateInfo ici{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
    ici.imageType = VK_IMAGE_TYPE_2D;
    ici.format = kDepthFormat;
    ici.extent = {extent_.width, extent_.height, 1};
    ici.mipLevels = 1;
    ici.arrayLayers = 1;
    ici.samples = VK_SAMPLE_COUNT_1_BIT;
    ici.usage = VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT;
    Check(vkCreateImage(device_, &ici, nullptr, &depthImage_), "vkCreateImage(depth)");
    VkMemoryRequirements req;
    vkGetImageMemoryRequirements(device_, depthImage_, &req);
    VkMemoryAllocateInfo mai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
    mai.allocationSize = req.size;
    mai.memoryTypeIndex = FindMemoryType(req.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
    Check(vkAllocateMemory(device_, &mai, nullptr, &depthMemory_), "vkAllocateMemory(depth)");
    Check(vkBindImageMemory(device_, depthImage_, depthMemory_, 0), "vkBindImageMemory");
    VkImageViewCreateInfo dvi{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
    dvi.image = depthImage_;
    dvi.viewType = VK_IMAGE_VIEW_TYPE_2D;
    dvi.format = kDepthFormat;
    dvi.subresourceRange = {VK_IMAGE_ASPECT_DEPTH_BIT, 0, 1, 0, 1};
    Check(vkCreateImageView(device_, &dvi, nullptr, &depthView_), "vkCreateImageView(depth)");
    CreateSceneTargets();
}

// The XR path (docs/research/vr_port_plan.md): one colour image instead of a window swapchain. Everything else -
// the pipelines, the scene targets of the graphics options, the screenshots - works exactly as on the window, because
// the frame is recorded through the same RenderTarget; Draw leaves the image in TRANSFER_SRC_OPTIMAL so that the
// session can copy it into the compositor's quad swapchain image.
void VkSceneRenderer::CreateOffscreen(VkExtent2D extent, VkFormat format) {
    extent_ = extent;
    colorFormat_ = format;
    offscreenTarget_ = CreateImage(extent_, colorFormat_,
                                   VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT,
                                   VK_SAMPLE_COUNT_1_BIT, VK_IMAGE_ASPECT_COLOR_BIT);
    images_.assign(1, offscreenTarget_.image);
    views_.assign(1, offscreenTarget_.view);
    const Image depth = CreateImage(extent_, kDepthFormat, VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT, VK_SAMPLE_COUNT_1_BIT, VK_IMAGE_ASPECT_DEPTH_BIT);
    depthImage_ = depth.image;
    depthMemory_ = depth.memory;
    depthView_ = depth.view;
    VkFormatProperties fp;
    vkGetPhysicalDeviceFormatProperties(physical_, colorFormat_, &fp);
    const VkFormatFeatureFlags need = VK_FORMAT_FEATURE_BLIT_SRC_BIT | VK_FORMAT_FEATURE_BLIT_DST_BIT | VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT;
    blitLinear_ = (fp.optimalTilingFeatures & need) == need;
    CreateSceneTargets();
}

void VkSceneRenderer::WaitFrame() {
    if (device_ && fence_) Check(vkWaitForFences(device_, 1, &fence_, VK_TRUE, UINT64_MAX), "vkWaitForFences");
    if (gpuQueryPending_) {
        uint64_t ticks[6]{};
        if (vkGetQueryPoolResults(device_, gpuQueries_, 0, 6, sizeof(ticks), ticks, sizeof(uint64_t), VK_QUERY_RESULT_64_BIT) == VK_SUCCESS) {
            const uint64_t mask = timestampBits_ >= 64 ? ~uint64_t(0) : (uint64_t(1) << timestampBits_) - 1;
            gpuMs_ = double((ticks[1] - ticks[0]) & mask) * timestampNs_ / 1e6;
            environmentGpuMs_=double((ticks[3]-ticks[2]) & mask)*timestampNs_/1e6;
            mirrorGpuMs_=double((ticks[5]-ticks[4]) & mask)*timestampNs_/1e6;
        }
        gpuQueryPending_ = false;
    }
}

VkSampleCountFlagBits VkSceneRenderer::ClampSamples(uint32_t requested) const {
    if (!physical_ || requested <= 1) return VK_SAMPLE_COUNT_1_BIT;
    VkPhysicalDeviceProperties props;
    vkGetPhysicalDeviceProperties(physical_, &props);
    const VkSampleCountFlags ok = props.limits.framebufferColorSampleCounts & props.limits.framebufferDepthSampleCounts;
    for (uint32_t n = 8; n >= 2; n >>= 1)
        if (n <= requested && (ok & n)) return VkSampleCountFlagBits(n);
    return VK_SAMPLE_COUNT_1_BIT;
}

VkSceneRenderer::Image VkSceneRenderer::CreateImage(VkExtent2D extent, VkFormat format, VkImageUsageFlags usage, VkSampleCountFlagBits samples,
                                                    VkImageAspectFlags aspect, uint32_t layers, uint32_t mipLevels,bool cube) {
    Image img;
    img.layers = layers; img.mipLevels = mipLevels;
    VkImageCreateInfo ici{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
    ici.imageType = VK_IMAGE_TYPE_2D;
    ici.flags=cube?VK_IMAGE_CREATE_CUBE_COMPATIBLE_BIT:0;
    ici.format = format;
    ici.extent = {extent.width, extent.height, 1};
    ici.mipLevels = mipLevels;
    ici.arrayLayers = layers;
    ici.samples = samples;
    ici.usage = usage;
    Check(vkCreateImage(device_, &ici, nullptr, &img.image), "vkCreateImage(scene)");
    VkMemoryRequirements req;
    vkGetImageMemoryRequirements(device_, img.image, &req);
    VkMemoryAllocateInfo mai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
    mai.allocationSize = req.size;
    mai.memoryTypeIndex = FindMemoryType(req.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
    if (usage & VK_IMAGE_USAGE_TRANSIENT_ATTACHMENT_BIT) {
        VkPhysicalDeviceMemoryProperties mp; vkGetPhysicalDeviceMemoryProperties(physical_, &mp);
        for (uint32_t i = 0; i < mp.memoryTypeCount; ++i)
            if ((req.memoryTypeBits & (1u << i)) && (mp.memoryTypes[i].propertyFlags & VK_MEMORY_PROPERTY_LAZILY_ALLOCATED_BIT)) {
                mai.memoryTypeIndex = i; break;
            }
    }
    Check(vkAllocateMemory(device_, &mai, nullptr, &img.memory), "vkAllocateMemory(scene)");
    Check(vkBindImageMemory(device_, img.image, img.memory, 0), "vkBindImageMemory(scene)");
    img.allocated = req.size;
    allocatedBytes_ += req.size;
    ReportAllocation();
    VkImageViewCreateInfo vci{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
    vci.image = img.image;
    vci.viewType = cube?VK_IMAGE_VIEW_TYPE_CUBE:layers > 1 ? VK_IMAGE_VIEW_TYPE_2D_ARRAY : VK_IMAGE_VIEW_TYPE_2D;
    vci.format = format;
    vci.subresourceRange = {aspect, 0, mipLevels, 0, layers};
    Check(vkCreateImageView(device_, &vci, nullptr, &img.view), "vkCreateImageView(scene)");
    if (layers > 1) // one view per eye: the two-pass stereo path renders into each array layer on its own
        for (uint32_t l = 0; l < layers && l < 6; l++) {
            vci.viewType = VK_IMAGE_VIEW_TYPE_2D;
            vci.subresourceRange = {aspect, 0, 1, l, 1};
            Check(vkCreateImageView(device_, &vci, nullptr, &img.layer[l]), "vkCreateImageView(eye)");
        }
    return img;
}

void VkSceneRenderer::DestroyImage(Image& img) {
    DestroyFramebuffers(); // a cached framebuffer keeps these views alive
    for (VkImageView& v : img.layer)
        if (v) vkDestroyImageView(device_, v, nullptr);
    if (img.view) vkDestroyImageView(device_, img.view, nullptr);
    if (img.image && img.ownsImage) vkDestroyImage(device_, img.image, nullptr);
    if (img.memory) { allocatedBytes_ -= img.allocated; vkFreeMemory(device_, img.memory, nullptr); }
    img = {};
}

void VkSceneRenderer::CreateSceneTargets() {
    DestroySceneTargets();
    DestroyImage(mirrorMsaa_);
    DestroyImage(mirrorMsaaDepth_);
    const VkSampleCountFlagBits samples = ClampSamples(options_.msaa);
    const float scale = std::clamp(options_.sceneScale, 0.25f, 4.0f);
    // The availability probe answers from the device: a depth format is not core-guaranteed to be sampleable
    // at every usage / sample count. It runs only while the option is on; when false the effect is inert and the
    // direct path is kept. The scene depth carries SAMPLED usage only then, so the option off allocates nothing.
    dofAvailable_ = options_.depthOfField && SampleableDepth(samples);
    const bool dofDepth = options_.depthOfField && dofAvailable_;
    // The direct path: everything into the swapchain image. Edge smoothing, bloom and depth of field force the
    // offscreen scene target instead so the composite pass has something to sample.
    if (!options_.sceneWidth && !options_.sceneHeight && scale == 1.0f && samples == VK_SAMPLE_COUNT_1_BIT && !options_.edgeSmoothing && !options_.bloom &&
        !dofDepth) return;
    if (extent_.width == 0 || extent_.height == 0) return;
    if (samples != VK_SAMPLE_COUNT_1_BIT) {
        mirrorMsaa_ = CreateImage(kMirrorExtent, colorFormat_, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT, samples, VK_IMAGE_ASPECT_COLOR_BIT);
        mirrorMsaaDepth_ = CreateImage(kMirrorExtent, kDepthFormat, VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT, samples, VK_IMAGE_ASPECT_DEPTH_BIT);
    }
    sceneExtent_ = {std::max(1u, uint32_t(std::lround(float(extent_.width) * scale))), std::max(1u, uint32_t(std::lround(float(extent_.height) * scale)))};
    if (options_.sceneWidth && options_.sceneHeight) sceneExtent_ = {options_.sceneWidth, options_.sceneHeight};
    sceneColor_ = CreateImage(sceneExtent_, colorFormat_, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_SAMPLED_BIT, VK_SAMPLE_COUNT_1_BIT,
                              VK_IMAGE_ASPECT_COLOR_BIT);
    if (samples != VK_SAMPLE_COUNT_1_BIT)
        sceneMsaa_ = CreateImage(sceneExtent_, colorFormat_, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT, samples, VK_IMAGE_ASPECT_COLOR_BIT);
    sceneDepth_ = CreateImage(sceneExtent_, kDepthFormat,
                              VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT | (dofDepth ? VK_IMAGE_USAGE_SAMPLED_BIT : 0),
                              samples, VK_IMAGE_ASPECT_DEPTH_BIT);
    // The bloom chain's half-res pair (bloom.frag): recreated with the scene targets, whose sets
    // WriteBloomBindings pins to these views.
    bloomExtent_ = {std::max(1u, sceneExtent_.width / 2), std::max(1u, sceneExtent_.height / 2)};
    const VkImageUsageFlags bloomUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
    bloomA_ = CreateImage(bloomExtent_, colorFormat_, bloomUsage, VK_SAMPLE_COUNT_1_BIT, VK_IMAGE_ASPECT_COLOR_BIT);
    bloomB_ = CreateImage(bloomExtent_, colorFormat_, bloomUsage, VK_SAMPLE_COUNT_1_BIT, VK_IMAGE_ASPECT_COLOR_BIT);
    WriteBloomBindings();
    dofBlur_ = dofDepth ? CreateImage(bloomExtent_, colorFormat_, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
                                      VK_SAMPLE_COUNT_1_BIT, VK_IMAGE_ASPECT_COLOR_BIT) : Image{};
    if (dofDepth) WriteDofBindings();
    if (samples != msaaSamples_) {
        DestroyPipelineSet(msaaPipelines_);
    DestroyPipelineSet(msaaModelPipelines_);DestroyPipelineSet(msaaModelCullPipelines_);
        msaaSamples_ = samples;
        if (samples != VK_SAMPLE_COUNT_1_BIT) {
            CreatePipelineSet(samples, msaaPipelines_);
            CreatePipelineSet(samples,msaaModelPipelines_,false,0,false,false,true);
            CreatePipelineSet(samples,msaaAuthoredPipelines_,false,0,false,false,true,false,false,false,false,false,true);
            CreatePipelineSet(samples,msaaModelCullPipelines_,false,0,false,false,true,false,true);
        }
    }
    sceneTargets_ = true;
}

void VkSceneRenderer::DestroySceneTargets() {
    DestroyImage(sceneColor_);
    DestroyImage(sceneMsaa_);
    DestroyImage(sceneDepth_);
    DestroyImage(bloomA_);
    DestroyImage(bloomB_);
    DestroyImage(dofBlur_);
    compositeSceneView_ = VK_NULL_HANDLE; // the composite's descriptors follow the scene and bloom views
    compositeDofView_ = VK_NULL_HANDLE;
    sceneTargets_ = false;
}

void VkSceneRenderer::SetOptions(const RenderOptions& options) {
    if (options == options_) return;
    const bool targetsChanged = options.sceneWidth != options_.sceneWidth || options.sceneHeight != options_.sceneHeight ||
        options.sceneScale != options_.sceneScale || ClampSamples(options.msaa) != ClampSamples(options_.msaa) ||
        options.edgeSmoothing != options_.edgeSmoothing || options.bloom != options_.bloom ||
        options.depthOfField != options_.depthOfField; // changes the CreateSceneTargets direct-path rule / bindings
    const bool presentChanged = options.vsync != options_.vsync && !offscreen_; // no presentation of our own in the XR path
    const bool outputChanged = options.outputHeight != options_.outputHeight && !offscreen_;
    if (targetsChanged || presentChanged || outputChanged) vkDeviceWaitIdle(device_);
    options_ = options;
    if (presentChanged || outputChanged) {
        DestroySwapchain(); // recreated with the new present mode / output size by the next Draw
        return;
    }
    if (targetsChanged && (swapchain_ || offscreen_)) CreateSceneTargets();
    // The stereo target carries its own MSAA images and pipelines: rebuild them when the sample count changed.
    if (stereoReady_ && ClampSamples(options_.msaa) != stereoSamples_) CreateStereoTarget(stereoExtent_, stereoFormat_, stereoMultiview_);
}

void VkSceneRenderer::DestroySwapchain() {
    DestroyFramebuffers(); // views_ / depthView_ are about to go away
    DestroySceneTargets();
    if (offscreen_) DestroyImage(offscreenTarget_); // views_[0] is its view
    else
        for (VkImageView v : views_) vkDestroyImageView(device_, v, nullptr);
    views_.clear();
    for (auto semaphore : rendered_) vkDestroySemaphore(device_, semaphore, nullptr);
    rendered_.clear();
    images_.clear();
    if (depthView_) vkDestroyImageView(device_, depthView_, nullptr);
    if (depthImage_) vkDestroyImage(device_, depthImage_, nullptr);
    if (depthMemory_) vkFreeMemory(device_, depthMemory_, nullptr);
    depthView_ = VK_NULL_HANDLE;
    depthImage_ = VK_NULL_HANDLE;
    depthMemory_ = VK_NULL_HANDLE;
    if (swapchain_) vkDestroySwapchainKHR(device_, swapchain_, nullptr);
    swapchain_ = VK_NULL_HANDLE;
}

void VkSceneRenderer::CreatePipeline() {
    // Binding 0: the PS1 VRAM words; binding 1: the external RGBA8 texture store (kExternalTexture); binding 2: the
    // two eyes of a stereo frame (only scene_stereo.vert reads it, the desktop shaders ignore it); binding 15: the
    // course glare array (scene_course.frag); binding 16: the external high bank; binding 17: the distance fade
    // uniform (distance_fade.glsl).
    VkDescriptorSetLayoutBinding bindings[18]{};
    for (uint32_t i = 0; i < 2; i++) {
        bindings[i].binding = i;
        bindings[i].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
        bindings[i].descriptorCount = 1;
        bindings[i].stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;
    }
    bindings[2].binding = 2;
    bindings[2].descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
    bindings[2].descriptorCount = 1;
    bindings[2].stageFlags = VK_SHADER_STAGE_VERTEX_BIT;
    VkDescriptorSetLayoutCreateInfo lci{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
    bindings[3] = {3, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr};
    bindings[4] = {4, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_VERTEX_BIT, nullptr};
    bindings[5] = {5, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr};
    bindings[6] = {6, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr};
    bindings[7] = {7, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr};
    bindings[8] = {8, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr};
    bindings[9] = {9, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr};
    bindings[10]={10,VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,1,VK_SHADER_STAGE_VERTEX_BIT,nullptr};
    bindings[11]={11,VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,1,VK_SHADER_STAGE_VERTEX_BIT|VK_SHADER_STAGE_FRAGMENT_BIT,nullptr};
    bindings[12]={12,VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,1,VK_SHADER_STAGE_FRAGMENT_BIT,nullptr};
    bindings[13]={13,VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER,1,VK_SHADER_STAGE_VERTEX_BIT|VK_SHADER_STAGE_FRAGMENT_BIT,nullptr};
    bindings[14]={14,VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,1,VK_SHADER_STAGE_FRAGMENT_BIT,nullptr};
    bindings[15]={15,VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,1,VK_SHADER_STAGE_FRAGMENT_BIT,nullptr};
    bindings[16]={16,VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,1,VK_SHADER_STAGE_FRAGMENT_BIT,nullptr};
    bindings[17]={17,VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER,1,VK_SHADER_STAGE_FRAGMENT_BIT,nullptr};
    lci.bindingCount = 18;
    lci.pBindings = bindings;
    Check(vkCreateDescriptorSetLayout(device_, &lci, nullptr, &setLayout_), "vkCreateDescriptorSetLayout");

    // Exact-fit accounting, zero slack (the next binding fails at startup): each of the two scene sets spends
    // 9 samplers + 3 UBOs + 6 storage buffers of its 18 bindings, the composite's 3 samplers, the three bloom
    // passes' 2 samplers each and the depth of field pass's 2 fill the rest -> 29 samplers, 6 UBOs, 12 storage
    // buffers, 7 sets.
    // Seven sets: the two main ones, the composite's, the three bloom passes' and the depth of field pass's.
    const VkDescriptorPoolSize poolSizes[3] = {{VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 12}, {VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 6}, {VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 29}};
    VkDescriptorPoolCreateInfo dpi{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
    dpi.maxSets = 7;
    dpi.poolSizeCount = 3;
    dpi.pPoolSizes = poolSizes;
    Check(vkCreateDescriptorPool(device_, &dpi, nullptr, &descPool_), "vkCreateDescriptorPool");
    VkDescriptorSetAllocateInfo dai{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
    dai.descriptorPool = descPool_;
    dai.descriptorSetCount = 1;
    dai.pSetLayouts = &setLayout_;
    Check(vkAllocateDescriptorSets(device_, &dai, &descSet_), "vkAllocateDescriptorSets");
    Check(vkAllocateDescriptorSets(device_, &dai, &mirrorSourceSet_), "vkAllocateDescriptorSets(mirror)");
    const VkDescriptorBufferInfo dbi[3] = {{textureBuffer_.buffer, 0, VK_WHOLE_SIZE}, {externalBuffer_.buffer, 0, std::min(externalBuffer_.size, VkDeviceSize(kExternalBankTexels)*sizeof(uint32_t))},
                                           {viewBuffer_.buffer, 0, VK_WHOLE_SIZE}};
    VkWriteDescriptorSet writes[18]{};
    for (uint32_t i = 0; i < 3; i++) {
        writes[i].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        writes[i].dstSet = descSet_;
        writes[i].dstBinding = i;
        writes[i].descriptorCount = 1;
        writes[i].descriptorType = i < 2 ? VK_DESCRIPTOR_TYPE_STORAGE_BUFFER : VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
        writes[i].pBufferInfo = &dbi[i];
    }
    const VkDescriptorImageInfo decodedInfo{decodedSampler_, decodedImage_.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
    const VkDescriptorBufferInfo tableInfo{decodedTable_.buffer, 0, VK_WHOLE_SIZE};
    writes[3] = writes[0]; writes[3].dstBinding = 3; writes[3].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER; writes[3].pBufferInfo = nullptr; writes[3].pImageInfo = &decodedInfo;
    writes[4] = writes[1]; writes[4].dstBinding = 4; writes[4].pBufferInfo = &tableInfo;
    const VkDescriptorImageInfo handInfo{decodedSampler_, handImage_.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
    writes[5] = writes[3]; writes[5].dstBinding = 5; writes[5].pImageInfo = &handInfo;
    const VkDescriptorImageInfo mirrorInfo{decodedSampler_, mirrorColor_.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
    writes[6] = writes[3]; writes[6].dstBinding = 6; writes[6].pImageInfo = &mirrorInfo;
    const VkDescriptorImageInfo modelInfo{decodedSampler_,modelImage_.view,VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
    writes[7]=writes[3];writes[7].dstBinding=7;writes[7].pImageInfo=&modelInfo;
    const VkDescriptorImageInfo studioInfo{decodedSampler_,paintStudio_.view,VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
    const VkDescriptorImageInfo courseInfo{decodedSampler_,paintCourse_.view,VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
    writes[8]=writes[3];writes[8].dstBinding=8;writes[8].pImageInfo=&studioInfo;
    writes[9]=writes[3];writes[9].dstBinding=9;writes[9].pImageInfo=&courseInfo;
    const VkDescriptorBufferInfo nativeVertices{nativeVertexBuffer_.buffer,0,VK_WHOLE_SIZE},nativeMaterials{nativeMaterialBuffer_.buffer,0,VK_WHOLE_SIZE};
    writes[10]=writes[4];writes[10].dstBinding=10;writes[10].pBufferInfo=&nativeVertices;
    writes[11]=writes[4];writes[11].dstBinding=11;writes[11].pBufferInfo=&nativeMaterials;
    const VkDescriptorImageInfo nativeEnvInfo{decodedSampler_,nativeEnvironment_.view,VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
    const VkDescriptorBufferInfo nativeViewsInfo{nativeEnvironmentViews_.buffer,0,VK_WHOLE_SIZE};
    writes[12]=writes[3];writes[12].dstBinding=12;writes[12].pImageInfo=&nativeEnvInfo;
    writes[13]=writes[2];writes[13].dstBinding=13;writes[13].pBufferInfo=&nativeViewsInfo;
    const VkDescriptorImageInfo generatedInfo{decodedSampler_,generatedImage_.view,VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
    writes[14]=writes[3];writes[14].dstBinding=14;writes[14].pImageInfo=&generatedInfo;
    const VkDescriptorImageInfo glareInfo{decodedSampler_,courseGlareImage_.view,VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
    writes[15]=writes[3];writes[15].dstBinding=15;writes[15].pImageInfo=&glareInfo;
    const VkDeviceSize bankBytes = VkDeviceSize(kExternalBankTexels) * sizeof(uint32_t);
    const VkDescriptorBufferInfo externalHigh{externalBuffer_.buffer,
        externalBuffer_.size > bankBytes ? bankBytes : 0,
        externalBuffer_.size > bankBytes ? externalBuffer_.size - bankBytes : externalBuffer_.size};
    const VkDescriptorBufferInfo fadeInfo{fadeBuffer_.buffer,0,VK_WHOLE_SIZE};
    writes[17]=writes[2];writes[17].dstBinding=17;writes[17].pBufferInfo=&fadeInfo;
    writes[16]=writes[1];writes[16].dstBinding=16;writes[16].pBufferInfo=&externalHigh;
    vkUpdateDescriptorSets(device_, 18, writes, 0, nullptr);
    // The source pass must not bind its own color attachment for sampling.
    for (auto& write : writes) write.dstSet = mirrorSourceSet_;
    writes[6].pImageInfo = &handInfo;
    writes[9].pImageInfo = &studioInfo;
    // Mirror cars keep their native GT4 materials, including the car environment cube.
    writes[12].pImageInfo = &nativeEnvInfo;
    writes[15].pImageInfo = &decodedInfo;
    vkUpdateDescriptorSets(device_, 18, writes, 0, nullptr);

    VkPushConstantRange pcr{VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(FrameParams)};
    VkPipelineLayoutCreateInfo pli{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
    pli.setLayoutCount = 1;
    pli.pSetLayouts = &setLayout_;
    pli.pushConstantRangeCount = 1;
    pli.pPushConstantRanges = &pcr;
    Check(vkCreatePipelineLayout(device_, &pli, nullptr, &pipelineLayout_), "vkCreatePipelineLayout");
    CreatePipelineSet(VK_SAMPLE_COUNT_1_BIT, pipelines_);
    CreatePipelineSet(VK_SAMPLE_COUNT_1_BIT, modelPipelines_, false, 0, false, false, true);
    CreatePipelineSet(VK_SAMPLE_COUNT_1_BIT,authoredPipelines_,false,0,false,false,true,false,false,false,false,false,true);
    CreatePipelineSet(VK_SAMPLE_COUNT_1_BIT,modelCullPipelines_,false,0,false,false,true,false,true);
    CreatePipelineSet(VK_SAMPLE_COUNT_1_BIT, uiPipelines_, false, 0, false, false, false, true);
    // Keep the menu shader and track capture shaders independent.
    CreatePipelineSet(VK_SAMPLE_COUNT_1_BIT, cachedMenuPipelines_, false, 0, true);
    CreatePipelineSet(VK_SAMPLE_COUNT_1_BIT,environmentPipelines_,false,0,true,false,false,false,false,true);
    CreateCompositePipeline();
    CreateBloomPipeline();
    CreateDofPipeline();
}

// The edge-smoothing composite (composite.frag): its own descriptor set layout (one combined image sampler for
// the scene colour, one for the bloom source and one for the depth of field source) and pipeline layout with the
// `Post` push block. The fullscreen triangle has no vertex input and the depth test/write stay off.
void VkSceneRenderer::CreateCompositePipeline() {
    VkDescriptorSetLayoutBinding bindings[3]{};
    for (uint32_t i = 0; i < 3; i++) {
        bindings[i].binding = i;
        bindings[i].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        bindings[i].descriptorCount = 1;
        bindings[i].stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;
    }
    VkDescriptorSetLayoutCreateInfo lci{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
    lci.bindingCount = 3;
    lci.pBindings = bindings;
    Check(vkCreateDescriptorSetLayout(device_, &lci, nullptr, &compositeSetLayout_), "vkCreateDescriptorSetLayout(composite)");
    VkPushConstantRange pcr{VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(PostParams)};
    VkPipelineLayoutCreateInfo pli{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
    pli.setLayoutCount = 1;
    pli.pSetLayouts = &compositeSetLayout_;
    pli.pushConstantRangeCount = 1;
    pli.pPushConstantRanges = &pcr;
    Check(vkCreatePipelineLayout(device_, &pli, nullptr, &compositePipelineLayout_), "vkCreatePipelineLayout(composite)");
    VkDescriptorSetAllocateInfo dai{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
    dai.descriptorPool = descPool_;
    dai.descriptorSetCount = 1;
    dai.pSetLayouts = &compositeSetLayout_;
    Check(vkAllocateDescriptorSets(device_, &dai, &compositeSet_), "vkAllocateDescriptorSets(composite)");

    auto makeModule = [&](const uint32_t* code, size_t bytes) {
        VkShaderModuleCreateInfo smi{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
        smi.codeSize = bytes;
        smi.pCode = code;
        VkShaderModule module;
        Check(vkCreateShaderModule(device_, &smi, nullptr, &module), "vkCreateShaderModule(composite)");
        return module;
    };
    const VkShaderModule vs = makeModule(kCompositeVertSpv, sizeof(kCompositeVertSpv));
    const VkShaderModule fs = makeModule(kCompositeFragSpv, sizeof(kCompositeFragSpv));
    VkPipelineShaderStageCreateInfo stages[2] = {{VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO},
                                                 {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO}};
    stages[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
    stages[0].module = vs;
    stages[0].pName = "main";
    stages[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
    stages[1].module = fs;
    stages[1].pName = "main";
    VkPipelineVertexInputStateCreateInfo vin{VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
    VkPipelineInputAssemblyStateCreateInfo ia{VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};
    ia.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    VkPipelineViewportStateCreateInfo vp{VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};
    vp.viewportCount = 1;
    vp.scissorCount = 1;
    VkPipelineRasterizationStateCreateInfo rs{VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
    rs.polygonMode = VK_POLYGON_MODE_FILL;
    rs.cullMode = VK_CULL_MODE_NONE;
    rs.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE;
    rs.lineWidth = 1.0f;
    VkPipelineMultisampleStateCreateInfo ms{VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
    ms.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
    VkPipelineDepthStencilStateCreateInfo ds{VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO};
    VkPipelineColorBlendAttachmentState cba{};
    cba.colorWriteMask = 0xF;
    VkPipelineColorBlendStateCreateInfo cb{VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
    cb.attachmentCount = 1;
    cb.pAttachments = &cba;
    VkDynamicState dynStates[] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
    VkPipelineDynamicStateCreateInfo dyn{VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO};
    dyn.dynamicStateCount = 2;
    dyn.pDynamicStates = dynStates;
    VkPipelineRenderingCreateInfo rendering{VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO};
    rendering.colorAttachmentCount = 1;
    rendering.pColorAttachmentFormats = &colorFormat_;
    rendering.depthAttachmentFormat = kDepthFormat;
    VkGraphicsPipelineCreateInfo gpi{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO};
    if (!useDynamicRendering_)
        gpi.renderPass = GetRenderPass(colorFormat_, VK_SAMPLE_COUNT_1_BIT, false, 0, VK_ATTACHMENT_LOAD_OP_CLEAR, false, false);
    else
        gpi.pNext = &rendering;
    gpi.stageCount = 2;
    gpi.pStages = stages;
    gpi.pVertexInputState = &vin;
    gpi.pInputAssemblyState = &ia;
    gpi.pViewportState = &vp;
    gpi.pRasterizationState = &rs;
    gpi.pMultisampleState = &ms;
    gpi.pDepthStencilState = &ds;
    gpi.pColorBlendState = &cb;
    gpi.pDynamicState = &dyn;
    gpi.layout = compositePipelineLayout_;
    Check(vkCreateGraphicsPipelines(device_, pipelineCache_, 1, &gpi, nullptr, &compositePipeline_), "vkCreateGraphicsPipelines(composite)");
    vkDestroyShaderModule(device_, vs, nullptr);
    vkDestroyShaderModule(device_, fs, nullptr);
}

// The bloom chain's pipeline (bloom.frag): the composite's fullscreen-triangle shape (two combined image
// samplers, one push block, no vertex input, no depth) with the BloomPass push block, shared by the three
// draws of RecordBloomPass (the mode push selects the pass). The render-pass fallback gets a colour-only
// pass: the half-res targets have no depth attachment.
void VkSceneRenderer::CreateBloomPipeline() {
    VkDescriptorSetLayoutBinding bindings[2]{};
    for (uint32_t i = 0; i < 2; i++) {
        bindings[i].binding = i;
        bindings[i].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        bindings[i].descriptorCount = 1;
        bindings[i].stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;
    }
    VkDescriptorSetLayoutCreateInfo lci{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
    lci.bindingCount = 2;
    lci.pBindings = bindings;
    Check(vkCreateDescriptorSetLayout(device_, &lci, nullptr, &bloomSetLayout_), "vkCreateDescriptorSetLayout(bloom)");
    VkPushConstantRange pcr{VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(BloomPassParams)};
    VkPipelineLayoutCreateInfo pli{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
    pli.setLayoutCount = 1;
    pli.pSetLayouts = &bloomSetLayout_;
    pli.pushConstantRangeCount = 1;
    pli.pPushConstantRanges = &pcr;
    Check(vkCreatePipelineLayout(device_, &pli, nullptr, &bloomPipelineLayout_), "vkCreatePipelineLayout(bloom)");
    const VkDescriptorSetLayout setLayouts[3] = {bloomSetLayout_, bloomSetLayout_, bloomSetLayout_};
    VkDescriptorSetAllocateInfo dai{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
    dai.descriptorPool = descPool_;
    dai.descriptorSetCount = 3;
    dai.pSetLayouts = setLayouts;
    Check(vkAllocateDescriptorSets(device_, &dai, bloomSets_), "vkAllocateDescriptorSets(bloom)");

    auto makeModule = [&](const uint32_t* code, size_t bytes) {
        VkShaderModuleCreateInfo smi{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
        smi.codeSize = bytes;
        smi.pCode = code;
        VkShaderModule module;
        Check(vkCreateShaderModule(device_, &smi, nullptr, &module), "vkCreateShaderModule(bloom)");
        return module;
    };
    const VkShaderModule vs = makeModule(kCompositeVertSpv, sizeof(kCompositeVertSpv));
    const VkShaderModule fs = makeModule(kBloomFragSpv, sizeof(kBloomFragSpv));
    VkPipelineShaderStageCreateInfo stages[2] = {{VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO},
                                                 {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO}};
    stages[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
    stages[0].module = vs;
    stages[0].pName = "main";
    stages[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
    stages[1].module = fs;
    stages[1].pName = "main";
    VkPipelineVertexInputStateCreateInfo vin{VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
    VkPipelineInputAssemblyStateCreateInfo ia{VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};
    ia.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    VkPipelineViewportStateCreateInfo vp{VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};
    vp.viewportCount = 1;
    vp.scissorCount = 1;
    VkPipelineRasterizationStateCreateInfo rs{VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
    rs.polygonMode = VK_POLYGON_MODE_FILL;
    rs.cullMode = VK_CULL_MODE_NONE;
    rs.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE;
    rs.lineWidth = 1.0f;
    VkPipelineMultisampleStateCreateInfo ms{VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
    ms.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
    VkPipelineDepthStencilStateCreateInfo ds{VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO};
    VkPipelineColorBlendAttachmentState cba{};
    cba.colorWriteMask = 0xF;
    VkPipelineColorBlendStateCreateInfo cb{VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
    cb.attachmentCount = 1;
    cb.pAttachments = &cba;
    VkDynamicState dynStates[] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
    VkPipelineDynamicStateCreateInfo dyn{VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO};
    dyn.dynamicStateCount = 2;
    dyn.pDynamicStates = dynStates;
    VkPipelineRenderingCreateInfo rendering{VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO};
    rendering.colorAttachmentCount = 1;
    rendering.pColorAttachmentFormats = &colorFormat_;
    VkGraphicsPipelineCreateInfo gpi{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO};
    if (!useDynamicRendering_)
        gpi.renderPass = GetRenderPass(colorFormat_, VK_SAMPLE_COUNT_1_BIT, false, 0, VK_ATTACHMENT_LOAD_OP_CLEAR, false, false, VK_NULL_HANDLE, false);
    else
        gpi.pNext = &rendering;
    gpi.stageCount = 2;
    gpi.pStages = stages;
    gpi.pVertexInputState = &vin;
    gpi.pInputAssemblyState = &ia;
    gpi.pViewportState = &vp;
    gpi.pRasterizationState = &rs;
    gpi.pMultisampleState = &ms;
    gpi.pDepthStencilState = &ds;
    gpi.pColorBlendState = &cb;
    gpi.pDynamicState = &dyn;
    gpi.layout = bloomPipelineLayout_;
    Check(vkCreateGraphicsPipelines(device_, pipelineCache_, 1, &gpi, nullptr, &bloomPipeline_), "vkCreateGraphicsPipelines(bloom)");
    vkDestroyShaderModule(device_, vs, nullptr);
    vkDestroyShaderModule(device_, fs, nullptr);
}

// The depth of field pass's pipeline (dof.frag): the composite's fullscreen-triangle shape (two combined image
// samplers, one push block, no vertex input, no depth) with the Dof push block. Two pipelines share that shape:
// the single-sample shader and the sampler2DMS variant used while the scene target is multisampled. The
// render-pass fallback gets a colour-only pass: the half-res target has no depth attachment.
void VkSceneRenderer::CreateDofPipeline() {
    VkDescriptorSetLayoutBinding bindings[2]{};
    for (uint32_t i = 0; i < 2; i++) {
        bindings[i].binding = i;
        bindings[i].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        bindings[i].descriptorCount = 1;
        bindings[i].stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;
    }
    VkDescriptorSetLayoutCreateInfo lci{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
    lci.bindingCount = 2;
    lci.pBindings = bindings;
    Check(vkCreateDescriptorSetLayout(device_, &lci, nullptr, &dofSetLayout_), "vkCreateDescriptorSetLayout(dof)");
    VkPushConstantRange pcr{VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(DofParams)};
    VkPipelineLayoutCreateInfo pli{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
    pli.setLayoutCount = 1;
    pli.pSetLayouts = &dofSetLayout_;
    pli.pushConstantRangeCount = 1;
    pli.pPushConstantRanges = &pcr;
    Check(vkCreatePipelineLayout(device_, &pli, nullptr, &dofPipelineLayout_), "vkCreatePipelineLayout(dof)");
    VkDescriptorSetAllocateInfo dai{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
    dai.descriptorPool = descPool_;
    dai.descriptorSetCount = 1;
    dai.pSetLayouts = &dofSetLayout_;
    Check(vkAllocateDescriptorSets(device_, &dai, &dofSet_), "vkAllocateDescriptorSets(dof)");

    auto makeModule = [&](const uint32_t* code, size_t bytes) {
        VkShaderModuleCreateInfo smi{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
        smi.codeSize = bytes;
        smi.pCode = code;
        VkShaderModule module;
        Check(vkCreateShaderModule(device_, &smi, nullptr, &module), "vkCreateShaderModule(dof)");
        return module;
    };
    auto makePipeline = [&](const uint32_t* code, size_t bytes) {
        const VkShaderModule vs = makeModule(kCompositeVertSpv, sizeof(kCompositeVertSpv));
        const VkShaderModule fs = makeModule(code, bytes);
        VkPipelineShaderStageCreateInfo stages[2] = {{VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO},
                                                     {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO}};
        stages[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
        stages[0].module = vs;
        stages[0].pName = "main";
        stages[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
        stages[1].module = fs;
        stages[1].pName = "main";
        VkPipelineVertexInputStateCreateInfo vin{VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
        VkPipelineInputAssemblyStateCreateInfo ia{VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};
        ia.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
        VkPipelineViewportStateCreateInfo vp{VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};
        vp.viewportCount = 1;
        vp.scissorCount = 1;
        VkPipelineRasterizationStateCreateInfo rs{VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
        rs.polygonMode = VK_POLYGON_MODE_FILL;
        rs.cullMode = VK_CULL_MODE_NONE;
        rs.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE;
        rs.lineWidth = 1.0f;
        VkPipelineMultisampleStateCreateInfo ms{VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
        ms.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
        VkPipelineDepthStencilStateCreateInfo ds{VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO};
        VkPipelineColorBlendAttachmentState cba{};
        cba.colorWriteMask = 0xF;
        VkPipelineColorBlendStateCreateInfo cb{VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
        cb.attachmentCount = 1;
        cb.pAttachments = &cba;
        VkDynamicState dynStates[] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
        VkPipelineDynamicStateCreateInfo dyn{VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO};
        dyn.dynamicStateCount = 2;
        dyn.pDynamicStates = dynStates;
        VkPipelineRenderingCreateInfo rendering{VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO};
        rendering.colorAttachmentCount = 1;
        rendering.pColorAttachmentFormats = &colorFormat_;
        VkGraphicsPipelineCreateInfo gpi{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO};
        if (!useDynamicRendering_)
            gpi.renderPass = GetRenderPass(colorFormat_, VK_SAMPLE_COUNT_1_BIT, false, 0, VK_ATTACHMENT_LOAD_OP_CLEAR, false, false, VK_NULL_HANDLE, false);
        else
            gpi.pNext = &rendering;
        gpi.stageCount = 2;
        gpi.pStages = stages;
        gpi.pVertexInputState = &vin;
        gpi.pInputAssemblyState = &ia;
        gpi.pViewportState = &vp;
        gpi.pRasterizationState = &rs;
        gpi.pMultisampleState = &ms;
        gpi.pDepthStencilState = &ds;
        gpi.pColorBlendState = &cb;
        gpi.pDynamicState = &dyn;
        gpi.layout = dofPipelineLayout_;
        VkPipeline pipeline = VK_NULL_HANDLE;
        Check(vkCreateGraphicsPipelines(device_, pipelineCache_, 1, &gpi, nullptr, &pipeline), "vkCreateGraphicsPipelines(dof)");
        vkDestroyShaderModule(device_, vs, nullptr);
        vkDestroyShaderModule(device_, fs, nullptr);
        return pipeline;
    };
    dofPipeline_ = makePipeline(kDofFragSpv, sizeof(kDofFragSpv));
    dofMsPipeline_ = makePipeline(kDofMsFragSpv, sizeof(kDofMsFragSpv));
}

void VkSceneRenderer::DestroyPipelineSet(VkPipeline set[kPipelineCount]) {
    for (uint32_t i = 0; i < kPipelineCount; i++) {
        // Cached variants own these handles; changing settings only drops the binding.
        set[i] = VK_NULL_HANDLE;
    }
}

void VkSceneRenderer::CreatePipelineSet(VkSampleCountFlagBits samples, VkPipeline out[kPipelineCount], bool stereo, uint32_t viewMask, bool cachedOnly, bool cachedHud, bool modelOnly, bool uiOnly, bool backCull, bool environmentOnly, bool worldOnly, bool courseOnly, bool authoredOnly, bool controlsOnly) {
    // Keep an explicit baseline switch for matched device A/B measurements.
    const bool optimizeCourse=!std::getenv("GT2_AUDIT_BASELINE69") ||
        std::getenv("GT2_AUDIT_OPTIMIZATION70") || std::getenv("GT2_AUDIT_ALL70");
    const bool splitCourse=courseOnly && (optimizeCourse || std::getenv("GT2_AUDIT_SPLIT_COURSE_PASSES"));
    const bool fixedBlur=splitCourse && (optimizeCourse || std::getenv("GT2_AUDIT_FIXED_GLARE_KERNEL"));
    // Course-only pipelines never render a stereo HUD plane. The normal smooth,
    // perspective mode needs neither affine varyings nor HUD-plane clipping.
    const bool leanCourse=courseOnly && options_.smoothTextures && !options_.affine && (optimizeCourse || std::getenv("GT2_AUDIT_LEAN_COURSE"));
    const uint64_t key = uint64_t(stereo ? stereoFormat_ : colorFormat_) << 32 |
        uint64_t(samples) | uint64_t(stereo) << 8 | uint64_t(viewMask) << 9 |
        uint64_t(cachedOnly) << 13 | uint64_t(cachedHud) << 14 | uint64_t(modelOnly) << 15 |
        uint64_t(uiOnly) << 16 | uint64_t(backCull) << 17 | uint64_t(environmentOnly) << 18 | uint64_t(worldOnly) << 19 | uint64_t(courseOnly) << 20 | uint64_t(authoredOnly) << 21 | uint64_t(splitCourse)<<22 | uint64_t(fixedBlur)<<23 | uint64_t(fixedBlur?courseGlareBlurCount_:0)<<24 | uint64_t(leanCourse)<<28 | uint64_t(controlsOnly)<<29;
    if (auto found = pipelineVariants_.find(key); found != pipelineVariants_.end()) {
        std::copy(found->second.begin(), found->second.end(), out); return;
    }
    if (!pipelineCache_) {
        VkPipelineCacheCreateInfo info{VK_STRUCTURE_TYPE_PIPELINE_CACHE_CREATE_INFO};
        Check(vkCreatePipelineCache(device_, &info, nullptr, &pipelineCache_), "pipeline cache");
    }
    auto makeModule = [&](const uint32_t* code, size_t bytes) {
        VkShaderModuleCreateInfo smi{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
        smi.codeSize = bytes;
        smi.pCode = code;
        VkShaderModule m;
        Check(vkCreateShaderModule(device_, &smi, nullptr, &m), "vkCreateShaderModule");
        return m;
    };
    VkShaderModule vs;
    if(environmentOnly)vs=makeModule(kEnvironmentVertSpv,sizeof(kEnvironmentVertSpv));
    else if ((cachedOnly || controlsOnly) && stereo) vs = viewMask ? makeModule(kCachedStereoMultiviewVertSpv, sizeof(kCachedStereoMultiviewVertSpv))
                                 : makeModule(kCachedStereoVertSpv, sizeof(kCachedStereoVertSpv));
    else if (stereo) vs = viewMask ? makeModule(kStereoMultiviewVertSpv, sizeof(kStereoMultiviewVertSpv))
                                  : makeModule(kStereoVertSpv, sizeof(kStereoVertSpv));
    else vs = makeModule(kVertSpv, sizeof(kVertSpv));
    VkShaderModule fs = controlsOnly ? makeModule(kControlsFragSpv,sizeof(kControlsFragSpv)) : courseOnly ? makeModule(kCourseFragSpv,sizeof(kCourseFragSpv)) : uiOnly ? makeModule(kUiFragSpv, sizeof(kUiFragSpv)) : modelOnly ? makeModule(kModelFragSpv, sizeof(kModelFragSpv)) : cachedOnly ? makeModule(kCachedFragSpv, sizeof(kCachedFragSpv)) : makeModule(kFragSpv, sizeof(kFragSpv));
    const VkShaderModule cachedBlendFs=cachedOnly ? makeModule(kCachedBlendFragSpv,sizeof(kCachedBlendFragSpv)) : VK_NULL_HANDLE;
    const VkShaderModule glassFs=modelOnly ? makeModule(kModelGlassFragSpv,sizeof(kModelGlassFragSpv)) : VK_NULL_HANDLE;
    const VkShaderModule diffuseFs=modelOnly ? makeModule(kModelDiffuseFragSpv,sizeof(kModelDiffuseFragSpv)) : VK_NULL_HANDLE;


    VkPipelineShaderStageCreateInfo stages[2] = {{VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO},
                                                 {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO}};
    stages[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
    stages[0].module = vs;
    stages[0].pName = "main";
    stages[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
    stages[1].module = fs;
    stages[1].pName = "main";
    const VkBool32 cacheSpecialization[]{VkBool32(cachedHud), VkBool32(worldOnly)};
    const VkSpecializationMapEntry cacheEntries[]{{0, 0, sizeof(VkBool32)}, {1, sizeof(VkBool32), sizeof(VkBool32)}};
    const VkSpecializationInfo cacheInfo{2, cacheEntries, sizeof(cacheSpecialization), cacheSpecialization};
    const VkBool32 worldSpecialization[]{VkBool32(worldOnly),VkBool32(courseOnly),VkBool32(authoredOnly)};
    const VkSpecializationMapEntry worldEntry[]{{1,0,sizeof(VkBool32)},{2,sizeof(VkBool32),sizeof(VkBool32)},{3,2*sizeof(VkBool32),sizeof(VkBool32)}};
    const VkSpecializationInfo worldInfo{3,worldEntry,sizeof(worldSpecialization),worldSpecialization};
    stages[0].pSpecializationInfo = courseOnly ? &worldInfo : nullptr;
    stages[1].pSpecializationInfo = cachedOnly ? &cacheInfo : (worldOnly || authoredOnly) ? &worldInfo : nullptr;

    // Binding 1: the UV rectangle of each vertex's triangle (SetVertices), for the smooth texture filter.
    const VkVertexInputBindingDescription vbind[3] = {{0, sizeof(SceneVertex), VK_VERTEX_INPUT_RATE_VERTEX},
                                                      {1, sizeof(float) * 4, VK_VERTEX_INPUT_RATE_VERTEX},
                                                      {2,sizeof(uint32_t),VK_VERTEX_INPUT_RATE_VERTEX}};
    VkVertexInputAttributeDescription attrs[9] = {
        {0, 0, VK_FORMAT_R32G32B32_SFLOAT, offsetof(SceneVertex, pos)},
        {1, 0, VK_FORMAT_R32G32_SFLOAT, offsetof(SceneVertex, texel)},
        {2, 0, VK_FORMAT_R32G32B32_SFLOAT, offsetof(SceneVertex, color)},
        {3, 0, VK_FORMAT_R32_UINT, offsetof(SceneVertex, page)},
        {4, 0, VK_FORMAT_R32_UINT, offsetof(SceneVertex, clut)},
        {5, 0, VK_FORMAT_R32_UINT, offsetof(SceneVertex, flags)},
        {6, 1, VK_FORMAT_R32G32B32A32_SFLOAT, 0},
        {8,0,VK_FORMAT_R32_SFLOAT,offsetof(SceneVertex,coverage)},
        {7,2,VK_FORMAT_R32_UINT,0}};
    VkPipelineVertexInputStateCreateInfo vin{VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
    vin.vertexBindingDescriptionCount = environmentOnly ? 3 : 2;
    vin.pVertexBindingDescriptions = vbind;
    vin.vertexAttributeDescriptionCount = environmentOnly ? 9 : 8;
    vin.pVertexAttributeDescriptions = attrs;

    VkPipelineInputAssemblyStateCreateInfo ia{VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};
    ia.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    VkPipelineViewportStateCreateInfo vp{VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};
    vp.viewportCount = 1;
    vp.scissorCount = 1;
    VkPipelineRasterizationStateCreateInfo rs{VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
    rs.polygonMode = VK_POLYGON_MODE_FILL;
    rs.cullMode = backCull ? VK_CULL_MODE_BACK_BIT : VK_CULL_MODE_NONE; // per-polygon culling in the fragment shader (kCullBack)
    rs.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE; // = the original's NCLIP < 0 on the y-down screen
    rs.lineWidth = 1.0f;
    VkPipelineMultisampleStateCreateInfo ms{VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
    ms.rasterizationSamples = samples;
    ms.alphaToCoverageEnable = samples != VK_SAMPLE_COUNT_1_BIT;
    VkPipelineDepthStencilStateCreateInfo ds{VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO};
    ds.depthTestEnable = VK_TRUE;
    ds.depthWriteEnable = VK_TRUE;
    ds.depthCompareOp = VK_COMPARE_OP_GREATER_OR_EQUAL; // reversed Z
    VkPipelineColorBlendAttachmentState cba{};
    cba.colorWriteMask = 0xF;
    VkPipelineColorBlendStateCreateInfo cb{VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
    cb.attachmentCount = 1;
    cb.pAttachments = &cba;
    VkDynamicState dynStates[] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR, VK_DYNAMIC_STATE_BLEND_CONSTANTS,
                                  VK_DYNAMIC_STATE_DEPTH_BIAS, VK_DYNAMIC_STATE_FRAGMENT_SHADING_RATE_KHR};
    VkPipelineDynamicStateCreateInfo dyn{VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO};
    dyn.dynamicStateCount = stereo && context_.ShadingRate() && cmdSetShadingRate_ ? 5u : 4u;
    dyn.pDynamicStates = dynStates;

    VkPipelineRenderingCreateInfo rendering{VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO};
    rendering.colorAttachmentCount = 1;
    rendering.pColorAttachmentFormats = stereo ? &stereoFormat_ : &colorFormat_;
    rendering.depthAttachmentFormat = kDepthFormat;
    rendering.viewMask = viewMask; // multiview: one pass writes both array layers

    VkGraphicsPipelineCreateInfo gpi{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO};
    VkPipelineFragmentShadingRateStateCreateInfoKHR rateState{VK_STRUCTURE_TYPE_PIPELINE_FRAGMENT_SHADING_RATE_STATE_CREATE_INFO_KHR};
    rateState.fragmentSize = {1, 1};
    rateState.combinerOps[0] = VK_FRAGMENT_SHADING_RATE_COMBINER_OP_KEEP_KHR;
    rateState.combinerOps[1] = ((cachedOnly || modelOnly) && !cachedHud) ? VK_FRAGMENT_SHADING_RATE_COMBINER_OP_REPLACE_KHR : VK_FRAGMENT_SHADING_RATE_COMBINER_OP_KEEP_KHR;
    if (!useDynamicRendering_) {
        // Vulkan 1.1/1.2: the pipeline names the render pass whose attachments it was built for. MSAA pipelines
        // always draw into the multisampled attachment that is resolved at the end of the pass.
        gpi.renderPass = GetRenderPass(stereo ? stereoFormat_ : colorFormat_, samples, samples != VK_SAMPLE_COUNT_1_BIT, viewMask,
                                       VK_ATTACHMENT_LOAD_OP_CLEAR, samples != VK_SAMPLE_COUNT_1_BIT, false,
                                       stereo && rateImage_.image ? rateImage_.view : VK_NULL_HANDLE);
    } else if (stereo && context_.ShadingRate()) {
        rendering.pNext = &rateState;
        gpi.flags |= VK_PIPELINE_CREATE_RENDERING_FRAGMENT_SHADING_RATE_ATTACHMENT_BIT_KHR;
    }
    if (useDynamicRendering_) gpi.pNext = &rendering;
    gpi.stageCount = 2;
    gpi.pStages = stages;
    gpi.pVertexInputState = &vin;
    gpi.pInputAssemblyState = &ia;
    gpi.pViewportState = &vp;
    gpi.pRasterizationState = &rs;
    gpi.pMultisampleState = &ms;
    gpi.pDepthStencilState = &ds;
    gpi.pColorBlendState = &cb;
    gpi.pDynamicState = &dyn;
    gpi.layout = pipelineLayout_;
    const bool pipelineStats=std::getenv("GT2_AUDIT_PIPELINE_STATS")!=nullptr;
    if(pipelineStats)gpi.flags|=VK_PIPELINE_CREATE_CAPTURE_STATISTICS_BIT_KHR;
    // PS1 semi-transparency as fixed-function blending: the constant factor (set per draw) carries the 1/2 and
    // 1/4 weights. Blended draws test depth but do not write it, like the original's painter's order.
    struct BlendMode { VkBlendFactor src, dst; VkBlendOp op; };
    const BlendMode modes[4] = {{VK_BLEND_FACTOR_CONSTANT_COLOR, VK_BLEND_FACTOR_CONSTANT_COLOR, VK_BLEND_OP_ADD},
                                {VK_BLEND_FACTOR_ONE, VK_BLEND_FACTOR_ONE, VK_BLEND_OP_ADD},
                                {VK_BLEND_FACTOR_ONE, VK_BLEND_FACTOR_ONE, VK_BLEND_OP_REVERSE_SUBTRACT},
                                {VK_BLEND_FACTOR_CONSTANT_COLOR, VK_BLEND_FACTOR_ONE, VK_BLEND_OP_ADD}};
    uint32_t passData[]{0,fixedBlur?courseGlareBlurCount_:0xffffffffu,uint32_t(leanCourse)};
    const VkSpecializationMapEntry passEntries[]{{4,0,4},{5,4,4},{6,8,4}};
    const VkSpecializationInfo passInfo{3,passEntries,sizeof(passData),passData};
    for (uint32_t i = 0; i < kPipelineCount; i++) {
        if(splitCourse || leanCourse){passData[0]=splitCourse?(i==14?3u:i==15?2u:1u):0u;stages[1].pSpecializationInfo=&passInfo;}
        stages[1].module=cachedBlendFs && (i<4 || i==6 || i==7 || i==8 || i==19) ? cachedBlendFs : i==6 && glassFs ? glassFs : (i==4 || i==5) && diffuseFs ? diffuseFs : fs;
        ds.depthTestEnable=VK_TRUE;
        cba.colorWriteMask=VK_COLOR_COMPONENT_R_BIT|VK_COLOR_COMPONENT_G_BIT|VK_COLOR_COMPONENT_B_BIT|VK_COLOR_COMPONENT_A_BIT;
        ds.depthCompareOp=VK_COMPARE_OP_GREATER_OR_EQUAL;
        if (i < 4) {
            cba.blendEnable = VK_TRUE;
            cba.srcColorBlendFactor = modelOnly && i==1?VK_BLEND_FACTOR_DST_ALPHA:modes[i].src;
            cba.dstColorBlendFactor = modes[i].dst;
            cba.colorBlendOp = modes[i].op;
            cba.srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
            cba.dstAlphaBlendFactor = VK_BLEND_FACTOR_ZERO;
            cba.alphaBlendOp = VK_BLEND_OP_ADD;
            ds.depthWriteEnable = VK_FALSE;
            rs.depthBiasEnable = VK_TRUE; // blended layers lie on opaque surfaces (shadows on the road): pull them nearer
        } else {
            cba.blendEnable = i >= 5;
            cba.srcColorBlendFactor = VK_BLEND_FACTOR_SRC_ALPHA;
            cba.dstColorBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
            cba.colorBlendOp = VK_BLEND_OP_ADD;
            cba.srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
            cba.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
            cba.alphaBlendOp = VK_BLEND_OP_ADD;
            ds.depthWriteEnable = i == 6 ? VK_FALSE : VK_TRUE;
            rs.depthBiasEnable = VK_FALSE;
        }
        if(i==7) {
            // Only overlays matched to an opaque depth-writing base use this
            // path. Alpha-tested holes have no surface depth, so a reflection
            // cannot fill them with the background's destination alpha.
            ds.depthCompareOp=VK_COMPARE_OP_EQUAL;ds.depthWriteEnable=VK_FALSE;
            rs.depthBiasEnable=VK_FALSE;cba.blendEnable=VK_TRUE;
            cba.srcColorBlendFactor=VK_BLEND_FACTOR_DST_ALPHA;
            cba.dstColorBlendFactor=VK_BLEND_FACTOR_ONE;cba.colorBlendOp=VK_BLEND_OP_ADD;
            cba.srcAlphaBlendFactor=VK_BLEND_FACTOR_ZERO;cba.dstAlphaBlendFactor=VK_BLEND_FACTOR_ONE;
        }
        if(i==8) {
            // The reflection geometry repeats the stock body exactly, or a
            // transparent reflection-only layer in front of the surface it
            // decorates (the S2000's rear glass). Keep the additive pass in
            // front of the depth buffer's opaque surface, but behind nearer
            // wheels and bodywork.
            ds.depthCompareOp=VK_COMPARE_OP_GREATER_OR_EQUAL;ds.depthWriteEnable=VK_FALSE;
            rs.depthBiasEnable=VK_FALSE;cba.blendEnable=VK_TRUE;
            cba.srcColorBlendFactor=cba.dstColorBlendFactor=VK_BLEND_FACTOR_ONE;
            cba.colorBlendOp=VK_BLEND_OP_ADD;
            cba.srcAlphaBlendFactor=VK_BLEND_FACTOR_ZERO;cba.dstAlphaBlendFactor=VK_BLEND_FACTOR_ONE;
        }
        if(i>=9 && i<19) {
            ds.depthCompareOp=VK_COMPARE_OP_GREATER_OR_EQUAL;ds.depthWriteEnable=i==12?VK_TRUE:VK_FALSE;
            rs.depthBiasEnable=VK_FALSE;cba.blendEnable=i==12?VK_FALSE:VK_TRUE;
            cba.srcColorBlendFactor=i==10?VK_BLEND_FACTOR_DST_ALPHA:VK_BLEND_FACTOR_SRC_ALPHA;
            cba.dstColorBlendFactor=i==10?VK_BLEND_FACTOR_ONE:VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
            cba.colorBlendOp=VK_BLEND_OP_ADD;cba.srcAlphaBlendFactor=VK_BLEND_FACTOR_ONE;cba.dstAlphaBlendFactor=VK_BLEND_FACTOR_ZERO;
            if(i==11)cba.colorWriteMask=VK_COLOR_COMPONENT_R_BIT|VK_COLOR_COMPONENT_G_BIT|VK_COLOR_COMPONENT_B_BIT;
        }
        if(i==13 || i==15) {
            ds.depthTestEnable=i==15?VK_FALSE:VK_TRUE;ds.depthWriteEnable=VK_FALSE;
            cba.blendEnable=VK_FALSE;cba.colorWriteMask=VK_COLOR_COMPONENT_A_BIT;
        }
        if(i==14) {
            ds.depthTestEnable=VK_FALSE;ds.depthWriteEnable=VK_FALSE;cba.blendEnable=VK_TRUE;
            cba.srcColorBlendFactor=std::getenv("GT2_AUDIT_GLARE_PATTERN")?VK_BLEND_FACTOR_ONE:VK_BLEND_FACTOR_DST_ALPHA;cba.dstColorBlendFactor=VK_BLEND_FACTOR_ONE;
            cba.colorWriteMask=VK_COLOR_COMPONENT_R_BIT|VK_COLOR_COMPONENT_G_BIT|VK_COLOR_COMPONENT_B_BIT;
        }
        if(i==16 || i==17 || i==18){cba.srcColorBlendFactor=i==17?VK_BLEND_FACTOR_DST_ALPHA:VK_BLEND_FACTOR_SRC_ALPHA;cba.dstColorBlendFactor=VK_BLEND_FACTOR_ONE;}
        if(i==17 || i==18)cba.colorWriteMask=VK_COLOR_COMPONENT_R_BIT|VK_COLOR_COMPONENT_G_BIT|VK_COLOR_COMPONENT_B_BIT;
        if(i==19) {
            ds.depthWriteEnable=VK_FALSE;rs.depthBiasEnable=VK_FALSE;
            cba.blendEnable=VK_TRUE;
            cba.srcColorBlendFactor=VK_BLEND_FACTOR_DST_ALPHA;
            cba.dstColorBlendFactor=VK_BLEND_FACTOR_ONE;
            cba.srcAlphaBlendFactor=VK_BLEND_FACTOR_ZERO;
            cba.dstAlphaBlendFactor=VK_BLEND_FACTOR_ONE;
        }
        if(i==20) {
            // Opaque surfaces behind depth-writing glass still cover the backdrop.
            ds.depthTestEnable=VK_FALSE;ds.depthWriteEnable=VK_FALSE;
            cba.srcColorBlendFactor=VK_BLEND_FACTOR_ZERO;
            cba.dstColorBlendFactor=VK_BLEND_FACTOR_ONE;
            cba.srcAlphaBlendFactor=VK_BLEND_FACTOR_ONE;
            cba.dstAlphaBlendFactor=VK_BLEND_FACTOR_ZERO;
        }
        if(i==21){cba.blendEnable=VK_FALSE;ds.depthWriteEnable=VK_TRUE;}
        // Native GS alpha stores reflectivity; it is not a sample coverage mask.
        ms.alphaToCoverageEnable = !modelOnly && i < 5 && samples != VK_SAMPLE_COUNT_1_BIT;
        Check(vkCreateGraphicsPipelines(device_, pipelineCache_, 1, &gpi, nullptr, &out[i]), "vkCreateGraphicsPipelines");
        if(pipelineStats && stereo && viewMask && ((courseOnly && (i==12 || i==14)) || (modelOnly && i==4))) {
            const auto properties=reinterpret_cast<PFN_vkGetPipelineExecutablePropertiesKHR>(vkGetDeviceProcAddr(device_,"vkGetPipelineExecutablePropertiesKHR"));
            const auto statistics=reinterpret_cast<PFN_vkGetPipelineExecutableStatisticsKHR>(vkGetDeviceProcAddr(device_,"vkGetPipelineExecutableStatisticsKHR"));
            if(!properties || !statistics)throw std::runtime_error("pipeline statistic entry points unavailable");
            VkPipelineInfoKHR info{VK_STRUCTURE_TYPE_PIPELINE_INFO_KHR};info.pipeline=out[i];uint32_t count=0;Check(properties(device_,&info,&count,nullptr),"pipeline properties");
            std::vector<VkPipelineExecutablePropertiesKHR> executables(count,{VK_STRUCTURE_TYPE_PIPELINE_EXECUTABLE_PROPERTIES_KHR});Check(properties(device_,&info,&count,executables.data()),"pipeline properties");
            for(uint32_t e=0;e<count;++e) {
                std::printf("PIPELINE course=%d split=%d blur=%d model=%d pass=%u samples=%u executable=%s subgroup=%u\n",int(courseOnly),int(splitCourse),int(fixedBlur),int(modelOnly),i,unsigned(samples),executables[e].name,executables[e].subgroupSize);
                VkPipelineExecutableInfoKHR ei{VK_STRUCTURE_TYPE_PIPELINE_EXECUTABLE_INFO_KHR};ei.pipeline=out[i];ei.executableIndex=e;uint32_t n=0;Check(statistics(device_,&ei,&n,nullptr),"pipeline stats");
                std::vector<VkPipelineExecutableStatisticKHR> stats(n,{VK_STRUCTURE_TYPE_PIPELINE_EXECUTABLE_STATISTIC_KHR});Check(statistics(device_,&ei,&n,stats.data()),"pipeline stats");
                for(const auto& stat:stats) {
                    double value=stat.format==VK_PIPELINE_EXECUTABLE_STATISTIC_FORMAT_FLOAT64_KHR?stat.value.f64:stat.format==VK_PIPELINE_EXECUTABLE_STATISTIC_FORMAT_INT64_KHR?double(stat.value.i64):stat.format==VK_PIPELINE_EXECUTABLE_STATISTIC_FORMAT_UINT64_KHR?double(stat.value.u64):double(stat.value.b32);
                    std::printf("  %s = %.3f (%s)\n",stat.name,value,stat.description);
                }
            }
        }
    }
    std::copy_n(out, kPipelineCount, pipelineVariants_[key].begin());
    vkDestroyShaderModule(device_, vs, nullptr);
    vkDestroyShaderModule(device_, fs, nullptr);
    if(cachedBlendFs)vkDestroyShaderModule(device_,cachedBlendFs,nullptr);
    if(glassFs)vkDestroyShaderModule(device_,glassFs,nullptr);
    if(diffuseFs)vkDestroyShaderModule(device_,diffuseFs,nullptr);
}

void VkSceneRenderer::WriteBuffer(Buffer& buffer, size_t offset, const void* data, size_t bytes) {
    if (!bytes) return;
    if (deferUploads_) {
        if (pendingWriteCount_ == pendingWrites_.size()) pendingWrites_.emplace_back();
        auto& write = pendingWrites_[pendingWriteCount_++];
        write.buffer = &buffer; write.offset = offset; write.elementSize = 0;
        write.first = 0; write.count = 0; write.bytes.resize(bytes);
        std::memcpy(write.bytes.data(), data, bytes);
    } else {
        WaitFrame();
        std::memcpy(static_cast<uint8_t*>(buffer.mapped) + offset, data, bytes);
    }
}

void VkSceneRenderer::UploadSceneFade() {
    const SceneFadeUniform fade{{clearColor[0], clearColor[1], clearColor[2], 1.0f},
                                {options_.distanceFade ? 1.0f : 0.0f, 0.0f, 0.0f, 0.0f}, lightModel, headlights};
    WriteBuffer(fadeBuffer_, 0, &fade, sizeof(fade));
}
void VkSceneRenderer::WriteVertices(Buffer& buffer, uint32_t first, uint32_t count, size_t elementSize, const void* data) {
    if (!count) return;
    const size_t bytes = size_t(count) * elementSize;
    if (deferUploads_) {
        if (pendingWriteCount_ == pendingWrites_.size()) pendingWrites_.emplace_back();
        auto& write = pendingWrites_[pendingWriteCount_++];
        write.buffer = &buffer; write.offset = 0; write.elementSize = elementSize;
        write.first = first; write.count = count;
        write.bytes.resize(bytes);
        std::memcpy(write.bytes.data(), data, bytes);
    } else {
        WaitFrame();
        const size_t offset = size_t(ResolveVertex(first, count)) * elementSize;
        std::memcpy(static_cast<uint8_t*>(buffer.mapped) + offset, data, bytes);
        if (&buffer == &vertexBuffer_) MarkVertexWrite(offset, bytes);
    }
}

uint32_t VkSceneRenderer::ResolveVertex(uint32_t first, uint32_t count) {
    const uint32_t end = first + count;
    constexpr uint32_t granularity = 512; // a run's block is rounded up, so small growth stays in place
    auto next = vertexRuns_.upper_bound(first);
    if (next != vertexRuns_.begin()) {
        auto run = std::prev(next);
        if (first < run->second.end && end <= run->second.end) return run->second.physical + (first - run->second.first);
        // This write continues the run (inside it or right after it) and no other run starts inside the range.
        const bool free = first >= run->second.first && first <= run->second.end &&
                          (next == vertexRuns_.end() || next->second.first >= end);
        if (free) {
            const uint32_t need = end - run->second.first;
            if (need <= run->second.capacity) {
                run->second.end = end;
                return run->second.physical + (first - run->second.first);
            }
            // The newest block can grow where it is, so chunked uploads stay O(1) instead of copying the run.
            if (run->second.physical + run->second.capacity == vertexUsed_) {
                uint32_t capacity = (std::max(need, run->second.capacity * 2) + granularity - 1) / granularity * granularity;
                const uint32_t room = kMaxVertices - (vertexUsed_ - run->second.capacity);
                capacity = std::min(capacity, room);
                if (capacity < need) throw std::runtime_error("SetVertices: vertex buffer is full");
                if (vertexUsed_ - run->second.capacity + capacity > vertexCapacity_)
                    GrowVertexArena(vertexUsed_ - run->second.capacity + capacity);
                vertexUsed_ += capacity - run->second.capacity;
                run->second.capacity = capacity;
                run->second.end = end;
                return run->second.physical + (first - run->second.first);
            }
        }
    }
    // A new range, or one that grows a run which cannot grow in place: rebuild the touched runs into one run.
    uint32_t lo = first, hi = end;
    auto scan = vertexRuns_.lower_bound(first);
    if (scan != vertexRuns_.begin() && std::prev(scan)->second.end >= lo) scan = std::prev(scan);
    std::vector<VertexRun> moved;
    while (scan != vertexRuns_.end() && scan->second.first <= hi) {
        lo = std::min(lo, scan->second.first);
        hi = std::max(hi, scan->second.end);
        moved.push_back(scan->second);
        scan = vertexRuns_.erase(scan);
    }
    uint32_t length = (hi - lo + granularity - 1) / granularity * granularity;
    uint32_t physical = ~0u;
    for (auto hole = vertexFree_.begin(); hole != vertexFree_.end(); ++hole) {
        if (hole->second < length) continue;
        physical = hole->first;
        const uint32_t left = hole->second - length;
        vertexFree_.erase(hole);
        if (left) vertexFree_.emplace(physical + length, left);
        break;
    }
    if (physical == ~0u) {
        physical = vertexUsed_;
        vertexUsed_ += length;
        if (vertexUsed_ > vertexCapacity_) GrowVertexArena(vertexUsed_);
        // Fragmentation can only make the packed content larger than the virtual span; the old buffer refused
        // content past kMaxVertices the same way.
        if (vertexUsed_ > vertexCapacity_) throw std::runtime_error("SetVertices: vertex buffer is full");
    }
    auto* vertexBytes = static_cast<uint8_t*>(vertexBuffer_.mapped);
    auto* rectBytes = static_cast<uint8_t*>(rectBuffer_.mapped);
    auto* codeBytes = static_cast<uint8_t*>(environmentCodes_.mapped);
    auto freeBlock = [&](uint32_t start, uint32_t size) {
        auto next = vertexFree_.upper_bound(start);
        if (next != vertexFree_.begin()) {
            auto before = std::prev(next);
            if (uint64_t(before->first) + before->second == start) {
                start = before->first;
                size += before->second;
                vertexFree_.erase(before);
            }
        }
        if (next != vertexFree_.end() && uint64_t(start) + size == next->first) {
            size += next->second;
            vertexFree_.erase(next);
        }
        vertexFree_.emplace(start, size);
    };
    for (const auto& run : moved) {
        const uint32_t target = physical + (run.first - lo);
        const size_t vertices = run.end - run.first;
        if (size_t(run.physical) + vertices > vertexCapacity_ || size_t(target) + vertices > vertexCapacity_)
            throw std::runtime_error("vertex arena: run outside the buffer");
        // The target is a hole or above the high-water, so it never aliases the run being moved (memmove anyway).
        MarkVertexWrite(size_t(target) * sizeof(SceneVertex), vertices * sizeof(SceneVertex));
        std::memmove(vertexBytes + size_t(target) * sizeof(SceneVertex),
                     vertexBytes + size_t(run.physical) * sizeof(SceneVertex), vertices * sizeof(SceneVertex));
        std::memmove(rectBytes + size_t(target) * 4 * sizeof(float),
                     rectBytes + size_t(run.physical) * 4 * sizeof(float), vertices * 4 * sizeof(float));
        std::memmove(codeBytes + size_t(target) * sizeof(uint32_t),
                     codeBytes + size_t(run.physical) * sizeof(uint32_t), vertices * sizeof(uint32_t));
        freeBlock(run.physical, run.capacity);
    }
    vertexRuns_.emplace(lo, VertexRun{lo, hi, physical, length});
    return physical + (first - lo);
}

void VkSceneRenderer::GrowVertexArena(uint32_t vertices) {
    if (vertices <= vertexCapacity_) return;
    if (vertices > kMaxVertices) throw std::runtime_error("SetVertices: vertex buffer is full");
    const uint32_t capacity = std::min(std::max({vertices, 32768u, vertexCapacity_ + std::min(vertexCapacity_ / 4, 65536u)}), kMaxVertices);
    vkDeviceWaitIdle(device_);
    Buffer grownVertex = CreateBuffer(size_t(capacity) * sizeof(SceneVertex), VK_BUFFER_USAGE_VERTEX_BUFFER_BIT);
    Buffer grownRect = CreateBuffer(size_t(capacity) * 4 * sizeof(float), VK_BUFFER_USAGE_VERTEX_BUFFER_BIT);
    Buffer grownCodes = CreateBuffer(size_t(capacity) * sizeof(uint32_t), VK_BUFFER_USAGE_VERTEX_BUFFER_BIT);
    // vertexUsed_ may already count the range that caused this growth: only the old capacity's bytes exist.
    const size_t used = std::min(vertexUsed_, vertexCapacity_);
    if (used) {
        std::memcpy(grownVertex.mapped, vertexBuffer_.mapped, used * sizeof(SceneVertex));
        std::memcpy(grownRect.mapped, rectBuffer_.mapped, used * 4 * sizeof(float));
        std::memcpy(grownCodes.mapped, environmentCodes_.mapped, used * sizeof(uint32_t));
    }
    DestroyBuffer(localVertices_);
    DestroyBuffer(vertexBuffer_); vertexBuffer_ = grownVertex;
    DestroyBuffer(rectBuffer_); rectBuffer_ = grownRect;
    DestroyBuffer(environmentCodes_); environmentCodes_ = grownCodes;
    vertexCapacity_ = capacity;
    std::printf("graphics: vertex arena %.1f MiB (%u vertices, %u used)\n",
                double(capacity) * (sizeof(SceneVertex) + 4 * sizeof(float) + sizeof(uint32_t)) / (1024 * 1024),
                capacity, vertexUsed_);
}

bool VkSceneRenderer::VertexRange(uint32_t first, uint32_t count, uint32_t& physicalFirst, int32_t& bias) const {
    const uint32_t end = first + count;
    auto next = vertexRuns_.upper_bound(first);
    if (next == vertexRuns_.begin()) return false;
    auto run = std::prev(next);
    if (first < run->second.first) return false;
    uint32_t covered = run->second.end;
    uint32_t physicalEnd = run->second.physical + (covered - run->second.first);
    while (covered < end) {
        // A gap is a range that was never written (it drew the zeros of the reserved buffer before); a run that
        // is not adjacent in physical memory cannot be one contiguous draw.
        ++run;
        if (run == vertexRuns_.end() || run->second.first != covered || run->second.physical != physicalEnd) return false;
        covered = run->second.end;
        physicalEnd = run->second.physical + (covered - run->second.first);
    }
    physicalFirst = run->second.physical + (first - run->second.first);
    bias = int32_t(int64_t(first) - int64_t(physicalFirst));
    return true;
}

const SceneVertex* VkSceneRenderer::VertexAt(uint32_t index,uint32_t count) const {
    auto next = vertexRuns_.upper_bound(index);
    if (next == vertexRuns_.begin()) return nullptr;
    const auto& run = std::prev(next)->second;
    if (index >= run.end) return nullptr;
    const auto* source=static_cast<const SceneVertex*>(vertexBuffer_.mapped)+run.physical+(index-run.first);
    if(!overlapRecording_)return source;
    // CPU material and bounds checks need this frame's geometry even while
    // the GPU still owns the mapped buffer. Overlay writes in submission order.
    bool copied=false;
    for(size_t i:stagedVertices_) {
        const auto& w=pendingWrites_[i];
        const auto lo=std::max(index,w.first), hi=std::min(index+count,w.first+w.count);
        if(lo>=hi)continue;
        if(!copied){stagedRange_.assign(source,source+count);copied=true;}
        std::memcpy(stagedRange_.data()+(lo-index),w.bytes.data()+size_t(lo-w.first)*sizeof(SceneVertex),
                    size_t(hi-lo)*sizeof(SceneVertex));
    }
    return copied?stagedRange_.data():source;
}

// Record into a spare command buffer while the preceding submission runs.
// Keep a single GPU frame in flight and wait before modifying shared storage.
bool VkSceneRenderer::PrepareOverlap() {
    stagedVertices_.clear();
    if(!deferUploads_ || !decodedUpload_.buffer || decodedLayers_<4 || !useDynamicRendering_ ||
       generatedAtlas_.dirty || modelAtlas_.dirty || rearViewIsMenuCar_ ||
       courseGlareFormat_!=stereoFormat_ || courseGlareExtent_.width!=courseGlareRequested_.width ||
       courseGlareExtent_.height!=courseGlareRequested_.height)return false;
    for(size_t i=0;i<pendingWriteCount_;++i) {
        auto& w=pendingWrites_[i];
        if(!w.elementSize)continue;
        auto it=vertexRuns_.upper_bound(w.first);
        if(it==vertexRuns_.begin())return false;
        const auto& run=std::prev(it)->second;
        if(w.first+w.count>run.end)return false;
        if(w.buffer==&vertexBuffer_) {
            stagedVertices_.push_back(i);
            MarkVertexWrite(size_t(run.physical+w.first-run.first)*sizeof(SceneVertex),w.bytes.size());
        }
    }
    std::swap(cmd_,spareCmd_);
    std::swap(courseBatchIndices_,spareIndices_);
    return true;
}

void VkSceneRenderer::FlushFrameUploads() {
    // Preserve call order, including overlapping dynamic ranges and VRAM rows. Vertex ranges resolve here, after
    // the fence, so a run that had to move in this batch is copied before the writes that follow it.
    for (size_t i = 0; i < pendingWriteCount_; ++i) {
        const auto& write = pendingWrites_[i];
        const size_t offset = write.elementSize ? size_t(ResolveVertex(write.first, write.count)) * write.elementSize
                                                : write.offset;
        if(offset>write.buffer->size || write.bytes.size()>write.buffer->size-offset)
            throw std::runtime_error("deferred upload exceeds destination buffer");
        if (!overlapRecording_ && write.buffer == &vertexBuffer_) MarkVertexWrite(offset, write.bytes.size());
        std::memcpy(static_cast<uint8_t*>(write.buffer->mapped) + offset, write.bytes.data(), write.bytes.size());
    }
    pendingWriteCount_ = 0;
    deferUploads_ = false;
}
// Consecutive imported-course ranges often have identical state but gaps in
// their source vertices after visibility rejection. One index stream retains
// their exact triangle order while avoiding a separate GPU draw for every gap.
void VkSceneRenderer::MarkVertexWrite(size_t offset, size_t bytes) {
    if (!localVertices_.buffer || !bytes) return;
    constexpr size_t pageBytes = kVertexPage * sizeof(SceneVertex);
    std::fill(dirtyVertexPages_.begin() + offset / pageBytes,
              dirtyVertexPages_.begin() + (offset + bytes + pageBytes - 1) / pageBytes, 1);
}

// The main view, mirror and reflection faces all read the same course. Keep the
// packed arena on discrete GPUs and transfer only pages changed since the fence.
void VkSceneRenderer::UploadLocalVertices(bool allowAllocation) {
    constexpr size_t pageBytes = kVertexPage * sizeof(SceneVertex);
    const auto size = vertexBuffer_.size;
    if (!localVertices_.buffer && allowAllocation && size >= (8u << 20) && size != attemptedVertexSize_) {
        attemptedVertexSize_ = size;
        VkPhysicalDeviceProperties props;
        vkGetPhysicalDeviceProperties(physical_, &props);
        uint64_t used = 0, budget = 0;
        if (props.deviceType != VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU ||
            !DeviceMemory(used, budget) || used + size + (256ull << 20) > budget) return;
        VkBufferCreateInfo info{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
        info.size = size;
        info.usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT | VK_BUFFER_USAGE_VERTEX_BUFFER_BIT;
        Buffer next;
        if (vkCreateBuffer(device_, &info, nullptr, &next.buffer) != VK_SUCCESS) return;
        VkMemoryRequirements req;
        vkGetBufferMemoryRequirements(device_, next.buffer, &req);
        VkMemoryAllocateInfo alloc{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
        alloc.allocationSize = req.size;
        VkPhysicalDeviceMemoryProperties memory;
        vkGetPhysicalDeviceMemoryProperties(physical_, &memory);
        for (; alloc.memoryTypeIndex < memory.memoryTypeCount; ++alloc.memoryTypeIndex) {
            const auto i = alloc.memoryTypeIndex;
            if ((req.memoryTypeBits & (1u << i)) && (memory.memoryTypes[i].propertyFlags & VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT)) break;
        }
        if (alloc.memoryTypeIndex == memory.memoryTypeCount || vkAllocateMemory(device_, &alloc, nullptr, &next.memory) != VK_SUCCESS) {
            vkDestroyBuffer(device_, next.buffer, nullptr);
            return;
        }
        if (vkBindBufferMemory(device_, next.buffer, next.memory, 0) != VK_SUCCESS) {
            DestroyBuffer(next);
            return;
        }
        next.size = size;
        localVertices_ = next;
        allocatedBytes_ += size;
        ReportAllocation();
        dirtyVertexPages_.assign((size + pageBytes - 1) / pageBytes, 1);
    }
    if (!localVertices_.buffer) return;
    bool copied = false;
    for (size_t i = 0; i < dirtyVertexPages_.size();) {
        if (!dirtyVertexPages_[i]) { ++i; continue; }
        const VkDeviceSize begin = i * pageBytes;
        do { dirtyVertexPages_[i++] = 0; } while (i < dirtyVertexPages_.size() && dirtyVertexPages_[i]);
        VkBufferCopy copy{begin, begin, std::min<VkDeviceSize>(size, i * pageBytes) - begin};
        vkCmdCopyBuffer(cmd_, vertexBuffer_.buffer, localVertices_.buffer, 1, &copy);
        copied = true;
    }
    if (!copied) return;
    VkMemoryBarrier barrier{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
    barrier.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
    barrier.dstAccessMask = VK_ACCESS_VERTEX_ATTRIBUTE_READ_BIT;
    vkCmdPipelineBarrier(cmd_, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_VERTEX_INPUT_BIT,
                         0, 1, &barrier, 0, nullptr, 0, nullptr);
}

// Exported triangles share corners. Keep the original vertex stream for
// clipping and bounds, and reuse identical vertices in indexed course draws.
void VkSceneRenderer::IndexCourse(uint32_t first,const std::vector<SceneVertex>& vertices) {
    courseIndexBase_=first;
    courseIndexMap_.resize(vertices.size());
    std::array<uint32_t,256> recent{};
    for(uint32_t i=0;i<vertices.size();++i) {
        const auto& v=vertices[i];
        uint32_t xyz[3];
        std::memcpy(xyz,v.pos,sizeof(xyz));
        const uint32_t key=(xyz[0]*2654435761u+xyz[1]*2246822519u+xyz[2]*3266489917u)>>24;
        auto& last=recent[key];
        if(i-last>64 || std::memcmp(&vertices[last],&v,sizeof(v)))last=i;
        courseIndexMap_[i]=last;
    }
}
void VkSceneRenderer::PrepareCourseBatchIndices(const std::vector<DrawItem>& items) {
    courseBatchCursor_=0;courseDrawsMerged_=0;
    if(std::getenv("GT2_AUDIT_NO_COURSE_BATCHES"))return;
    uint64_t count=0;
    for(const auto& item:items)if(item.courseState)count+=uint64_t(item.vertexCount)*2;
    for(const auto& face:nativeEnvironmentFaces_)for(const auto& item:face)if(item.courseState)count+=item.vertexCount;
    if(count>UINT32_MAX)throw std::runtime_error("course batch index count");
    if(courseBatchIndices_.size<count*sizeof(uint32_t)) {
        DestroyBuffer(courseBatchIndices_);
        courseBatchIndices_=CreateBuffer(size_t(count)*sizeof(uint32_t),VK_BUFFER_USAGE_INDEX_BUFFER_BIT);
    }
}
void VkSceneRenderer::SetVertices(uint32_t first, const std::vector<SceneVertex>& vertices) {
    // Promote only complete uploads within the native model-set slots.
    // Paint probes, scenery and menu composites use separate vertex ranges.
    if (first >= kModelSetVertexBase && uint64_t(first) + vertices.size() <= kPaintProbeVertexBase && !vertices.empty()) {
        PromoteModelTextures(first,vertices); return;
    }
    SetVerticesRaw(first,vertices);
}
std::vector<SceneVertex> VkSceneRenderer::VerticesForAudit(const DrawItem& item) const {
    if(uint64_t(item.firstVertex)+item.vertexCount>kMaxVertices)throw std::runtime_error("audit vertex range");
    std::vector<SceneVertex> out;
    out.reserve(item.vertexCount);
    for (uint32_t i = 0; i < item.vertexCount; ++i) {
        const SceneVertex* vertex = VertexAt(item.firstVertex + i);
        if (!vertex) throw std::runtime_error("audit vertex range was never uploaded");
        out.push_back(*vertex);
    }
    return out;
}
void VkSceneRenderer::EnsureNativeCapacity(Buffer& buffer, uint32_t& capacity, uint32_t need, uint32_t limit,
                                           size_t elementSize, uint32_t chunk, uint32_t binding) {
    if (need <= capacity) return;
    const uint32_t grown = std::min((need + chunk - 1) / chunk * chunk, limit);
    vkDeviceWaitIdle(device_);
    Buffer next = CreateBuffer(size_t(grown) * elementSize, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT);
    std::memset(next.mapped, 0, size_t(next.size)); // the shader may read an entry before it is written
    if (buffer.mapped) std::memcpy(next.mapped, buffer.mapped, std::min<size_t>(buffer.size, next.size));
    DestroyBuffer(buffer);
    buffer = next;
    capacity = grown;
    const VkDescriptorBufferInfo info{buffer.buffer, 0, VK_WHOLE_SIZE};
    VkWriteDescriptorSet write{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
    write.dstBinding = binding; write.descriptorCount = 1; write.descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
    write.pBufferInfo = &info;
    for (VkDescriptorSet set : {descSet_, mirrorSourceSet_}) {
        if (!set) continue;
        write.dstSet = set;
        vkUpdateDescriptorSets(device_, 1, &write, 0, nullptr);
    }
}

void VkSceneRenderer::SetNativeModelVertices(uint32_t first,const std::vector<NativeModelVertex>& vertices,const std::vector<SceneVertex>* mesh) {
    if(uint64_t(first)+vertices.size()>uint64_t(kRaceCarSlots)*kModelSetVertexStride)throw std::runtime_error("native vertex range");
    if(mesh && !vertices.empty() && mesh->size()==vertices.size() && vertices.size()<=kModelSetVertexStride && first%kModelSetVertexStride==0) {
        const size_t slot=first/kModelSetVertexStride;
        auto& buffer=carIndices_[slot];
        // Model normals, material and alpha are fetched by gl_VertexIndex.
        // Only share a corner if both vertex streams agree.
        std::vector<uint32_t> indices(vertices.size());
        std::array<uint32_t,256> recent{};
        for(uint32_t i=0;i<vertices.size();++i) {
            const auto& v=(*mesh)[i];
            uint32_t xyz[3];
            std::memcpy(xyz,v.pos,sizeof(xyz));
            auto& last=recent[(xyz[0]*2654435761u+xyz[1]*2246822519u+xyz[2]*3266489917u)>>24];
            if(i-last>64 || std::memcmp(&(*mesh)[last],&v,sizeof(v)) ||
               std::memcmp(&vertices[last],&vertices[i],sizeof(NativeModelVertex)))last=i;
            indices[i]=last;
        }
        if(buffer.buffer)WaitFrame();
        DestroyBuffer(buffer);
        buffer=CreateBuffer(indices.size()*sizeof(uint32_t),VK_BUFFER_USAGE_INDEX_BUFFER_BIT);
        std::memcpy(buffer.mapped,indices.data(),indices.size()*sizeof(uint32_t));
        carIndexCount_[slot]=uint32_t(indices.size());
    }
    EnsureNativeCapacity(nativeVertexBuffer_, nativeVertexCapacity_, first + uint32_t(vertices.size()),
                         kRaceCarSlots * kModelSetVertexStride, sizeof(NativeModelVertex), 16384, 10);
    WriteBuffer(nativeVertexBuffer_,size_t(first)*sizeof(NativeModelVertex),vertices.data(),vertices.size()*sizeof(NativeModelVertex));
}
void VkSceneRenderer::SetNativeModelMaterials(uint32_t first,const std::vector<NativeModelMaterial>& materials) {
    if(uint64_t(first)+materials.size()>uint64_t(kRaceCarSlots)*kNativeMaterialsPerSlot)throw std::runtime_error("native material range");
    EnsureNativeCapacity(nativeMaterialBuffer_, nativeMaterialCapacity_, first + uint32_t(materials.size()),
                         kRaceCarSlots * kNativeMaterialsPerSlot, sizeof(NativeModelMaterial), 2048, 11);
    WriteBuffer(nativeMaterialBuffer_,size_t(first)*sizeof(NativeModelMaterial),materials.data(),materials.size()*sizeof(NativeModelMaterial));
}
void VkSceneRenderer::SetVerticesRaw(uint32_t first, const std::vector<SceneVertex>& vertices) {
    if (uint64_t(first) + vertices.size() > kMaxVertices) throw std::runtime_error("SetVertices: vertex buffer is full");
    if(first>=kModelSetVertexBase && first<kPaintProbeVertexBase)
        carIndexCount_[(first-kModelSetVertexBase)/kModelSetVertexStride]=0;
    if(!courseIndexMap_.empty() && first<courseIndexBase_+courseIndexMap_.size() &&
       first+vertices.size()>courseIndexBase_)courseIndexMap_.clear();
    boundsCache_.Invalidate(first, uint32_t(vertices.size()));
    boundsCache_.Uploaded(first, vertices.data(), uint32_t(vertices.size()));
    if(vertexFlags_.size()<size_t(first)+vertices.size())vertexFlags_.resize(size_t(first)+vertices.size());
    for(size_t i=0;i<vertices.size();++i)vertexFlags_[size_t(first)+i]=vertices[i].flags;
    for(auto it=environmentCodedRanges_.begin();it!=environmentCodedRanges_.end();) {
        const uint32_t start=uint32_t(it->first>>32),count=uint32_t(it->first);
        if(uint64_t(first)<uint64_t(start)+count && uint64_t(start)<uint64_t(first)+vertices.size())it=environmentCodedRanges_.erase(it);else ++it;
    }
    for(auto it=modelRasterRuns_.begin();it!=modelRasterRuns_.end();) {
        const uint32_t start=uint32_t(it->first>>32),count=uint32_t(it->first);
        if(uint64_t(first)<uint64_t(start)+count && uint64_t(start)<uint64_t(first)+vertices.size())it=modelRasterRuns_.erase(it);else ++it;
    }

    for(auto it=generatedWorldRanges_.begin();it!=generatedWorldRanges_.end();) {
        const uint32_t start=uint32_t(it->first>>32),count=uint32_t(it->first);
        if(uint64_t(first)<uint64_t(start)+count && uint64_t(start)<uint64_t(first)+vertices.size())it=generatedWorldRanges_.erase(it);
        else ++it;
    }
    for(auto it=controlsRanges_.begin();it!=controlsRanges_.end();) {
        const uint32_t start=uint32_t(it->first>>32),count=uint32_t(it->first);
        if(uint64_t(first)<uint64_t(start)+count && uint64_t(start)<uint64_t(first)+vertices.size())it=controlsRanges_.erase(it);
        else ++it;
    }
    for(auto it=modelRanges_.begin();it!=modelRanges_.end();) {
        const uint32_t start=uint32_t(it->first>>32),count=uint32_t(it->first);
        if(uint64_t(first)<uint64_t(start)+count && uint64_t(start)<uint64_t(first)+vertices.size())it=modelRanges_.erase(it);
        else ++it;
    }
    for (auto it = materialRanges_.begin(); it != materialRanges_.end();) {
        const uint32_t start = uint32_t(it->first >> 32), count = uint32_t(it->first);
        if (uint64_t(first) < uint64_t(start) + count && uint64_t(start) < uint64_t(first) + vertices.size()) it = materialRanges_.erase(it);
        else ++it;
    }
    WriteVertices(vertexBuffer_, first, uint32_t(vertices.size()), sizeof(SceneVertex), vertices.data());
    // Every caller writes triangle lists starting at `first`: the UV rectangle of each triangle for the smooth filter.
    rectScratch_.resize(vertices.size() * 4);
    float* rect = rectScratch_.data();
    for (size_t t = 0; t < vertices.size(); t += 3) {
        const size_t n = std::min<size_t>(3, vertices.size() - t);
        float r[4] = {vertices[t].texel[0], vertices[t].texel[1], vertices[t].texel[0], vertices[t].texel[1]};
        for (size_t k = 1; k < n; k++) {
            r[0] = std::min(r[0], vertices[t + k].texel[0]);
            r[1] = std::min(r[1], vertices[t + k].texel[1]);
            r[2] = std::max(r[2], vertices[t + k].texel[0]);
            r[3] = std::max(r[3], vertices[t + k].texel[1]);
        }
        for (size_t k = 0; k < n; k++) std::memcpy(rect + (t + k) * 4, r, sizeof(r));
    }
    WriteVertices(rectBuffer_, first, uint32_t(vertices.size()), 4 * sizeof(float), rect);
}

void VkSceneRenderer::UploadVram(uint32_t firstRow, uint32_t rowCount, const uint16_t* words) {
    if (uint64_t(firstRow) + rowCount > kVramRows) throw std::runtime_error("UploadVram: rows out of range");
    if (!rowCount) return;
    if (vramKnown_.empty()) {
        vramKnown_.resize(kVramRows, false);
        vramShadow_.resize(size_t(kVramRows) * kVramWidth);
    }
    auto changed = [&](uint32_t row) {
        const size_t source = size_t(row) * kVramWidth, target = size_t(firstRow + row) * kVramWidth;
        return !vramKnown_[firstRow + row] || !std::equal(words + source, words + source + kVramWidth, vramShadow_.data() + target);
    };
    for (uint32_t row = 0; row < rowCount;) {
        if (!changed(row)) { ++row; continue; }
        const uint32_t begin = row++;
        while (row < rowCount && changed(row)) ++row;
        const size_t source = size_t(begin) * kVramWidth, count = size_t(row - begin) * kVramWidth;
        const size_t target = size_t(firstRow + begin) * kVramWidth;
        const std::vector<uint32_t> converted(words + source, words + source + count);
        WriteBuffer(textureBuffer_, target * sizeof(uint32_t), converted.data(), converted.size() * sizeof(uint32_t));
        std::copy(words + source, words + source + count, vramShadow_.data() + target);
        std::fill(vramKnown_.begin() + firstRow + begin, vramKnown_.begin() + firstRow + row, true);
        decoded_.Invalidate(firstRow + begin, row - begin);
        environmentCodedRanges_.clear();
        for(auto it=hdUiPages_.begin();it!=hdUiPages_.end();) {
            const uint32_t y=(it->first>>16)&0x7fff;
            if(firstRow+begin<y+256 && firstRow+row>y) it=hdUiPages_.erase(it); else ++it;
        }
    }
}

void VkSceneRenderer::UploadExternalTexture(uint32_t firstTexel, uint32_t count, const uint32_t* rgba) {
    if (uint64_t(firstTexel) + count > kExternalTexels) throw std::runtime_error("UploadExternalTexture: texels out of range");
    if (!count) return;
    EnsureExternalCapacity(firstTexel + count);
    WriteBuffer(externalBuffer_, size_t(firstTexel) * sizeof(uint32_t), rgba, size_t(count) * sizeof(uint32_t));
    if (firstTexel>=kModelSetTexelBase && firstTexel<kGeneratedWorldTexelBase) {
        modelSourcePixels_[firstTexel].assign(rgba,rgba+count);
        modelAtlas_.Invalidate(firstTexel);
        if(const auto it=modelSourceSizes_.find(firstTexel);it!=modelSourceSizes_.end()) {
            uint32_t origin=0;
            modelAtlas_.Insert(firstTexel,it->second&65535u,it->second>>16,modelSourcePixels_[firstTexel],origin,nativeTextureSources_.contains(firstTexel));
        }
    }
}

void VkSceneRenderer::Draw(const std::vector<DrawItem>& items, const std::string& screenshotPath, size_t sceneItems) {
    WaitFrame();EnsureCourseGlare(false);
    // Win32 can keep presenting successfully while its drawable changes (maximize,
    // borderless fullscreen or restore). Do not rely solely on OUT_OF_DATE from
    // acquire/present: rebuild size-dependent targets before rendering the frame.
    if (!offscreen_) {
        VkExtent2D drawable{};
        if (context_.WindowExtent(drawable)) {
            if (!drawable.width || !drawable.height) return; // minimized: keep pumping window messages
            if (swapchain_ && (drawable.width != extent_.width || drawable.height != extent_.height)) {
                Check(vkDeviceWaitIdle(device_), "resize wait");
                DestroySwapchain();
            }
        }
    }
    if (!screenshotPath.empty())
        if (const char* path = std::getenv("GT2_RENDER_CAPTURE")) SaveCapture(path, items, sceneItems);
    // Wayland's WSI never reports OUT_OF_DATE/SUBOPTIMAL on resize, so compare the window ourselves.
    VkExtent2D drawable{};
    if (swapchain_ && extentFromWindow_ && context_.WindowExtent(drawable) && drawable.width && drawable.height &&
        (drawable.width != surfaceExtent_.width || drawable.height != surfaceExtent_.height)) {
        vkDeviceWaitIdle(device_);
        DestroySwapchain();
    }
    if (!swapchain_ && !offscreen_) {
        CreateSwapchain();
        if (!swapchain_) return;
    }
    // A timeout/device error is not completion: do not overwrite uploads or
    // reset the command buffer while the prior submission may still use them.
    WaitFrame();
    FlushFrameUploads();
    UploadSceneFade();
    PrepareFrameTextures(items,sceneItems);
    PrepareCourseBatchIndices(items);
    const bool hasMenuCar = std::any_of(items.begin(), items.end(),
        [](const DrawItem& item) { return item.space == kSpaceMenuCar && item.vertexCount != 0; });
    // Keep the car pass separate from the textured menu on Metal, even at 1x.
#ifdef __APPLE__
    const bool separateMenuCar = true;
#else
    const bool separateMenuCar = ClampSamples(options_.msaa) != VK_SAMPLE_COUNT_1_BIT || std::getenv("GT2_MENU_CAR_TARGET") != nullptr;
#endif
    if (hasMenuCar && separateMenuCar) {
        EnsureMenuCarTarget(extent_);
        menuCarActive_ = menuCarColor_.image != VK_NULL_HANDLE;
        if (menuCarActive_) BindRearView(menuCarColor_.view, true);
    } else {
        if (rearViewIsMenuCar_) BindRearView(mirrorColor_.view, false);
        menuCarActive_ = false;
    }

    uint32_t imageIndex = 0;
    if (!offscreen_) {
        VkResult acq = vkAcquireNextImageKHR(device_, swapchain_, UINT64_MAX, acquired_, VK_NULL_HANDLE, &imageIndex);
        if (acq == VK_ERROR_OUT_OF_DATE_KHR) {
            vkDeviceWaitIdle(device_);
            DestroySwapchain();
            return;
        }
        if (acq != VK_SUCCESS && acq != VK_SUBOPTIMAL_KHR) Check(acq, "vkAcquireNextImageKHR");
    }
    Check(vkResetFences(device_, 1, &fence_), "vkResetFences");

    const bool capture = pauseStrip_ || !screenshotPath.empty();
    const VkDeviceSize captureBytes = VkDeviceSize(extent_.width) * extent_.height * 4;
    if (capture && readback_.size < captureBytes) {
        DestroyBuffer(readback_);
        readback_ = CreateBuffer(captureBytes, VK_BUFFER_USAGE_TRANSFER_DST_BIT);
    }

    Check(vkResetCommandBuffer(cmd_, 0), "vkResetCommandBuffer");
    VkCommandBufferBeginInfo bi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    Check(vkBeginCommandBuffer(cmd_, &bi), "vkBeginCommandBuffer");
    if(gpuQueries_){
        vkCmdResetQueryPool(cmd_,gpuQueries_,0,6);
        vkCmdWriteTimestamp(cmd_,VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,gpuQueries_,0);
    }
    UploadHandImage();
    UploadModelImage();UploadGeneratedImage();
    UploadPaintEnvironment();UploadPaintProbe();
    UploadLocalVertices(std::any_of(items.begin(), items.end(), [](const auto& item) { return item.courseState != 0; }));
    UploadDecodedTextures();

    if(gpuQueries_)vkCmdWriteTimestamp(cmd_,VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,gpuQueries_,2);
    RecordCourseGlare(items,sceneItems,false);
    RecordNativeEnvironment();
    if(gpuQueries_)vkCmdWriteTimestamp(cmd_,VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT,gpuQueries_,3);
    if(gpuQueries_)vkCmdWriteTimestamp(cmd_,VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT,gpuQueries_,4);
    RecordMirrorPass(items, sceneItems);
    if(gpuQueries_)vkCmdWriteTimestamp(cmd_,VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT,gpuQueries_,5);
    if (menuCarActive_) RecordMenuCarPass(items);
    sceneItems = std::min(sceneItems, items.size());
    if (sceneItems > 0 && sceneTargets_) {
        DrawScenePass(items, sceneItems, imageIndex);
    } else {
        Transition(cmd_, images_[imageIndex], VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_UNDEFINED,
                   VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, 0, VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,
                   VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT);
        Transition(cmd_, depthImage_, VK_IMAGE_ASPECT_DEPTH_BIT, VK_IMAGE_LAYOUT_UNDEFINED,
                   VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL, 0, VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,
                   VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT);
        sceneDepthStore_ = false; // the direct path renders into the window with no sampled scene depth
        BeginTargetRendering(WindowTarget(imageIndex), {VK_ATTACHMENT_LOAD_OP_CLEAR});
        RecordItems(items, 0, items.size(), extent_, pipelines_, sceneItems);
        EndTargetRendering();
    }
    FinishFrame(imageIndex, screenshotPath);
}

// The window's target: the swapchain image `imageIndex` and the window's depth buffer.
RenderTarget VkSceneRenderer::WindowTarget(uint32_t imageIndex) const {
    RenderTarget target;
    target.colorView = views_[imageIndex];
    target.colorFormat = colorFormat_;
    target.depthView = depthView_;
    target.depthFormat = kDepthFormat;
    target.extent = extent_;
    target.layers = 1;
    return target;
}

// Dynamic rendering into `target` (depth cleared and not stored), colour cleared or kept. On a Vulkan 1.1/1.2
// device the same call records an equivalent render pass instead.
void VkSceneRenderer::BeginTargetRendering(const RenderTarget& target, const PassOptions& options) {
    if (!useDynamicRendering_) {
        BeginRenderPassTarget(target, options);
        return;
    }
    VkRenderingAttachmentInfo color{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
    color.imageView = target.colorView;
    color.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    color.loadOp = options.colorLoad;
    color.storeOp = options.discardColor ? VK_ATTACHMENT_STORE_OP_DONT_CARE : VK_ATTACHMENT_STORE_OP_STORE;
    if (options.transparentClear) color.clearValue.color = {{0.0f, 0.0f, 0.0f, 0.0f}};
    else color.clearValue.color = {{clearColor[0], clearColor[1], clearColor[2], recordNativeEnvironment_ ? 0.0f : 1.0f}};
    if (options.resolveView) {
        color.resolveMode = VK_RESOLVE_MODE_AVERAGE_BIT;
        color.resolveImageView = options.resolveView;
        color.resolveImageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    }
    VkRenderingAttachmentInfo depth{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
    depth.imageView = target.depthView;
    depth.imageLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
    depth.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
    depth.storeOp = options.storeDepth ? VK_ATTACHMENT_STORE_OP_STORE : VK_ATTACHMENT_STORE_OP_DONT_CARE;
    depth.clearValue.depthStencil = {0.0f, 0}; // reversed Z: 0 = infinitely far
    VkRenderingInfo ri{VK_STRUCTURE_TYPE_RENDERING_INFO};
    ri.renderArea = {{0, 0}, target.extent};
    ri.layerCount = target.layers;
    ri.viewMask = target.viewMask;
    ri.colorAttachmentCount = 1;
    ri.pColorAttachments = &color;
    ri.pDepthAttachment = target.depthView ? &depth : nullptr;
    VkRenderingFragmentShadingRateAttachmentInfoKHR rateAttachment{VK_STRUCTURE_TYPE_RENDERING_FRAGMENT_SHADING_RATE_ATTACHMENT_INFO_KHR};
    if (options.shadingRate && rateImage_.image) {
        rateAttachment.imageView = rateImage_.view; // one identical rate map is broadcast to both eyes
        rateAttachment.imageLayout = VK_IMAGE_LAYOUT_FRAGMENT_SHADING_RATE_ATTACHMENT_OPTIMAL_KHR;
        rateAttachment.shadingRateAttachmentTexelSize = rateTexel_;
        ri.pNext = &rateAttachment;
    }
    cmdBeginRendering_(cmd_, &ri);
}

void VkSceneRenderer::EndTargetRendering() {
    if (useDynamicRendering_) cmdEndRendering_(cmd_);
    else vkCmdEndRenderPass(cmd_);
}

void VkSceneRenderer::DestroyFramebuffers() {
    for (auto& entry : framebuffers_) vkDestroyFramebuffer(device_, entry.second, nullptr);
    framebuffers_.clear();
}

// The Vulkan 1.1/1.2 path: render passes and framebuffers cached by their attachment set. The surrounding code
// already transitions every image to its attachment layout, so the pass uses the attachment layouts as both its
// initial and final layout - the same state dynamic rendering leaves behind and the next transition expects.
VkRenderPass VkSceneRenderer::GetRenderPass(VkFormat colorFormat, VkSampleCountFlagBits samples, bool resolve, uint32_t viewMask,
                                            VkAttachmentLoadOp colorLoad, bool discardColor, bool storeDepth, VkImageView rateView, bool withDepth) {
    const std::array<uint64_t, 9> key{uint64_t(colorFormat), uint64_t(samples), resolve ? 1u : 0u, viewMask, uint64_t(colorLoad),
                                      discardColor ? 1u : 0u, storeDepth ? 1u : 0u, HandleBits(rateView), withDepth ? 1u : 0u};
    const auto found = renderPasses_.find(key);
    if (found != renderPasses_.end()) return found->second;
    // Attachment order everywhere in the renderer: colour, resolve (if any), depth, shading-rate map (if any).
    VkAttachmentDescription attachments[4]{};
    VkAttachmentReference colorRef{0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
    uint32_t count = 0;
    attachments[count].format = colorFormat;
    attachments[count].samples = samples;
    attachments[count].loadOp = colorLoad;
    attachments[count].storeOp = discardColor ? VK_ATTACHMENT_STORE_OP_DONT_CARE : VK_ATTACHMENT_STORE_OP_STORE;
    attachments[count].stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    attachments[count].stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    attachments[count].initialLayout = attachments[count].finalLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    count++;
    VkAttachmentReference resolveRef{};
    if (resolve) {
        attachments[count].format = colorFormat;
        attachments[count].samples = VK_SAMPLE_COUNT_1_BIT;
        attachments[count].loadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
        attachments[count].storeOp = VK_ATTACHMENT_STORE_OP_STORE;
        attachments[count].stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
        attachments[count].stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
        attachments[count].initialLayout = attachments[count].finalLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        resolveRef = {count, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
        count++;
    }
    VkAttachmentReference depthRef{};
    if (withDepth) {
        attachments[count].format = kDepthFormat;
        attachments[count].samples = samples;
        attachments[count].loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
        attachments[count].storeOp = storeDepth ? VK_ATTACHMENT_STORE_OP_STORE : VK_ATTACHMENT_STORE_OP_DONT_CARE;
        attachments[count].stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
        attachments[count].stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
        attachments[count].initialLayout = attachments[count].finalLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
        depthRef = {count, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL};
        count++;
    }
    VkAttachmentReference rateRef{};
    if (rateView) {
        attachments[count].format = kShadingRateFormat;
        attachments[count].samples = VK_SAMPLE_COUNT_1_BIT;
        attachments[count].loadOp = VK_ATTACHMENT_LOAD_OP_LOAD; // uploaded once, then read as it is
        attachments[count].storeOp = VK_ATTACHMENT_STORE_OP_STORE; // preserve the map for later frames
        attachments[count].stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
        attachments[count].stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
        attachments[count].initialLayout = attachments[count].finalLayout = VK_IMAGE_LAYOUT_FRAGMENT_SHADING_RATE_ATTACHMENT_OPTIMAL_KHR;
        rateRef = {count, VK_IMAGE_LAYOUT_FRAGMENT_SHADING_RATE_ATTACHMENT_OPTIMAL_KHR};
        count++;
    }
    VkRenderPass pass = VK_NULL_HANDLE;
    if (!rateView) {
        VkSubpassDescription subpass{};
        subpass.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
        subpass.colorAttachmentCount = 1;
        subpass.pColorAttachments = &colorRef;
        subpass.pResolveAttachments = resolve ? &resolveRef : nullptr;
        subpass.pDepthStencilAttachment = withDepth ? &depthRef : nullptr;
        uint32_t mask = viewMask;
        VkRenderPassMultiviewCreateInfo multiview{VK_STRUCTURE_TYPE_RENDER_PASS_MULTIVIEW_CREATE_INFO};
        multiview.subpassCount = 1;
        multiview.pViewMasks = &mask;
        VkRenderPassCreateInfo rpci{VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO};
        if (viewMask) {
            if (!context_.Multiview()) throw std::runtime_error("Vulkan: multiview is not supported by this GPU");
            rpci.pNext = &multiview;
        }
        rpci.attachmentCount = count;
        rpci.pAttachments = attachments;
        rpci.subpassCount = 1;
        rpci.pSubpasses = &subpass;
        Check(vkCreateRenderPass(device_, &rpci, nullptr, &pass), "vkCreateRenderPass");
    } else {
        // Foveation in VR: a fragment shading rate attachment can only be declared in VkSubpassDescription2, so this
        // pass is built with vkCreateRenderPass2 and multiview moves from VkRenderPassMultiviewCreateInfo into viewMask.
        if (!createRenderPass2_) throw std::runtime_error("Vulkan: vkCreateRenderPass2 (core in 1.2, VK_KHR_create_renderpass2 on 1.1) is needed for foveation without dynamic rendering");
        if (viewMask && !context_.Multiview()) throw std::runtime_error("Vulkan: multiview is not supported by this GPU");
        VkAttachmentDescription2 descriptions[4]{};
        for (uint32_t i = 0; i < count; ++i) {
            descriptions[i].sType = VK_STRUCTURE_TYPE_ATTACHMENT_DESCRIPTION_2;
            descriptions[i].format = attachments[i].format;
            descriptions[i].samples = attachments[i].samples;
            descriptions[i].loadOp = attachments[i].loadOp;
            descriptions[i].storeOp = attachments[i].storeOp;
            descriptions[i].stencilLoadOp = attachments[i].stencilLoadOp;
            descriptions[i].stencilStoreOp = attachments[i].stencilStoreOp;
            descriptions[i].initialLayout = attachments[i].initialLayout;
            descriptions[i].finalLayout = attachments[i].finalLayout;
        }
        VkAttachmentReference2 colorRef2{VK_STRUCTURE_TYPE_ATTACHMENT_REFERENCE_2};
        colorRef2.attachment = colorRef.attachment;
        colorRef2.layout = colorRef.layout;
        VkAttachmentReference2 resolveRef2{VK_STRUCTURE_TYPE_ATTACHMENT_REFERENCE_2};
        resolveRef2.attachment = resolveRef.attachment;
        resolveRef2.layout = resolveRef.layout;
        VkAttachmentReference2 depthRef2{VK_STRUCTURE_TYPE_ATTACHMENT_REFERENCE_2};
        depthRef2.attachment = depthRef.attachment;
        depthRef2.layout = depthRef.layout;
        VkAttachmentReference2 rateRef2{VK_STRUCTURE_TYPE_ATTACHMENT_REFERENCE_2};
        rateRef2.attachment = rateRef.attachment;
        rateRef2.layout = rateRef.layout;
        VkFragmentShadingRateAttachmentInfoKHR rateInfo{VK_STRUCTURE_TYPE_FRAGMENT_SHADING_RATE_ATTACHMENT_INFO_KHR};
        rateInfo.pFragmentShadingRateAttachment = &rateRef2;
        rateInfo.shadingRateAttachmentTexelSize = rateTexel_;
        VkSubpassDescription2 subpass{VK_STRUCTURE_TYPE_SUBPASS_DESCRIPTION_2};
        subpass.pNext = &rateInfo; // the rate map is declared on the subpass, not as a member
        subpass.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
        subpass.viewMask = viewMask;
        subpass.colorAttachmentCount = 1;
        subpass.pColorAttachments = &colorRef2;
        subpass.pResolveAttachments = resolve ? &resolveRef2 : nullptr;
        subpass.pDepthStencilAttachment = withDepth ? &depthRef2 : nullptr;
        VkRenderPassCreateInfo2 rpci{VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO_2};
        rpci.attachmentCount = count;
        rpci.pAttachments = descriptions;
        rpci.subpassCount = 1;
        rpci.pSubpasses = &subpass;
        Check(createRenderPass2_(device_, &rpci, nullptr, &pass), "vkCreateRenderPass2");
    }
    renderPasses_[key] = pass;
    return pass;
}

void VkSceneRenderer::BeginRenderPassTarget(const RenderTarget& target, const PassOptions& options) {
    const bool resolve = options.resolveView != VK_NULL_HANDLE;
    // Foveation is an attachment here; the same 1-layer map is used by both eyes of a multiview pass.
    const VkImageView rateView = options.shadingRate && rateImage_.image ? rateImage_.view : VK_NULL_HANDLE;
    VkRenderPass pass = GetRenderPass(target.colorFormat, target.samples, resolve, target.viewMask, options.colorLoad,
                                      options.discardColor, options.storeDepth, rateView, target.depthView != VK_NULL_HANDLE);
    const std::array<uint64_t, 5> fbKey{HandleBits(pass), HandleBits(target.colorView), HandleBits(target.depthView),
                                        HandleBits(options.resolveView), HandleBits(rateView)};
    VkFramebuffer framebuffer = framebuffers_[fbKey];
    if (!framebuffer) {
        VkImageView views[4];
        uint32_t count = 0;
        views[count++] = target.colorView;
        if (resolve) views[count++] = options.resolveView;
        if (target.depthView) views[count++] = target.depthView;
        if (rateView) views[count++] = rateView;
        uint32_t layers = FramebufferLayers(target.viewMask, target.layers);
        VkFramebufferCreateInfo fci{VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO};
        fci.renderPass = pass;
        fci.attachmentCount = count;
        fci.pAttachments = views;
        fci.width = target.extent.width;
        fci.height = target.extent.height;
        fci.layers = layers;
        Check(vkCreateFramebuffer(device_, &fci, nullptr, &framebuffer), "vkCreateFramebuffer");
        framebuffers_[fbKey] = framebuffer;
    }
    // One clear value per attachment, in attachment order: colour, resolve (ignored by its load op), depth.
    VkClearValue color{};
    if (options.transparentClear) color.color = {{0.0f, 0.0f, 0.0f, 0.0f}};
    else color.color = {{clearColor[0], clearColor[1], clearColor[2], recordNativeEnvironment_ ? 0.0f : 1.0f}};
    const RenderPassClears clears = MakeRenderPassClears(color, resolve, target.depthView != VK_NULL_HANDLE);
    VkRenderPassBeginInfo begin{VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO};
    begin.renderPass = pass;
    begin.framebuffer = framebuffer;
    begin.renderArea = {{0, 0}, target.extent};
    begin.clearValueCount = clears.count;
    begin.pClearValues = clears.values;
    vkCmdBeginRenderPass(cmd_, &begin, VK_SUBPASS_CONTENTS_INLINE);
}

void VkSceneRenderer::RecordItems(const std::vector<DrawItem>& items, size_t first, size_t last, VkExtent2D extent, const VkPipeline pipelines[kPipelineCount],
                                  size_t sceneItems) {
    static const bool auditCabinPipelines = std::getenv("GT2_AUDIT_CABIN_PIPELINES") != nullptr;
    static const bool auditCoarseCourseCutouts = std::getenv("GT2_AUDIT_COARSE_COURSE_CUTOUTS") != nullptr;
    static const bool auditEnableAuthoredShader = std::getenv("GT2_AUDIT_ENABLE_AUTHORED_SHADER") != nullptr;
    static const bool auditEnableCompactSplit = std::getenv("GT2_AUDIT_ENABLE_COMPACT_SPLIT") != nullptr;
    static const bool auditGeneralAuthoredShader = std::getenv("GT2_AUDIT_GENERAL_AUTHORED_SHADER") != nullptr;
    const bool auditGeneralCachedWorld = std::getenv("GT2_AUDIT_GENERAL_CACHED_WORLD") != nullptr;
    static const bool auditGeneralControls = std::getenv("GT2_AUDIT_GENERAL_CONTROLS") != nullptr;
    static const bool auditGeneralCourseEnv = std::getenv("GT2_AUDIT_GENERAL_COURSE_ENV") != nullptr;
    static const bool auditGeneralCourseShader = std::getenv("GT2_AUDIT_GENERAL_COURSE_SHADER") != nullptr;
    static const bool auditGeneralMirrorModels = std::getenv("GT2_AUDIT_GENERAL_MIRROR_MODELS") != nullptr;
    static const bool auditGeneralModelShader = std::getenv("GT2_AUDIT_GENERAL_MODEL_SHADER") != nullptr;
    const bool auditGeneralUiShader = std::getenv("GT2_AUDIT_GENERAL_UI_SHADER") != nullptr;
    static const bool auditNoCompactSplit = std::getenv("GT2_AUDIT_NO_COMPACT_SPLIT") != nullptr;
    static const bool auditNoCourseBatches = std::getenv("GT2_AUDIT_NO_COURSE_BATCHES") != nullptr;
    static const bool auditNoFrustumCull = std::getenv("GT2_AUDIT_NO_FRUSTUM_CULL") != nullptr;
    static const bool auditNoNativeCull = std::getenv("GT2_AUDIT_NO_NATIVE_CULL") != nullptr;
    const bool auditUnfoveatedGenerated = std::getenv("GT2_AUDIT_UNFOVEATED_GENERATED") != nullptr;
    VkPipeline monoCoursePipelines[kPipelineCount]{};
    VkViewport viewport{0, 0, float(extent.width), float(extent.height), 0, .5f};
    VkRect2D scissor{{0, 0}, extent};
    vkCmdSetViewport(cmd_, 0, 1, &viewport);
    vkCmdSetScissor(cmd_, 0, 1, &scissor);
    const VkDescriptorSet descriptors = (recordMirror_ || recordMenuCar_ || recordCourseGlare_) ? mirrorSourceSet_ : descSet_;
    vkCmdBindDescriptorSets(cmd_, VK_PIPELINE_BIND_POINT_GRAPHICS, pipelineLayout_, 0, 1, &descriptors, 0, nullptr);
    const VkBuffer vertexBuffers[3] = {localVertices_.buffer ? localVertices_.buffer : vertexBuffer_.buffer, rectBuffer_.buffer,environmentCodes_.buffer};
    const VkDeviceSize zero[3] = {0, 0,0};
    vkCmdBindVertexBuffers(cmd_, 0, 3, vertexBuffers, zero);
    const uint32_t sceneOptions = (options_.smoothTextures ? kOptionSmoothTextures : 0u) | (options_.affine ? kOptionAffine : 0u) | (options_.mipmaps ? kOptionMipmaps : 0u);
    uint32_t boundPipeline = ~0u;
    int boundShadingRate = -1;
    int boundDepthBias = -1;
    int boundCabinDepth = 0;
    bool clipped = false;
    bool compositeDrawn = false; // one menu-car composite per 2D pass, even when a page appends two cars
    for (size_t i = first; i < last; i++) {
        const DrawItem& item = items[i];
        if ((item.space == kSpaceMirrorSource) != recordMirror_) continue;
        const bool menuCarItem = item.space == kSpaceMenuCar;
        const bool menuCarTexture = item.space == kSpaceMenuCarTexture;
        if (recordMenuCar_) {
            if (!menuCarItem) continue;
        } else if (menuCarItem ? menuCarActive_ : (menuCarTexture && (!menuCarActive_ || compositeDrawn))) continue;
        if (menuCarTexture) compositeDrawn = true;
        if (item.vertexCount == 0) continue;
        if(bool(item.courseState&0x01000000u)!=recordCourseGlare_)continue;
        if((recordMirror_ || recordNativeEnvironment_) && (item.courseState&0x02c00000u))continue;
        // The arena stores the uploaded ranges packed; this draw's physical first vertex and the bias back to the
        // virtual index the shader's native-model lookup needs.
        uint32_t physicalFirst = 0;
        int32_t vertexBias = 0;
        if (!VertexRange(item.firstVertex, item.vertexCount, physicalFirst, vertexBias)) {
            const uint64_t range = (uint64_t(item.firstVertex) << 32) | item.vertexCount;
            if (missingVertexRanges_.insert(range).second)
                std::printf("graphics: draw of %u vertices at %u was never uploaded, skipped\n",
                            item.vertexCount, item.firstVertex);
            continue;
        }
        // Reversed Z: disjoint ranges preserve depth within each layer and
        // guarantee that grass/curbs cannot overwrite occupied interior pixels.
        const int depthLayer=DepthBand(item,recordStereo_);
        if(boundCabinDepth!=depthLayer) {
            // Screen HUD must also remain in front of the cabin. Preserve
            // reversed-Z ordering within each layer, including its alpha draws.
            viewport.minDepth=depthLayer==3?.875f:depthLayer==2?.75f:depthLayer==1?.5f:0.f;
            viewport.maxDepth=depthLayer==3?1.f:depthLayer==2?.875f:depthLayer==1?.75f:.5f;
            vkCmdSetViewport(cmd_,0,1,&viewport);
            boundCabinDepth=depthLayer;
        }
        // Reject whole offscreen ranges before material classification and run splitting.
        // Only side planes are tested: visibility distance, detail, and near-plane
        // intersections are unchanged. Stereo retains geometry seen by either eye.
        // Imported ranges were already culled on CPU in AppendImportedCourse. Their
        // merged spans change with visibility; re-reading uncached mapped VRAM to
        // build a second bounds cache causes large frame stalls on long tracks.
        if (!item.courseState && !item.clearDepth && uint64_t(item.firstVertex) + item.vertexCount <= kMaxVertices &&
            ((recordStereo_ && item.space == kSpaceWorld) || recordNativeEnvironment_ ||
             (!recordStereo_ && item.space == kSpaceWorld && item.vertexCount >= 2048 &&
              !(item.brakeLit & 0x40000000u))) &&
            !auditNoFrustumCull) {
            ++culling_.tested;
            const auto& bounds = boundsCache_.Get(VertexAt(item.firstVertex,item.vertexCount), item.firstVertex, item.vertexCount);
            const float identity[]{1,0,0,0,0,1,0,0,0,0,1,0,0,0,0,1};
            const bool visible = recordStereo_ && !recordNativeEnvironment_ ?
                BoundsInStereo(bounds, stereoViews_.worldVP, item.mvp) : BoundsInView(bounds, identity, item.mvp);
            if (!visible) { ++culling_.culled; continue; }
        }
        bool singleRun=false,runCull=false;
        // GS culling was previously delayed until after texture sampling. Split
        // immutable runs without sorting/removing triangles, and reject their
        // backfaces before rasterization. The hint occupies unused brake bits.
        if(!item.courseState && !recordMirror_ && !(item.brakeLit & 0x40000000u) && item.firstVertex>=kModelSetVertexBase &&
           uint64_t(item.firstVertex)+item.vertexCount<=kMaxVertices && !auditNoNativeCull) {
            const uint64_t key=(uint64_t(item.firstVertex)<<32)|item.vertexCount;
            auto [found,added]=modelRasterRuns_.try_emplace(key);
            if(added) {
                bool native=false,allCompact=true;
                for(uint32_t v=0;v<item.vertexCount;v+=3) {
                    const uint32_t flags=vertexFlags_.at(item.firstVertex+v);native|=(flags & kModelNative)!=0;
                    bool compact=true;
                    for(uint32_t k=0;k<3 && v+k<item.vertexCount;++k) {
                        const auto f=vertexFlags_.at(item.firstVertex+v+k);
                        if(((f&kTextured)||(f&kMirrorTexture)) && !(f&kModelAtlasTexture))compact=false;
                    }
                    allCompact=allCompact && compact;
                    const bool cull=(flags & (kModelNative|kCullBack))==(kModelNative|kCullBack);
                    const bool depthWrite=NativeBlendWritesDepth(flags);
                    if(found->second.empty() || found->second.back().cull!=cull || found->second.back().depthWrite!=depthWrite || found->second.back().compact!=compact)
                        found->second.push_back({item.firstVertex+v,3,cull,compact,depthWrite});
                    else found->second.back().count+=3;
                }
                if((!native && found->second.size()==1) || ((!auditEnableCompactSplit || auditNoCompactSplit) && (!native || !allCompact)))found->second.clear();
            }
            if(found->second.size()==1) {
                singleRun=true;runCull=found->second.front().cull;
            } else if(!found->second.empty()) {
                std::vector<DrawItem> parts;for(const auto& run:found->second) {
                    auto part=item;part.firstVertex=run.first;part.vertexCount=run.count;
                    part.brakeLit|=0x40000000u|(run.cull?0x80000000u:0u);parts.push_back(part);
                }
                // Parts inherit their parent draw's decoded-texture decision,
                // not unrelated entries at the start of the main draw list.
                auto originalCached=std::move(cachedDraws_);
                cachedDraws_.assign(parts.size(),i<originalCached.size()?originalCached[i]:0);
                RecordItems(parts,0,parts.size(),extent,pipelines,i<sceneItems?parts.size():0);
                cachedDraws_=std::move(originalCached);
                // Recursive recording changes bindings, scissor and bias.
                boundPipeline=~0u;boundDepthBias=-1;boundCabinDepth=-1;boundShadingRate=-1;clipped=true;continue;
            }
        }

        // Menu cars share the HUD projection in stereo. Their clipping must move
        // with that plane rather than use a fixed framebuffer scissor.
        const bool hud = recordStereo_ && (item.space == kSpaceScreen || item.space == kSpaceMenuCar ||
                                           item.space == kSpaceMenuCarTexture);
        const bool hasClip = item.scissor[2] > item.scissor[0] && item.scissor[3] > item.scissor[1];
        const bool wantClip = hasClip && !hud;
        if (wantClip) {
            const float W = float(extent.width), H = float(extent.height);
            const int32_t x0 = std::clamp(int32_t(std::lround(item.scissor[0] * W)), 0, int32_t(extent.width));
            const int32_t y0 = std::clamp(int32_t(std::lround(item.scissor[1] * H)), 0, int32_t(extent.height));
            const int32_t x1 = std::clamp(int32_t(std::lround(item.scissor[2] * W)), x0, int32_t(extent.width));
            const int32_t y1 = std::clamp(int32_t(std::lround(item.scissor[3] * H)), y0, int32_t(extent.height));
            const VkRect2D rect{{x0, y0}, {uint32_t(x1 - x0), uint32_t(y1 - y0)}};
            vkCmdSetScissor(cmd_, 0, 1, &rect);
            clipped = true;
        } else if (clipped) {
            vkCmdSetScissor(cmd_, 0, 1, &scissor);
            clipped = false;
        }
        if (item.clearDepth) { // a sub-view: its own depth inside the scissor rectangle (reversed Z: 0 = far)
            VkClearAttachment clear{};
            clear.aspectMask = VK_IMAGE_ASPECT_DEPTH_BIT;
            clear.clearValue.depthStencil = {0.0f, 0};
            VkClearRect rect{};
            rect.rect = scissor;
            if (wantClip) {
                const float W = float(extent.width), H = float(extent.height);
                const int32_t x0 = std::clamp(int32_t(std::lround(item.scissor[0] * W)), 0, int32_t(extent.width));
                const int32_t y0 = std::clamp(int32_t(std::lround(item.scissor[1] * H)), 0, int32_t(extent.height));
                const int32_t x1 = std::clamp(int32_t(std::lround(item.scissor[2] * W)), x0, int32_t(extent.width));
                const int32_t y1 = std::clamp(int32_t(std::lround(item.scissor[3] * H)), y0, int32_t(extent.height));
                rect.rect = {{x0, y0}, {uint32_t(x1 - x0), uint32_t(y1 - y0)}};
            }
            rect.layerCount = recordLayers_;
            if (rect.rect.extent.width && rect.rect.extent.height) vkCmdClearAttachments(cmd_, 1, &clear, 1, &rect);
        }
        // The HUD mirror draws into the main pass with reversed winding. Cockpit mirrors use a separate target.
        const bool mirrorCar = (recordMirror_ || item.mirrorView == 3) && item.firstVertex >= kModelSetVertexBase;
        // Car mirror-mask glass samples the HUD hand texture in the mirror source
        // pass (the pass cannot sample its own target); that read shows up as
        // pink reflections. The car body already carries the solid coverage.
        if (mirrorCar && item.firstVertex < kMaxVertices && (vertexFlags_.at(size_t(item.firstVertex)) & kMirrorTexture)) continue;
        uint32_t which = item.blend==kBlendStockSurfaceEnvironment?8u:item.blend==kBlendNativeSurfaceEnvironment?7u:item.blend==kBlendNativeEnvironment?19u:item.blend < 4 ? item.blend : item.blend == kBlendAlpha ? 6u : (i >= sceneItems ? 5u : 4u);
        // Imported car body ranges can be authored in the alpha pass. In the
        // mirror that makes the whole car translucent; keep its coverage solid.
        if (mirrorCar && item.blend == kBlendAlpha) which = 4u;
        const bool cached = !singleRun && !(item.brakeLit & 0x40000000u) && !item.courseState && ((recordStereo_ && !recordMirror_) || recordNativeEnvironment_) && i < cachedDraws_.size() && cachedDraws_[i];
        // Menu body/wheel ranges carry kCarPaint on their first vertex. They are
        // single-sample screen draws even when the race scene uses MSAA. Leave
        // 2D UI, shadows/reflections, external textures and cache misses on the
        // general shader; the complete cached material path is shared with VR.
        const bool cachedMenu = cachedMenuShader_ && !recordStereo_ && !recordMirror_ && i >= sceneItems &&
            i < cachedDraws_.size() && cachedDraws_[i] && item.firstVertex < kMaxVertices &&
            (VertexAt(item.firstVertex)->flags & kCarPaint);
        bool modelOnly=false,authoredOnly=false;
        if(!item.courseState && !recordStereo2D_ && item.space != kSpaceMenuCarTexture && (!recordMirror_ || (!recordNativeEnvironment_ && !auditGeneralMirrorModels)) && (recordStereo_ || pipelines==pipelines_ || pipelines==msaaPipelines_) && item.firstVertex>=kModelSetVertexBase &&
           uint64_t(item.firstVertex)+item.vertexCount<=kPaintProbeVertexBase && !auditGeneralModelShader) {
            const uint64_t range=(uint64_t(item.firstVertex)<<32)|item.vertexCount;
            auto [found,added]=modelRanges_.try_emplace(range,uint8_t(1));
            if(added)for(uint32_t v=0;v<item.vertexCount;++v){
                const auto flags=vertexFlags_.at(size_t(item.firstVertex)+v);
                if(flags & kModelNative)found->second|=2;
                // The compact shader supports masked atlas mirrors only.
                // Untextured authored glass uses the general mirror UV path.
                if(((flags & kMirrorTexture) && !(flags & kModelAtlasTexture)) || ((flags & kTextured) && !(flags & kModelAtlasTexture))){found->second=false;break;}
            }
            modelOnly=(found->second&1)!=0;
            authoredOnly=modelOnly && !(found->second&2) && auditEnableAuthoredShader && !auditGeneralAuthoredShader;
        }
        // Native diffuse alpha stores the GS environment-pass weight, not
        // body coverage. Menu placement must not turn an opaque model into
        // an alpha-composited UI quad. Glass has its own explicit blend pass.
        const bool importedModel=item.firstVertex>=kModelSetVertexBase &&
            uint64_t(item.firstVertex)+item.vertexCount<=kPaintProbeVertexBase && item.space!=kSpaceMenuCarTexture;
        if(importedModel && item.blend==kBlendOpaque)which=21u;
        const bool modelCoverage=item.blend==kBlendModelCoverage;
        if(modelCoverage)which=20u;
        // GS glass/body coats can blend colour while still writing depth.
        // Preserve that coverage before later environment layers are drawn.
        if(!mirrorCar && item.blend==kBlendAlpha && NativeBlendWritesDepth(vertexFlags_.at(item.firstVertex)))which=5u;
        if(item.courseState&0x80000000u)which=(item.courseState&0x00800000u)?14u:(item.courseState&0x00400000u)?15u:(item.courseState&0x02000000u)?13u:(item.courseState&0x04000000u)?((item.courseState&0x08000000u)?17u:10u):(item.courseState&0x00200000u)?((item.courseState&0x08000000u)?18u:16u):item.blend==kBlendOpaque?12u:(item.courseState&0x08000000u)?11u:9u;
        // Palette-indexed HD UI uses the same equations in a small shader.
        // Mixing its contour path with the general model shader can hang Adreno.
        // Restrict this pipeline to UI ranges and compatible vertex flags.
        const bool monoUi=!recordStereo_ && !recordMirror_ && pipelines==pipelines_ && i>=sceneItems &&
            item.firstVertex>=TitleView::kVertexBase &&
            uint64_t(item.firstVertex)+item.vertexCount<=uint64_t(TitleView::kVertexBase)+TitleView::kVertexLimit;
        const bool stereoUi=recordStereo_ && recordStereo2D_ && !recordMirror_ && i>=sceneItems &&
            item.space==kSpaceScreen && uint64_t(item.firstVertex)+item.vertexCount<=kMaxVertices;
        bool uiOnly=(monoUi || stereoUi) && !auditGeneralUiShader;
        if(uiOnly)for(uint32_t v=0;v<item.vertexCount;++v){
            const auto flags=vertexFlags_.at(size_t(item.firstVertex)+v);
            if(!SupportsMenuShader(flags) || (stereoUi && (flags & kNearestUi))){uiOnly=false;break;}
        }
        // Generated world materials use the general shader, but must retain the
        // same peripheral shading rate as original track textures. Never apply
        // this to screen UI, mirrors, or mixed model ranges.
        bool generatedWorld=false;
        if(recordStereo_ && !recordStereo2D_ && !recordMirror_ && !recordCourseGlare_ && !recordNativeEnvironment_ && i<sceneItems && !hud &&
           !auditUnfoveatedGenerated) {
            // Imported-course storage contains only the course exporter material
            // contract. Its compact-texture bit is not a model audit flag here.
            // Merged spans vary with visibility: do not rescan every vertex per frame.
            if(item.courseState &&
               uint64_t(item.firstVertex)+item.vertexCount<=kMaxVertices)generatedWorld=true;
            else {
            const uint64_t range=(uint64_t(item.firstVertex)<<32)|item.vertexCount;
            auto [found,added]=generatedWorldRanges_.try_emplace(range,true);
            if(added)for(uint32_t v=0;v<item.vertexCount;++v) {
                const auto flags=vertexFlags_.at(size_t(item.firstVertex)+v);
                constexpr uint32_t allowed=kTextured|kRawTexture|kCarPaint|kExternalTexture|
                    (3u<<8)|kSemiTransparent|kCullBack|(3u<<kNearTierShift)|
                    kGeneratedMipTexture|kClampTextureRect|kModelClampU|kModelClampV;
                // Original course decal/filter markers share bits with native glass.
                // They remain course-only when no external image is bound.
                const uint32_t materialFlags=(flags & kExternalTexture)?flags:flags & ~(kCourseDecal|kCourseSoft);
                if((materialFlags & ~allowed) || ((flags & kExternalTexture) && !(flags & kGeneratedMipTexture))) {
                    found->second=false;break;
                }
            }
            generatedWorld=found->second;
            }
        }
        const bool monoCourse = item.courseState && !recordStereo_ && !recordMirror_ && !recordMenuCar_ &&
            !recordCourseGlare_ && !recordNativeEnvironment_ && i < sceneItems && !hud;
        if (monoCourse && !monoCoursePipelines[0])
            CreatePipelineSet(pipelines == msaaPipelines_ ? msaaSamples_ : VK_SAMPLE_COUNT_1_BIT,
                              monoCoursePipelines, false, 0, false, false, false, false, false, false, true, true);
        const bool courseOnly=(recordCourseGlare_ && recordStereo_) || ((monoCourse || generatedWorld || (recordMirror_ && !recordMenuCar_ && (recordNativeEnvironment_ ? (environmentCoursePipelines_[0] && !auditGeneralCourseEnv) : (mirrorCoursePipelines_[0]!=VK_NULL_HANDLE)))) && item.courseState && !auditGeneralCourseShader);
        if(auditCabinPipelines && item.cabinDepth==1) {
            static std::set<uint64_t> logged;
            const uint64_t key=(uint64_t(item.firstVertex)<<32)|item.vertexCount;
            if(logged.insert(key).second) {
                size_t fallback=0,mirror=0;uint32_t flags=0;
                for(uint32_t v=0;v<item.vertexCount;++v){const auto f=vertexFlags_.at(item.firstVertex+v);flags|=f;fallback+=bool((f&kTextured)&&!(f&kModelAtlasTexture));mirror+=bool(f&kMirrorTexture);}
                std::printf("Cabin pipeline: first=%u vertices=%u blend=%u model=%d cached=%d world=%d flags=%08x fallback=%zu mirror=%zu\n",item.firstVertex,item.vertexCount,item.blend,int(modelOnly),int(cached),int(generatedWorld),flags,fallback,mirror);
            }
        }
        const bool controlsRange=item.firstVertex>=kVrDrivingVertexBase &&
            uint64_t(item.firstVertex)+item.vertexCount<=uint64_t(kVrDrivingVertexBase)+kVrDrivingVertexLimit;
        const bool cabinRange=item.firstVertex>=kCockpitVertexBase &&
            uint64_t(item.firstVertex)+item.vertexCount<=uint64_t(kCockpitVertexBase)+kCockpitVertexLimit;
        bool controlsOnly=false;
        if(recordStereo_ && !recordStereo2D_ && !recordMirror_ && !hud &&
           (controlsRange || cabinRange) &&
           !auditGeneralControls) {
            const uint64_t range=(uint64_t(item.firstVertex)<<32)|item.vertexCount;
            auto [found,added]=controlsRanges_.try_emplace(range,true);
            if(added)for(uint32_t v=0;v<item.vertexCount;++v){
                const auto flags=vertexFlags_.at(size_t(item.firstVertex)+v);
                constexpr uint32_t allowed=kTextured|kExternalTexture|kHandTexture|kModelClampU|kModelClampV;
                if((flags&~allowed) || ((flags&kTextured) && !(flags&(kHandTexture|kExternalTexture)))){found->second=false;break;}
            }
            controlsOnly=found->second;
        }
        const bool cachedWorld = generatedWorld && cached && !auditGeneralCachedWorld;
        if (cachedWorld) ++cachedWorldDraws_;
        const bool hardwareCull=(runCull || (item.brakeLit & 0x80000000u)!=0) && !mirrorCar;
        const uint32_t pipelineKey = (controlsOnly?8192u:0u)+(cachedWorld?4096u:0u)+(modelCoverage?2048u:0u)+(authoredOnly?1024u:0u)+(hardwareCull?256u:0u)+which + (courseOnly ? 320 : generatedWorld && !cached ? 192 : uiOnly ? 160 : modelOnly ? 128 : cachedMenu ? 96 : cached ? (hud ? 64 : 32) : 0);
        if (pipelineKey != boundPipeline) {
            vkCmdBindPipeline(cmd_, VK_PIPELINE_BIND_POINT_GRAPHICS, controlsOnly ? stereoControlsPipelines_[which] : cachedWorld ? stereoCachedWorldPipelines_[which] : courseOnly ? (recordCourseGlare_ ? courseGlareStereoPipelines_[which] : recordNativeEnvironment_ ? environmentCoursePipelines_[which] : recordMirror_ ? mirrorCoursePipelines_[which] : monoCourse ? monoCoursePipelines[which] : stereoCoursePipelines_[which]) : generatedWorld && !cached ? stereoWorldPipelines_[which] : uiOnly ? (recordStereo_?stereoUiPipelines_[which]:uiPipelines_[which]) : authoredOnly ? (recordStereo_ ? stereoAuthoredPipelines_[which] : pipelines==msaaPipelines_ ? msaaAuthoredPipelines_[which] : authoredPipelines_[which]) : modelOnly ? (recordStereo_ ? (hardwareCull?stereoModelCullPipelines_[which]:stereoModelPipelines_[which]) : pipelines==msaaPipelines_ ? (hardwareCull?msaaModelCullPipelines_[which]:msaaModelPipelines_[which]) : hardwareCull?modelCullPipelines_[which]:modelPipelines_[which]) : cachedMenu ? cachedMenuPipelines_[which] : cached ? (recordNativeEnvironment_ ? environmentPipelines_[which] : recordStereo2D_ ? (hud ? stereo2dCachedHudPipelines_[which] : stereo2dPipelines_[which]) : hud ? cachedHudPipelines_[which] : cachedPipelines_[which]) : pipelines[which]);
            const float k = modelCoverage ? 0.f : which == 0 ? 0.5f : 0.25f;
            const float constants[4] = {k, k, k, 1.0f};
            vkCmdSetBlendConstants(cmd_, constants);
            boundPipeline = pipelineKey;
        }
        if (recordStereo_ && !recordMirror_ && context_.ShadingRate() && cmdSetShadingRate_) {
            const bool coarse = item.softParticle==1 && which == 1 && item.stpPass == 2 &&
                                (softParticleRateSamples_ & stereoSamples_) != 0;
            const bool cutout=item.courseState && item.softParticle==2 && !auditCoarseCourseCutouts;
            const int rate = coarse ? 2 : ((cached || modelOnly || generatedWorld) && !hud && !cutout ? 1 : 0);
            if (rate != boundShadingRate) {
                const VkExtent2D size{coarse ? 2u : 1u, coarse ? 2u : 1u};
                const VkFragmentShadingRateCombinerOpKHR ops[2] = {VK_FRAGMENT_SHADING_RATE_COMBINER_OP_KEEP_KHR,
                    rate == 1 ? VK_FRAGMENT_SHADING_RATE_COMBINER_OP_REPLACE_KHR : VK_FRAGMENT_SHADING_RATE_COMBINER_OP_KEEP_KHR};
                cmdSetShadingRate_(cmd_, &size, ops);
                boundShadingRate = rate;
            }
        }
        const bool modelPaint = item.firstVertex < kMaxVertices &&
            (VertexAt(item.firstVertex)->flags & kModelReflection);
        // Imported clearcoat reuses the exact opaque surface. The PS1 decal
        // bias can reveal hidden panels through the body, and its slope term
        // grows without bound on nearly edge-on triangles. Keep the native
        // paint pass at its authored depth; retain decal bias for PS1 layers.
        const int depthBias = which < 4 && !modelPaint && !modelCoverage;
        if (depthBias != boundDepthBias) {
            vkCmdSetDepthBias(cmd_, depthBias ? 4096.0f : 0.0f, 0.0f, depthBias ? 8.0f : 0.0f);
            boundDepthBias = depthBias;
        }
        FrameParams params;
        std::memcpy(params.mvp, item.mvp, sizeof(params.mvp));
        params.nativeModelRotation=item.nativeModelRotation;
        params.vertexBias = vertexBias;
        params.paint = item.paint;
        params.brakeLit = item.brakeLit & 0x3fffffffu;
        if(item.courseState){params.paint=item.courseState;std::memcpy(&params.brakeLit,&item.courseGain,sizeof(float));}
        params.stpPass = (mirrorCar && item.blend == kBlendAlpha) ? 0u : item.stpPass;
        const bool sceneLike = i < sceneItems || item.space == kSpaceMenuCar || importedModel;
        params.options = sceneLike ? sceneOptions : 0u;
        if(item.headlightReceiver && !recordMirror_ && !recordCourseGlare_ && !recordNativeEnvironment_) params.options |= 0x80000000u;
        if(modelCoverage)params.options|=256u;
        // The stock reflection pass reads the game's blue chrome env map. In the
        // mirror that hue repaints car bodies (red reads as pink), so flag it.
        if ((recordMirror_ || item.mirrorView) && item.blend == kBlendStockSurfaceEnvironment) params.options |= kOptionMirrorStockReflection;
        if(sceneLike && nativeCameraActive_)params.options|=16u;
        if (sceneLike && !recordMirror_ && (recordMenuCar_ || (recordStereo_ ? stereoSamples_ : msaaSamples_) != VK_SAMPLE_COUNT_1_BIT)) params.options |= 4u;
        params.space = item.space;   // read by the stereo shader only
        params.eye = recordEye_;
        params.options |= (item.mirrorView ? item.mirrorView : (recordMirror_ ? 1u : 0u)) << kOptionMirrorViewShift;
        // Camera and mirror Draw Distance are separate; the cockpit mirror pass is always the mirror's own range, and a
        // mirror overlaid in the main pass carries DrawItem::mirrorView. The sky sits at infinity and the paint-probe
        // environment capture keeps its own range.
        const float distance = recordMirror_ || item.mirrorView ? options_.mirrorFarClip : options_.farClip;
        params.farClip = sceneLike && !recordNativeEnvironment_ && item.space != kSpaceSky ? distance : 0.0f;
        if (hud) for (int k = 0; k < 4; ++k) params.hudClip[k] = hasClip ? item.scissor[k] * 2 - 1 : (k < 2 ? -1.0f : 1.0f);
        vkCmdPushConstants(cmd_, pipelineLayout_, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0,
                           sizeof(FrameParams), &params);
        if(courseOnly && !item.clearDepth && !(item.vertexCount%3) && !(item.courseState&0x00400000u) &&
           courseBatchIndices_.buffer && !auditNoCourseBatches) {
            size_t end=i+1;uint64_t count=item.vertexCount;
            while(end<last && (end<sceneItems)==(i<sceneItems)) {
                const auto& next=items[end];
                if(next.vertexCount%3 || !SameCourseDrawState(item,next,recordStereo_ && foveation_>0 && !auditCoarseCourseCutouts))break;
                count+=next.vertexCount;++end;
            }
            if((end>i+1 || !courseIndexMap_.empty()) && (uint64_t(courseBatchCursor_)+count)*sizeof(uint32_t)<=courseBatchIndices_.size) {
                const uint32_t begin=courseBatchCursor_;
                auto* indices=static_cast<uint32_t*>(courseBatchIndices_.mapped);
                uint32_t cursor=begin;
                for(size_t draw=i;draw<end;++draw) {
                    const auto& span=items[draw];
                    uint32_t physicalSpan=0;int32_t ignoredBias=0;
                    if(!VertexRange(span.firstVertex,span.vertexCount,physicalSpan,ignoredBias))throw std::runtime_error("course batch contains a missing vertex range");
                    const uint32_t offset=span.firstVertex-courseIndexBase_;
                    if(uint64_t(offset)+span.vertexCount<=courseIndexMap_.size()) {
                        const uint32_t* map=courseIndexMap_.data()+offset;
                        for(uint32_t v=0;v<span.vertexCount;++v)indices[cursor+v]=physicalSpan+(map[v]-offset);
                    } else std::iota(indices+cursor,indices+cursor+span.vertexCount,physicalSpan);
                    cursor+=span.vertexCount;
                }
                courseBatchCursor_=cursor;
                vkCmdBindIndexBuffer(cmd_,courseBatchIndices_.buffer,0,VK_INDEX_TYPE_UINT32);
                vkCmdDrawIndexed(cmd_,uint32_t(count),1,begin,0,0);
                courseDrawsMerged_+=uint32_t(end-i-1);i=end-1;continue;
            }
        }
        if(item.firstVertex>=kModelSetVertexBase && item.firstVertex<kPaintProbeVertexBase) {
            const uint32_t relative=item.firstVertex-kModelSetVertexBase;
            const uint32_t slot=relative/kModelSetVertexStride,offset=relative%kModelSetVertexStride;
            if(offset+item.vertexCount<=carIndexCount_[slot] && physicalFirst>=offset) {
                vkCmdBindIndexBuffer(cmd_,carIndices_[slot].buffer,0,VK_INDEX_TYPE_UINT32);
                vkCmdDrawIndexed(cmd_,item.vertexCount,1,offset,int32_t(physicalFirst-offset),0);
                continue;
            }
        }
        vkCmdDraw(cmd_, item.vertexCount, 1, physicalFirst, 0);
    }
}

// A fixed-size mono target replaces the HUD mirror pass in cockpit mode.
// It uses the same low-detail draw list, with no CPU readback or extra eye passes.
void VkSceneRenderer::RecordMirrorPass(const std::vector<DrawItem>& items, size_t sceneItems) {
    size_t first = 0, last = 0;
    for (size_t i = 0; i < std::min(sceneItems, items.size()); ++i) {
        if (items[i].space != kSpaceMirrorSource) continue;
        if (!last) first = i;
        last = i + 1;
    }
    if (!last && mirrorInitialized_) return;
    const bool msaa = mirrorMsaa_.image != VK_NULL_HANDLE && mirrorMsaaDepth_.image != VK_NULL_HANDLE;
    Transition(cmd_, mirrorColor_.image, VK_IMAGE_ASPECT_COLOR_BIT,
        mirrorInitialized_ ? VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL : VK_IMAGE_LAYOUT_UNDEFINED,
        VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, mirrorInitialized_ ? VkAccessFlags(VK_ACCESS_SHADER_READ_BIT) : VkAccessFlags(0),
        VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT, mirrorInitialized_ ? VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT : VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,
        VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT);
    CreatePipelineSet(msaa ? msaaSamples_ : VK_SAMPLE_COUNT_1_BIT,mirrorCoursePipelines_,false,0,false,false,false,false,false,false,true,true);
    const Image& mirrorDepth = msaa ? mirrorMsaaDepth_ : mirrorDepth_;
    Transition(cmd_, mirrorDepth.image, VK_IMAGE_ASPECT_DEPTH_BIT, VK_IMAGE_LAYOUT_UNDEFINED,
        VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL, 0, VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,
        VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT);
    if (msaa)
        Transition(cmd_, mirrorMsaa_.image, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_UNDEFINED,
            VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, 0, VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,
            VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT);
    RenderTarget target;
    target.colorView = msaa ? mirrorMsaa_.view : mirrorColor_.view;
    target.colorFormat = colorFormat_;
    target.depthView = mirrorDepth.view;
    target.depthFormat = kDepthFormat;
    target.extent = kMirrorExtent;
    target.samples = msaa ? msaaSamples_ : VK_SAMPLE_COUNT_1_BIT;
    BeginTargetRendering(target, {VK_ATTACHMENT_LOAD_OP_CLEAR, msaa ? mirrorColor_.view : VK_NULL_HANDLE, msaa});
    recordMirror_ = true;
    RecordItems(items, first, last, kMirrorExtent, msaa ? msaaPipelines_ : pipelines_, sceneItems);
    recordMirror_ = false;
    EndTargetRendering();
    Transition(cmd_, mirrorColor_.image, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
        VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT,
        VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT);
    mirrorInitialized_ = true;
}

void VkSceneRenderer::BindRearView(VkImageView view, bool menuCar) {
    if (!view || !descSet_) return;
    VkDescriptorImageInfo info{decodedSampler_, view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
    VkWriteDescriptorSet write{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
    write.dstSet = descSet_;
    write.dstBinding = 6;
    write.descriptorCount = 1;
    write.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    write.pImageInfo = &info;
    vkUpdateDescriptorSets(device_, 1, &write, 0, nullptr);
    rearViewIsMenuCar_ = menuCar;
}

// The composite's descriptor set follows the current scene colour view and the depth of field source (the
// BindRearView pattern): written when either view changed, once per scene-target rebuild.
void VkSceneRenderer::EnsureCompositeSceneBinding() {
    const VkImageView dofView = options_.depthOfField && dofAvailable_ ? dofBlur_.view : compositeBlack_.view;
    if (!compositeSet_ || (compositeSceneView_ == sceneColor_.view && compositeDofView_ == dofView)) return;
    const VkDescriptorImageInfo scene{decodedSampler_, sceneColor_.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
    const VkDescriptorImageInfo bloom{decodedSampler_, options_.bloom ? bloomB_.view : compositeBlack_.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
    const VkDescriptorImageInfo dof{decodedSampler_, dofView, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
    const VkDescriptorImageInfo* sources[3] = {&scene, &bloom, &dof};
    VkWriteDescriptorSet writes[3]{};
    for (uint32_t i = 0; i < 3; i++) {
        writes[i].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        writes[i].dstSet = compositeSet_;
        writes[i].dstBinding = i;
        writes[i].descriptorCount = 1;
        writes[i].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        writes[i].pImageInfo = sources[i];
    }
    vkUpdateDescriptorSets(device_, 3, writes, 0, nullptr);
    compositeSceneView_ = sceneColor_.view;
    compositeDofView_ = dofView;
}

// The bloom passes' descriptor sets follow the scene and bloom views (the BindRearView pattern): written
// after every scene-target rebuild, one set per pass pinning that pass's source (the bright-pass reads the
// scene, the two blur passes read the previous pass's result; the unused sampler binds the 1x1 black).
void VkSceneRenderer::WriteBloomBindings() {
    if (!bloomSets_[0]) return;
    const VkDescriptorImageInfo scene{decodedSampler_, sceneColor_.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
    const VkDescriptorImageInfo black{decodedSampler_, compositeBlack_.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
    const VkDescriptorImageInfo bright{decodedSampler_, bloomB_.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
    const VkDescriptorImageInfo blurred{decodedSampler_, bloomA_.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
    const VkDescriptorImageInfo* sources[3][2] = {{&scene, &black}, {&black, &bright}, {&black, &blurred}};
    VkWriteDescriptorSet writes[6]{};
    for (uint32_t i = 0; i < 3; i++)
        for (uint32_t b = 0; b < 2; b++) {
            VkWriteDescriptorSet& write = writes[i * 2 + b];
            write.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
            write.dstSet = bloomSets_[i];
            write.dstBinding = b;
            write.descriptorCount = 1;
            write.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
            write.pImageInfo = sources[i][b];
        }
    vkUpdateDescriptorSets(device_, 6, writes, 0, nullptr);
}

// The bloom chain of the composite (bloom.frag): bright-pass + half-res downsample of the scene colour into
// bloomB_, the horizontal Gaussian over it into bloomA_, the vertical Gaussian over that back into bloomB_
// (whose view the composite's bloom sampler binds). Every pass pair on a shared image gets its own explicit
// Transition, like the composite -> 2D pair of DrawScenePass.
void VkSceneRenderer::RecordBloomPass() {
    const VkExtent2D half = bloomExtent_;
    RenderTarget target;
    target.colorFormat = colorFormat_;
    target.extent = half;
    target.layers = 1;
    BloomPassParams bloom{};
    bloom.texel[0] = 1.0f / float(half.width);
    bloom.texel[1] = 1.0f / float(half.height);
    bloom.threshold = 0.45f; // the 0.10 soft knee of the bright-pass lives in bloom.frag
    VkViewport viewport{0, 0, float(half.width), float(half.height), 0, 1};
    VkRect2D scissor{{0, 0}, half};
    auto drawPass = [&](uint32_t mode, const Image& destination, VkDescriptorSet set) {
        target.colorView = destination.view;
        BeginTargetRendering(target, {VK_ATTACHMENT_LOAD_OP_CLEAR});
        vkCmdBindPipeline(cmd_, VK_PIPELINE_BIND_POINT_GRAPHICS, bloomPipeline_);
        vkCmdBindDescriptorSets(cmd_, VK_PIPELINE_BIND_POINT_GRAPHICS, bloomPipelineLayout_, 0, 1, &set, 0, nullptr);
        bloom.mode = float(mode);
        vkCmdPushConstants(cmd_, bloomPipelineLayout_, VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(bloom), &bloom);
        vkCmdSetViewport(cmd_, 0, 1, &viewport);
        vkCmdSetScissor(cmd_, 0, 1, &scissor);
        vkCmdDraw(cmd_, 3, 1, 0, 0);
        EndTargetRendering();
    };
    // Mode 0: the bright-pass + downsample of the scene colour into bloomB_.
    Transition(cmd_, bloomB_.image, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, 0,
               VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT);
    drawPass(0, bloomB_, bloomSets_[0]);
    // Mode 1: the horizontal Gaussian over bloomB_ into bloomA_.
    Transition(cmd_, bloomB_.image, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
               VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT);
    Transition(cmd_, bloomA_.image, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, 0,
               VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT);
    drawPass(1, bloomA_, bloomSets_[1]);
    // Mode 2: the vertical Gaussian over bloomA_ into bloomB_.
    Transition(cmd_, bloomA_.image, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
               VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT);
    Transition(cmd_, bloomB_.image, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
               VK_ACCESS_SHADER_READ_BIT, VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT);
    drawPass(2, bloomB_, bloomSets_[2]);
    // The composite's bloom sampler reads bloomB_.
    Transition(cmd_, bloomB_.image, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
               VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT);
}

// The depth of field set follows the scene colour and depth views (the BindRearView pattern): written after
// every scene-target rebuild. The depth view is declared SHADER_READ_ONLY; RecordDofPass transitions the image
// there from the scene pass's attachment layout.
void VkSceneRenderer::WriteDofBindings() {
    if (!dofSet_) return;
    const VkDescriptorImageInfo scene{decodedSampler_, sceneColor_.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
    const VkDescriptorImageInfo depth{depthSampler_, sceneDepth_.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
    VkWriteDescriptorSet writes[2]{};
    for (uint32_t i = 0; i < 2; i++) {
        writes[i].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        writes[i].dstSet = dofSet_;
        writes[i].dstBinding = i;
        writes[i].descriptorCount = 1;
        writes[i].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        writes[i].pImageInfo = i == 0 ? &scene : &depth;
    }
    vkUpdateDescriptorSets(device_, 2, writes, 0, nullptr);
}

// The depth of field pass (dof.frag): the scene colour and the stored scene depth into the half-res disc blur.
// The scene pass wrote depth (PassOptions::storeDepth) for this read; the depth stays SHADER_READ_ONLY until the
// next frame starts from UNDEFINED. The multisampled depth uses the sampler2DMS variant.
void VkSceneRenderer::RecordDofPass() {
    const VkExtent2D half = bloomExtent_;
    Transition(cmd_, sceneDepth_.image, VK_IMAGE_ASPECT_DEPTH_BIT, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL,
               VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT,
               VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT);
    RenderTarget target;
    target.colorFormat = colorFormat_;
    target.extent = half;
    target.layers = 1;
    target.colorView = dofBlur_.view;
    DofParams dof{};
    dof.texel[0] = 1.0f / float(half.width);
    dof.texel[1] = 1.0f / float(half.height);
    dof.focus = dofFocus_;
    dof.zNear = dofNear_;
    Transition(cmd_, dofBlur_.image, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, 0,
               VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT);
    BeginTargetRendering(target, {VK_ATTACHMENT_LOAD_OP_CLEAR});
    vkCmdBindPipeline(cmd_, VK_PIPELINE_BIND_POINT_GRAPHICS, sceneMsaa_.image != VK_NULL_HANDLE ? dofMsPipeline_ : dofPipeline_);
    vkCmdBindDescriptorSets(cmd_, VK_PIPELINE_BIND_POINT_GRAPHICS, dofPipelineLayout_, 0, 1, &dofSet_, 0, nullptr);
    vkCmdPushConstants(cmd_, dofPipelineLayout_, VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(dof), &dof);
    VkViewport viewport{0, 0, float(half.width), float(half.height), 0, 1};
    VkRect2D scissor{{0, 0}, half};
    vkCmdSetViewport(cmd_, 0, 1, &viewport);
    vkCmdSetScissor(cmd_, 0, 1, &scissor);
    vkCmdDraw(cmd_, 3, 1, 0, 0);
    EndTargetRendering();
    // The composite's depth of field sampler reads dofBlur_.
    Transition(cmd_, dofBlur_.image, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
               VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT);
}

// Sampling a depth format is not core-guaranteed for every usage / sample count: the answer comes from the
// device, not from an assumption about D32_SFLOAT. False disables the effect (one log line per scene rebuild).
bool VkSceneRenderer::SampleableDepth(VkSampleCountFlagBits samples) const {
    VkImageFormatProperties properties{};
    const VkResult result = vkGetPhysicalDeviceImageFormatProperties(physical_, kDepthFormat, VK_IMAGE_TYPE_2D,
        VK_IMAGE_TILING_OPTIMAL, VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT, 0, &properties);
    const bool sampleable = result == VK_SUCCESS && (properties.sampleCounts & samples) != 0;
    if (!sampleable)
        std::fprintf(stderr, "graphics: depth of field unavailable (depth not sampleable at %ux)\n", uint32_t(samples));
    return sampleable;
}

void VkSceneRenderer::SetDepthOfFieldFocus(float metres, float zNear) {
    dofFocus_ = std::max(metres, 0.0f);
    dofNear_ = zNear;
}

// One-shot upload of the composite's 1x1 black bloom source (the handImage_ pattern).
void VkSceneRenderer::UploadCompositeBlack() {
    if (!compositeBlackPending_) return;
    VkImageMemoryBarrier barrier{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
    barrier.srcQueueFamilyIndex = barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    barrier.image = compositeBlack_.image; barrier.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    barrier.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED; barrier.newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
    barrier.dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
    vkCmdPipelineBarrier(cmd_, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
        0, 0, nullptr, 0, nullptr, 1, &barrier);
    VkBufferImageCopy copy{}; copy.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
    copy.imageExtent = {1, 1, 1};
    vkCmdCopyBufferToImage(cmd_, compositeBlackUpload_.buffer, compositeBlack_.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &copy);
    barrier.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL; barrier.newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    barrier.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT; barrier.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
    vkCmdPipelineBarrier(cmd_, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,
        0, 0, nullptr, 0, nullptr, 1, &barrier);
    compositeBlackPending_ = false;
}

void VkSceneRenderer::EnsureMenuCarTarget(VkExtent2D extent) {
    const VkSampleCountFlagBits samples = ClampSamples(options_.msaa);
    if (extent.width == 0 || extent.height == 0 || colorFormat_ == VK_FORMAT_UNDEFINED) return;
    if (menuCarColor_.image && menuCarExtent_.width == extent.width && menuCarExtent_.height == extent.height && menuCarSamples_ == samples) return;
    vkDeviceWaitIdle(device_);
    DestroyImage(menuCarColor_);
    DestroyImage(menuCarMsaa_);
    DestroyImage(menuCarDepth_);
    DestroyPipelineSet(menuCarPipelines_);
    menuCarExtent_ = extent;
    menuCarSamples_ = samples;
    menuCarColor_ = CreateImage(extent, colorFormat_, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
                                VK_SAMPLE_COUNT_1_BIT, VK_IMAGE_ASPECT_COLOR_BIT);
    if (samples != VK_SAMPLE_COUNT_1_BIT) menuCarMsaa_ = CreateImage(extent, colorFormat_, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT, samples, VK_IMAGE_ASPECT_COLOR_BIT);
    menuCarDepth_ = CreateImage(extent, kDepthFormat, VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT, samples, VK_IMAGE_ASPECT_DEPTH_BIT);
    CreatePipelineSet(samples, menuCarPipelines_);
    menuCarInitialized_ = false;
    rearViewIsMenuCar_ = false; // the target view changed; Draw rebinds it
}

// The menu/showroom car is 3D but sits in the middle of a 2D frame. Render only its items into a
// multisampled target, resolve, and let the 2D list composite it at the same position.
void VkSceneRenderer::RecordMenuCarPass(const std::vector<DrawItem>& items) {
    const bool resolve = menuCarSamples_ != VK_SAMPLE_COUNT_1_BIT;
    if (!menuCarColor_.image || (resolve && !menuCarMsaa_.image)) return;
    Transition(cmd_, menuCarColor_.image, VK_IMAGE_ASPECT_COLOR_BIT,
        menuCarInitialized_ ? VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL : VK_IMAGE_LAYOUT_UNDEFINED,
        VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
        menuCarInitialized_ ? VkAccessFlags(VK_ACCESS_SHADER_READ_BIT) : VkAccessFlags(0),
        VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,
        menuCarInitialized_ ? VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT : VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,
        VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT);
    if (resolve) Transition(cmd_, menuCarMsaa_.image, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_UNDEFINED,
        VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, 0, VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,
        VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT);
    Transition(cmd_, menuCarDepth_.image, VK_IMAGE_ASPECT_DEPTH_BIT, VK_IMAGE_LAYOUT_UNDEFINED,
        VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL, 0, VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,
        VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT);
    RenderTarget target;
    target.colorView = resolve ? menuCarMsaa_.view : menuCarColor_.view;
    target.colorFormat = colorFormat_;
    target.depthView = menuCarDepth_.view;
    target.depthFormat = kDepthFormat;
    target.extent = menuCarExtent_;
    target.samples = menuCarSamples_;
    BeginTargetRendering(target, {VK_ATTACHMENT_LOAD_OP_CLEAR, resolve ? menuCarColor_.view : VK_NULL_HANDLE, resolve, true});
    recordMenuCar_ = true;
    RecordItems(items, 0, items.size(), menuCarExtent_, menuCarPipelines_, items.size());
    // The GS destination alpha is a reflection weight. Resolve opaque model
    // coverage after those reflections, without changing the accumulated colour.
    std::vector<DrawItem> coverage;
    for(const auto& item:items)if(item.space==kSpaceMenuCar && item.blend==kBlendOpaque &&
        item.firstVertex>=kModelSetVertexBase && uint64_t(item.firstVertex)+item.vertexCount<=kPaintProbeVertexBase) {
        auto draw=item;draw.blend=kBlendModelCoverage;coverage.push_back(draw);
    }
    RecordItems(coverage,0,coverage.size(),menuCarExtent_,menuCarPipelines_,coverage.size());
    recordMenuCar_ = false;
    EndTargetRendering();
    Transition(cmd_, menuCarColor_.image, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
        VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT,
        VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT);
    menuCarInitialized_ = true;
}

void VkSceneRenderer::UploadPaintEnvironment() {
    if(!paintPending_)return;
    auto barrier=[&](Image& image,VkImageLayout from,VkImageLayout to,VkAccessFlags src,VkAccessFlags dst,uint32_t mip,uint32_t count) {
        VkImageMemoryBarrier b{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};b.image=image.image;
        b.srcQueueFamilyIndex=b.dstQueueFamilyIndex=VK_QUEUE_FAMILY_IGNORED;
        b.oldLayout=from;b.newLayout=to;b.srcAccessMask=src;b.dstAccessMask=dst;
        b.subresourceRange={VK_IMAGE_ASPECT_COLOR_BIT,mip,count,0,6};
        vkCmdPipelineBarrier(cmd_,VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,0,0,nullptr,0,nullptr,1,&b);
    };
    barrier(paintStudio_,VK_IMAGE_LAYOUT_UNDEFINED,VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,0,VK_ACCESS_TRANSFER_WRITE_BIT,0,kPaintEnvironmentMips);
    VkBufferImageCopy copy{};copy.imageSubresource={VK_IMAGE_ASPECT_COLOR_BIT,0,0,6};copy.imageExtent={kPaintEnvironmentSize,kPaintEnvironmentSize,1};
    vkCmdCopyBufferToImage(cmd_,paintUpload_.buffer,paintStudio_.image,VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,1,&copy);
    for(uint32_t mip=0;mip<kPaintEnvironmentMips;++mip) {
        barrier(paintStudio_,VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,VK_ACCESS_TRANSFER_WRITE_BIT,VK_ACCESS_TRANSFER_READ_BIT,mip,1);
        if(mip+1==kPaintEnvironmentMips)break;
        VkImageBlit blit{};blit.srcSubresource={VK_IMAGE_ASPECT_COLOR_BIT,mip,0,6};blit.dstSubresource={VK_IMAGE_ASPECT_COLOR_BIT,mip+1,0,6};
        blit.srcOffsets[1]={int32_t(kPaintEnvironmentSize>>mip),int32_t(kPaintEnvironmentSize>>mip),1};
        blit.dstOffsets[1]={int32_t(kPaintEnvironmentSize>>(mip+1)),int32_t(kPaintEnvironmentSize>>(mip+1)),1};
        vkCmdBlitImage(cmd_,paintStudio_.image,VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,paintStudio_.image,VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,1,&blit,VK_FILTER_LINEAR);
    }
    barrier(paintStudio_,VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,VK_ACCESS_TRANSFER_READ_BIT,VK_ACCESS_SHADER_READ_BIT,0,kPaintEnvironmentMips);
    barrier(paintCourse_,VK_IMAGE_LAYOUT_UNDEFINED,VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,0,VK_ACCESS_TRANSFER_WRITE_BIT,0,kPaintEnvironmentMips);
    const VkClearColorValue sky{{.35f,.43f,.55f,1}};const VkImageSubresourceRange range{VK_IMAGE_ASPECT_COLOR_BIT,0,kPaintEnvironmentMips,0,6};
    vkCmdClearColorImage(cmd_,paintCourse_.image,VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,&sky,1,&range);
    barrier(paintCourse_,VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,VK_ACCESS_TRANSFER_WRITE_BIT,VK_ACCESS_SHADER_READ_BIT,0,kPaintEnvironmentMips);
    paintPending_=false;paintCourseInitialized_=true;
}

void VkSceneRenderer::BakePaintEnvironment(const std::array<std::vector<DrawItem>,6>& faces) {
    // One small static probe per course load. No extra race-frame submissions.
    WaitFrame();FlushFrameUploads();
    std::vector<DrawItem> combined;for(const auto& face:faces)combined.insert(combined.end(),face.begin(),face.end());
    PrepareDecodedTextures(combined,combined.size());
    Check(vkResetFences(device_,1,&fence_),"vkResetFences(paint)");
    Check(vkResetCommandBuffer(cmd_,0),"vkResetCommandBuffer(paint)");
    VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};Check(vkBeginCommandBuffer(cmd_,&begin),"vkBeginCommandBuffer(paint)");
    UploadLocalVertices(false);
    UploadHandImage();UploadModelImage();UploadGeneratedImage();UploadDecodedTextures();UploadPaintEnvironment();
    auto barrier=[&](VkImageLayout from,VkImageLayout to,VkAccessFlags src,VkAccessFlags dst,uint32_t mip,uint32_t count) {
        VkImageMemoryBarrier b{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};b.image=paintCourse_.image;
        b.srcQueueFamilyIndex=b.dstQueueFamilyIndex=VK_QUEUE_FAMILY_IGNORED;
        b.oldLayout=from;b.newLayout=to;b.srcAccessMask=src;b.dstAccessMask=dst;b.subresourceRange={VK_IMAGE_ASPECT_COLOR_BIT,mip,count,0,6};
        vkCmdPipelineBarrier(cmd_,VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,0,0,nullptr,0,nullptr,1,&b);
    };
    barrier(VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,VK_ACCESS_SHADER_READ_BIT,VK_ACCESS_TRANSFER_WRITE_BIT,0,kPaintEnvironmentMips);
    barrier(VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,VK_ACCESS_TRANSFER_WRITE_BIT,VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,0,1);
    const VkExtent2D size{kPaintEnvironmentSize,kPaintEnvironmentSize};
    auto depth=CreateImage(size,kDepthFormat,VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT,VK_SAMPLE_COUNT_1_BIT,VK_IMAGE_ASPECT_DEPTH_BIT);
    Transition(cmd_,depth.image,VK_IMAGE_ASPECT_DEPTH_BIT,VK_IMAGE_LAYOUT_UNDEFINED,VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL,0,VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT);
    const std::array<float,3> saved{clearColor[0],clearColor[1],clearColor[2]};
    recordMirror_=true;
    for(size_t f=0;f<6;++f) {
        RenderTarget target;target.colorView=paintCourse_.layer[f];target.colorFormat=colorFormat_;target.depthView=depth.view;target.depthFormat=kDepthFormat;target.extent=size;
        BeginTargetRendering(target, {VK_ATTACHMENT_LOAD_OP_CLEAR});
        auto items=faces[f];for(auto& item:items)item.space=kSpaceMirrorSource;
        RecordItems(items,0,items.size(),size,pipelines_,items.size());EndTargetRendering();
        VkMemoryBarrier sync{VK_STRUCTURE_TYPE_MEMORY_BARRIER};sync.srcAccessMask=sync.dstAccessMask=VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
        vkCmdPipelineBarrier(cmd_,VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT,VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT,0,1,&sync,0,nullptr,0,nullptr);
    }
    recordMirror_=false;std::copy(saved.begin(),saved.end(),clearColor);
    barrier(VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,VK_ACCESS_TRANSFER_READ_BIT,0,1);
    for(uint32_t mip=1;mip<kPaintEnvironmentMips;++mip) {
        VkImageBlit blit{};blit.srcSubresource={VK_IMAGE_ASPECT_COLOR_BIT,mip-1,0,6};blit.dstSubresource={VK_IMAGE_ASPECT_COLOR_BIT,mip,0,6};
        blit.srcOffsets[1]={int32_t(kPaintEnvironmentSize>>(mip-1)),int32_t(kPaintEnvironmentSize>>(mip-1)),1};blit.dstOffsets[1]={int32_t(kPaintEnvironmentSize>>mip),int32_t(kPaintEnvironmentSize>>mip),1};
        vkCmdBlitImage(cmd_,paintCourse_.image,VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,paintCourse_.image,VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,1,&blit,VK_FILTER_LINEAR);
        barrier(VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,VK_ACCESS_TRANSFER_WRITE_BIT,VK_ACCESS_TRANSFER_READ_BIT,mip,1);
    }
    barrier(VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,VK_ACCESS_TRANSFER_READ_BIT,VK_ACCESS_SHADER_READ_BIT,0,kPaintEnvironmentMips);
    Check(vkEndCommandBuffer(cmd_),"vkEndCommandBuffer(paint)");VkSubmitInfo submit{VK_STRUCTURE_TYPE_SUBMIT_INFO};submit.commandBufferCount=1;submit.pCommandBuffers=&cmd_;
    Check(vkQueueSubmit(queue_,1,&submit,fence_),"vkQueueSubmit(paint)");WaitFrame();DestroyImage(depth);
    std::printf("native scene: paint environment captured six 128px course faces\n");
}

namespace {
std::vector<VkBufferImageCopy> PaintProbeCopies() {
    std::vector<VkBufferImageCopy> copies;VkDeviceSize offset=0;
    for(uint32_t mip=0;mip<kPaintEnvironmentMips;++mip) {
        const uint32_t side=kPaintEnvironmentSize>>mip;
        VkBufferImageCopy c{};c.bufferOffset=offset;c.imageSubresource={VK_IMAGE_ASPECT_COLOR_BIT,mip,0,6};c.imageExtent={side,side,1};
        copies.push_back(c);offset+=VkDeviceSize(side)*side*6*4;
    }
    return copies;
}
}
void VkSceneRenderer::ClearPaintProbes() {
    paintProbes_.clear();paintProbeSelected_=-1;paintProbePending_=false;
    nativeEnvironmentPending_=false;for(auto& face:nativeEnvironmentFaces_)face.clear();
    const float inactive[4]{};WriteBuffer(nativeEnvironmentViews_,3*64,inactive,16);nativeCameraActive_=false;
}
std::vector<uint8_t> VkSceneRenderer::NativeEnvironmentForAudit() {
    WaitFrame();if(!nativeEnvironmentInitialized_)throw std::runtime_error("native environment not rendered");
    const size_t bytes=size_t(kNativeEnvironmentWidth)*kNativeEnvironmentHeight*3*4;
    if(readback_.size<bytes){DestroyBuffer(readback_);readback_=CreateBuffer(bytes,VK_BUFFER_USAGE_TRANSFER_DST_BIT);}
    Check(vkResetFences(device_,1,&fence_),"native environment audit fence");
    Check(vkResetCommandBuffer(cmd_,0),"native environment audit command");
    VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};Check(vkBeginCommandBuffer(cmd_,&begin),"native environment audit begin");
    Transition(cmd_,nativeEnvironment_.image,VK_IMAGE_ASPECT_COLOR_BIT,VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
        VK_ACCESS_SHADER_READ_BIT,VK_ACCESS_TRANSFER_READ_BIT,VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,VK_PIPELINE_STAGE_TRANSFER_BIT,3);
    VkBufferImageCopy copy{};copy.imageSubresource={VK_IMAGE_ASPECT_COLOR_BIT,0,0,3};copy.imageExtent={kNativeEnvironmentWidth,kNativeEnvironmentHeight,1};
    vkCmdCopyImageToBuffer(cmd_,nativeEnvironment_.image,VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,readback_.buffer,1,&copy);
    Transition(cmd_,nativeEnvironment_.image,VK_IMAGE_ASPECT_COLOR_BIT,VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
        VK_ACCESS_TRANSFER_READ_BIT,VK_ACCESS_SHADER_READ_BIT,VK_PIPELINE_STAGE_TRANSFER_BIT,VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,3);
    VkMemoryBarrier host{VK_STRUCTURE_TYPE_MEMORY_BARRIER};host.srcAccessMask=VK_ACCESS_TRANSFER_WRITE_BIT;host.dstAccessMask=VK_ACCESS_HOST_READ_BIT;
    vkCmdPipelineBarrier(cmd_,VK_PIPELINE_STAGE_TRANSFER_BIT,VK_PIPELINE_STAGE_HOST_BIT,0,1,&host,0,nullptr,0,nullptr);
    Check(vkEndCommandBuffer(cmd_),"native environment audit end");VkSubmitInfo submit{VK_STRUCTURE_TYPE_SUBMIT_INFO};submit.commandBufferCount=1;submit.pCommandBuffers=&cmd_;
    Check(vkQueueSubmit(queue_,1,&submit,fence_),"native environment audit submit");WaitFrame();
    const auto* p=static_cast<const uint8_t*>(readback_.mapped);return {p,p+bytes};
}
void VkSceneRenderer::EnsureCourseGlare(bool stereo) {
    if(stereo && stereoReady_)CreatePipelineSet(stereoSamples_,stereoCoursePipelines_,true,stereoMultiview_?0x3u:0u,false,false,false,false,false,false,true,true);
    const auto format=stereo?stereoFormat_:colorFormat_;
    if(courseGlareFormat_!=format || courseGlareExtent_.width!=courseGlareRequested_.width || courseGlareExtent_.height!=courseGlareRequested_.height) {
        DestroyPipelineSet(courseGlareStereoPipelines_);DestroyImage(courseGlareImage_);DestroyImage(courseGlareDepth_);
        courseGlareExtent_=courseGlareRequested_;
        courseGlareDepth_=CreateImage(courseGlareExtent_,kDepthFormat,VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT,VK_SAMPLE_COUNT_1_BIT,VK_IMAGE_ASPECT_DEPTH_BIT,2);
        courseGlareImage_=CreateImage(courseGlareExtent_,format,VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT|VK_IMAGE_USAGE_SAMPLED_BIT,VK_SAMPLE_COUNT_1_BIT,VK_IMAGE_ASPECT_COLOR_BIT,2);
        courseGlareFormat_=format;courseGlareInitialized_=false;
        VkDescriptorImageInfo info{decodedSampler_,courseGlareImage_.view,VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
        VkWriteDescriptorSet write{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};write.dstSet=descSet_;write.dstBinding=15;write.descriptorCount=1;write.descriptorType=VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;write.pImageInfo=&info;
        vkUpdateDescriptorSets(device_,1,&write,0,nullptr);
    }
    if(stereo)CreatePipelineSet(VK_SAMPLE_COUNT_1_BIT,courseGlareStereoPipelines_,true,
        stereoMultiview_ && useDynamicRendering_ ? 3u : 0u,false,false,false,false,false,false,true,true);
}
void VkSceneRenderer::RecordCourseGlare(const std::vector<DrawItem>& items,size_t sceneItems,bool stereo) {
    const bool active=std::any_of(items.begin(),items.end(),[](const auto& item){return (item.courseState&0x01000000u)!=0;});
    if(!active && courseGlareInitialized_)return;
    Transition(cmd_,courseGlareImage_.image,VK_IMAGE_ASPECT_COLOR_BIT,VK_IMAGE_LAYOUT_UNDEFINED,VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,0,VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,2);
    Transition(cmd_,courseGlareDepth_.image,VK_IMAGE_ASPECT_DEPTH_BIT,VK_IMAGE_LAYOUT_UNDEFINED,VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL,0,VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT,2);
    const bool both=stereo && stereoMultiview_ && useDynamicRendering_;
    for(int eye=0;eye<(both?1:2);++eye) {
        RenderTarget target;target.viewMask=both?3u:0u;
        target.colorView=both?courseGlareImage_.view:courseGlareImage_.layer[eye];target.colorFormat=courseGlareFormat_;
        target.depthView=both?courseGlareDepth_.view:courseGlareDepth_.layer[eye];target.depthFormat=kDepthFormat;target.extent=courseGlareExtent_;
        BeginTargetRendering(target,{VK_ATTACHMENT_LOAD_OP_CLEAR,VK_NULL_HANDLE,false,true});recordCourseGlare_=true;recordStereo_=stereo;recordEye_=uint32_t(eye);
        if(active && (stereo || eye==0))RecordItems(items,0,items.size(),courseGlareExtent_,stereo?courseGlareStereoPipelines_:pipelines_,sceneItems);
        if(std::getenv("GT2_AUDIT_GLARE_PATTERN"))for(uint32_t y=0;y<8;++y)for(uint32_t x=0;x<8;++x) {
            VkClearAttachment pattern{};pattern.aspectMask=VK_IMAGE_ASPECT_COLOR_BIT;
            pattern.clearValue.color={{float((x*3+y*5)%8)/7.f,float((x*7+y*2)%8)/7.f,float((x+y*3+uint32_t(eye))%8)/7.f,1.f}};
            const uint32_t x0=x*courseGlareExtent_.width/8,x1=(x+1)*courseGlareExtent_.width/8,y0=y*courseGlareExtent_.height/8,y1=(y+1)*courseGlareExtent_.height/8;
            VkClearRect rect{{{int32_t(x0),int32_t(y0)},{x1-x0,y1-y0}},0,1};vkCmdClearAttachments(cmd_,1,&pattern,1,&rect);
        }
        recordCourseGlare_=false;recordStereo_=false;recordEye_=0;EndTargetRendering();
    }
    Transition(cmd_,courseGlareImage_.image,VK_IMAGE_ASPECT_COLOR_BIT,VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,VK_ACCESS_SHADER_READ_BIT,VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,2);
    courseGlareInitialized_=true;
}
void VkSceneRenderer::SetCourseLighting(const std::array<float,4>& direction,const std::array<float,4>& specular,const std::array<float,4>& glare) {
    const uint32_t packed=uint32_t(glare[3]);
    courseGlareBlurCount_=(packed>>20)&15u;
    courseGlareRequested_=packed?VkExtent2D{packed&1023u,(packed>>10)&1023u}:VkExtent2D{64,64};
    const std::array<std::array<float,4>,3> values{direction,specular,glare};
    WriteBuffer(nativeEnvironmentViews_,3*64+16+sizeof(NativeSceneLighting),values.data(),sizeof(values));
}
std::vector<uint8_t> VkSceneRenderer::MirrorForAudit() {
    WaitFrame();if(!mirrorInitialized_)throw std::runtime_error("mirror not rendered");
    const size_t bytes=size_t(kMirrorExtent.width)*kMirrorExtent.height*4;
    if(readback_.size<bytes){DestroyBuffer(readback_);readback_=CreateBuffer(bytes,VK_BUFFER_USAGE_TRANSFER_DST_BIT);}
    Check(vkResetFences(device_,1,&fence_),"mirror audit fence");
    Check(vkResetCommandBuffer(cmd_,0),"mirror audit command");
    VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};Check(vkBeginCommandBuffer(cmd_,&begin),"mirror audit begin");
    Transition(cmd_,mirrorColor_.image,VK_IMAGE_ASPECT_COLOR_BIT,VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
        VK_ACCESS_SHADER_READ_BIT,VK_ACCESS_TRANSFER_READ_BIT,VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,VK_PIPELINE_STAGE_TRANSFER_BIT,1);
    VkBufferImageCopy copy{};copy.imageSubresource={VK_IMAGE_ASPECT_COLOR_BIT,0,0,1};copy.imageExtent={kMirrorExtent.width,kMirrorExtent.height,1};
    vkCmdCopyImageToBuffer(cmd_,mirrorColor_.image,VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,readback_.buffer,1,&copy);
    Transition(cmd_,mirrorColor_.image,VK_IMAGE_ASPECT_COLOR_BIT,VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
        VK_ACCESS_TRANSFER_READ_BIT,VK_ACCESS_SHADER_READ_BIT,VK_PIPELINE_STAGE_TRANSFER_BIT,VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,1);
    VkMemoryBarrier host{VK_STRUCTURE_TYPE_MEMORY_BARRIER};host.srcAccessMask=VK_ACCESS_TRANSFER_WRITE_BIT;host.dstAccessMask=VK_ACCESS_HOST_READ_BIT;
    vkCmdPipelineBarrier(cmd_,VK_PIPELINE_STAGE_TRANSFER_BIT,VK_PIPELINE_STAGE_HOST_BIT,0,1,&host,0,nullptr,0,nullptr);
    Check(vkEndCommandBuffer(cmd_),"mirror audit end");VkSubmitInfo submit{VK_STRUCTURE_TYPE_SUBMIT_INFO};submit.commandBufferCount=1;submit.pCommandBuffers=&cmd_;
    Check(vkQueueSubmit(queue_,1,&submit,fence_),"mirror audit submit");WaitFrame();
    const auto* p=static_cast<const uint8_t*>(readback_.mapped);return {p,p+bytes};
}
std::vector<uint8_t> VkSceneRenderer::SceneForAudit() {
    // The offscreen Draw leaves images_[0] in VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL.
    WaitFrame();
    const size_t bytes=size_t(extent_.width)*extent_.height*4;
    if(readback_.size<bytes){DestroyBuffer(readback_);readback_=CreateBuffer(bytes,VK_BUFFER_USAGE_TRANSFER_DST_BIT);}
    Check(vkResetFences(device_,1,&fence_),"scene audit fence");
    Check(vkResetCommandBuffer(cmd_,0),"scene audit command");
    VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};Check(vkBeginCommandBuffer(cmd_,&begin),"scene audit begin");
    VkBufferImageCopy copy{};copy.imageSubresource={VK_IMAGE_ASPECT_COLOR_BIT,0,0,1};copy.imageExtent={extent_.width,extent_.height,1};
    vkCmdCopyImageToBuffer(cmd_,images_[0],VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,readback_.buffer,1,&copy);
    VkMemoryBarrier host{VK_STRUCTURE_TYPE_MEMORY_BARRIER};host.srcAccessMask=VK_ACCESS_TRANSFER_WRITE_BIT;host.dstAccessMask=VK_ACCESS_HOST_READ_BIT;
    vkCmdPipelineBarrier(cmd_,VK_PIPELINE_STAGE_TRANSFER_BIT,VK_PIPELINE_STAGE_HOST_BIT,0,1,&host,0,nullptr,0,nullptr);
    Check(vkEndCommandBuffer(cmd_),"scene audit end");VkSubmitInfo submit{VK_STRUCTURE_TYPE_SUBMIT_INFO};submit.commandBufferCount=1;submit.pCommandBuffers=&cmd_;
    Check(vkQueueSubmit(queue_,1,&submit,fence_),"scene audit submit");WaitFrame();
    const auto* p=static_cast<const uint8_t*>(readback_.mapped);return {p,p+bytes};
}
void VkSceneRenderer::SetNativeSceneLighting(const NativeSceneLighting& light) {
    WriteBuffer(nativeEnvironmentViews_,3*64+16,&light,sizeof(light));
}
void VkSceneRenderer::QueueNativeEnvironment(const std::array<std::vector<DrawItem>,3>& faces,
        const std::array<std::array<float,16>,3>& cameras, unsigned mask) {
    nativeEnvironmentMask_=mask;
    nativeEnvironmentFaces_=faces;nativeEnvironmentPending_=true;
    // This UBO transforms reflection directions (w=0); capture translations
    // never participate. Avoid dirtying immutable shader constants per frame.
    auto directions=cameras;for(auto& m:directions)m[12]=m[13]=m[14]=0;
    if(!nativeCameraKnown_ || directions!=nativeCameraShadow_) {
        WriteBuffer(nativeEnvironmentViews_,0,directions.data(),3*64);
        nativeCameraShadow_=directions;nativeCameraKnown_=true;
    }
    if(!nativeCameraActive_) {
        const float active[]{1,0,0,0};WriteBuffer(nativeEnvironmentViews_,3*64,active,16);nativeCameraActive_=true;
    }
}
void VkSceneRenderer::RecordNativeEnvironment() {
    // This capture belongs to the current frame's command buffer, with no
    // separate submission/wait and no map from a different chunk centre.
    if(!nativeEnvironmentInitialized_ || nativeEnvironmentPending_) {
        CreatePipelineSet(VK_SAMPLE_COUNT_1_BIT,environmentCoursePipelines_,false,0,false,false,false,false,false,false,true,true);
        Transition(cmd_,nativeEnvironment_.image,VK_IMAGE_ASPECT_COLOR_BIT,
            nativeEnvironmentInitialized_?VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL:VK_IMAGE_LAYOUT_UNDEFINED,
            VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,nativeEnvironmentInitialized_?VK_ACCESS_SHADER_READ_BIT:0,
            VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,3);
        Transition(cmd_,nativeEnvironmentDepth_.image,VK_IMAGE_ASPECT_DEPTH_BIT,VK_IMAGE_LAYOUT_UNDEFINED,
            VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL,0,VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,
            VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT);
        const std::array<float,3> saved{clearColor[0],clearColor[1],clearColor[2]};
        clearColor[0]=clearColor[1]=clearColor[2]=0;recordMirror_=true;recordNativeEnvironment_=true;
        auto mainCached=std::move(cachedDraws_);
        for(size_t f=0;f<3;++f) {
            if(nativeEnvironmentInitialized_ && !(nativeEnvironmentMask_ & (1u<<f))) continue;
            RenderTarget target;target.colorView=nativeEnvironment_.layer[f];target.colorFormat=colorFormat_;
            target.depthView=nativeEnvironmentDepth_.view;target.depthFormat=kDepthFormat;
            target.extent={kNativeEnvironmentWidth,kNativeEnvironmentHeight};
            BeginTargetRendering(target, {VK_ATTACHMENT_LOAD_OP_CLEAR});
            const auto& items=nativeEnvironmentFaces_[f];
            cachedDraws_=nativeEnvironmentCached_[f];
            if(std::getenv("GT2_DEBUG_NATIVE_ENV")) {
                size_t inside=0,count=0;
                for(const auto& item:items) {
                    const auto* vertices=VertexAt(item.firstVertex,item.vertexCount);
                    if(!vertices)continue;
                    for(uint32_t j=0;j<item.vertexCount;++j) {
                        const auto& v=vertices[j];float p[4]{};
                        for(int k=0;k<4;++k)p[k]=item.mvp[k]*v.pos[0]+item.mvp[4+k]*v.pos[1]+item.mvp[8+k]*v.pos[2]+item.mvp[12+k];
                        if(p[3]>0 && p[2]>=0 && p[2]<=p[3] && std::abs(p[0])<=p[3] && std::abs(p[1])<=p[3])++inside;
                        ++count;
                    }
                }
                std::printf("Env face %zu: %zu items %zu inside/%zu vertices\n",f,items.size(),inside,count);
            }

            RecordItems(items,0,items.size(),target.extent,pipelines_,items.size());EndTargetRendering();
            VkMemoryBarrier sync{VK_STRUCTURE_TYPE_MEMORY_BARRIER};sync.srcAccessMask=VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
            sync.dstAccessMask=VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT|VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
            vkCmdPipelineBarrier(cmd_,VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT,VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT,0,1,&sync,0,nullptr,0,nullptr);
        }
        recordNativeEnvironment_=false;cachedDraws_=std::move(mainCached);
        recordMirror_=false;std::copy(saved.begin(),saved.end(),clearColor);
        Transition(cmd_,nativeEnvironment_.image,VK_IMAGE_ASPECT_COLOR_BIT,VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
            VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,VK_ACCESS_SHADER_READ_BIT,
            VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,3);
        nativeEnvironmentInitialized_=true;nativeEnvironmentPending_=captureEnvironmentReplay_;
    }
}
void VkSceneRenderer::CachePaintProbe(int key,const std::array<std::vector<DrawItem>,6>& faces) {
    BakePaintEnvironment(faces);
    const auto copies=PaintProbeCopies();const auto& last=copies.back();
    const size_t bytes=size_t(last.bufferOffset)+size_t(last.imageExtent.width)*last.imageExtent.height*24;
    if(!paintProbeUpload_.buffer)paintProbeUpload_=CreateBuffer(bytes,VK_BUFFER_USAGE_TRANSFER_SRC_BIT|VK_BUFFER_USAGE_TRANSFER_DST_BIT);
    Check(vkResetFences(device_,1,&fence_),"vkResetFences(probe cache)");
    Check(vkResetCommandBuffer(cmd_,0),"vkResetCommandBuffer(probe cache)");
    VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};Check(vkBeginCommandBuffer(cmd_,&begin),"vkBeginCommandBuffer(probe cache)");
    VkImageMemoryBarrier b{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};b.image=paintCourse_.image;
    b.srcQueueFamilyIndex=b.dstQueueFamilyIndex=VK_QUEUE_FAMILY_IGNORED;b.subresourceRange={VK_IMAGE_ASPECT_COLOR_BIT,0,kPaintEnvironmentMips,0,6};
    b.oldLayout=VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;b.newLayout=VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;b.srcAccessMask=VK_ACCESS_SHADER_READ_BIT;b.dstAccessMask=VK_ACCESS_TRANSFER_READ_BIT;
    vkCmdPipelineBarrier(cmd_,VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,VK_PIPELINE_STAGE_TRANSFER_BIT,0,0,nullptr,0,nullptr,1,&b);
    vkCmdCopyImageToBuffer(cmd_,paintCourse_.image,VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,paintProbeUpload_.buffer,uint32_t(copies.size()),copies.data());
    std::swap(b.oldLayout,b.newLayout);b.srcAccessMask=VK_ACCESS_TRANSFER_READ_BIT;b.dstAccessMask=VK_ACCESS_SHADER_READ_BIT;
    VkMemoryBarrier host{VK_STRUCTURE_TYPE_MEMORY_BARRIER};host.srcAccessMask=VK_ACCESS_TRANSFER_WRITE_BIT;host.dstAccessMask=VK_ACCESS_HOST_READ_BIT;
    vkCmdPipelineBarrier(cmd_,VK_PIPELINE_STAGE_TRANSFER_BIT,VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT|VK_PIPELINE_STAGE_HOST_BIT,0,1,&host,0,nullptr,1,&b);
    Check(vkEndCommandBuffer(cmd_),"vkEndCommandBuffer(probe cache)");VkSubmitInfo submit{VK_STRUCTURE_TYPE_SUBMIT_INFO};submit.commandBufferCount=1;submit.pCommandBuffers=&cmd_;
    Check(vkQueueSubmit(queue_,1,&submit,fence_),"vkQueueSubmit(probe cache)");WaitFrame();
    const auto* p=static_cast<const uint8_t*>(paintProbeUpload_.mapped);paintProbes_[key].assign(p,p+bytes);
    paintProbeSelected_=-1;
}
void VkSceneRenderer::SelectPaintProbe(int key) {
    if(key==paintProbeSelected_)return;
    const auto it=paintProbes_.find(key);if(it==paintProbes_.end())return;
    WriteBuffer(paintProbeUpload_,0,it->second.data(),it->second.size());paintProbePending_=true;paintProbeSelected_=key;
}
void VkSceneRenderer::UploadPaintProbe() {
    if(!paintProbePending_)return;
    VkImageMemoryBarrier b{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};b.image=paintCourse_.image;
    b.srcQueueFamilyIndex=b.dstQueueFamilyIndex=VK_QUEUE_FAMILY_IGNORED;b.subresourceRange={VK_IMAGE_ASPECT_COLOR_BIT,0,kPaintEnvironmentMips,0,6};
    b.oldLayout=VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;b.newLayout=VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;b.srcAccessMask=VK_ACCESS_SHADER_READ_BIT;b.dstAccessMask=VK_ACCESS_TRANSFER_WRITE_BIT;
    vkCmdPipelineBarrier(cmd_,VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,VK_PIPELINE_STAGE_TRANSFER_BIT,0,0,nullptr,0,nullptr,1,&b);
    const auto copies=PaintProbeCopies();vkCmdCopyBufferToImage(cmd_,paintProbeUpload_.buffer,paintCourse_.image,VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,uint32_t(copies.size()),copies.data());
    std::swap(b.oldLayout,b.newLayout);b.srcAccessMask=VK_ACCESS_TRANSFER_WRITE_BIT;b.dstAccessMask=VK_ACCESS_SHADER_READ_BIT;
    vkCmdPipelineBarrier(cmd_,VK_PIPELINE_STAGE_TRANSFER_BIT,VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,0,0,nullptr,0,nullptr,1,&b);paintProbePending_=false;
}

// The scene at its own resolution / sample count: items[0, sceneItems) into the scene target (MSAA resolved into
// sceneColor_), then either the edge-smoothing composite (composite.frag: FXAA + CAS) or sceneColor_ blitted into
// the swapchain image (linear when scaled), then the 2D layers over it at the window's resolution with a fresh
// depth buffer (they are drawn at z = 1, always in front).
void VkSceneRenderer::DrawScenePass(const std::vector<DrawItem>& items, size_t sceneItems, uint32_t imageIndex) {
    const bool msaa = sceneMsaa_.image != VK_NULL_HANDLE;
    Transition(cmd_, sceneColor_.image, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, 0,
               VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT);
    if (msaa)
        Transition(cmd_, sceneMsaa_.image, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, 0,
                   VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT);
    Transition(cmd_, sceneDepth_.image, VK_IMAGE_ASPECT_DEPTH_BIT, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL, 0,
               VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT);
    RenderTarget target;
    target.colorView = msaa ? sceneMsaa_.view : sceneColor_.view;
    target.colorFormat = colorFormat_;
    target.depthView = sceneDepth_.view;
    target.depthFormat = kDepthFormat;
    target.extent = sceneExtent_;
    target.samples = msaa ? msaaSamples_ : VK_SAMPLE_COUNT_1_BIT;
    // The depth store is the effect's cost and is paid only while the pass actually runs (the focus guard off).
    const bool dof = options_.depthOfField && dofAvailable_ && dofFocus_ > 0.0f;
    sceneDepthStore_ = dof;
    BeginTargetRendering(target, {VK_ATTACHMENT_LOAD_OP_CLEAR, msaa ? sceneColor_.view : VK_NULL_HANDLE, msaa, false, false, dof});
    RecordItems(items, 0, sceneItems, sceneExtent_, msaa ? msaaPipelines_ : pipelines_, sceneItems);
    EndTargetRendering();

    if (options_.edgeSmoothing || options_.bloom || (options_.depthOfField && dofAvailable_)) {
        // The composite pass replaces the blit: FXAA + CAS (edge smoothing) and the bloom glow sample the
        // scene colour and draw the fullscreen triangle into the window (cleared; the triangle covers it).
        Transition(cmd_, sceneColor_.image, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                   VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT);
        if (dof) RecordDofPass();
        if (options_.bloom) RecordBloomPass();
        UploadCompositeBlack();
        Transition(cmd_, images_[imageIndex], VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, 0,
                   VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT);
        BeginTargetRendering(WindowTarget(imageIndex), {VK_ATTACHMENT_LOAD_OP_CLEAR});
        EnsureCompositeSceneBinding();
        vkCmdBindPipeline(cmd_, VK_PIPELINE_BIND_POINT_GRAPHICS, compositePipeline_);
        vkCmdBindDescriptorSets(cmd_, VK_PIPELINE_BIND_POINT_GRAPHICS, compositePipelineLayout_, 0, 1, &compositeSet_, 0, nullptr);
        PostParams post;
        // post.texel is the SCENE texel (every tap offsets in the scene texture's UV), not the window's.
        post.texel[0] = 1.0f / float(sceneExtent_.width);
        post.texel[1] = 1.0f / float(sceneExtent_.height);
        post.fxaa = options_.edgeSmoothing ? 1.0f : 0.0f;
        post.sharpen = options_.edgeSmoothing && (sceneExtent_.width < extent_.width || sceneExtent_.height < extent_.height) ? 0.4f : 0.0f;
        post.bloomStrength = options_.bloom ? 0.425f : 0.0f;
        post.dofStrength = dof ? 1.0f : 0.0f;
        vkCmdPushConstants(cmd_, compositePipelineLayout_, VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(post), &post);
        VkViewport viewport{0, 0, float(extent_.width), float(extent_.height), 0, 1};
        VkRect2D scissor{{0, 0}, extent_};
        vkCmdSetViewport(cmd_, 0, 1, &viewport);
        vkCmdSetScissor(cmd_, 0, 1, &scissor);
        vkCmdDraw(cmd_, 3, 1, 0, 0);
        EndTargetRendering();
        // The 2D pass loads the window colour the composite just wrote: make the write available to it
        // (the render pass's initialLayout == finalLayout carries no implicit dependency).
        Transition(cmd_, images_[imageIndex], VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                   VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT, VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,
                   VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT);
    } else {
        Transition(cmd_, sceneColor_.image, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                   VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT, VK_ACCESS_TRANSFER_READ_BIT, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT);
        Transition(cmd_, images_[imageIndex], VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 0,
                   VK_ACCESS_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT);
        VkImageBlit blit{};
        blit.srcSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
        blit.srcOffsets[1] = {int32_t(sceneExtent_.width), int32_t(sceneExtent_.height), 1};
        blit.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
        blit.dstOffsets[1] = {int32_t(extent_.width), int32_t(extent_.height), 1};
        const bool same = sceneExtent_.width == extent_.width && sceneExtent_.height == extent_.height;
        vkCmdBlitImage(cmd_, sceneColor_.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, images_[imageIndex], VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &blit,
                       (!same && blitLinear_) ? VK_FILTER_LINEAR : VK_FILTER_NEAREST);
        Transition(cmd_, images_[imageIndex], VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                   VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
                   VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT);
    }
    Transition(cmd_, depthImage_, VK_IMAGE_ASPECT_DEPTH_BIT, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL, 0,
               VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT);
    BeginTargetRendering(WindowTarget(imageIndex), {VK_ATTACHMENT_LOAD_OP_LOAD});
    RecordItems(items, sceneItems, items.size(), extent_, pipelines_, sceneItems);
    EndTargetRendering();
}

void VkSceneRenderer::FinishFrame(uint32_t imageIndex, const std::string& screenshotPath) {
    if ((++frames_ & 63) == 0) SampleDeviceMemory();
    const bool capture = pauseStrip_ || !screenshotPath.empty();
    VkImageLayout layout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    VkAccessFlags access = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
    VkPipelineStageFlags stage = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
    if (capture) {
        Transition(cmd_, images_[imageIndex], VK_IMAGE_ASPECT_COLOR_BIT, layout, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                   access, VK_ACCESS_TRANSFER_READ_BIT, stage, VK_PIPELINE_STAGE_TRANSFER_BIT);
        VkBufferImageCopy region{};
        region.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
        const auto rows=pauseStrip_?std::min(extent_.height,std::max(1u,extent_.width/4)):extent_.height;
        region.imageExtent = {extent_.width, rows, 1};
        region.imageOffset.y=int32_t((extent_.height-rows)/2);
        vkCmdCopyImageToBuffer(cmd_, images_[imageIndex], VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, readback_.buffer, 1, &region);
        layout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
        access = VK_ACCESS_TRANSFER_READ_BIT;
        stage = VK_PIPELINE_STAGE_TRANSFER_BIT;
    }
    // The XR path has no presentation: the frame is left ready to be copied into the compositor's swapchain image.
    Transition(cmd_, images_[imageIndex], VK_IMAGE_ASPECT_COLOR_BIT, layout,
               offscreen_ ? VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL : VK_IMAGE_LAYOUT_PRESENT_SRC_KHR, access,
               offscreen_ ? VkAccessFlags(VK_ACCESS_TRANSFER_READ_BIT) : VkAccessFlags(0), stage,
               offscreen_ ? VK_PIPELINE_STAGE_TRANSFER_BIT : VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT);
    if(gpuQueries_)vkCmdWriteTimestamp(cmd_,VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT,gpuQueries_,1);
    Check(vkEndCommandBuffer(cmd_), "vkEndCommandBuffer");

    VkPipelineStageFlags waitStage = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
    VkSubmitInfo si{VK_STRUCTURE_TYPE_SUBMIT_INFO};
    si.waitSemaphoreCount = offscreen_ ? 0u : 1u;
    si.pWaitSemaphores = &acquired_;
    si.pWaitDstStageMask = &waitStage;
    si.commandBufferCount = 1;
    si.pCommandBuffers = &cmd_;
    si.signalSemaphoreCount = offscreen_ ? 0u : 1u;
    si.pSignalSemaphores = offscreen_ ? nullptr : &rendered_[imageIndex];
    Check(vkQueueSubmit(queue_, 1, &si, fence_), "vkQueueSubmit");
    gpuQueryPending_=gpuQueries_!=VK_NULL_HANDLE;

    if (capture) {
        WaitFrame();
        if(pauseStrip_)pauseCaptured_=true; else SaveScreenshot(screenshotPath);
    }
    if (offscreen_) return;

    VkPresentInfoKHR pi{VK_STRUCTURE_TYPE_PRESENT_INFO_KHR};
    pi.waitSemaphoreCount = 1;
    pi.pWaitSemaphores = &rendered_[imageIndex];
    pi.swapchainCount = 1;
    pi.pSwapchains = &swapchain_;
    pi.pImageIndices = &imageIndex;
    VkResult pres = vkQueuePresentKHR(queue_, &pi);
    VkExtent2D drawable{};
    const bool resized = pres == VK_SUBOPTIMAL_KHR && context_.WindowExtent(drawable) && drawable.width && drawable.height &&
                         (drawable.width != surfaceExtent_.width || drawable.height != surfaceExtent_.height);
    // SUBOPTIMAL is still a successful presentation. Cocoa can report it while
    // entering fullscreen without changing the drawable; avoid rebuilding every frame.
    if (pres == VK_ERROR_OUT_OF_DATE_KHR || resized) {
        vkDeviceWaitIdle(device_);
        DestroySwapchain();
    } else if (pres != VK_SUBOPTIMAL_KHR) {
        Check(pres, "vkQueuePresentKHR");
    }
}

void VkSceneRenderer::SaveScreenshot(const std::string& path) { SaveReadback(path, extent_, colorFormat_); }

void VkSceneRenderer::SaveReadback(const std::string& path, VkExtent2D extent, VkFormat format) {
    const size_t pixels = size_t(extent.width) * extent.height;
    std::vector<uint8_t> rgba(pixels * 4);
    const auto* src = static_cast<const uint8_t*>(readback_.mapped);
    const bool bgr = format == VK_FORMAT_B8G8R8A8_UNORM || format == VK_FORMAT_B8G8R8A8_SRGB;
    for (size_t i = 0; i < pixels; i++) {
        rgba[i * 4 + 0] = src[i * 4 + (bgr ? 2 : 0)];
        rgba[i * 4 + 1] = src[i * 4 + 1];
        rgba[i * 4 + 2] = src[i * 4 + (bgr ? 0 : 2)];
        rgba[i * 4 + 3] = 255;
    }
    gt2::WritePngRgba(path, int(extent.width), int(extent.height), rgba);
}

// ---------------------------------------------------------------- stereo (docs/research/vr_port_plan.md)

void VkSceneRenderer::CreateStereoTarget(VkExtent2D extent, VkFormat format, bool multiview) {
    if (extent.width == 0 || extent.height == 0) throw std::runtime_error("CreateStereoTarget: empty extent");
    if (stereoReady_ && extent.width == stereoExtent_.width && extent.height == stereoExtent_.height &&
        format == stereoFormat_ && multiview == stereoMultiview_ && ClampSamples(options_.msaa) == stereoSamples_) return;
    const bool reusePipelines = stereoReady_ && format == stereoFormat_ && multiview == stereoMultiview_ &&
                                ClampSamples(options_.msaa) == stereoSamples_;
    const bool hadRateImage = rateImage_.image != VK_NULL_HANDLE;
    vkDeviceWaitIdle(device_);
    DestroyStereoTarget();
    stereoExtent_ = extent;
    stereoFormat_ = format;
    stereoMultiview_ = multiview;
    stereoSamples_ = ClampSamples(options_.msaa);
    stereoColor_ = CreateImage(stereoExtent_, stereoFormat_, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT,
                               VK_SAMPLE_COUNT_1_BIT, VK_IMAGE_ASPECT_COLOR_BIT, 2);
    if (stereoSamples_ != VK_SAMPLE_COUNT_1_BIT)
        stereoMsaa_ = CreateImage(stereoExtent_, stereoFormat_, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSIENT_ATTACHMENT_BIT, stereoSamples_, VK_IMAGE_ASPECT_COLOR_BIT, 2);
    const VkImageUsageFlags depthUsage = VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT |
        (stereoSamples_ == VK_SAMPLE_COUNT_1_BIT ? VK_IMAGE_USAGE_TRANSFER_SRC_BIT : VK_IMAGE_USAGE_TRANSIENT_ATTACHMENT_BIT);
    stereoDepth_ = CreateImage(stereoExtent_, kDepthFormat, depthUsage,
                               stereoSamples_, VK_IMAGE_ASPECT_DEPTH_BIT, 2);
    // The HUD/menu pass is always single-sample, so it needs its own depth target.
    stereoDepth2D_ = CreateImage(stereoExtent_, kDepthFormat, VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT,
                                 VK_SAMPLE_COUNT_1_BIT, VK_IMAGE_ASPECT_DEPTH_BIT, 2);
    // The shading-rate map before the pipelines: in the render-pass path it is an attachment of the pass they name.
    CreateRateImage();
    if (reusePipelines && hadRateImage == (rateImage_.image != VK_NULL_HANDLE)) {
        stereoReady_ = true;
        return;
    }
    DestroyPipelineSet(stereoPipelines_);
    DestroyPipelineSet(cachedPipelines_);
    DestroyPipelineSet(cachedHudPipelines_);
    CreatePipelineSet(stereoSamples_, stereoPipelines_, true, multiview ? 0x3u : 0u);
    CreatePipelineSet(stereoSamples_, stereoWorldPipelines_, true, multiview ? 0x3u : 0u, false,false,false,false,false,false,true);
    DestroyPipelineSet(stereoControlsPipelines_);
    CreatePipelineSet(stereoSamples_,stereoControlsPipelines_,true,multiview?0x3u:0u,false,false,false,false,false,false,false,false,false,true);
    CreatePipelineSet(stereoSamples_,stereoCoursePipelines_,true,multiview?0x3u:0u,false,false,false,false,false,false,true,true);
    DestroyPipelineSet(stereo2dPipelines_);
    DestroyPipelineSet(stereo2dCachedHudPipelines_);
    DestroyPipelineSet(stereoUiPipelines_);
    CreatePipelineSet(VK_SAMPLE_COUNT_1_BIT, stereo2dPipelines_, true, multiview ? 0x3u : 0u);
    CreatePipelineSet(VK_SAMPLE_COUNT_1_BIT,stereoUiPipelines_,true,multiview?0x3u:0u,false,false,false,true);
    CreatePipelineSet(VK_SAMPLE_COUNT_1_BIT, stereo2dCachedHudPipelines_, true, multiview ? 0x3u : 0u, true, true);
    DestroyPipelineSet(stereoUiPipelines_);
    CreatePipelineSet(VK_SAMPLE_COUNT_1_BIT, stereoUiPipelines_, true, multiview ? 0x3u : 0u, false, false, false, true);
    DestroyPipelineSet(stereoModelPipelines_);
    DestroyPipelineSet(stereoModelCullPipelines_);
    CreatePipelineSet(stereoSamples_, stereoModelPipelines_, true, multiview ? 0x3u : 0u, false, false, true);
    CreatePipelineSet(stereoSamples_,stereoAuthoredPipelines_,true,multiview?0x3u:0u,false,false,true,false,false,false,false,false,true);
    CreatePipelineSet(stereoSamples_,stereoModelCullPipelines_,true,multiview?0x3u:0u,false,false,true,false,true);
    CreatePipelineSet(stereoSamples_, cachedPipelines_, true, multiview ? 0x3u : 0u, true);
    DestroyPipelineSet(stereoCachedWorldPipelines_);
    CreatePipelineSet(stereoSamples_, stereoCachedWorldPipelines_, true, multiview ? 0x3u : 0u, true,false,false,false,false,false,true);
    CreatePipelineSet(stereoSamples_, cachedHudPipelines_, true, multiview ? 0x3u : 0u, true, true);
    stereoReady_ = true;
}

void VkSceneRenderer::SetExternalStereoImage(VkImage image) {
    externalStereoImage_ = image;
    if (!image || externalStereoViews_.count(image)) return;
    Image target; target.image = image; target.ownsImage = false; target.layers = 2;
    VkImageViewCreateInfo view{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
    view.image = image; view.format = stereoFormat_; view.viewType = VK_IMAGE_VIEW_TYPE_2D_ARRAY;
    view.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 2};
    try {
        Check(vkCreateImageView(device_, &view, nullptr, &target.view), "direct stereo view");
        for (uint32_t eye = 0; eye < 2; ++eye) {
            view.viewType = VK_IMAGE_VIEW_TYPE_2D; view.subresourceRange.baseArrayLayer = eye; view.subresourceRange.layerCount = 1;
            Check(vkCreateImageView(device_, &view, nullptr, &target.layer[eye]), "direct stereo eye view");
        }
        externalStereoViews_.emplace(image, target);
    } catch (...) { DestroyImage(target); externalStereoImage_ = VK_NULL_HANDLE; throw; }
}

#if defined(__ANDROID__) || defined(GT2_WARP_AUDIT)
#include "warp_render.inl"
#endif

void VkSceneRenderer::DestroyStereoTarget() {
#if defined(__ANDROID__) || defined(GT2_WARP_AUDIT)
    DestroyWarp();
#endif
    DestroyImage(rateImage_); DestroyBuffer(rateUpload_); rateUploaded_ = false;
    externalStereoImage_ = VK_NULL_HANDLE;
    for (auto& [image, views] : externalStereoViews_) { (void)image; DestroyImage(views); }
    externalStereoViews_.clear();
    DestroyImage(stereoColor_);
    DestroyImage(stereoMsaa_);
    DestroyImage(stereoDepth_);
    DestroyImage(stereoDepth2D_);
    stereoReady_ = false;
}

// One pass of a stereo frame: `layer` < 0 = a single multiview pass (viewMask 0b11) writing both array layers,
// otherwise one array layer with the eye index in the push constant. `hudPass` selects the 1x pass after the
// multisampled scene: HUD, panels and menus keep the desktop path's hard 2D pixels in VR too.
void VkSceneRenderer::RecordStereoPass(const std::vector<DrawItem>& items, size_t sceneItems, int layer, bool hudPass) {
    const Image& colorTarget = externalStereoImage_ ? externalStereoViews_.at(externalStereoImage_) : stereoColor_;
    const bool msaa = !hudPass && stereoMsaa_.image != VK_NULL_HANDLE;
    const bool all = layer < 0;
    const size_t eye = all ? 0 : size_t(layer);
    const size_t first = hudPass ? sceneItems : 0;
    // AppSW needs the depth band of visible HUD pixels. Resolving before
    // the HUD would give the instruments the motion of the road behind them.
    const size_t last = hudPass || WarpActive() ? items.size() : sceneItems;
    RenderTarget target;
    target.colorView = msaa ? (all ? stereoMsaa_.view : stereoMsaa_.layer[eye]) : (all ? colorTarget.view : colorTarget.layer[eye]);
    target.colorFormat = stereoFormat_;
    target.depthView = hudPass ? (all ? stereoDepth2D_.view : stereoDepth2D_.layer[eye])
                               : (all ? SceneDepth().view : SceneDepth().layer[eye]);
    target.depthFormat = kDepthFormat;
    target.extent = stereoExtent_;
    target.samples = msaa ? stereoSamples_ : VK_SAMPLE_COUNT_1_BIT;
    target.viewMask = all ? 0x3u : 0u;
    const VkAttachmentLoadOp colorLoad = (!hudPass || sceneItems == 0) ? VK_ATTACHMENT_LOAD_OP_CLEAR : VK_ATTACHMENT_LOAD_OP_LOAD;
    BeginTargetRendering(target, {colorLoad, msaa ? (all ? colorTarget.view : colorTarget.layer[eye]) : VK_NULL_HANDLE,
                                  msaa, false, rateImage_.image != VK_NULL_HANDLE, !hudPass && (!msaa || WarpActive())});
    recordEye_ = uint32_t(eye);
    recordLayers_ = 1;
    recordStereo_ = true;
    recordStereo2D_ = hudPass;
    RecordItems(items, first, last, stereoExtent_, hudPass ? stereo2dPipelines_ : stereoPipelines_, sceneItems);
    recordStereo2D_ = false;
    recordStereo_ = false;
    recordEye_ = 0;
    EndTargetRendering();
}

// Re-render the last scene once into our own image. The compositor already
// owns the submitted swapchain image when the menu opens.
void VkSceneRenderer::CapturePauseStrip(const std::vector<DrawItem>& items,size_t sceneItems,uint16_t* strip,bool stereo) {
    if((stereo && !stereoReady_) || !sceneItems || sceneItems>items.size() || !strip) return;
    std::vector<DrawItem> scene(items.begin(),items.begin()+sceneItems);
    if(stereo) SetExternalStereoImage(VK_NULL_HANDLE);
    pauseCaptured_=false;
    pauseStrip_=true;
    try { if(stereo) DrawStereo(scene,{},scene.size()); else Draw(scene,{},scene.size()); } catch (...) { pauseStrip_=false; throw; }
    pauseStrip_=false;
    if(!pauseCaptured_)return;
    const auto* pixels=static_cast<const uint8_t*>(readback_.mapped);
    const auto format=stereo?stereoFormat_:colorFormat_;
    const auto extent=stereo?stereoExtent_:extent_;
    const bool bgra=format==VK_FORMAT_B8G8R8A8_UNORM || format==VK_FORMAT_B8G8R8A8_SRGB;
    const unsigned w=extent.width,h=std::min(extent.height,std::max(1u,w/4));
    for(unsigned y=0;y<104;++y)for(unsigned x=0;x<416;++x) {
        const auto* p=pixels+4*((y*h/104)*w+x*w/416);
        const unsigned fade=std::min(x,96u);
        auto c=[&](int k){return (p[k]*fade/96)>>3;};
        strip[y*416+x]=uint16_t(0x8000|c(bgra?2:0)|(c(1)<<5)|(c(bgra?0:2)<<10));
    }
}

std::vector<uint8_t> VkSceneRenderer::CaptureStereoForAudit(const std::vector<DrawItem>& items,size_t sceneItems) {
    if(externalStereoImage_)throw std::runtime_error("audit requires owned stereo target");
    auditStereoReadback_=true;
    try {DrawStereo(items,{},sceneItems);}catch(...){auditStereoReadback_=false;throw;}
    auditStereoReadback_=false;
    const size_t bytes=size_t(stereoExtent_.width)*stereoExtent_.height*2*4;
    const auto* p=static_cast<const uint8_t*>(readback_.mapped);
    return {p,p+bytes};
}
std::vector<float> VkSceneRenderer::CaptureStereoDepthForAudit(const std::vector<DrawItem>& items,size_t sceneItems) {
    static_assert(kDepthFormat==VK_FORMAT_D32_SFLOAT);
    if(externalStereoImage_ || stereoSamples_!=VK_SAMPLE_COUNT_1_BIT)
        throw std::runtime_error("depth audit requires owned single-sample stereo target");
    auditStereoReadback_=true;auditStereoDepthReadback_=true;
    try {DrawStereo(items,{},sceneItems);}catch(...) {
        auditStereoReadback_=false;auditStereoDepthReadback_=false;throw;
    }
    auditStereoReadback_=false;auditStereoDepthReadback_=false;
    const size_t count=size_t(stereoExtent_.width)*stereoExtent_.height*2;
    const auto* values=static_cast<const float*>(readback_.mapped);
    return {values,values+count};
}
void VkSceneRenderer::DrawStereo(const std::vector<DrawItem>& items, const std::string& screenshotPath, size_t sceneItems) {
    overlapRecording_=sceneItems && screenshotPath.empty() && !auditStereoReadback_ && WarpActive() && PrepareOverlap();
    if(!overlapRecording_){WaitFrame();FlushFrameUploads();UploadSceneFade();}
    EnsureCourseGlare(true);
    if (!stereoReady_) throw std::runtime_error("DrawStereo: no stereo target");
    const Image& colorTarget = externalStereoImage_ ? externalStereoViews_.at(externalStereoImage_) : stereoColor_;
    culling_ = {};
    if (rearViewIsMenuCar_) BindRearView(mirrorColor_.view, false);
    menuCarActive_ = false;
    PrepareFrameTextures(items,sceneItems);
    PrepareCourseBatchIndices(items);
    // Factor the asymmetric eye projection once for all native car vertices.
    for(int eye=0;eye<2;++eye) {
        const float* m=stereoViews_.worldVP[eye];
        auto& basis=stereoViews_.eyeBasis[eye];
        auto& ray=stereoViews_.eyeRay[eye];
        const float f2=m[3]*m[3]+m[7]*m[7]+m[11]*m[11];
        const float inv=f2<1e-12f?0.f:1.f/std::sqrt(f2);
        stereoViews_.invForward[eye]=inv;
        for(int k=0;k<3;++k)basis[k][2]=inv?-m[4*k+3]*inv:(k==2?-1.f:0.f);
        for(int j=0;j<2;++j) {
            const float shift=inv?(m[j]*m[3]+m[j+4]*m[7]+m[j+8]*m[11])/f2:0.f;
            ray[j]=shift;
            float len2=0;
            for(int k=0;k<3;++k) {
                const float a=m[4*k+j]-shift*m[4*k+3];
                basis[k][j]=a;len2+=a*a;
            }
            const float scale=(j?-1.f:1.f)/std::max(1e-12f,std::sqrt(len2));
            ray[j+2]=inv?scale:0.f;
            for(int k=0;k<3;++k)basis[k][j]=len2>1e-12f?basis[k][j]*scale:(k==j?(j?-1.f:1.f):0.f);
        }
    }


    const bool capture = pauseStrip_ || !screenshotPath.empty() || auditStereoReadback_;
    const uint32_t copyHeight=pauseStrip_ ? std::min(stereoExtent_.height,std::max(1u,stereoExtent_.width/4)) : stereoExtent_.height;
    const VkDeviceSize captureBytes = VkDeviceSize(stereoExtent_.width) * copyHeight * 4 * (auditStereoReadback_?2:1);
    if (capture && readback_.size < captureBytes) {
        DestroyBuffer(readback_);
        readback_ = CreateBuffer(captureBytes, VK_BUFFER_USAGE_TRANSFER_DST_BIT);
    }

    Check(vkResetCommandBuffer(cmd_, 0), "vkResetCommandBuffer");
    VkCommandBufferBeginInfo bi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    Check(vkBeginCommandBuffer(cmd_, &bi), "vkBeginCommandBuffer");
    UploadHandImage();
    UploadModelImage();UploadGeneratedImage();
    UploadPaintEnvironment();UploadPaintProbe();
    UploadLocalVertices(std::any_of(items.begin(), items.end(), [](const auto& item) { return item.courseState != 0; }));
    UploadDecodedTextures();
    UploadRateImage();
    if (gpuQueries_) {
        vkCmdResetQueryPool(cmd_, gpuQueries_, 0, 6);
        vkCmdWriteTimestamp(cmd_, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, gpuQueries_, 0);
    }
    if(gpuQueries_)vkCmdWriteTimestamp(cmd_,VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,gpuQueries_,2);
    RecordCourseGlare(items,sceneItems,true);
    RecordNativeEnvironment();
    if(gpuQueries_)vkCmdWriteTimestamp(cmd_,VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT,gpuQueries_,3);
    if(gpuQueries_)vkCmdWriteTimestamp(cmd_,VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT,gpuQueries_,4);
    RecordMirrorPass(items, sceneItems);
    if(gpuQueries_)vkCmdWriteTimestamp(cmd_,VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT,gpuQueries_,5);
    Transition(cmd_, colorTarget.image, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, 0,
               VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, 2);
    if (stereoMsaa_.image)
        Transition(cmd_, stereoMsaa_.image, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, 0,
                   VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, 2);
    Transition(cmd_, SceneDepth().image, VK_IMAGE_ASPECT_DEPTH_BIT, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL, 0,
               VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT, 2);

    sceneItems = std::min(sceneItems, items.size());
    const bool hasScene = sceneItems > 0;
    const bool has2D = sceneItems < items.size() && !(hasScene && WarpActive());
    if (has2D)
        Transition(cmd_, stereoDepth2D_.image, VK_IMAGE_ASPECT_DEPTH_BIT, VK_IMAGE_LAYOUT_UNDEFINED,
                   VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL, 0, VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,
                   VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT, 2);
    if (stereoMultiview_) {
        if (hasScene) RecordStereoPass(items, sceneItems, -1, false);
        if (has2D) RecordStereoPass(items, sceneItems, -1, true);
    } else {
        if (hasScene) {
            RecordStereoPass(items, sceneItems, 0, false);
            RecordStereoPass(items, sceneItems, 1, false);
        }
        if (has2D) {
            RecordStereoPass(items, sceneItems, 0, true);
            RecordStereoPass(items, sceneItems, 1, true);
        }
    }

    if (!externalStereoImage_ || capture) Transition(cmd_, colorTarget.image, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
               VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT, VK_ACCESS_TRANSFER_READ_BIT, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
               VK_PIPELINE_STAGE_TRANSFER_BIT, 2);
#if defined(__ANDROID__) || defined(GT2_WARP_AUDIT)
    const bool submitWarp=WarpActive();
    if (submitWarp) RecordWarp();
    else
#endif
    if (stereoSamples_ == VK_SAMPLE_COUNT_1_BIT) Transition(cmd_, stereoDepth_.image, VK_IMAGE_ASPECT_DEPTH_BIT, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL,
               VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT, VK_ACCESS_TRANSFER_READ_BIT,
               VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 2);
    if (capture) { // Normal screenshots retain the left eye; the audit reads both.
        VkBufferImageCopy region{};
        region.imageSubresource = {VkImageAspectFlags(auditStereoDepthReadback_?VK_IMAGE_ASPECT_DEPTH_BIT:VK_IMAGE_ASPECT_COLOR_BIT), 0, 0, auditStereoReadback_?2u:1u};
        region.imageExtent = {stereoExtent_.width, copyHeight, 1};
        region.imageOffset.y=int32_t((stereoExtent_.height-copyHeight)/2);
        vkCmdCopyImageToBuffer(cmd_, auditStereoDepthReadback_?stereoDepth_.image:colorTarget.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, readback_.buffer, 1, &region);
    }
    if (externalStereoImage_ && capture)
        Transition(cmd_, colorTarget.image, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
            VK_ACCESS_TRANSFER_READ_BIT, VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, 2);
    if (gpuQueries_) vkCmdWriteTimestamp(cmd_, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, gpuQueries_, 1);
    Check(vkEndCommandBuffer(cmd_), "vkEndCommandBuffer");

    VkSubmitInfo si{VK_STRUCTURE_TYPE_SUBMIT_INFO};
    si.commandBufferCount = 1;
    si.pCommandBuffers = &cmd_;
    if(overlapRecording_) {
        WaitFrame();
        FlushFrameUploads();
        UploadSceneFade();
        CommitDecodedUploads();
        decoded_.uploads.clear();
        overlapRecording_=false;
    }
    std::memcpy(viewBuffer_.mapped,&stereoViews_,sizeof(StereoViews));
#if defined(__ANDROID__) || defined(GT2_WARP_AUDIT)
    if(submitWarp)std::memcpy(warpBuffer_.mapped,&warpData_,sizeof(warpData_));
#endif
    Check(vkResetFences(device_,1,&fence_),"vkResetFences(stereo)");
    Check(vkQueueSubmit(queue_, 1, &si, fence_), "vkQueueSubmit(stereo)");
    gpuQueryPending_ = gpuQueries_ != VK_NULL_HANDLE;
    if (capture) {
        WaitFrame();
        if(pauseStrip_)pauseCaptured_=true; else if(!screenshotPath.empty())SaveReadback(screenshotPath, stereoExtent_, stereoFormat_);
    }
}

} // namespace gt2view
