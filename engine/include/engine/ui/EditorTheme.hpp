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
    // les limites des réglages, dans le fichier comme dans les param
    inline constexpr float MIN_OPACITY = 0.2f;      // en dessous tu vois plus rien donc on va pas en dessous
    inline constexpr float MAX_ROUNDING = 12.0f;
    inline constexpr float MIN_SPACING = 2.0f;
    inline constexpr float MAX_SPACING = 16.0f;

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
    // pour bien voir : noir et blanc, bordures nettes, aucune transparence
    inline constexpr EditorTheme HIGH_CONTRAST = {
        .background = IM_COL32(  0,   0,   0, 255),
        .panel      = IM_COL32(  0,   0,   0, 255),
        .text       = IM_COL32(255, 255, 255, 255),
        .accent     = IM_COL32(  0,  95, 230, 255),
        .opacity    = 1.0f,
        .rounding   = 0.0f,
        .spacing    = 8.0f,
    };
    // tout est noir : le calcul ne suffit pas pour distinguer les champs et les boutons du panneau
    inline const std::vector<ThemeColor> HIGH_CONTRAST_COLORS = {
        { ImGuiCol_TextDisabled,            IM_COL32(200, 200, 200, 255) },
        { ImGuiCol_Border,                  IM_COL32(170, 170, 170, 255) },
        { ImGuiCol_Separator,               IM_COL32(170, 170, 170, 255) },
        { ImGuiCol_TableBorderStrong,       IM_COL32(170, 170, 170, 255) },
        { ImGuiCol_TableBorderLight,        IM_COL32(110, 110, 110, 255) },
        { ImGuiCol_FrameBg,                 IM_COL32( 50,  50,  50, 255) },
        { ImGuiCol_FrameBgHovered,          IM_COL32( 80,  80,  80, 255) },
        { ImGuiCol_FrameBgActive,           IM_COL32(100, 100, 100, 255) },
        { ImGuiCol_Button,                  IM_COL32( 70,  70,  70, 255) },
        { ImGuiCol_ButtonHovered,           IM_COL32(100, 100, 100, 255) },
        { ImGuiCol_TabSelected,             IM_COL32( 70,  70,  70, 255) },
        { ImGuiCol_TabDimmedSelected,       IM_COL32( 50,  50,  50, 255) },
        { ImGuiCol_ScrollbarGrab,           IM_COL32(130, 130, 130, 255) },
        { ImGuiCol_ScrollbarGrabHovered,    IM_COL32(170, 170, 170, 255) },
        { ImGuiCol_ScrollbarGrabActive,     IM_COL32(210, 210, 210, 255) },
    };
}

// calcule toutes les couleurs et les formes d'ImGui, puis met celles choisies à la main
void applyEditorTheme(const EditorTheme& theme, const std::vector<ThemeColor>& colors = {});
// seulement les formes : les coins arrondis et l'espacement 
void applyThemeShape(float rounding, float spacing);
// l'inverse : retrove les 7 réglages d'après ce qui est affiché (pour Sombre, Clair et Classique)
EditorTheme themeFromStyle();
// une couleur du thème, corrigée pour s'afficher comme il faut 
ImVec4 screenColor(ImU32 color);
// la couleur d'ImGui telle qu'on la voit en ce moment (index : ImGuiCol_Button...)
ImU32 shownColor(int index);
// un thème sombre son texte est plus clair que ses panneaux 
bool isDark(const EditorTheme& theme);