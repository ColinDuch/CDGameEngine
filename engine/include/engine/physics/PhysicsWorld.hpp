#pragma once 

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

#include <cstdint>
#include <memory>
#include <vector>

/*
monde physique : enveloppe autour de Jolt Physics
aucun en-tete Jolt ici : seul PhysicsWorld.cpp les inclut,
le reste du moteur n a pas a les connaitre (et compile plus vite)
*/

class PhysicsWorld {
    public:
        PhysicsWorld();     // initialise Jolt
        ~PhysicsWorld();    // et le libere

        // pas de copie : Jolt n est initialise qu une fois
        PhysicsWorld(const PhysicsWorld&) = delete;
        PhysicsWorld& operator=(const PhysicsWorld&) = delete;

        void beginPlay();       // au play : simulation remise a zero
        void endPlay();     // au stop
        void step(float dt);    // a chaque image penbant le play

        // forme d'un corps : nouvelles formes toujours à la fin
        enum class Shape { Box, Sphere };

        // corps rataché à un objet dans la scène (par son id stable)
        // center et halfExtent : dans le repère de l'objet, échelle déjà appliquée
        // une sphère prend la plus grande demi-taille comme rayon
        void addBody(uint32_t objectId, Shape shape, const glm::vec3& position, const glm::quat& rotation,
                     const glm::vec3& center, const glm::vec3& halfExtent, bool dynamic, float mass = 1.0f);
        
        // personnag : capsule debout, deplacee par le moteur (pas par les forces)
        // footOffset : position des pieds dans le repere de l objet, echelle appliquee
        void addCharacter(uint32_t objectId, const glm::vec3& position, const glm::quat& rotation,
            float radius, float height, const glm::vec3& footOffset);

        // vitesse horizontale voulue d un personnage (m/s, axes du monde) ; la verticale reste a la physique
        void setCharacterMove(uint32_t objectId, const glm::vec2& velocity);

        void characterJump(uint32_t objectId, float speed);     // vitesse verticale donnee au prochain pas
        bool isCharacter(uint32_t objectId) const;
        bool isCharacterGrounded(uint32_t objectId) const;      // pose sur un sol praticable
        bool getVelocity(uint32_t objectId, glm::vec3& velocity) const;     // personnage ou corps, en m/s

        // corps dynamique (Physique : Dynamique)
        bool isDynamic(uint32_t objectId) const;
        void addForce(uint32_t objectId, const glm::vec3& force);   // N, pour cette image (a redeonner a chaque image)
        void addImpulse(uint32_t objectId, const glm::vec3& impulse);   // N.s, d un coup (saut, explosion)
        void setVelocity(uint32_t objectId, const glm::vec3& velocity);     // m/s

        // lancer de rayon contre le corps et le terrain (pas les personnages)
        struct RayHit {
            bool hit = false;
            float distance =0.0f;   // en metres depuis l origine
            glm::vec3 point{ 0.0f };    // point touche
            glm::vec3 normal{ 0.0f };   // perpendiculaire a la surface, vers l exterieur
            uint32_t objectId = 0;      // id de l objet touche ; terrainId() pour le terrain
        };
        // ignoreObjectid : un objet que le rayon traverse (celui qui tire, la cible de la caméra...)
        RayHit raycast(const glm::vec3& origin, const glm::vec3& direction, float maxDistance,
                       uint32_t ignoreObjectid = 0) const;
        static uint32_t terrainId();

        // terrain statique : grille de hauteurs resX x et resY (index = iy*resX + ix), centree, Z-up
        void addTerrain(const std::vector<float>& heights, int resX, int resY, float sizeX, float sizeY,
            const glm::vec3& position, const glm::quat& rotation, const glm::vec3& scale);

        // position et rotation simulees ; false si l objet n a pas de corps
        bool getTransform(uint32_t objectId, glm::vec3& position, glm::quat& rotation) const;

        void clear();   // retire tous les corps 
        void removeBody(uint32_t objectId);     // retire le coprs d un objet, s il en a un
    private:
        void updateCharacters();    // un pas de deplacement des personnages
        struct Impl;    // les objets Jolt, chaches dans le .cpp
        std::unique_ptr<Impl> impl;
};