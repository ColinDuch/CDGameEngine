#pragma once

#include <engine/renderer/Texture.hpp>
#include <engine/renderer/VulkanContext.hpp>

#include <cstddef>
#include <memory>
#include <string>

// Partage les Texture entre sous-meshes et objets.
// La table ne détient que des weak_ptr : la VRAM se libère quand plus
// personne n'utilise la texture, sans intervention.
namespace TextureCache {
    // Texture chargée depuis un fichier. Lève si le fichier est illisible.
    // srgb : couleur ou donnée, voir le constructeur de Texture.
    std::shared_ptr<Texture> get(const VulkanContext& ctx, const std::string& filepath, bool srgb = true);

    // Textures procédurales partagées (damier de diagnostic, normale plate, damier de blockout).
    std::shared_ptr<Texture> getChecker(const VulkanContext& ctx);
    std::shared_ptr<Texture> getFlatNormal(const VulkanContext& ctx);
    std::shared_ptr<Texture> getBlockout(const VulkanContext& ctx);

    // Le damier de blockout s'utilise comme un chemin de texture : get(ctx, BLOCKOUT) la fabrique.
    // Un nom qui commence pas '#' ne peut pas être un vrai fichier : il désigne une texture générée.
    inline constexpr const char* BLOCKOUT = "#blockout";
    inline bool isProcedural(const std::string& path) { return !path.empty() && path[0] =='#'; }

    // Retire les entrées dont plus personne ne se sert. Purement cosmétique.
    void purge();
    std::size_t liveCount();
}