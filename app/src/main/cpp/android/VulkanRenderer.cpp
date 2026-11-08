#include "VulkanRenderer.h"

#include <android/log.h>
#include <vulkan/vulkan_android.h>

#include <algorithm>
#include <cstring>

#include "geometry_frag.h"
#include "geometry_vert.h"
#include "spectrogram_frag.h"
#include "spectrogram_vert.h"

#define LOG_TAG "PitchariumVk"
#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, LOG_TAG, __VA_ARGS__)
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, LOG_TAG, __VA_ARGS__)

namespace pm {
namespace {

constexpr uint32_t kTextureWidth = SpectrogramHistory::kColumns;  // 256
constexpr uint32_t kTextureHeight = SpectrogramHistory::kRows;    // 384
constexpr VkDeviceSize kTextureBytes = VkDeviceSize{kTextureWidth} * kTextureHeight;

struct SpectrogramPushConstants {
    float rectNdc[4];
    float scroll[4];
};

bool check(VkResult result, const char* what) {
    if (result != VK_SUCCESS) {
        LOGE("%s failed: %d", what, static_cast<int>(result));
        return false;
    }
    return true;
}

}  // namespace

VulkanRenderer::~VulkanRenderer() { shutdown(); }

bool VulkanRenderer::init(ANativeWindow* window) {
    shutdown();
    if (!createInstanceAndSurface(window) || !pickDeviceAndQueue() || !createRenderPass() ||
        !createSwapchain() || !createTexture() || !createDescriptors() || !createPipelines() ||
        !createFrameResources()) {
        shutdown();
        return false;
    }
    LOGI("Vulkan ready: %ux%u", extent_.width, extent_.height);
    return true;
}

void VulkanRenderer::shutdown() {
    if (device_ != VK_NULL_HANDLE) {
        vkDeviceWaitIdle(device_);
        for (auto& frame : frames_) {
            if (frame.inFlight) vkDestroyFence(device_, frame.inFlight, nullptr);
            if (frame.imageAvailable) vkDestroySemaphore(device_, frame.imageAvailable, nullptr);
            if (frame.stagingBuffer) vkDestroyBuffer(device_, frame.stagingBuffer, nullptr);
            if (frame.stagingMemory) vkFreeMemory(device_, frame.stagingMemory, nullptr);
            if (frame.vertexBuffer) vkDestroyBuffer(device_, frame.vertexBuffer, nullptr);
            if (frame.vertexMemory) vkFreeMemory(device_, frame.vertexMemory, nullptr);
            frame = FrameResources{};
        }
        if (commandPool_) vkDestroyCommandPool(device_, commandPool_, nullptr);
        if (spectrogramPipeline_) vkDestroyPipeline(device_, spectrogramPipeline_, nullptr);
        if (geometryPipeline_) vkDestroyPipeline(device_, geometryPipeline_, nullptr);
        if (spectrogramLayout_) vkDestroyPipelineLayout(device_, spectrogramLayout_, nullptr);
        if (geometryLayout_) vkDestroyPipelineLayout(device_, geometryLayout_, nullptr);
        if (descriptorPool_) vkDestroyDescriptorPool(device_, descriptorPool_, nullptr);
        if (descriptorLayout_) vkDestroyDescriptorSetLayout(device_, descriptorLayout_, nullptr);
        if (sampler_) vkDestroySampler(device_, sampler_, nullptr);
        if (textureView_) vkDestroyImageView(device_, textureView_, nullptr);
        if (texture_) vkDestroyImage(device_, texture_, nullptr);
        if (textureMemory_) vkFreeMemory(device_, textureMemory_, nullptr);
        destroySwapchain();
        if (renderPass_) vkDestroyRenderPass(device_, renderPass_, nullptr);
        vkDestroyDevice(device_, nullptr);
    }
    if (surface_ != VK_NULL_HANDLE) vkDestroySurfaceKHR(instance_, surface_, nullptr);
    if (instance_ != VK_NULL_HANDLE) vkDestroyInstance(instance_, nullptr);

    instance_ = VK_NULL_HANDLE;
    surface_ = VK_NULL_HANDLE;
    physicalDevice_ = VK_NULL_HANDLE;
    device_ = VK_NULL_HANDLE;
    queue_ = VK_NULL_HANDLE;
    commandPool_ = VK_NULL_HANDLE;
    spectrogramPipeline_ = geometryPipeline_ = VK_NULL_HANDLE;
    spectrogramLayout_ = geometryLayout_ = VK_NULL_HANDLE;
    descriptorPool_ = VK_NULL_HANDLE;
    descriptorLayout_ = VK_NULL_HANDLE;
    descriptorSet_ = VK_NULL_HANDLE;
    sampler_ = VK_NULL_HANDLE;
    textureView_ = VK_NULL_HANDLE;
    texture_ = VK_NULL_HANDLE;
    textureMemory_ = VK_NULL_HANDLE;
    renderPass_ = VK_NULL_HANDLE;
    textureInitialized_ = false;
    frameIndex_ = 0;
}

bool VulkanRenderer::createInstanceAndSurface(ANativeWindow* window) {
    VkApplicationInfo app{VK_STRUCTURE_TYPE_APPLICATION_INFO};
    app.pApplicationName = "Pitcharium";
    app.apiVersion = VK_API_VERSION_1_0;

    const char* extensions[] = {VK_KHR_SURFACE_EXTENSION_NAME,
                                VK_KHR_ANDROID_SURFACE_EXTENSION_NAME};
    VkInstanceCreateInfo info{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
    info.pApplicationInfo = &app;
    info.enabledExtensionCount = 2;
    info.ppEnabledExtensionNames = extensions;
    if (!check(vkCreateInstance(&info, nullptr, &instance_), "vkCreateInstance")) return false;

    VkAndroidSurfaceCreateInfoKHR surfaceInfo{VK_STRUCTURE_TYPE_ANDROID_SURFACE_CREATE_INFO_KHR};
    surfaceInfo.window = window;
    return check(vkCreateAndroidSurfaceKHR(instance_, &surfaceInfo, nullptr, &surface_),
                 "vkCreateAndroidSurfaceKHR");
}

bool VulkanRenderer::pickDeviceAndQueue() {
    uint32_t count = 0;
    vkEnumeratePhysicalDevices(instance_, &count, nullptr);
    std::vector<VkPhysicalDevice> devices(count);
    vkEnumeratePhysicalDevices(instance_, &count, devices.data());

    for (VkPhysicalDevice candidate : devices) {
        uint32_t familyCount = 0;
        vkGetPhysicalDeviceQueueFamilyProperties(candidate, &familyCount, nullptr);
        std::vector<VkQueueFamilyProperties> families(familyCount);
        vkGetPhysicalDeviceQueueFamilyProperties(candidate, &familyCount, families.data());
        for (uint32_t i = 0; i < familyCount; ++i) {
            VkBool32 present = VK_FALSE;
            vkGetPhysicalDeviceSurfaceSupportKHR(candidate, i, surface_, &present);
            if ((families[i].queueFlags & VK_QUEUE_GRAPHICS_BIT) && present) {
                physicalDevice_ = candidate;
                queueFamily_ = i;
                break;
            }
        }
        if (physicalDevice_ != VK_NULL_HANDLE) break;
    }
    if (physicalDevice_ == VK_NULL_HANDLE) {
        LOGE("No Vulkan device with graphics + present");
        return false;
    }

    const float priority = 1.0f;
    VkDeviceQueueCreateInfo queueInfo{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO};
    queueInfo.queueFamilyIndex = queueFamily_;
    queueInfo.queueCount = 1;
    queueInfo.pQueuePriorities = &priority;

    const char* extensions[] = {VK_KHR_SWAPCHAIN_EXTENSION_NAME};
    VkDeviceCreateInfo info{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO};
    info.queueCreateInfoCount = 1;
    info.pQueueCreateInfos = &queueInfo;
    info.enabledExtensionCount = 1;
    info.ppEnabledExtensionNames = extensions;
    if (!check(vkCreateDevice(physicalDevice_, &info, nullptr, &device_), "vkCreateDevice")) {
        return false;
    }
    vkGetDeviceQueue(device_, queueFamily_, 0, &queue_);
    return true;
}

bool VulkanRenderer::createRenderPass() {
    // The swapchain format is chosen before the render pass is needed; query it here.
    uint32_t formatCount = 0;
    vkGetPhysicalDeviceSurfaceFormatsKHR(physicalDevice_, surface_, &formatCount, nullptr);
    std::vector<VkSurfaceFormatKHR> formats(formatCount);
    vkGetPhysicalDeviceSurfaceFormatsKHR(physicalDevice_, surface_, &formatCount, formats.data());
    if (formats.empty()) return false;
    // UNORM (not sRGB) to match the original's GLES2 framebuffer arithmetic.
    swapchainFormat_ = formats[0].format;
    for (const auto& f : formats) {
        if (f.format == VK_FORMAT_R8G8B8A8_UNORM || f.format == VK_FORMAT_B8G8R8A8_UNORM) {
            swapchainFormat_ = f.format;
            break;
        }
    }

    VkAttachmentDescription color{};
    color.format = swapchainFormat_;
    color.samples = VK_SAMPLE_COUNT_1_BIT;
    color.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
    color.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    color.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    color.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    color.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    color.finalLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;

    VkAttachmentReference ref{0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
    VkSubpassDescription subpass{};
    subpass.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
    subpass.colorAttachmentCount = 1;
    subpass.pColorAttachments = &ref;

    VkSubpassDependency dependency{};
    dependency.srcSubpass = VK_SUBPASS_EXTERNAL;
    dependency.dstSubpass = 0;
    dependency.srcStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
    dependency.dstStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
    dependency.dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;

    VkRenderPassCreateInfo info{VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO};
    info.attachmentCount = 1;
    info.pAttachments = &color;
    info.subpassCount = 1;
    info.pSubpasses = &subpass;
    info.dependencyCount = 1;
    info.pDependencies = &dependency;
    return check(vkCreateRenderPass(device_, &info, nullptr, &renderPass_), "vkCreateRenderPass");
}

bool VulkanRenderer::createSwapchain() {
    VkSurfaceCapabilitiesKHR caps{};
    vkGetPhysicalDeviceSurfaceCapabilitiesKHR(physicalDevice_, surface_, &caps);

    extent_ = caps.currentExtent;
    if (extent_.width == 0xFFFFFFFFu || extent_.width == 0 || extent_.height == 0) {
        return false;
    }

    uint32_t imageCount = std::max(caps.minImageCount, 3u);
    if (caps.maxImageCount > 0) imageCount = std::min(imageCount, caps.maxImageCount);

    VkCompositeAlphaFlagBitsKHR alpha = VK_COMPOSITE_ALPHA_INHERIT_BIT_KHR;
    for (VkCompositeAlphaFlagBitsKHR candidate :
         {VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR, VK_COMPOSITE_ALPHA_INHERIT_BIT_KHR}) {
        if (caps.supportedCompositeAlpha & candidate) {
            alpha = candidate;
            break;
        }
    }
    // Let the compositor handle display rotation; the app always draws upright.
    VkSurfaceTransformFlagBitsKHR transform =
        (caps.supportedTransforms & VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR)
            ? VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR
            : caps.currentTransform;

    VkSwapchainCreateInfoKHR info{VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR};
    info.surface = surface_;
    info.minImageCount = imageCount;
    info.imageFormat = swapchainFormat_;
    info.imageColorSpace = VK_COLOR_SPACE_SRGB_NONLINEAR_KHR;
    info.imageExtent = extent_;
    info.imageArrayLayers = 1;
    info.imageUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
    info.imageSharingMode = VK_SHARING_MODE_EXCLUSIVE;
    info.preTransform = transform;
    info.compositeAlpha = alpha;
    info.presentMode = VK_PRESENT_MODE_FIFO_KHR;  // vsync-paced
    info.clipped = VK_TRUE;
    if (!check(vkCreateSwapchainKHR(device_, &info, nullptr, &swapchain_), "vkCreateSwapchainKHR")) {
        return false;
    }

    uint32_t count = 0;
    vkGetSwapchainImagesKHR(device_, swapchain_, &count, nullptr);
    swapchainImages_.resize(count);
    vkGetSwapchainImagesKHR(device_, swapchain_, &count, swapchainImages_.data());

    swapchainViews_.resize(count);
    framebuffers_.resize(count);
    renderFinished_.resize(count);
    for (uint32_t i = 0; i < count; ++i) {
        VkImageViewCreateInfo viewInfo{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
        viewInfo.image = swapchainImages_[i];
        viewInfo.viewType = VK_IMAGE_VIEW_TYPE_2D;
        viewInfo.format = swapchainFormat_;
        viewInfo.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
        if (!check(vkCreateImageView(device_, &viewInfo, nullptr, &swapchainViews_[i]),
                   "vkCreateImageView")) {
            return false;
        }
        VkFramebufferCreateInfo fbInfo{VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO};
        fbInfo.renderPass = renderPass_;
        fbInfo.attachmentCount = 1;
        fbInfo.pAttachments = &swapchainViews_[i];
        fbInfo.width = extent_.width;
        fbInfo.height = extent_.height;
        fbInfo.layers = 1;
        if (!check(vkCreateFramebuffer(device_, &fbInfo, nullptr, &framebuffers_[i]),
                   "vkCreateFramebuffer")) {
            return false;
        }
        VkSemaphoreCreateInfo semInfo{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
        if (!check(vkCreateSemaphore(device_, &semInfo, nullptr, &renderFinished_[i]),
                   "vkCreateSemaphore")) {
            return false;
        }
    }
    swapchainDirty_ = false;
    return true;
}

void VulkanRenderer::destroySwapchain() {
    if (device_ == VK_NULL_HANDLE) return;
    for (VkSemaphore s : renderFinished_) vkDestroySemaphore(device_, s, nullptr);
    for (VkFramebuffer fb : framebuffers_) vkDestroyFramebuffer(device_, fb, nullptr);
    for (VkImageView v : swapchainViews_) vkDestroyImageView(device_, v, nullptr);
    renderFinished_.clear();
    framebuffers_.clear();
    swapchainViews_.clear();
    swapchainImages_.clear();
    if (swapchain_ != VK_NULL_HANDLE) vkDestroySwapchainKHR(device_, swapchain_, nullptr);
    swapchain_ = VK_NULL_HANDLE;
}

uint32_t VulkanRenderer::findMemoryType(uint32_t typeBits, VkMemoryPropertyFlags props) const {
    VkPhysicalDeviceMemoryProperties memory{};
    vkGetPhysicalDeviceMemoryProperties(physicalDevice_, &memory);
    for (uint32_t i = 0; i < memory.memoryTypeCount; ++i) {
        if ((typeBits & (1u << i)) && (memory.memoryTypes[i].propertyFlags & props) == props) {
            return i;
        }
    }
    return UINT32_MAX;
}

bool VulkanRenderer::createBuffer(VkDeviceSize size, VkBufferUsageFlags usage,
                                  VkMemoryPropertyFlags props, VkBuffer& buffer,
                                  VkDeviceMemory& memory) {
    VkBufferCreateInfo info{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
    info.size = size;
    info.usage = usage;
    info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    if (!check(vkCreateBuffer(device_, &info, nullptr, &buffer), "vkCreateBuffer")) return false;
    VkMemoryRequirements req{};
    vkGetBufferMemoryRequirements(device_, buffer, &req);
    VkMemoryAllocateInfo alloc{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
    alloc.allocationSize = req.size;
    alloc.memoryTypeIndex = findMemoryType(req.memoryTypeBits, props);
    if (alloc.memoryTypeIndex == UINT32_MAX) return false;
    if (!check(vkAllocateMemory(device_, &alloc, nullptr, &memory), "vkAllocateMemory")) {
        return false;
    }
    return check(vkBindBufferMemory(device_, buffer, memory, 0), "vkBindBufferMemory");
}

bool VulkanRenderer::createTexture() {
    VkImageCreateInfo info{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
    info.imageType = VK_IMAGE_TYPE_2D;
    info.format = VK_FORMAT_R8_UNORM;
    info.extent = {kTextureWidth, kTextureHeight, 1};
    info.mipLevels = 1;
    info.arrayLayers = 1;
    info.samples = VK_SAMPLE_COUNT_1_BIT;
    info.tiling = VK_IMAGE_TILING_OPTIMAL;
    info.usage = VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
    info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    info.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    if (!check(vkCreateImage(device_, &info, nullptr, &texture_), "vkCreateImage")) return false;

    VkMemoryRequirements req{};
    vkGetImageMemoryRequirements(device_, texture_, &req);
    VkMemoryAllocateInfo alloc{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
    alloc.allocationSize = req.size;
    alloc.memoryTypeIndex = findMemoryType(req.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
    if (alloc.memoryTypeIndex == UINT32_MAX) return false;
    if (!check(vkAllocateMemory(device_, &alloc, nullptr, &textureMemory_), "vkAllocateMemory")) {
        return false;
    }
    vkBindImageMemory(device_, texture_, textureMemory_, 0);

    VkImageViewCreateInfo viewInfo{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
    viewInfo.image = texture_;
    viewInfo.viewType = VK_IMAGE_VIEW_TYPE_2D;
    viewInfo.format = VK_FORMAT_R8_UNORM;
    viewInfo.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    if (!check(vkCreateImageView(device_, &viewInfo, nullptr, &textureView_), "texture view")) {
        return false;
    }

    // orig 0x1AA270: LINEAR filtering, REPEAT wrapping (time axis scrolls by offset).
    VkSamplerCreateInfo samplerInfo{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
    samplerInfo.magFilter = VK_FILTER_LINEAR;
    samplerInfo.minFilter = VK_FILTER_LINEAR;
    samplerInfo.mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST;
    samplerInfo.addressModeU = VK_SAMPLER_ADDRESS_MODE_REPEAT;
    samplerInfo.addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    samplerInfo.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    samplerInfo.maxLod = 0.0f;
    return check(vkCreateSampler(device_, &samplerInfo, nullptr, &sampler_), "vkCreateSampler");
}

bool VulkanRenderer::createDescriptors() {
    VkDescriptorSetLayoutBinding binding{};
    binding.binding = 0;
    binding.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    binding.descriptorCount = 1;
    binding.stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;
    VkDescriptorSetLayoutCreateInfo layoutInfo{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
    layoutInfo.bindingCount = 1;
    layoutInfo.pBindings = &binding;
    if (!check(vkCreateDescriptorSetLayout(device_, &layoutInfo, nullptr, &descriptorLayout_),
               "descriptor layout")) {
        return false;
    }

    VkDescriptorPoolSize size{VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1};
    VkDescriptorPoolCreateInfo poolInfo{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
    poolInfo.maxSets = 1;
    poolInfo.poolSizeCount = 1;
    poolInfo.pPoolSizes = &size;
    if (!check(vkCreateDescriptorPool(device_, &poolInfo, nullptr, &descriptorPool_),
               "descriptor pool")) {
        return false;
    }

    VkDescriptorSetAllocateInfo allocInfo{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
    allocInfo.descriptorPool = descriptorPool_;
    allocInfo.descriptorSetCount = 1;
    allocInfo.pSetLayouts = &descriptorLayout_;
    if (!check(vkAllocateDescriptorSets(device_, &allocInfo, &descriptorSet_), "descriptor set")) {
        return false;
    }

    VkDescriptorImageInfo imageInfo{sampler_, textureView_,
                                    VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
    VkWriteDescriptorSet write{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
    write.dstSet = descriptorSet_;
    write.dstBinding = 0;
    write.descriptorCount = 1;
    write.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    write.pImageInfo = &imageInfo;
    vkUpdateDescriptorSets(device_, 1, &write, 0, nullptr);
    return true;
}

VkShaderModule VulkanRenderer::createShaderModule(const uint32_t* code, size_t size) {
    VkShaderModuleCreateInfo info{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
    info.codeSize = size;
    info.pCode = code;
    VkShaderModule module = VK_NULL_HANDLE;
    check(vkCreateShaderModule(device_, &info, nullptr, &module), "vkCreateShaderModule");
    return module;
}

bool VulkanRenderer::createPipelines() {
    // Layouts
    VkPushConstantRange spectrogramRange{VK_SHADER_STAGE_VERTEX_BIT, 0,
                                         sizeof(SpectrogramPushConstants)};
    VkPipelineLayoutCreateInfo spectrogramLayoutInfo{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
    spectrogramLayoutInfo.setLayoutCount = 1;
    spectrogramLayoutInfo.pSetLayouts = &descriptorLayout_;
    spectrogramLayoutInfo.pushConstantRangeCount = 1;
    spectrogramLayoutInfo.pPushConstantRanges = &spectrogramRange;
    if (!check(vkCreatePipelineLayout(device_, &spectrogramLayoutInfo, nullptr, &spectrogramLayout_),
               "spectrogram layout")) {
        return false;
    }
    VkPushConstantRange geometryRange{VK_SHADER_STAGE_VERTEX_BIT, 0, sizeof(float) * 2};
    VkPipelineLayoutCreateInfo geometryLayoutInfo{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
    geometryLayoutInfo.pushConstantRangeCount = 1;
    geometryLayoutInfo.pPushConstantRanges = &geometryRange;
    if (!check(vkCreatePipelineLayout(device_, &geometryLayoutInfo, nullptr, &geometryLayout_),
               "geometry layout")) {
        return false;
    }

    VkShaderModule spectrogramVert = createShaderModule(k_spectrogram_vert, k_spectrogram_vert_size);
    VkShaderModule spectrogramFrag = createShaderModule(k_spectrogram_frag, k_spectrogram_frag_size);
    VkShaderModule geometryVert = createShaderModule(k_geometry_vert, k_geometry_vert_size);
    VkShaderModule geometryFrag = createShaderModule(k_geometry_frag, k_geometry_frag_size);
    bool ok = spectrogramVert && spectrogramFrag && geometryVert && geometryFrag;

    // Shared fixed-function state
    VkPipelineViewportStateCreateInfo viewport{VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};
    viewport.viewportCount = 1;
    viewport.scissorCount = 1;
    VkPipelineRasterizationStateCreateInfo raster{
        VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
    raster.polygonMode = VK_POLYGON_MODE_FILL;
    raster.cullMode = VK_CULL_MODE_NONE;
    raster.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE;
    raster.lineWidth = 1.0f;
    VkPipelineMultisampleStateCreateInfo multisample{
        VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
    multisample.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
    VkDynamicState dynamicStates[] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
    VkPipelineDynamicStateCreateInfo dynamic{VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO};
    dynamic.dynamicStateCount = 2;
    dynamic.pDynamicStates = dynamicStates;

    VkPipelineColorBlendAttachmentState opaqueBlend{};
    opaqueBlend.colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT |
                                 VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;
    VkPipelineColorBlendAttachmentState alphaBlend = opaqueBlend;
    alphaBlend.blendEnable = VK_TRUE;
    alphaBlend.srcColorBlendFactor = VK_BLEND_FACTOR_SRC_ALPHA;
    alphaBlend.dstColorBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
    alphaBlend.colorBlendOp = VK_BLEND_OP_ADD;
    alphaBlend.srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
    alphaBlend.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
    alphaBlend.alphaBlendOp = VK_BLEND_OP_ADD;

    // Spectrogram pipeline: no vertex input, triangle strip.
    if (ok) {
        VkPipelineShaderStageCreateInfo stages[2]{};
        stages[0] = {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0,
                     VK_SHADER_STAGE_VERTEX_BIT, spectrogramVert, "main", nullptr};
        stages[1] = {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0,
                     VK_SHADER_STAGE_FRAGMENT_BIT, spectrogramFrag, "main", nullptr};
        VkPipelineVertexInputStateCreateInfo vertexInput{
            VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
        VkPipelineInputAssemblyStateCreateInfo assembly{
            VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};
        assembly.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP;
        VkPipelineColorBlendStateCreateInfo blend{
            VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
        blend.attachmentCount = 1;
        blend.pAttachments = &opaqueBlend;

        VkGraphicsPipelineCreateInfo info{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO};
        info.stageCount = 2;
        info.pStages = stages;
        info.pVertexInputState = &vertexInput;
        info.pInputAssemblyState = &assembly;
        info.pViewportState = &viewport;
        info.pRasterizationState = &raster;
        info.pMultisampleState = &multisample;
        info.pColorBlendState = &blend;
        info.pDynamicState = &dynamic;
        info.layout = spectrogramLayout_;
        info.renderPass = renderPass_;
        ok = check(vkCreateGraphicsPipelines(device_, VK_NULL_HANDLE, 1, &info, nullptr,
                                             &spectrogramPipeline_),
                   "spectrogram pipeline");
    }

    // Geometry pipeline: position + colour vertices, triangle list, alpha blending.
    if (ok) {
        VkPipelineShaderStageCreateInfo stages[2]{};
        stages[0] = {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0,
                     VK_SHADER_STAGE_VERTEX_BIT, geometryVert, "main", nullptr};
        stages[1] = {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0,
                     VK_SHADER_STAGE_FRAGMENT_BIT, geometryFrag, "main", nullptr};
        VkVertexInputBindingDescription binding{0, sizeof(GeometryVertex),
                                                VK_VERTEX_INPUT_RATE_VERTEX};
        VkVertexInputAttributeDescription attributes[2] = {
            {0, 0, VK_FORMAT_R32G32_SFLOAT, offsetof(GeometryVertex, x)},
            {1, 0, VK_FORMAT_R32G32B32A32_SFLOAT, offsetof(GeometryVertex, r)},
        };
        VkPipelineVertexInputStateCreateInfo vertexInput{
            VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
        vertexInput.vertexBindingDescriptionCount = 1;
        vertexInput.pVertexBindingDescriptions = &binding;
        vertexInput.vertexAttributeDescriptionCount = 2;
        vertexInput.pVertexAttributeDescriptions = attributes;
        VkPipelineInputAssemblyStateCreateInfo assembly{
            VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};
        assembly.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
        VkPipelineColorBlendStateCreateInfo blend{
            VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
        blend.attachmentCount = 1;
        blend.pAttachments = &alphaBlend;

        VkGraphicsPipelineCreateInfo info{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO};
        info.stageCount = 2;
        info.pStages = stages;
        info.pVertexInputState = &vertexInput;
        info.pInputAssemblyState = &assembly;
        info.pViewportState = &viewport;
        info.pRasterizationState = &raster;
        info.pMultisampleState = &multisample;
        info.pColorBlendState = &blend;
        info.pDynamicState = &dynamic;
        info.layout = geometryLayout_;
        info.renderPass = renderPass_;
        ok = check(vkCreateGraphicsPipelines(device_, VK_NULL_HANDLE, 1, &info, nullptr,
                                             &geometryPipeline_),
                   "geometry pipeline");
    }

    for (VkShaderModule m : {spectrogramVert, spectrogramFrag, geometryVert, geometryFrag}) {
        if (m) vkDestroyShaderModule(device_, m, nullptr);
    }
    return ok;
}

bool VulkanRenderer::createFrameResources() {
    VkCommandPoolCreateInfo poolInfo{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
    poolInfo.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
    poolInfo.queueFamilyIndex = queueFamily_;
    if (!check(vkCreateCommandPool(device_, &poolInfo, nullptr, &commandPool_), "command pool")) {
        return false;
    }
    const VkMemoryPropertyFlags hostVisible =
        VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
    for (auto& frame : frames_) {
        VkCommandBufferAllocateInfo alloc{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
        alloc.commandPool = commandPool_;
        alloc.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
        alloc.commandBufferCount = 1;
        if (!check(vkAllocateCommandBuffers(device_, &alloc, &frame.commandBuffer), "cmd buffer")) {
            return false;
        }
        VkFenceCreateInfo fenceInfo{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
        fenceInfo.flags = VK_FENCE_CREATE_SIGNALED_BIT;
        VkSemaphoreCreateInfo semInfo{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
        if (!check(vkCreateFence(device_, &fenceInfo, nullptr, &frame.inFlight), "fence") ||
            !check(vkCreateSemaphore(device_, &semInfo, nullptr, &frame.imageAvailable),
                   "semaphore")) {
            return false;
        }
        if (!createBuffer(kTextureBytes, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, hostVisible,
                          frame.stagingBuffer, frame.stagingMemory) ||
            !createBuffer(kMaxGeometryVertices * sizeof(GeometryVertex),
                          VK_BUFFER_USAGE_VERTEX_BUFFER_BIT, hostVisible, frame.vertexBuffer,
                          frame.vertexMemory)) {
            return false;
        }
        vkMapMemory(device_, frame.stagingMemory, 0, VK_WHOLE_SIZE, 0, &frame.stagingMapped);
        vkMapMemory(device_, frame.vertexMemory, 0, VK_WHOLE_SIZE, 0, &frame.vertexMapped);
    }
    return true;
}

void VulkanRenderer::recordSpectrogramUpload(VkCommandBuffer cmd, FrameResources& frame,
                                             SpectrogramHistory& history) {
    int firstColumn = 0;
    int dirty = history.takeDirtyColumns(firstColumn);
    if (!textureInitialized_) {
        dirty = SpectrogramHistory::kColumns;
        firstColumn = 0;
    }
    if (dirty <= 0) return;
    dirty = std::min(dirty, SpectrogramHistory::kColumns);

    std::memcpy(frame.stagingMapped, history.pixels(), static_cast<size_t>(kTextureBytes));

    VkBufferImageCopy regions[2]{};
    uint32_t regionCount = 0;
    auto addRegion = [&](int x, int width) {
        VkBufferImageCopy& r = regions[regionCount++];
        r.bufferOffset = static_cast<VkDeviceSize>(x);
        r.bufferRowLength = kTextureWidth;
        r.bufferImageHeight = kTextureHeight;
        r.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
        r.imageOffset = {x, 0, 0};
        r.imageExtent = {static_cast<uint32_t>(width), kTextureHeight, 1};
    };
    if (dirty >= SpectrogramHistory::kColumns) {
        addRegion(0, SpectrogramHistory::kColumns);
    } else {
        const int firstRun = std::min(dirty, SpectrogramHistory::kColumns - firstColumn);
        addRegion(firstColumn, firstRun);
        if (dirty > firstRun) addRegion(0, dirty - firstRun);
    }

    VkImageMemoryBarrier toTransfer{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
    toTransfer.srcAccessMask = textureInitialized_ ? VK_ACCESS_SHADER_READ_BIT : 0;
    toTransfer.dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
    toTransfer.oldLayout = textureInitialized_ ? VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL
                                               : VK_IMAGE_LAYOUT_UNDEFINED;
    toTransfer.newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
    toTransfer.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    toTransfer.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    toTransfer.image = texture_;
    toTransfer.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    vkCmdPipelineBarrier(cmd,
                         textureInitialized_ ? VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT
                                             : VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,
                         VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, nullptr, 0, nullptr, 1, &toTransfer);

    vkCmdCopyBufferToImage(cmd, frame.stagingBuffer, texture_, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                           regionCount, regions);

    VkImageMemoryBarrier toShader = toTransfer;
    toShader.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
    toShader.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
    toShader.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
    toShader.newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,
                         0, 0, nullptr, 0, nullptr, 1, &toShader);
    textureInitialized_ = true;
}

bool VulkanRenderer::drawFrame(SpectrogramHistory& history, const SpectrogramPlacement& placement,
                               const GeometryBatch& geometry) {
    if (!isReady()) return false;
    if (swapchainDirty_) {
        vkDeviceWaitIdle(device_);
        destroySwapchain();
        if (!createSwapchain()) return true;  // zero-size window: try again later
    }

    FrameResources& frame = frames_[static_cast<size_t>(frameIndex_)];
    vkWaitForFences(device_, 1, &frame.inFlight, VK_TRUE, UINT64_MAX);

    uint32_t imageIndex = 0;
    VkResult acquired = vkAcquireNextImageKHR(device_, swapchain_, UINT64_MAX,
                                              frame.imageAvailable, VK_NULL_HANDLE, &imageIndex);
    if (acquired == VK_ERROR_OUT_OF_DATE_KHR) {
        swapchainDirty_ = true;
        return true;
    }
    if (acquired == VK_ERROR_SURFACE_LOST_KHR) return false;
    if (acquired != VK_SUCCESS && acquired != VK_SUBOPTIMAL_KHR) return false;
    vkResetFences(device_, 1, &frame.inFlight);

    VkCommandBuffer cmd = frame.commandBuffer;
    vkResetCommandBuffer(cmd, 0);
    VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    vkBeginCommandBuffer(cmd, &begin);

    if (placement.visible) recordSpectrogramUpload(cmd, frame, history);

    VkClearValue clear{};
    clear.color = {{0.0f, 0.0f, 0.0f, 1.0f}};
    VkRenderPassBeginInfo pass{VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO};
    pass.renderPass = renderPass_;
    pass.framebuffer = framebuffers_[imageIndex];
    pass.renderArea = {{0, 0}, extent_};
    pass.clearValueCount = 1;
    pass.pClearValues = &clear;
    vkCmdBeginRenderPass(cmd, &pass, VK_SUBPASS_CONTENTS_INLINE);

    const float w = static_cast<float>(extent_.width);
    const float h = static_cast<float>(extent_.height);
    VkViewport viewport{0.0f, 0.0f, w, h, 0.0f, 1.0f};
    VkRect2D scissor{{0, 0}, extent_};
    vkCmdSetViewport(cmd, 0, 1, &viewport);
    vkCmdSetScissor(cmd, 0, 1, &scissor);

    if (textureInitialized_ && placement.visible) {
        SpectrogramPushConstants pc{};
        pc.rectNdc[0] = placement.x0 / w * 2.0f - 1.0f;
        pc.rectNdc[1] = placement.y0 / h * 2.0f - 1.0f;
        pc.rectNdc[2] = placement.x1 / w * 2.0f - 1.0f;
        pc.rectNdc[3] = placement.y1 / h * 2.0f - 1.0f;
        // orig 0xD45DC: u0 = column / 256, where `column` is the next slot to overwrite,
        // i.e. the oldest column.
        pc.scroll[0] = static_cast<float>(history.nextColumn()) /
                       static_cast<float>(SpectrogramHistory::kColumns);
        pc.scroll[1] = placement.rotated ? 1.0f : 0.0f;
        vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, spectrogramPipeline_);
        vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, spectrogramLayout_, 0, 1,
                                &descriptorSet_, 0, nullptr);
        vkCmdPushConstants(cmd, spectrogramLayout_, VK_SHADER_STAGE_VERTEX_BIT, 0, sizeof(pc), &pc);
        vkCmdDraw(cmd, 4, 1, 0, 0);
    }

    const size_t vertexCount = std::min(geometry.vertices().size(), kMaxGeometryVertices);
    if (vertexCount > 0) {
        std::memcpy(frame.vertexMapped, geometry.vertices().data(),
                    vertexCount * sizeof(GeometryVertex));
        const float viewportSize[2] = {w, h};
        VkDeviceSize offset = 0;
        vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, geometryPipeline_);
        vkCmdPushConstants(cmd, geometryLayout_, VK_SHADER_STAGE_VERTEX_BIT, 0,
                           sizeof(viewportSize), viewportSize);
        vkCmdBindVertexBuffers(cmd, 0, 1, &frame.vertexBuffer, &offset);
        vkCmdDraw(cmd, static_cast<uint32_t>(vertexCount - vertexCount % 3), 1, 0, 0);
    }

    vkCmdEndRenderPass(cmd);
    vkEndCommandBuffer(cmd);

    VkPipelineStageFlags waitStage = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
    VkSubmitInfo submit{VK_STRUCTURE_TYPE_SUBMIT_INFO};
    submit.waitSemaphoreCount = 1;
    submit.pWaitSemaphores = &frame.imageAvailable;
    submit.pWaitDstStageMask = &waitStage;
    submit.commandBufferCount = 1;
    submit.pCommandBuffers = &cmd;
    submit.signalSemaphoreCount = 1;
    submit.pSignalSemaphores = &renderFinished_[imageIndex];
    if (!check(vkQueueSubmit(queue_, 1, &submit, frame.inFlight), "vkQueueSubmit")) return false;

    VkPresentInfoKHR present{VK_STRUCTURE_TYPE_PRESENT_INFO_KHR};
    present.waitSemaphoreCount = 1;
    present.pWaitSemaphores = &renderFinished_[imageIndex];
    present.swapchainCount = 1;
    present.pSwapchains = &swapchain_;
    present.pImageIndices = &imageIndex;
    VkResult presented = vkQueuePresentKHR(queue_, &present);
    if (presented == VK_ERROR_OUT_OF_DATE_KHR || presented == VK_SUBOPTIMAL_KHR) {
        swapchainDirty_ = true;
    } else if (presented == VK_ERROR_SURFACE_LOST_KHR) {
        return false;
    }

    frameIndex_ = (frameIndex_ + 1) % kFramesInFlight;
    return true;
}

}  // namespace pm
