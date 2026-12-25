#pragma once 

#include <imgui.h>

#include <vector>

// les 7 réglages d'un thème : toutes les couleurs de l'interface sont calculées avec
struct EditorTheme {
    ImU32 background;       // le plus foncé : barres de titres, menus, champs de saisie
    ImU32 panel;            // le fond des paneaux
    ImU32 text;
    ImU32 accent;           // ce qui est sélectionné ou cliqué 
    float opacity;          // celle des panneaux : 1 = on ne voit rien derrière 0 = on voit au travers
    float rounding;         // coins arrondis, en pixels
    float spacing;          // place entre les éléments, en pixels
};

// une couleur choisie à la mano, à la place des calculées
struct ThemeColor {
    int index;      // laquelle ? ImGuiCol_Button, ImGuiCol_Tab.. tel est le mystère 
    ImU32 color;
};

namespace Themes {
    // l'arrond et l'espacement d'ImGui, pour sombre, clair et classique 
    inline constexpr float DEFAULT_ROUNDING = 0.0f;
    inline constexpr float DEFAULT_SPACING = 8.0f;

    // proches des autres logiciels, sans être identiques
    inline constexpr EditorTheme BLENDER = {
        .background = IM_COL32( 24,  24,  24, 255),
        .panel      = IM_COL32( 42,  42,  42, 255),
        .text       = IM_COL32(230, 230, 230, 255),
        .accent     = IM_COL32( 71, 114, 179, 255),
        .opacity    = 1.0f,
        .rounding   = 5.0f,
        .spacing    = 8.0f,
    };
    inline constexpr EditorTheme UNITY = {
        .background = IM_COL32( 40,  40,  40, 255),
        .panel      = IM_COL32( 56,  56,  56, 255),
        .text       = IM_COL32(210, 210, 210, 255),
        .accent     = IM_COL32( 44,  93, 135, 255),
        .opacity    = 1.0f,
        .rounding   = 2.0f,
        .spacing    = 8.0f,
    };
    inline constexpr EditorTheme UNREAL = {
        .background = IM_COL32( 15,  15,  15, 255),
        .panel      = IM_COL32( 26,  26,  26, 255),
        .text       = IM_COL32(220, 220, 220, 255),
        .accent     = IM_COL32(  0, 112, 224, 255),
        .opacity    = 1.0f,
        .rounding   = 4.0f,
        .spacing    = 8.0f,
    };
}

// calcule toutes les couleurs et les formes d'ImGui, puis met celles choisies à la main
void applyEditorTheme(const EditorTheme& theme, const std::vector<ThemeColor>& colors = {});
// seulement les formes : les coins arrondis et l'espacement 
void applyThemeShape(float rounding, float spacing);