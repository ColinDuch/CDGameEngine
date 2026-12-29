#pragma once 

#include <filesystem>
#include <string>
#include <vector>

// Copier un fichier dans le projet, sans jamais en écraser un autre 
// un fichier déjà dans folder ne bouge pas. Rend le chemin de la copie, lance une erreur si ça rate 

// Une image : si le nom est pris par une autre, elle devient nomRandom_1.jpg par exemple
std::string copyImage(const std::string& src, const std::filesystem::path& folder);

/*
Un modèle ou une anim, avec ses imgs et son .bin. Le fichier garde son nom, car Assimp s'en sert
pour nommer les anims : si son nom est pris, il va dans un dossier, exemple_1/exmple.gltf 
newName : un autre nom de fichier, sans l'extension (vide = il garde le sien) 
*/
std::string copyModel(const std::string& src, const std::filesystem::path& folder,
                      const std::vector<std::string>& images = {}, const std::string& newName = "");

// le nom d'un modèle d'après son fichier : exmple.gltf -> exmple, exemple_1/exemple.gltf -> exemple -> exemple_1
std::string modelName(const std::string& path);