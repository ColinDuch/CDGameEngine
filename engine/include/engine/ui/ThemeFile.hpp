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

// écrit themes/<leNomQueTuVeux>.txt : false si c'est pas possible 
bool saveThemeFile(const std::string& name, const ThemeFile& file);
// «wanted» si il est libre, sinon «wanted 2» , «wanted 3», ...
std::string freeThemeName(const std::string& wanted);

// un nom qui peut servir de nom de fichier, sous windows aussi 
bool validThemeName(const std::string& name);
// false si impossible 
bool renameThemeFile(const std::string& from, const std::string& to);
bool deleteThemeFile(const std::string& name);