#pragma once

#define GLFW_INCLUDE_VULKAN
#include <GLFW/glfw3.h>

class DescriptorSet {
public:
    DescriptorSet(VkDevice device, VkDescriptorPool pool, VkDescriptorSetLayout layout,
                  VkBuffer uniformBuffer,
                  VkImageView textureImageView, VkSampler textureSampler,
                  VkImageView normalImageView, VkSampler normalSampler);
    ~DescriptorSet();       // rend le set au pool

    // une copie rendrait deux fois le même set au pool 
    DescriptorSet(const DescriptorSet&) = delete;
    DescriptorSet& operator=(const DescriptorSet&) = delete;

    VkDescriptorSet getHandle() const { return descriptorSet; }

private:
    VkDevice device;
    VkDescriptorPool pool; 
    VkDescriptorSet descriptorSet;
};