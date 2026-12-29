#pragma once

#define GLFW_INCLUDE_VULKAN
#include <GLFW/glfw3.h>

#include <engine/renderer/VulkanContext.hpp>
#include <engine/renderer/Texture.hpp>

#include <glm/glm.hpp>
#include <memory>
#include <string>

// Les 8 cartes d'un matériau PBR étendu. L'ordre fixe les bindings du shader
// (binding 1 = Albedo ... binding 8 = Opacity) : ne pas le changer sans
// mettre à jour shader.frag EN MÊME TEMPS.
enum MapSlot {
    MAP_ALBEDO = 0,
    MAP_NORMAL,
    MAP_ROUGHNESS,
    MAP_METALLIC,
    MAP_AO,
    MAP_HEIGHT,
    MAP_EMISSIVE,
    MAP_OPACITY,
    MAP_COUNT
};

// Nom lisible de chaque carte (pour l'UI). Défini dans le .cpp.
extern const char* const MapSlotNames[MAP_COUNT];

// Une carte de COULEUR (albédo, émissif) est en sRGB, comme une photo. Les autres sont des 
// DONNEE (normal, rugosité, métal, AO, hauteur, opacité) : elles se lisnet telles quelles.
inline bool isColorMap(int slot) { return slot == MAP_ALBEDO || slot == MAP_EMISSIVE; }

// Facteurs du matériau, envoyés au shader dans un petit UBO (std140).
// Chaque bloc fait 16 octets : ne pas réordonner sans vérifier l'alignement.
struct MaterialParams {
    glm::vec4 baseColor{1.0f, 1.0f, 1.0f, 1.0f};   // rgb = teinte, a = opacité

    float metallic  = 0.0f;
    float roughness = 0.5f;
    float aoStrength = 1.0f;
    float normalStrength = 1.0f;

    glm::vec4 emissive{0.0f, 0.0f, 0.0f, 1.0f};    // rgb = couleur, a = intensité

    float heightScale = 0.05f;   // amplitude du parallax
    float alphaCutoff = 0.5f;    // seuil de découpe (mode masque)
    float uvTiling    = 1.0f;    // répétition des UV
    int   mapFlags    = 0;       // bit i = la carte i est chargée
};

// Matériau PARTAGÉ : plusieurs SceneObject peuvent pointer le même.
// Possède ses textures, son UBO de facteurs et son descriptor set (set 2).
class MaterialAsset {
public:
    MaterialAsset(const VulkanContext& ctx, VkDescriptorPool pool,
                  VkDescriptorSetLayout layout, const std::string& name);
    ~MaterialAsset();

    MaterialAsset(const MaterialAsset&) = delete;
    MaterialAsset& operator=(const MaterialAsset&) = delete;

    // Crée le layout partagé par tous les matériaux (UBO 0 + 8 samplers).
    // À appeler UNE fois, avant de construire le moindre matériau.
    static VkDescriptorSetLayout createLayout(VkDevice device);

    void setMap(int slot, const std::string& path);   // charge une carte
    void clearMap(int slot);                          // revient à la valeur par défaut
    void keepMissingMap(int slot, const std::string& path);     // fichier introuvable : on garde juste le chemin 
    void uploadParams();                              // après avoir modifié params()

    MaterialParams&       params()       { return paramData; }
    const MaterialParams& params() const { return paramData; }

    bool hasMap(int slot) const { return (paramData.mapFlags & (1 << slot)) != 0; }
    // un chemin mais pas de texture : le fichier n'a pas pu se charger 
    bool isMapMissing(int slot) const { return !hasMap(slot) && !mapPaths[slot].empty(); }

    // Opacité en dessous de laquelle le matériau devient transparent.
    // 0.999 et pas 1.0 : marge pour les arrondis (le slider peut laisser 0.99999).
    static constexpr float OPAQUE_ALPHA = 0.999f;

    // Transparent = opacité baissée OU carte d'opacité chargée.
    // Décide si l'objet passe dans la passe transparente (triée, dessinée après les opaques).
    bool isTransparent() const {
        return paramData.baseColor.a < OPAQUE_ALPHA || hasMap(MAP_OPACITY);
    }

    const std::string& getMapPath(int slot) const { return mapPaths[slot]; }
    // change juste le chemin, sans recharger l'image (elle vient d'être copiée dans projet)
    void setMapPath(int slot, const std::string& p) { mapPaths[slot] = p; }

    const std::string& getName() const { return name; }
    void setName(const std::string& n) { name = n; }

    VkDescriptorSet getSet() const { return descriptorSet; }

private:
    void createDefaultMaps();
    void createParamBuffer();
    void writeSet();

    const VulkanContext&  ctx;
    VkDescriptorPool      pool;
    VkDescriptorSetLayout layout;
    VkDescriptorSet       descriptorSet = VK_NULL_HANDLE;

    std::string name;
    MaterialParams paramData;

    std::shared_ptr<Texture> maps[MAP_COUNT];       // on partage avec TextureCache si vide on prends defaults
    std::unique_ptr<Texture> defaults[MAP_COUNT];   // gardés pour pouvoir revenir en arrière
    std::string mapPaths[MAP_COUNT];

    VkBuffer       paramBuffer = VK_NULL_HANDLE;
    VkDeviceMemory paramMemory = VK_NULL_HANDLE;
    void*          paramMapped = nullptr;
};
