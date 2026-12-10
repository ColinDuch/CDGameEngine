#pragma once 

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

    // garde-fous, pas des gouts : distance d'orbite permise, en mètres
    static constexpr float MIN_DISTANCE = 0.5f;     // plus près, la caméra traverserait l'objet visé
    static constexpr float MAX_DISTANCE = 5000.0f;  // plus loin, la précision des float se dégrade
};