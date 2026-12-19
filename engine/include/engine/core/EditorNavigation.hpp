#pragma once 

#include <GLFW/glfw3.h>

// un geste de navigation : un bouton de souris tenu avec Ctrl / Maj / Alt
struct MouseGesture {
    int button = -1;        // GLFW_MOUSE_BUTTON_LEFT / MIDDLE / RIGHT, -1 = aucun 
    int mods = 0;           // GLFW_MOD_CONTROL | GLFW_MOD_SHIFT | GLFW_MOD_ALT
};

/*
vistesse de la caméra de l'éditeur. Ce sont les préférences de l'utilisateur
(elles dépendent de sa souris ou de son pavé tactile, pas du jeu) : enregistrées dans
preferences.txt et réglables dans Paramètres. Les valeurs par défaut vont à une souris classique.
*/

struct EditorNavigation {
    float orbitDegPerPixel = 0.3f;      // orbite : degrés de rotation par picel de souris 
                                        // exemple 100 pixels de déplacement de souris sur une écran 1920 de large donnerait 30 degrés 
                                        // donc il faut 1200 pixels pour faire un 360 (avec les réglages de base)
    float panPerPixel = 0.0015f;        // déplcement : mètres par pixel, pour une caméra à 1 m du point visé
                                        // (multiplié par la distance : de loin, un même geste déplace plus)
    float zoomPercent = 10.0f;          // chaque cran de molette rapproche de se pourcentage de la distance (10%)
    float dragZoomPerPixel = 0.05f;     // Alt + Ctrl + glisser : crans de zoom par pixel
    float trackpadOrbitDeg = 6.0f;      // pavé tactile : déegrés d'orbite par cran de défilement à deux doigts 
    float trackpadPanPixels = 20.0f;    // pavé tactile : pixels de déplacment par cran

    // les gestes de souris (préréglages Moteur)
    MouseGesture orbit      { GLFW_MOUSE_BUTTON_MIDDLE, 0 };
    MouseGesture orbitAlt   { GLFW_MOUSE_BUTTON_RIGHT, 0 };     // le clic molette est parfois pris par le système 
    MouseGesture pan        { GLFW_MOUSE_BUTTON_MIDDLE, GLFW_MOD_SHIFT };
    MouseGesture zoom       { GLFW_MOUSE_BUTTON_MIDDLE, GLFW_MOD_CONTROL };
    MouseGesture fly        { -1, 0 };      // voler tant que le bouton est tenu (pour Unity, Unreal et Godot); aucun par défaut 
    bool emulate3Button = true;     // Alt + clic gauche = clic molette (souris sans molette, pavé tactile)

    // le bouton qui fait ce geste quand ces Crtl / Maj / Alt sont tenus, -1 si aucun 
    int buttonFor(const MouseGesture& g, int held) const {
        if (g.button < 0) return -1;
        if (held == g.mods) return g.button;
        // souris 3 boutons émulé : Alt + clic gauche fait le clic molette, Alt n'est pas compté 
        const bool altHeld = (held & GLFW_MOD_ALT) != 0;
        if (emulate3Button && altHeld && g.button == GLFW_MOUSE_BUTTON_MIDDLE && (held & ~GLFW_MOD_ALT) == g.mods) {
            return GLFW_MOUSE_BUTTON_LEFT;
        }
        return -1;
    }

    // garde-fous, pas des gouts : distance d'orbite permise, en mètres
    static constexpr float MIN_DISTANCE = 0.5f;     // plus près, la caméra traverserait l'objet visé
    static constexpr float MAX_DISTANCE = 5000.0f;  // plus loin, la précision des float se dégrade
};