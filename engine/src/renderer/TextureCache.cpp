#include <engine/renderer/TextureCache.hpp>
#include <engine/renderer/CheckerTexture.hpp>
#include <engine/renderer/DefaultNormal.hpp>

#include <unordered_map>

namespace {
    // weak_ptr : la table n'empêche jamais la libération.
    std::unordered_map<std::string, std::weak_ptr<Texture>> entries;

    // Clés réservées aux textures procédurales (un '#' ne peut pas être un chemin).
    const char* kChecker    = "#checker256";
    const char* kFlatNormal = "#flatnormal";

    // Damier de diagnostic (texture manquante) : 256 px de côté, 8 cases par côté
    // -> des cases de 32 px, bien visibles même de près.
    constexpr int CHECKER_SIZE  = 256;      // côté en pixels
    constexpr int CHECKER_TILES = 8;        // cases par côté

    // Normale plate : tous les pixels sont identiques, 2 x 2 suffit
    constexpr int FLAT_NORMAL_SIZE = 2;
}

std::shared_ptr<Texture> TextureCache::get(const VulkanContext& ctx,
                                           const std::string& filepath) {
    auto it = entries.find(filepath);
    if (it != entries.end()) {
        if (auto existing = it->second.lock()) return existing;
        entries.erase(it);          // entrée morte : on recharge
    }

    auto tex = std::make_shared<Texture>(ctx, filepath);
    entries[filepath] = tex;
    return tex;
}

std::shared_ptr<Texture> TextureCache::getChecker(const VulkanContext& ctx) {
    auto it = entries.find(kChecker);
    if (it != entries.end()) {
        if (auto existing = it->second.lock()) return existing;
        entries.erase(it);
    }

    auto pixels = generateCheckerboard(CHECKER_SIZE, CHECKER_TILES);
    auto tex = std::make_shared<Texture>(ctx, pixels.data(), CHECKER_SIZE, CHECKER_SIZE);
    entries[kChecker] = tex;
    return tex;
}

std::shared_ptr<Texture> TextureCache::getFlatNormal(const VulkanContext& ctx) {
    auto it = entries.find(kFlatNormal);
    if (it != entries.end()) {
        if (auto existing = it->second.lock()) return existing;
        entries.erase(it);
    }

    auto pixels = generateFlatNormal();
    auto tex = std::make_shared<Texture>(ctx, pixels.data(), FLAT_NORMAL_SIZE, FLAT_NORMAL_SIZE);
    entries[kFlatNormal] = tex;
    return tex;
}

void TextureCache::purge() {
    for (auto it = entries.begin(); it != entries.end(); ) {
        if (it->second.expired()) it = entries.erase(it);
        else                      ++it;
    }
}

std::size_t TextureCache::liveCount() {
    std::size_t n = 0;
    for (const auto& e : entries) {
        if (!e.second.expired()) ++n;
    }
    return n;
}