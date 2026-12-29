#pragma once

#define GLFW_INCLUDE_VULKAN
#include <GLFW/glfw3.h>

#include <engine/renderer/VulkanContext.hpp>
#include <engine/renderer/Texture.hpp>

#include <memory>
#include <string>

// Carte d'environnement équirectangulaire (set 1, binding 0).
// Globale à la scène : un seul descriptor set, réécrit sur place au chargement.
class EnvironmentMap {
public:
    EnvironmentMap(const VulkanContext& ctx, VkDescriptorPool pool);
    ~EnvironmentMap();

    EnvironmentMap(const EnvironmentMap&) = delete;
    EnvironmentMap& operator=(const EnvironmentMap&) = delete;

    void setTexture(const std::string& path);
    void setDefault();          // le ciel dégradé, sans fichier 
    void keepMissing(const std::string& path);  // fichier introuvable : ciel par défaut, mais on garde le chemin
    void setShadowMap(VkImageView view, VkSampler samp) {
        shadowView = view; shadowSampler = samp; writeSet();
    }

    VkDescriptorSetLayout getLayout() const { return layout; }
    VkDescriptorSet       getSet()    const { return set; }
    const std::string&    getPath()   const { return path; }
    bool                  isMissing() const { return missing; }
    void setPath(const std::string& p) { path = p; }    // change juste le chemin, sans recharger l'image

private:
    void writeSet();

    const VulkanContext&  ctx;
    VkDescriptorPool      pool;
    VkDescriptorSetLayout layout = VK_NULL_HANDLE;
    VkDescriptorSet       set    = VK_NULL_HANDLE;
    std::unique_ptr<Texture> texture;
    bool missing = false;       // le fichier de path n'a pas pu se charger 
    std::string path;
    VkImageView shadowView = VK_NULL_HANDLE;
    VkSampler   shadowSampler = VK_NULL_HANDLE;
};