#pragma once

#include <cstdint>

// Constantes de configuration globales du moteur, regroupées ici pour
// éviter les valeurs magiques dispersées dans le code.
namespace Config {
    // Fenêtre
    inline constexpr int WindowWidth = 1280;
    inline constexpr int WindowHeight = 720;
    inline constexpr const char* WindowTitle = "GameEngine";

    // Nombre max de tirroirs (descriptor sets) dans la réserve du moteur :
    // un pas matériau, plus le terrain, la grille, l'environnement, ...
    inline constexpr uint32_t DescriptorPoolCapacity = 4096;
    // Nombre max de textures qu'ImGui peut afficher en même temps
    // (police, images du HUD, ...). ImGui crée lui-même sa réserve de cette taille.
    inline constexpr uint32_t ImGuiTextureCapacity = 1000;

    // Scène
    inline constexpr const char* SceneExportPath = "scene_export.gltf";
    
}