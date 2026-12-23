#pragma once 

#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>

// lit un fichier entier, false si on ne peut pas 
inline bool readTextFile(const std::filesystem::path& path, std::string& out) {
    std::ifstream f(path, std::ios::binary);
    if (!f) return false;
    std::stringstream text;
    text << f.rdbuf();      // tout le fichier d'un coup
    out = text.str();
    return true;
}