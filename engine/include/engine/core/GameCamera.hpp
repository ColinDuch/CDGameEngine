#pragma once

#include <cstdint>
#include <string>

/*
caméra de jeu : en Play, elle remplace la caméra de l'éditeur.
Ses réglages sont enregistrés avec la scène, et les scripts peuvent les changer en jeu.
*/
struct GameCamera {
    enum class Mode { Editor, ThirdPerson, FirstPerson, TopDown };     // nouveaux modes : TOUJOURS à la fin
    Mode mode = Mode::Editor;       // Editor : la caméra de l'éditeur reste en Play
    uint32_t targetId = 0;          // objet suivi, par son id stable
    float distance = 5.0f;          // mètres entre la caméra et le point visé
    float height = 1.6f;            // point visé (ou les yeux), au-dessus de l'origine de la cible
    float pitch = -15.0f;           // degrés ; négatif = regarde vers le bas

    // regarder autour : la valeur de départ du jeu, que les menu d'options du joueur peut changer (en lua)
    float mouseSensitivity = 0.15f;     // degrés de rotation par pixel de souris
    float stickSpeed = 140.0f;          // degrés par seconde, stick droit poussé à fond
    bool invertY = false;               // vrai : pousser vers le haut fait regarder vers le bas et inversement

    // l'oreille sur la cible, à hauteur de tête (height), au lieu de la caméra. Elle regarde 
    // Qand même comme la caméra  : un son  à gauche de l'écran s'entend à gauche 
    bool listenFromTarget = false;

    // limites d'inclinaison en jeu, en degrés (négatif = regarde vers le bas)
    static constexpr float FIRST_PERSON_PITCH_LIMIT = 85.0f;    // ses pieds ou le ciel, sans aller jusqu'à la verticale 
    static constexpr float THIRD_PERSON_PITCH_MIN = -80.0f;     // caméra presque au-dessus du personnage 
    static constexpr float THIRD_PERSON_PITCH_MAX = 60.0f;      // au-dela, la caméra passerait sous le sol
    
    // bras à ressort (troisième personne et vue de dessus)
    static constexpr float WALL_MARGIN = 0.25f;     // mètres gardés entre la caméra et un mur
    static constexpr float MIN_DISTANCE = 0.3f;     // mètres : jamais plus près du point visé, même collé à un mur
    static constexpr float RETURN_SPEED = 6.0f;     // recul après un mur : environ 1/6 de seconde pour revenir

    // le mode en toutes lettres : pour scene.json et pour les scripts Lua
    static const char* modeName(Mode m) {
        switch (m) {
            case Mode::ThirdPerson: return "third_person";
            case Mode::FirstPerson: return "first_person";
            case Mode::TopDown:     return "top_down";
            default:                return "editor";
        }
    }
    // false si le nom est inconnu (le mode n'est alors pas modifié)
    static bool modeFromName(const std::string& n, Mode& out) {
        if (n == "editor")       { out = Mode::Editor;      return true;}
        if (n == "third_person") { out = Mode::ThirdPerson; return true; }
        if (n == "first_person") { out = Mode::FirstPerson; return true; }
        if (n == "top_down")     { out = Mode::TopDown;     return true; }
        return false;
    }
};