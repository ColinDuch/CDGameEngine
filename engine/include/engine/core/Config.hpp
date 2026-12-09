#pragma once

#include <cstdint>

// Constantes de configuration globales du moteur, regroupées ici pour
// éviter les valeurs magiques dispersées dans le code.
namespace Config {
    // Fenêtre
    inline constexpr int WindowWidth = 800;
    inline constexpr int WindowHeight = 600;
    inline constexpr const char* WindowTitle = "GameEngine";

    // Rendu
    inline constexpr uint32_t DescriptorPoolCapacity = 256;

    // Scène
    inline constexpr const char* SceneExportPath = "scene_export.gltf";
    
}