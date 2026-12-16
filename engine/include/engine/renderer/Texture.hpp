#pragma once

#define GLFW_INCLUDE_VULKAN

#include <GLFW/glfw3.h>

#include <engine/renderer/VulkanContext.hpp>

#include <string>

class Texture {
public:
    // srgb : vrai pour une COULEUR (albédo, émissif, image), que le GPU convertit en linéaire      
    // à la lecture ; faux pour une DONNEE (normale, rugosité, métal, AO, hauteur, opacité),
    // lue telle quelle. Un .hdr est toujours linéaire, quel que soit ce choix
    Texture(const VulkanContext& ctx, const std::string& filepath, bool srgb = true);
    ~Texture();

    Texture(const Texture&) = delete;
    Texture& operator=(const Texture&) = delete;

    Texture(const VulkanContext& ctx, const unsigned char* pixels, int width, int height, bool srgb = true);

    VkImageView getImageView() const { return imageView; }
    VkSampler getSampler() const { return sampler; }

private:
    void createTextureImage(const std::string& filepath, VkCommandPool commandPool, VkQueue graphicsQueue);
    // Partie commune aux deux constructeurs : image GPU, copie des pixels, puis mipmaps.
    // pixels au format de 'format' (4 canaux), imageSize en octets.
    void createImage(const void* pixels, VkDeviceSize imageSize, int width, int height,
                     VkCommandPool commandPool, VkQueue graphicsQueue);
    void createTextureImageView();
    void createTextureSampler();
    void generateMipmaps(VkCommandPool commandPool, VkQueue graphicsQueue,
        int texWidth, int texHeight);

    VkBuffer createStagingBuffer(const void* pixels, VkDeviceSize size, VkDeviceMemory& stagingMemory);
    void transitionImageLayout(VkCommandPool commandPool, VkQueue graphicsQueue, VkImageLayout oldLayout, VkImageLayout newLayout);
    void copyBufferToImage(VkCommandPool commandPool, VkQueue graphicsQueue, VkBuffer buffer, uint32_t width, uint32_t height);

    VkPhysicalDevice physicalDevice;
    VkDevice device;

    VkImage image;
    VkDeviceMemory imageMemory;
    VkImageView imageView;
    VkSampler sampler;
    VkFormat format = VK_FORMAT_R8G8B8A8_SRGB;   // choisi par le constructeur (srgb), float pour une .hdr
    uint32_t mipLevels = 1;
    float anisotropy = 1.0f;    // copié du VulkanContext : 1 = désactivé
};