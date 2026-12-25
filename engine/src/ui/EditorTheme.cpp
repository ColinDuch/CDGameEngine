#include <engine/ui/EditorTheme.hpp>
#include <engine/ui/EditorPalette.hpp>

#include <cmath>

namespace {
    // un mélange de deux couleurs : 0 = que la première, 1 = la deuxième 
    ImVec4 mix(const ImVec4& a, const ImVec4& b, float amount) {
        return ImVec4(a.x + (b.x - a.x) * amount,
                      a.y + (b.y - a.y) * amount,
                      a.z + (b.z - a.z) * amount, 1.0f);
    }

    // la même couleur, plus ou moins transparente 
    ImVec4 fade(const ImVec4& c, float alpha) {
        return ImVec4(c.x, c.y, c.z, alpha);
    }

    // L'inverse de ce que fait le GPU quand il écrit une image sRGB
    // les nombres viennent de la norme sRGB
    float toLinear(float v) {
        return v <= 0.04045f ? v / 12.92f : std::pow((v + 0.055f) / 1.055f, 2.4f);
    }
}

void applyThemeShape(float rounding, float spacing) {
    ImGuiStyle& style = ImGui::GetStyle();
    style.WindowRounding    = rounding;
    style.ChildRounding     = rounding;
    style.PopupRounding     = rounding;
    style.FrameRounding     = rounding;
    style.GrabRounding      = rounding;
    // avec un espacement de 8, on retrouve les valeurs d'ImGui
    style.WindowPadding     = ImVec2(spacing, spacing);
    style.ItemSpacing       = ImVec2(spacing, spacing * 0.5f);
    style.FramePadding      = ImVec2(spacing * 0.5f, spacing * 0.375f);
}

void applyEditorTheme(const EditorTheme& theme, const std::vector<ThemeColor>& colors) {
    applyThemeShape(theme.rounding, theme.spacing);

    const ImVec4 back   = asVec4(theme.background);
    const ImVec4 panel  = asVec4(theme.panel);
    const ImVec4 text   = asVec4(theme.text);
    const ImVec4 accent = asVec4(theme.accent);
    const ImVec4 none(0.0f, 0.0f, 0.0f, 0.0f);

    // vers le texte = plus clair sur un thème sombre, plus foncé sur un thème clair
    const ImVec4 accentText = mix(accent, text, 0.5f);     // l'accent, mais assez clair pour se lire
    const ImVec4 line       = mix(panel, text, 0.2f);      // les traits de séparation

    // d'abord un thème complet : si ImGui ajoute une couleur un jour, elle aura une valeur
    ImGui::StyleColorsDark();
    ImVec4* c = ImGui::GetStyle().Colors;

    // ---- Textes ----
    c[ImGuiCol_Text]                      = text;
    c[ImGuiCol_TextDisabled]              = mix(panel, text, 0.55f);
    c[ImGuiCol_TextLink]                  = accentText;
    c[ImGuiCol_TextSelectedBg]            = fade(accent, 0.6f);
    c[ImGuiCol_InputTextCursor]           = text;

    // ---- Fonds : seuls les panneaux peuvent être transparents ----
    c[ImGuiCol_WindowBg]                  = fade(panel, theme.opacity);
    c[ImGuiCol_ChildBg]                   = none;
    c[ImGuiCol_PopupBg]                   = panel;
    c[ImGuiCol_MenuBarBg]                 = back;
    c[ImGuiCol_TitleBg]                   = back;
    c[ImGuiCol_TitleBgActive]             = back;
    c[ImGuiCol_TitleBgCollapsed]          = back;
    c[ImGuiCol_DockingEmptyBg]            = back;
    c[ImGuiCol_ModalWindowDimBg]          = ImVec4(0.0f, 0.0f, 0.0f, 0.5f);
    c[ImGuiCol_NavWindowingDimBg]         = ImVec4(0.0f, 0.0f, 0.0f, 0.5f);

    // ---- Traits ----
    c[ImGuiCol_Border]                    = line;
    c[ImGuiCol_BorderShadow]              = none;
    c[ImGuiCol_Separator]                 = line;
    c[ImGuiCol_SeparatorHovered]          = accent;
    c[ImGuiCol_SeparatorActive]           = accent;
    c[ImGuiCol_TreeLines]                 = line;

    // ---- Champs, cases et curseurs ----
    c[ImGuiCol_FrameBg]                   = back;
    c[ImGuiCol_FrameBgHovered]            = mix(back, text, 0.08f);
    c[ImGuiCol_FrameBgActive]             = mix(back, text, 0.16f);
    c[ImGuiCol_CheckMark]                 = accentText;
    c[ImGuiCol_CheckboxSelectedBg]        = back;
    c[ImGuiCol_SliderGrab]                = mix(accent, text, 0.2f);
    c[ImGuiCol_SliderGrabActive]          = accentText;

    // ---- Boutons ----
    c[ImGuiCol_Button]                    = mix(panel, text, 0.16f);
    c[ImGuiCol_ButtonHovered]             = mix(panel, text, 0.26f);
    c[ImGuiCol_ButtonActive]              = accent;

    // ---- Listes et sélection ----
    c[ImGuiCol_Header]                    = fade(accent, 0.6f);
    c[ImGuiCol_HeaderHovered]             = fade(accent, 0.8f);
    c[ImGuiCol_HeaderActive]              = accent;

    // ---- Onglets ----
    c[ImGuiCol_Tab]                       = back;
    c[ImGuiCol_TabHovered]                = accent;
    c[ImGuiCol_TabSelected]               = mix(panel, text, 0.1f);
    c[ImGuiCol_TabSelectedOverline]       = accent;
    c[ImGuiCol_TabDimmed]                 = back;
    c[ImGuiCol_TabDimmedSelected]         = panel;
    c[ImGuiCol_TabDimmedSelectedOverline] = none;
    c[ImGuiCol_UnsavedMarker]             = text;

    // ---- Barres de défilement et coins à tirer ----
    c[ImGuiCol_ScrollbarBg]               = none;
    c[ImGuiCol_ScrollbarGrab]             = mix(panel, text, 0.25f);
    c[ImGuiCol_ScrollbarGrabHovered]      = mix(panel, text, 0.35f);
    c[ImGuiCol_ScrollbarGrabActive]       = mix(panel, text, 0.45f);
    c[ImGuiCol_ResizeGrip]                = line;
    c[ImGuiCol_ResizeGripHovered]         = accent;
    c[ImGuiCol_ResizeGripActive]          = accent;

    // ---- Tableaux ----
    c[ImGuiCol_TableHeaderBg]             = mix(panel, text, 0.08f);
    c[ImGuiCol_TableBorderStrong]         = line;
    c[ImGuiCol_TableBorderLight]          = mix(panel, text, 0.12f);
    c[ImGuiCol_TableRowBg]                = none;
    c[ImGuiCol_TableRowBgAlt]             = fade(text, 0.015f);

    // ---- Graphiques ----
    c[ImGuiCol_PlotLines]                 = accentText;
    c[ImGuiCol_PlotLinesHovered]          = text;
    c[ImGuiCol_PlotHistogram]             = accentText;
    c[ImGuiCol_PlotHistogramHovered]      = text;

    // ---- Déplacer et ancrer ----
    c[ImGuiCol_DockingPreview]            = fade(accent, 0.6f);
    c[ImGuiCol_DragDropTarget]            = accentText;
    c[ImGuiCol_DragDropTargetBg]          = none;
    c[ImGuiCol_NavCursor]                 = accentText;
    c[ImGuiCol_NavWindowingHighlight]     = accentText;

    // celles choisies à la mano passent après le calcul
    for (const ThemeColor& chosen : colors) c[chosen.index] = asVec4(chosen.color);

    // La carte graphique éclaircit les couleurs en écrivant l'image en sRGB : 
    // on lesassombrit d'abord, pour retrouver à l'écran celles du thème
    for (int i = 0; i < ImGuiCol_COUNT; ++i) {
        c[i].x = toLinear(c[i].x);
        c[i].y = toLinear(c[i].y);
        c[i].z = toLinear(c[i].z);
    }
}