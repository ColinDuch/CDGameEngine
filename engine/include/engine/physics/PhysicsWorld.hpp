#pragma once 

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

#include <cstdint>
#include <memory>
#include <vector>

/*
monde physique : enveloppe autour de Jolt Physics
aucun en-tête Jolt ici : seul PhysicsWorld.cpp les inclut,
le reste du moteur n'a pas à les connaître (et compile plus vite)
*/

class PhysicsWorld {
    public:
        PhysicsWorld();     // initialise Jolt
        ~PhysicsWorld();    // et le libère

        // pas de copie : Jolt n'est initialisé qu'une fois
        PhysicsWorld(const PhysicsWorld&) = delete;
        PhysicsWorld& operator=(const PhysicsWorld&) = delete;

        void beginPlay();       // au Play : simulation remise à zéro
        void endPlay();     // au Stop
        void step(float dt);    // à chaque image pendant le Play

        // forme d'un corps : nouvelles formes toujours à la fin
        enum class Shape { Box, Sphere };

        // corps rataché à un objet dans la scène (par son id stable)
        // center et halfExtent : dans le repère de l'objet, échelle déjà appliquée
        // une sphère prend la plus grande demi-taille comme rayon
        void addBody(uint32_t objectId, Shape shape, const glm::vec3& position, const glm::quat& rotation,
                     const glm::vec3& center, const glm::vec3& halfExtent, bool dynamic, float mass = 1.0f);
        
        // personnage : capsule debout, déplacée par le moteur (pas par les forces)
        // footOffset : position des pieds dans le repère de l'objet, échelle appliquée
        void addCharacter(uint32_t objectId, const glm::vec3& position, const glm::quat& rotation,
            float radius, float height, const glm::vec3& footOffset);

        // vitesse horizontale voulue d'un personnage (m/s, axes du monde) ; la verticale reste à la physique
        void setCharacterMove(uint32_t objectId, const glm::vec2& velocity);

        void characterJump(uint32_t objectId, float speed);     // vitesse verticale donnée au prochain pas
        bool isCharacter(uint32_t objectId) const;
        bool isCharacterGrounded(uint32_t objectId) const;      // posé sur un sol praticable
        bool getVelocity(uint32_t objectId, glm::vec3& velocity) const;     // personnage ou corps, en m/s

        // corps dynamique (Physique : Dynamique)
        bool isDynamic(uint32_t objectId) const;
        void addForce(uint32_t objectId, const glm::vec3& force);   // N, pour cette image (à redonner à chaque image)
        void addImpulse(uint32_t objectId, const glm::vec3& impulse);   // N.s, d'un coup (saut, explosion)
        void setVelocity(uint32_t objectId, const glm::vec3& velocity);     // m/s

        // lancer de rayon contre les corps et le terrain (pas les personnages)
        struct RayHit {
            bool hit = false;
            float distance =0.0f;   // en mètres depuis l'origine
            glm::vec3 point{ 0.0f };    // point touché
            glm::vec3 normal{ 0.0f };   // perpendiculaire à la surface, vers l'extérieur
            uint32_t objectId = 0;      // id de l'objet touché ; terrainId() pour le terrain
        };
        // ignoreObjectId : un objet que le rayon traverse (celui qui tire, la cible de la caméra...)
        RayHit raycast(const glm::vec3& origin, const glm::vec3& direction, float maxDistance,
                       uint32_t ignoreObjectid = 0) const;
        static uint32_t terrainId();

        // terrain statique : grille de hauteurs resX x resY (index = iy*resX + ix), centrée, Z-up
        void addTerrain(const std::vector<float>& heights, int resX, int resY, float sizeX, float sizeY,
            const glm::vec3& position, const glm::quat& rotation, const glm::vec3& scale);

        // position et rotation simulées ; false si l'objet n'a pas de corps
        bool getTransform(uint32_t objectId, glm::vec3& position, glm::quat& rotation) const;

        void clear();   // retire tous les corps 
        void removeBody(uint32_t objectId);     // retire le corps d'un objet, s'il en a un
    private:
        void updateCharacters();    // un pas de déplacement des personnages
        struct Impl;    // les objets Jolt, cachés dans le .cpp
        std::unique_ptr<Impl> impl;
};