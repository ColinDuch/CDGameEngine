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
    std::shared_ptr<Texture> get(const VulkanContext& ctx, const std::string& filepath);

    // Textures procédurales partagées (damier de diagnostic, normale plate).
    std::shared_ptr<Texture> getChecker(const VulkanContext& ctx);
    std::shared_ptr<Texture> getFlatNormal(const VulkanContext& ctx);

    // Retire les entrées dont plus personne ne se sert. Purement cosmétique.
    void purge();
    std::size_t liveCount();
}