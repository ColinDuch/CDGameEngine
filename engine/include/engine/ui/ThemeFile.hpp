#pragma once 

#include <engine/ui/EditorTheme.hpp>

#include <string>
#include <vector>

// un thème lu dans themes/<nom>.txt
struct ThemeFile {
    EditorTheme theme = Themes::BLENDER;    // ce qui manque dans le fichier vient du thème Blender
    std::vector<ThemeColor> colors;         // les lignes color. ... : vide = tout est calculé
};

// false si le fichier n'éxiste pas ou si on n'y comprend rien
bool loadThemeFile(const std::string& name, ThemeFile& out);
// les noms des fichiers de themes/, sans le .txt, dans l'ordre alphabétique 
std::vector<std::string> listThemeFiles();