#pragma once 

#include <imgui.h>

// une couleur détaillée : laquelle, dans quel groupe, et son nom dans la liste 
struct ThemeColorInfo {
    int index;      // ImGuiCol_...
    const char* group;
    const char* label;
};

// les groupes doivent rester ensemble : un nouveau nom de groupe = un nouveau titre
inline constexpr ThemeColorInfo THEME_COLORS[] = {
    { ImGuiCol_Button,                  "Buttons",              "Normal" },
    { ImGuiCol_ButtonHovered,           "Buttons",              "Hovered" },
    { ImGuiCol_ButtonActive,            "Buttons",              "Clicked" },

    { ImGuiCol_FrameBg,                 "Fields and sliders",   "Normal" },
    { ImGuiCol_FrameBgHovered,          "Fields and sliders",   "Hovered" },
    { ImGuiCol_FrameBgActive,           "Fields and sliders",   "Clicked" },
    { ImGuiCol_CheckMark,               "Fields and sliders",   "Check mark" },
    { ImGuiCol_SliderGrab,              "Fields and sliders",   "Slider handle" },
    { ImGuiCol_SliderGrabActive,        "Fields and sliders",   "Slider handle, held" },

    { ImGuiCol_Header,                  "Lists and selection",  "Selected" },
    { ImGuiCol_HeaderHovered,           "Lists and selection",  "Hovered" },
    { ImGuiCol_HeaderActive,            "Lists and selection",  "Clicked" },
    { ImGuiCol_TextSelectedBg,          "Lists and selection",  "Selected text" },

    { ImGuiCol_Tab,                     "Tabs",                 "Normal" },
    { ImGuiCol_TabHovered,              "Tabs",                 "Hovered" },
    { ImGuiCol_TabSelected,             "Tabs",                 "Open" },
    { ImGuiCol_TabSelectedOverline,     "Tabs",                 "Line above the open tab" },
    { ImGuiCol_TabDimmed,               "Tabs",                 "Normal, other panels" },
    { ImGuiCol_TabDimmedSelected,       "Tabs",                 "Open, other panels" },

    { ImGuiCol_MenuBarBg,               "Bars and popups",      "Menu bar" },
    { ImGuiCol_PopupBg,                 "Bars and popups",      "Menus and popups" },
    { ImGuiCol_TitleBg,                 "Bars and popups",      "Title bar" },
    { ImGuiCol_TitleBgActive,           "Bars and popups",      "Title bar, active window" },
    { ImGuiCol_ScrollbarGrab,           "Bars and popups",      "Scrollbar" },
    { ImGuiCol_ScrollbarGrabHovered,    "Bars and popups",      "Scrollbar, hovered" },
    { ImGuiCol_ScrollbarGrabActive,     "Bars and popups",      "Scrollbar, held" },

    { ImGuiCol_TextDisabled,            "Texts and lines",      "Greyed text" },
    { ImGuiCol_TextLink,                "Texts and lines",      "Links" },
    { ImGuiCol_Border,                  "Texts and lines",      "Borders" },
    { ImGuiCol_Separator,               "Texts and lines",      "Separators" },
    { ImGuiCol_SeparatorHovered,        "Texts and lines",      "Separators, hovered" },
    { ImGuiCol_TableHeaderBg,           "Texts and lines",      "Table header" },
    { ImGuiCol_TableBorderStrong,       "Texts and lines",      "Table borders" },
    { ImGuiCol_TableBorderLight,        "Texts and lines",      "Table inner lines" },

    { ImGuiCol_PlotLines,               "Charts and dragging",  "Curves" },
    { ImGuiCol_PlotHistogram,           "Charts and dragging",  "Bars" },
    { ImGuiCol_DockingPreview,          "Charts and dragging",  "Where a panel will dock" },
    { ImGuiCol_DragDropTarget,          "Charts and dragging",  "Where an item will drop" },
};