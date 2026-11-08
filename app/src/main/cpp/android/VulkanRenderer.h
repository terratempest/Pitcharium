// Vulkan 1.0 renderer for the Pitch Spectrogram view: one repeating intensity texture
// (the spectrogram ring) plus a batch of coloured triangles (lines, text, panels).
// All methods are called from the render thread only.
#pragma once

#include <android/native_window.h>
#include <vulkan/vulkan.h>

#include <array>
#include <vector>

#include "Geometry.h"
#include "SpectrogramHistory.h"

namespace pm {

struct SpectrogramPlacement {
    float x0, y0, x1, y1;  // pixels
    bool rotated;          // landscape layout (orig 0x7B974)
    bool visible = true;   // false: another view is drawn, so skip the spectrogram entirely
};

class VulkanRenderer {
public:
    VulkanRenderer() = default;
    ~VulkanRenderer();

    bool init(ANativeWindow* window);
    void shutdown();
    bool isReady() const { return device_ != VK_NULL_HANDLE && swapchain_ != VK_NULL_HANDLE; }

    int width() const { return static_cast<int>(extent_.width); }
    int height() const { return static_cast<int>(extent_.height); }

    // Uploads new spectrogram columns, draws, presents. Blocks at vsync (FIFO present).
    // Returns false if the surface was lost and init() must be called again.
    bool drawFrame(SpectrogramHistory& history, const SpectrogramPlacement& placement,
                   const GeometryBatch& geometry);

    // Call when the window size changed.
    void requestSwapchainRebuild() { swapchainDirty_ = true; }

private:
    static constexpr int kFramesInFlight = 2;
    static constexpr size_t kMaxGeometryVertices = 1 << 16;

    struct FrameResources {
        VkCommandBuffer commandBuffer = VK_NULL_HANDLE;
        VkFence inFlight = VK_NULL_HANDLE;
        VkSemaphore imageAvailable = VK_NULL_HANDLE;
        VkBuffer stagingBuffer = VK_NULL_HANDLE;
        VkDeviceMemory stagingMemory = VK_NULL_HANDLE;
        void* stagingMapped = nullptr;
        VkBuffer vertexBuffer = VK_NULL_HANDLE;
        VkDeviceMemory vertexMemory = VK_NULL_HANDLE;
        void* vertexMapped = nullptr;
    };

    bool createInstanceAndSurface(ANativeWindow* window);
    bool pickDeviceAndQueue();
    bool createSwapchain();
    void destroySwapchain();
    bool createRenderPass();
    bool createTexture();
    bool createDescriptors();
    bool createPipelines();
    bool createFrameResources();
    bool createBuffer(VkDeviceSize size, VkBufferUsageFlags usage, VkMemoryPropertyFlags props,
                      VkBuffer& buffer, VkDeviceMemory& memory);
    uint32_t findMemoryType(uint32_t typeBits, VkMemoryPropertyFlags props) const;
    VkShaderModule createShaderModule(const uint32_t* code, size_t size);
    void recordSpectrogramUpload(VkCommandBuffer cmd, FrameResources& frame,
                                 SpectrogramHistory& history);

    VkInstance instance_ = VK_NULL_HANDLE;
    VkSurfaceKHR surface_ = VK_NULL_HANDLE;
    VkPhysicalDevice physicalDevice_ = VK_NULL_HANDLE;
    VkDevice device_ = VK_NULL_HANDLE;
    uint32_t queueFamily_ = 0;
    VkQueue queue_ = VK_NULL_HANDLE;

    VkSwapchainKHR swapchain_ = VK_NULL_HANDLE;
    VkFormat swapchainFormat_ = VK_FORMAT_UNDEFINED;
    VkExtent2D extent_{};
    std::vector<VkImage> swapchainImages_;
    std::vector<VkImageView> swapchainViews_;
    std::vector<VkFramebuffer> framebuffers_;
    std::vector<VkSemaphore> renderFinished_;  // one per swapchain image
    bool swapchainDirty_ = false;

    VkRenderPass renderPass_ = VK_NULL_HANDLE;

    VkImage texture_ = VK_NULL_HANDLE;
    VkDeviceMemory textureMemory_ = VK_NULL_HANDLE;
    VkImageView textureView_ = VK_NULL_HANDLE;
    VkSampler sampler_ = VK_NULL_HANDLE;
    bool textureInitialized_ = false;

    VkDescriptorSetLayout descriptorLayout_ = VK_NULL_HANDLE;
    VkDescriptorPool descriptorPool_ = VK_NULL_HANDLE;
    VkDescriptorSet descriptorSet_ = VK_NULL_HANDLE;

    VkPipelineLayout spectrogramLayout_ = VK_NULL_HANDLE;
    VkPipeline spectrogramPipeline_ = VK_NULL_HANDLE;
    VkPipelineLayout geometryLayout_ = VK_NULL_HANDLE;
    VkPipeline geometryPipeline_ = VK_NULL_HANDLE;

    VkCommandPool commandPool_ = VK_NULL_HANDLE;
    std::array<FrameResources, kFramesInFlight> frames_{};
    int frameIndex_ = 0;
};

}  // namespace pm
