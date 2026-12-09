#pragma once

#include <engine/core/Localization.hpp>

#include <string>

// Fenêtres et popups : le TEXTE suit la langue, l'ID (après ###) reste fixe.
// Sans ça, changer de langue casserait l'agencement docké (ImGui identifie par le nom).
inline std::string trWin(const char* key, const char* id) {
    return std::string(Lang::tr(key)) + "###" + id;
}