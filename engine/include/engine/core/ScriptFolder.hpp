#pragma once 

#include <string>
#include <vector>

// un dossier dans la liste des scripts : ses sous-dossier et leurs fichiers
struct ScriptFolder {
    std::string name;                   // le nom affiché
    std::vector<ScriptFolder> folders;  // les sous dossiers
    std::vector<std::string> files;     // les .lua chemins relatifs au projet
};