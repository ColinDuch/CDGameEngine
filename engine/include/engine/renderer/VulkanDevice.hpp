#pragma once

#define GLFW_INCLUDE_VULKAN
#include <GLFW/glfw3.h>
#include <optional>
#include <vector>
#include <string>

struct QueueFamilyIndices {
    std::optional<uint32_t> graphicsFamily;
    std::optional<uint32_t> presentFamily;

    bool isComplete() const {
        return graphicsFamily.has_value() && presentFamily.has_value();
    }
};

class VulkanDevice {
public:
    // wantedGpu ; un morceau du nom du GPU voulu ("7700", "llvmpipe"), sans tenir compte des majuscules.
    // Vide, ou introuvable : le GPU le mieux noté (une carte dédiée avant un GPU intégré)
    VulkanDevice(VkInstance instance, VkSurfaceKHR surface, const std::string& wantedGpu = "");
    ~VulkanDevice();

    VulkanDevice(const VulkanDevice&) = delete;
    VulkanDevice& operator=(const VulkanDevice&) = delete;

    VkDevice getHandle() const { return device; }
    VkPhysicalDevice getPhysicalDevice() const { return physicalDevice; }
    VkQueue getGraphicsQueue() const { return graphicsQueue; }
    VkQueue getPresentQueue() const { return presentQueue; }
    QueueFamilyIndices getQueueFamilyIndices() const { return queueFamilyIndices; }
    const std::vector<std::string>& getUsableGpuNames() const { return usableGpuNames;  } // pour Paramètres
    const std::string& getGpuName() const { return gpuName; }                             // celui qui tourne
    float getMaxAnisotropy() const { return maxAnisotropy; }                              // 1 = filtrtage anisotrope indisponnible

private:
    void pickPhysicalDevice(const std::string& wantedGpu);
    void createLogicalDevice();

    bool isDeviceSuitable(VkPhysicalDevice candidate);
    int rateDeviceSuitability(VkPhysicalDevice candidate);
    bool checkDeviceExtensionSupport(VkPhysicalDevice candidate);
    QueueFamilyIndices findQueueFamilies(VkPhysicalDevice candidate);

    VkInstance instance;
    VkSurfaceKHR surface;

    VkPhysicalDevice physicalDevice = VK_NULL_HANDLE;
    std::vector<std::string> usableGpuNames;
    std::string gpuName;
    float maxAnisotropy = 1.0f;     // échantillons maximum du filatrage anisotrope sur cette carte
    VkDevice device;

    VkQueue graphicsQueue;
    VkQueue presentQueue;

    QueueFamilyIndices queueFamilyIndices;

    const std::vector<const char*> deviceExtensions = {
        VK_KHR_SWAPCHAIN_EXTENSION_NAME
    };
};