#pragma once

#define GLFW_INCLUDE_VULKAN
#include <GLFW/glfw3.h>

// Regroupe les 4 handles Vulkan qui voyagent toujours ensemble pour la
// création de ressources (buffers, textures, transferts). Passé par référence const.
struct VulkanContext {
    VkPhysicalDevice physicalDevice = VK_NULL_HANDLE;
    VkDevice device = VK_NULL_HANDLE;
    VkCommandPool commandPool = VK_NULL_HANDLE;
    VkQueue graphicsQueue = VK_NULL_HANDLE;
    float anisotropy = 1.0f;    // flitrage anisotrope des textures (1 = désactivé), fixé au démarrage
};