#pragma once

#include <glm/vec3.hpp>
#include <cmath>
#include <limits>
#include <glm/geometric.hpp>

// constantes et petites fonctions mathématiques partagées par tout le moteur
namespace Math {
    constexpr float PI = 3.14159265358979f;     // un demi-tour, en radians (180 degrés)
    constexpr float TWO_PI = 2.0f * PI;         // un tour complet (360 degrés)
    constexpr float HALF_PI = 0.5f * PI;        // un quart de tour (90 degrés)

    // Plus grand que n'importe quel nombre : valeur de départ quand on cherche un minimum
    // (et -INF pour un maximum). La première vraie valeur la remplace toujours.
    constexpr float INF = std::numeric_limits<float>::infinity();

    // Monde Z-up : un vecteur "haut" de référence pour construire un repère autour de dir.
    // Normalement Z. Mais si dir est presque vertical, Z lui est presque parallèle : leur produit
    // vectoriel tombe vers zéro et le repère devient invalide. On prend alors Y à la place.
    constexpr float NEAR_VERTICAL = 0.99f;      // |dir.z| au-dessus : moins de 8 degrés de la verticale
    inline glm::vec3 upReference(const glm::vec3& dir) {
        return (std::abs(dir.z) > NEAR_VERTICAL) ? glm::vec3(0.0f, 1.0f, 0.0f) : glm::vec3(0.0f, 0.0f, 1.0f);
    }

    // Monde en Z-up : "tout droit vers le bas". Sert de soleil de secours.
    constexpr glm::vec3 DOWN{0.0f, 0.0f, -1.0f};

    // Longueur en dessous de laquelle un vecteur est trop court pour donner une direction :
    // le normaliser reviendrait à diviser pas presque zéro (résultat absurde ou NaN).
    constexpr float MIN_DIRECTION_LENGTH = 0.0001f;

    // Normlise v, ou renvoie fallback si v est presque null (ex : soleil réglé sur 0, 0, 0).
    inline glm::vec3 safeNormalize(const glm::vec3& v, const glm::vec3& fallback) {
        const float len = glm::length(v);
        return (len < MIN_DIRECTION_LENGTH) ? fallback : v / len;
    }
}