#include <engine/renderer/TextureCache.hpp>
#include <engine/renderer/CheckerTexture.hpp>
#include <engine/renderer/DefaultNormal.hpp>

#include <unordered_map>
#include <filesystem>

namespace {
    // weak_ptr : la table n'empêche jamais la libération.
    std::unordered_map<std::string, std::weak_ptr<Texture>> entries;

    // Clés réservées aux textures procédurales (un '#' ne peut pas être un chemin).
    const char* kChecker    = "#checker256";
    const char* kFlatNormal = "#flatnormal";
    // Ajouté à la clé d'une texture lue comme donnée : la même image peut servir couleur
    // à une endroit et de donnée à un autre, ce sont alors deux textures disctinctes.
    const char* kLinearSuffix = "|linear";

    // Damier de diagnostic (texture manquante) : 256 px de côté, 8 cases par côté
    // -> des cases de 32 px, bien visibles même de près.
    constexpr int CHECKER_SIZE  = 256;      // côté en pixels
    constexpr int CHECKER_TILES = 8;        // cases par côté

    // Normale plate : tous les pixels sont identiques, 2 x 2 suffit
    constexpr int FLAT_NORMAL_SIZE = 2;

    // Damier de blockout : une tuile = 1 m, la taille de tuile par défaut de la projection par objet.
    constexpr int BLOCKOUT_SIZE             = 256;  // pixels pour 1 m
    constexpr int BLOCKOUT_CELLS            = 2;    // cases par côté : des cases de 0.5 m
    constexpr int BLOCKOUT_LINE_PX          = 8;    // épaisseur de la ligne du mètre : 8 px = environ 3 cm
    // gris doux (0 = noir, 255 = blanc) : assez de contraste pour lire la forme sans se fatiguer les yeux
    constexpr unsigned char BLOCKOUT_LIGHT  = 190;
    constexpr unsigned char BLOCKOUT_DARK   = 165;
    constexpr unsigned char BLOCKOUT_LINE   = 80;
}

std::shared_ptr<Texture> TextureCache::get(const VulkanContext& ctx,
                                           const std::string& filepath, bool srgb) {
    if (filepath == BLOCKOUT) return getBlockout(ctx);  // texture générée, pas un fichier

    //la date du fichier dait partie de la clé : une image modifiée dans un autre logiciels est relue
    std::error_code ec;     // fichier introuvable : pas d'erreurs ici, c'est Texture qui la lance (donc damier)
    const auto date = static_cast<long long>(
        std::filesystem::last_write_time(filepath,ec).time_since_epoch().count());
    std::string key =filepath + "|" + std::to_string(date);
    if (!srgb) key += kLinearSuffix;
    auto it = entries.find(key);
    if (it != entries.end()) {
        if (auto existing = it->second.lock()) return existing;
        entries.erase(it);          // entrée morte : on recharge
    }

    auto tex = std::make_shared<Texture>(ctx, filepath, srgb);
    entries[key] = tex;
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
    auto tex = std::make_shared<Texture>(ctx, pixels.data(), FLAT_NORMAL_SIZE, FLAT_NORMAL_SIZE, false);    // donnée
    entries[kFlatNormal] = tex;
    return tex;
}

std::shared_ptr<Texture> TextureCache::getBlockout(const VulkanContext& ctx) {
    auto it = entries.find(BLOCKOUT);
    if (it != entries.end()) {
        if (auto existing = it->second.lock()) return existing;
        entries.erase(it);
    }

    auto pixels = generateBlockoutGrid(BLOCKOUT_SIZE, BLOCKOUT_CELLS, BLOCKOUT_LINE_PX,
                                       BLOCKOUT_LIGHT, BLOCKOUT_DARK, BLOCKOUT_LINE);
    auto tex = std::make_shared<Texture>(ctx, pixels.data(), BLOCKOUT_SIZE, BLOCKOUT_SIZE);
    entries[BLOCKOUT] = tex;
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