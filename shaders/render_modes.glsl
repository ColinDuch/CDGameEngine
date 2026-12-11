// numéro des modes de rendu : le "comment colorer" de chaque dessin.
// DOIT rester identique à engine/include/engine/renderer/RenderMode.hpp (même nom, même numéro)
// Ce fichier n'est pas compilé seul : shader.frag et terrain.frag l'incluent
const int RENDER_TEXTURE            = 0;    // la texture du modèle
const int RENDER_MISSING_TEXTURE    = 1;    // damier gris et blanc : fichier de texture introuvable
const int RENDER_NO_UV              = 2;    // damier magenta et noir : modèle sans UV
const int RENDER_GRID               = 3;    // gris uni : la grille de l'éditeur
const int RENDER_MATERIAL_COLOR     = 4;    // couleur unie du matériau
const int RENDER_MATERIAL           = 5;    // matériau PBR de la bibliothèque 
const int RENDER_TERRAIN_CHECKER    = 6;    // terrain : damier aligné sur le monde
const int RENDER_TERRAIN_LAYERS     = 7;    // terrain : les 4 couches de matériaux
