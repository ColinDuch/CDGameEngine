#pragma once

#define GLFW_INCLUDE_VULKAN

#include <GLFW/glfw3.h>

struct ImFont;

class ImGuiLayer {
public:
    ImGuiLayer(GLFWwindow* window, VkInstance instance, VkPhysicalDevice physicalDevice,
               VkDevice device, uint32_t graphicsQueueFamily, VkQueue graphicsQueue,
               VkRenderPass renderPass, uint32_t imageCount, VkCommandPool commandPool);
    ~ImGuiLayer();

    ImGuiLayer(const ImGuiLayer&) = delete;
    ImGuiLayer& operator=(const ImGuiLayer&) = delete;

    void beginFrame();
    void render(VkCommandBuffer commandBuffer);
    ImFont* getHudFont() const { return hudFont; }      // police du jeu, nette à toutes les tailles

private:
    VkDevice device;
    VkDescriptorPool descriptorPool;
    ImFont* hudFont = nullptr;
};