#pragma once

#include <glm/vec3.hpp>
#include <cmath>

// constantes et petites fonctions mathématiques partagées par tout le moteur
namespace Math {
    constexpr float PI = 3.14159265358979f;     // un demi-tour, en radians (180 degrés)
    constexpr float TWO_PI = 2.0f * PI;         // un tour complet (360 degrés)
    constexpr float HALF_PI = 0.5f * PI;        // un quart de tour (90 degrés)

    // Monde Z-up : un vecteur "haut" de référence pour construire un repère autour de dir.
    // Normalement Z. Mais si dir est presque vertical, Z lui est presque parallèle : leur produit
    // vectoriel tombe vers zéro et le repère devient invalide. On prend alors Y à la place.
    constexpr float NEAR_VERTICAL = 0.99f;      // |dir.z| au-dessus : moins de 8 degrés de la verticale
    inline glm::vec3 upReference(const glm::vec3& dir) {
        return (std::abs(dir.z) > NEAR_VERTICAL) ? glm::vec3(0.0f, 1.0f, 0.0f) : glm::vec3(0.0f, 0.0f, 1.0f);
    }
}