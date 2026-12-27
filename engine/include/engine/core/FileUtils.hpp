#pragma once 

#include <engine/core/Localization.hpp>

#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <stdexcept>

// lit un fichier entier, false si on ne peut pas 
inline bool readTextFile(const std::filesystem::path& path, std::string& out) {
    std::ifstream f(path, std::ios::binary);
    if (!f) return false;
    std::stringstream text;
    text << f.rdbuf();      // tout le fichier d'un coup
    out = text.str();
    return true;
}

// écrit d'abord à coté, puis remplace l'ancien d'un coup : un plantage ou un autre problèmes ne l'abîme pas 
// lance une erreur si ça rate, l'ancien fichier este alors comme il était 
inline void writeFileSafely(const std::string& path, const std::string& content) {
    const std::string tmp = path + ".tmp";
    std::ofstream file(tmp, std::ios::binary);
    file.write(content.data(), static_cast<std::streamsize>(content.size()));
    file.close();   // tout part sur le disque ici : c'est là ou l'on sait si ça a fonctionné 
    if (file.fail()) throw std::runtime_error(Lang::fmt("Cannot write: %s", path.c_str()));
    std::filesystem::rename(tmp, path);
}