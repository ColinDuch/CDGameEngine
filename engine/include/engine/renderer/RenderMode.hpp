#pragma once 

#include <string>

/*
le "comment colorer" de chaque dessin, envoyé au shader dans les push constants.
DOIT rester identique à shader/render_modes.glsl (même nom, même numéro) :
aucun compilateur ne vérifie que le C++ et GLSL sont d''accord.
Ces numéros ne sont enregistrés dans aucun fichier : on peut les réorganiser,
à condition de changer les deux fichiers ensemble.
*/

enum class RenderMode : int {
    Texture = 0,            // la texture du modèle (ou son damier projeté en blockout)
    MissingTexture = 1,     // damier gris et blanc : texture référencée mais fichier introuvable
    NoUV = 2,               // damier magenta et noir : modèle sans coordonnées de textures donc pas d'UV
    Grid = 3,               // gris uni : la grille de l'éditeur
    MaterialColor = 4,      // couleur unie du matériau : modèle sans texture
    Material = 5,           // matériau PBR de la bibliothèque (les 8 cartes)
    TerrainChecker = 6,     // terrain : damier aligné sur le monde, 1 m par carreau
    TerrainLayers = 7,      // terrain : les 4 couches de matériaux, selon l'altitude et la pente
};

// le terrain s'enregistre en toutes lettres dans scene.json, jamais par son numéro,
// comme ça si les numéro changent la scène ne casse pas
inline const char* terrainViewName(RenderMode m) {
    return m == RenderMode::TerrainChecker ? "checker" : "layers";
}
inline RenderMode terrainViewFromName(const std::string& n) {
    return n == "checker" ? RenderMode::TerrainChecker : RenderMode::TerrainLayers;
}