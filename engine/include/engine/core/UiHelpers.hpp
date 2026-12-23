#pragma once

#include <engine/core/Localization.hpp>

#include <glm/glm.hpp>
#include <imgui.h>

#include <string>
#include <cctype>

// Fenêtres et popups : le TEXTE suit la langue, l'ID (après ###) reste fixe.
// Sans ça, changer de langue casserait l'agencement docké (ImGui identifie par le nom).
inline std::string trWin(const char* key, const char* id) {
    return std::string(Lang::tr(key)) + "###" + id;
}

// w du clip space = profondeur du point devant la cam
// en dessous de ce sueil le point est derrière ou collé a la cam
inline constexpr float MIN_CLIP_W = 0.0001f;

// clip space ->pixels à l'écran, renvoie false si le point est derrière la cam
// sert à tout ce qu'on dessine par-dessus la vue 3D : icones, gizmo, collisions, ...
inline bool clipToScreen(const glm::vec4& clip, float width, float height, ImVec2& out) {
    if (clip.w <= MIN_CLIP_W) return false;
    const glm::vec3 ndc = glm::vec3(clip) / clip.w;     // écran normalisé de -1 à 1
    out = ImVec2((ndc.x * 0.5f + 0.5f) * width,
                 (ndc.y * 0.5f + 0.5f) * height);
    return true;
}

// Le texte en minuscule, pour une recherche qui ignore les majuscules
// les lettres accentuées restent telles quelles
inline std::string lowercase(std::string text) {
    for (char& c : text) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return text;
}