#include <engine/renderer/DescriptorPool.hpp>
#include <stdexcept>
#include <array>

namespace {
    // le tiroir le plus gourmand est un matériau : 1 UBO + 8 textures.
    // On réserve avec de la marge : 2 UBO et 10 textures par tiroir.
    constexpr uint32_t UBOS_PER_SET     = 2;
    constexpr uint32_t SAMPLERS_PER_SET = 10;
}

DescriptorPool::DescriptorPool(VkDevice device, uint32_t maxSets) : device(device) {
    std::array<VkDescriptorPoolSize, 2> poolSizes{};
    poolSizes[0].type = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
    poolSizes[0].descriptorCount = maxSets * UBOS_PER_SET;
    poolSizes[1].type = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    poolSizes[1].descriptorCount = maxSets * SAMPLERS_PER_SET;

    VkDescriptorPoolCreateInfo poolInfo{};
    poolInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
    // permet de rendre un set au pool (vkFreeDescriptorSets) quand son propriétaire disparait :
    // sans ce drapeau, chaque set pris est perdu jusqu'à la femreture du moteur
    poolInfo.flags = VK_DESCRIPTOR_POOL_CREATE_FREE_DESCRIPTOR_SET_BIT;
    poolInfo.poolSizeCount = static_cast<uint32_t>(poolSizes.size());
    poolInfo.pPoolSizes = poolSizes.data();
    poolInfo.maxSets = maxSets;

    if (vkCreateDescriptorPool(device, &poolInfo, nullptr, &pool) != VK_SUCCESS) {
        throw std::runtime_error("failed to create descriptor pool!");
    }
}

DescriptorPool::~DescriptorPool() {
    vkDestroyDescriptorPool(device, pool, nullptr);
}