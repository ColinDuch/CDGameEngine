#include <engine/core/Application.hpp>

#include <engine/renderer/TextureCache.hpp>

#include <engine/script/ScriptEngine.hpp>

#include <engine/ui/ImGuiLayer.hpp>

#include <imgui.h>
#include <imgui_impl_vulkan.h>

#include <algorithm>
#include <cfloat>
#include <exception>
#include <iostream>
#include <string>

/*
le HUD des scripts (Engine.hudText, hudRect, hudButton) déssiné devant la scène
et le cache des img affichées par ImGui : celles du HUD et les icones de l'éditeur
*/

// le HUD des scripts : un écran de 1920 x 1080, étiré à la taille de la fenêtre.
// Dessiné derrière les panneaux de l'éditeur, devant la scène 
void Application::drawHud() {
    if (!isPlaying || !scripts) return;

    // ombre portée sous les textes : elle les garde lisibles sur un fond clair (ciel, neige)
    constexpr float SHADOW_OFFSET = 0.05f;      // décalage vers le bas à droite, en fraction de la taille du texte...
    constexpr float SHADOW_MIN = 1.0f;          // ...mais au moins 1 pixel, sinon elle disparaît sur un petit texte
    constexpr float SHADOW_OPACITY = 0.6f;      // noire, à 60 % de l'opacité du texte
    const ImU32 MISSING_IMAGE = IM_COL32(255, 0, 255, 255);     // magenta : la couleur des textures manquantes

    ImFont* font = imguiLayer->getHudFont();
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    // facteurs d'étirement : un pixel du HUD vaut sx pixels de la fenêtre en largeur, sy en hauteur
    const float sx = vp->WorkSize.x / ScriptEngine::HUD_WIDTH;
    const float sy = vp->WorkSize.y / ScriptEngine::HUD_HEIGHT;
    ImDrawList* dl = ImGui::GetBackgroundDrawList();

    for (const auto& it : scripts->getHudItems()) {
        const ImVec2 pos(vp->WorkPos.x + it.x * sx, vp->WorkPos.y + it.y * sy);
        const ImU32 color = ImGui::ColorConvertFloat4ToU32(ImVec4(it.r, it.g, it.b, it.a));

        if (it.kind == ScriptEngine::HudItem::Kind::Image) {
            if (it.w <= 0.0f || it.h <= 0.0f) continue;
            const ImVec2 end(pos.x + it.w * sx, pos.y + it.h * sy);
            const UiImage& img = loadUiImage(hudImages, it.text);
            if (img.set == VK_NULL_HANDLE) {
                dl->AddRectFilled(pos, end, MISSING_IMAGE);
            } else {
                // ImGui désigne une texture par un nombre : on lui donne le descriptor set Vulkan de l'image
                const ImTextureID id = static_cast<ImTextureID>(reinterpret_cast<uintptr_t>(img.set));
                // (0,0)-(1,1) : toute l'image, du coin haut gauche au coin bas droit ; color la teinte 
                dl->AddImage(id, pos, end, ImVec2(0.0f, 0.0f), ImVec2(1.0f, 1.0f), color);
            }
            continue;
        }

        if (it.kind == ScriptEngine::HudItem::Kind::Rect) {
            if (it.w <= 0.0f || it.h <= 0.0f) continue;
            const ImVec2 end(pos.x + it.w * sx, pos.y + it.h * sy);
            dl->AddRectFilled(pos, end, color, it.rounding * sy);
            continue;
        }

        // texte : sa taille suit la hauteur de la fenêtre, comme tout le HUD
        const float size = it.size * sy;
        ImVec2 p = pos;
        // aligné au centre (0.5) ou à droite (1) : on recule de cette part de la largeur mesurée du texte
        if (it.align > 0.0f) p.x -= font->CalcTextSizeA(size, FLT_MAX, 0.0f, it.text.c_str()).x * it.align;

        const float shadow = std::max(SHADOW_MIN, size * SHADOW_OFFSET);
        const ImU32 shadowColor = ImGui::ColorConvertFloat4ToU32(ImVec4(0.0f, 0.0f, 0.0f, it.a * SHADOW_OPACITY));
        dl->AddText(font, size, ImVec2(p.x + shadow, p.y + shadow), shadowColor, it.text.c_str());
        dl->AddText(font, size, p, color, it.text.c_str());
    }
}

// une img chargée 1 seule fois dans ce cache
// introuvable : on s'en souvient aussi pour pas réessayer 
const Application::UiImage& Application::loadUiImage(UiImageCache& cache ,const std::string& rel) {
    auto it = cache.find(rel);
    if (it != cache.end()) return it->second;

    UiImage img;
    try {
        img.texture = TextureCache::get(vulkanContext, projectPath(rel));
        img.set = ImGui_ImplVulkan_AddTexture(img.texture->getImageView(), VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    } catch (const std::exception& e) {
        img = UiImage{};
        std::cerr << "[image] " << rel << " : " << e.what() << std::endl;
    }
    return cache.emplace(rel, img).first->second;
}

// au Stop et à la fermeture : le GPU doit d'abord avoir fini de les dessiner
void Application::clearUiImages(UiImageCache& cache) {
    if (cache.empty()) return;
    vkDeviceWaitIdle(vulkanDevice->getHandle());
    for (auto& [rel, img] : cache) {
        if (img.set != VK_NULL_HANDLE) ImGui_ImplVulkan_RemoveTexture(img.set);
    }
    cache.clear();
}