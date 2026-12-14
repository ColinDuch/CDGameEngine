#pragma once

#include <engine/renderer/Skeleton.hpp>

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <string>
#include <vector>

// Marge sur les temps d'animations (secondes) : 0.1 ms.
// Un temps calculé par additions (temps += dt) ne tombe jamais pile sur la durée :
// sans marge , "fin de l'animation" ou "graduation 1 s" pourrait être ratées.
inline constexpr float ANIM_TIME_EPSILON = 1e-4f;

struct VecKey {float time = 0.0f; glm::vec3 value{0.0f}; };
struct QuatKey {float time = 0.0f; glm::quat value{1.0f, 0.0f, 0.0f, 0.0f}; }; 

struct AnimChannel {
    int bone = -1;                      // index de l'os dans le squelette 
    std::vector<VecKey> positions;
    std::vector<QuatKey> rotations;
    std::vector<VecKey> scales;
};

/*
un évènement posé sur la timeline. 
Ce n'est pas l'import d'un FBX : 
c'est pour poser des évènements particuliers sur 
une animation, par exemple : de 8 à 16, le perso est invincible.
*/
struct AnimNotify {
    float time = 0.0f;  // secondes depuis le début du clip
    std::string name;   // son nom
};

struct AnimationClip {
    std::string name;
    float duration = 0.0f;              // en secondes, converties lors de l'import
    float fps = 30.0f;
    std::vector<AnimChannel> channels;
    std::vector<AnimNotify> notifies;
    bool inPlace = false;   // "sur place" : le déplacement de la racine est retiré

    /*
    transformation locale à l'instant t ; les os non animés restent où ils sont.
    Ainsi, si une zone du rig n'est pas animée (problème à l'import ou à l'export), 
    le moteur ne plante pas : les os inanimés ne bougeront simplement pas. 
    */
    std::vector<glm::mat4> sampleLocals(const Skeleton& sk, float t) const;
    Pose samplePose(const Skeleton& sk, float t) const;
};

// mélange de deux poses 
Pose blendPoses(const Pose& a, const Pose& b, float w);
