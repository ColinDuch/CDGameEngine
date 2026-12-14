#include <engine/physics/PhysicsWorld.hpp>

#include <engine/core/MathUtils.hpp>

#include <Jolt/Jolt.h>
#include <Jolt/RegisterTypes.h>

#include <Jolt/Core/Factory.h>
#include <Jolt/Core/TempAllocator.h>
#include <Jolt/Core/JobSystemThreadPool.h>

#include <Jolt/Physics/PhysicsSettings.h>
#include <Jolt/Physics/PhysicsSystem.h>

#include <Jolt/Physics/Collision/Shape/BoxShape.h>
#include <Jolt/Physics/Collision/Shape/SphereShape.h>
#include <Jolt/Physics/Collision/Shape/RotatedTranslatedShape.h>
#include <Jolt/Physics/Collision/Shape/HeightFieldShape.h>
#include <Jolt/Physics/Collision/Shape/CapsuleShape.h>
#include <Jolt/Physics/Collision/RayCast.h>
#include <Jolt/Physics/Collision/CastResult.h>

#include <Jolt/Physics/Character/CharacterVirtual.h>

#include <Jolt/Physics/Body/BodyLock.h>
#include <Jolt/Physics/Body/BodyFilter.h>
#include <Jolt/Physics/Body/BodyCreationSettings.h>

#include <algorithm>
#include <thread>
#include <unordered_map>
#include <iostream>

/*
---------------------------------------------------------------------------
Couches : Jolt ne teste que les paires de couches qui peuvent se toucher
deux statiques ne se testent jamais entre eux, c'est un gros gain
---------------------------------------------------------------------------
*/

namespace Layers {
    constexpr JPH::ObjectLayer STATIC = 0;      // sol, murs : ne bougent jamais
    constexpr JPH::ObjectLayer MOVING = 1;      // tout ce qui bouge
    constexpr JPH::uint COUNT = 2;
}

// Taille minimales : Jolt refuse (ou rend instables) les formes et les masses nulles.
namespace {
    constexpr float MIN_HALF_EXTENT     = 0.01f;    // demi-épaisseur mini d'une boîte  : 1 cm
    constexpr float MIN_MASS            = 0.001f;   // masse mini d'un corps dynamique : 1 g
    constexpr float MIN_CAPSULE_RADIUS  = 0.05f;    // rayon mini du personnage : 5 cm
    constexpr float MIN_HALF_CYLINDER   = 0.01f;    // demi-hauteur mini de la partie droite de la capsule : 1 cm
    // Partie horizontale de la normale du sol (longeur au carré) en dessousde laquelle
    // on ne peut pas en tirer une direction de pente : 0.001² = sol quasi plat
    constexpr float MIN_SLOPE_DIR_SQ    = 1e-6f;
}

namespace {
    // une couche "large" par couche d'objet : le cas le plus simple
    class BroadPhaseLayers final : public JPH::BroadPhaseLayerInterface {
        public :
            JPH::uint GetNumBroadPhaseLayers() const override { return Layers::COUNT; }
            JPH::BroadPhaseLayer GetBroadPhaseLayer(JPH::ObjectLayer layer) const override {
                return JPH::BroadPhaseLayer(static_cast<JPH::uint8>(layer));
            }
#if defined(JPH_EXTERNAL_PROFILE) || defined(JPH_PROFILE_ENABLED)
        const char* GetBroadPhaseLayerName(JPH::BroadPhaseLayer layer) const override {
            return layer.GetValue() == Layers::STATIC ? "STATIC" : "MOVING";
        }
#endif
    };

    // qui peut toucher qui : seulement si l'un des deux bouge
    class ObjectVsBroadPhase final : public JPH::ObjectVsBroadPhaseLayerFilter {
        public:
            bool ShouldCollide(JPH::ObjectLayer a, JPH::BroadPhaseLayer b) const override {
                return a == Layers::MOVING || b.GetValue() == Layers::MOVING;
            }
    };

    class ObjectVsObject final : public JPH::ObjectLayerPairFilter {
        public:
            bool ShouldCollide(JPH::ObjectLayer a, JPH::ObjectLayer b) const override {
                return a == Layers::MOVING || b == Layers::MOVING;
            }
    };

    constexpr float FIXED_STEP = 1.0f / 60.0f;  // la physique avance par pas fixes
    constexpr uint32_t TERRAIN_ID = 0xFFFFFFFF;     // clé du terrain : aucun objet n'a cet id
    constexpr uint32_t MAX_BODIES = 65536;
    constexpr uint32_t MAX_BODY_PAIRS = 131072;
    constexpr uint32_t MAX_CONTACTS = 32768;

    // glm <-> Jolt : mêmes conventions, seul l'ordre du quaternion diffère
    JPH::Vec3 toJolt(const glm::vec3& v) { return JPH::Vec3(v.x, v.y, v.z); }
    JPH::Quat toJolt(const glm::quat& q) { return JPH::Quat(q.x, q.y, q.z, q.w); }
}

struct PhysicsWorld::Impl {
    // 32 Mo de mémoire de travail par pas ; si une scène énorme en demande plus, malloc prend le relais au lieu de planter
    JPH::TempAllocatorImplWithMallocFallback tempAllocator{ 32 * 1024 * 1024 };
    JPH::JobSystemThreadPool jobs{
        JPH::cMaxPhysicsJobs, JPH::cMaxPhysicsBarriers,
        static_cast<int>(std::max(1u, std::thread::hardware_concurrency()) - 1)
    };

    BroadPhaseLayers broadPhaseLayers;
    ObjectVsBroadPhase objectVsBroadPhase;
    ObjectVsObject objectVsObject;
    JPH::PhysicsSystem system;

    float accumulator = 0.0f;   // temps pas encore simulé
    int steps = 0;      // pas simulés depuis le Play
    float simulated = 0.0f;     // temps simulé depuis le Play
    std::unordered_map<uint32_t, JPH::BodyID> bodies;   // id d'objet -> corps Jolt
    std::unordered_map<uint32_t, glm::vec3> pendingForces;      // forces demandées pendant l'image

    // personnages : ce ne sont pas des corps Jolt, mais des capsules déplacées à la main
    struct Character {
        JPH::Ref<JPH::CharacterVirtual> character;
        glm::vec2 move{ 0.0f };     // vitesse horizontale voulue, en m/s
        float jump = 0.0f;      // saut demandé, appliqué au prochain pas
    };
    std::unordered_map<uint32_t, Character> characters;
    bool reportedFull = false;      // "trop de corps" : une ligne par Play, pas une par objet

    Impl() {
        // corps, paires proches, contacts. Au-delà, Jolt ignore les contacts en trop : les objets traversent le sol.
        // Une contrainte de contact pèse 480 octets : 32768 contacts = 15 Mo de mémoire de travail par pas
        system.Init(MAX_BODIES, 0, MAX_BODY_PAIRS, MAX_CONTACTS, broadPhaseLayers, objectVsBroadPhase, objectVsObject);
        system.SetGravity(JPH::Vec3(0.0f, 0.0f, -9.81f));       // monde en Z-up
    }
};

PhysicsWorld::PhysicsWorld() {
    // allocateur, fabrique et types : une seule fois, avant tout autre objet Jolt
    JPH::RegisterDefaultAllocator();
    JPH::Factory::sInstance = new JPH::Factory();
    JPH::RegisterTypes();

    impl = std::make_unique<Impl>();

    std::cout << "[physics] Jolt " << JPH_VERSION_MAJOR << "." << JPH_VERSION_MINOR << "." << JPH_VERSION_PATCH << " pret" << std::endl;
}

PhysicsWorld::~PhysicsWorld() {
    clear();
    impl.reset();       // les objets Jolt partent avant qu'on désenregistre les types

    JPH::UnregisterTypes();
    delete JPH::Factory::sInstance;
    JPH::Factory::sInstance = nullptr;

    std::cout << "[physics] arret" << std::endl;
}

void PhysicsWorld::beginPlay() {
    impl->accumulator = 0.0f;
    impl->steps = 0;
    impl->simulated = 0.0f;
    impl->reportedFull = false;
}

void PhysicsWorld::endPlay() {
    clear();
    std::cout << "[physics] " << impl->steps << " pas simules en " << impl->simulated << " s" << std::endl;
}

void PhysicsWorld::step(float dt) {
    const float frame = std::min(dt, 0.25f);    // une image très longue ne fait pas exploser le calcul

    // les forces de l'image deviennent une impulsion (force x durée de l'image) :
    // le résultat ne dépend ni des fps ni du nombre de pas simulés dans l'image
    JPH::BodyInterface& bodiesApi = impl->system.GetBodyInterface();
    for (const auto& [objectId, force] : impl->pendingForces) {
        const auto it = impl->bodies.find(objectId);
        if (it != impl->bodies.end()) bodiesApi.AddImpulse(it->second, toJolt(force * frame));
    }
    impl->pendingForces.clear();
    impl->accumulator += frame;
    while (impl->accumulator >= FIXED_STEP) {
        updateCharacters();
        impl->system.Update(FIXED_STEP, 1, &impl->tempAllocator, &impl->jobs);
        impl->accumulator -= FIXED_STEP;
        impl->steps++;
        impl->simulated += FIXED_STEP;
    }
}

void PhysicsWorld::addBody(uint32_t objectId, Shape shape, const glm::vec3& position, const glm::quat& rotation,
                           const glm::vec3& center, const glm::vec3& halfExtent, bool dynamic, float mass) {
    removeBody(objectId);   // un seul corps par objet : l'ancien est remplacé
    // une boîte plate (un plan) n'a pas d'épaisseur : on lui en donne un minimum
    const glm::vec3 half = glm::max(glm::abs(halfExtent), glm::vec3(MIN_HALF_EXTENT));
    const float radius = std::min(JPH::cDefaultConvexRadius, std::min(half.x, std::min(half.y, half.z)));

    // la boîte est centrée sur le mesh, pas forcément sur l'origine de l'objet (ex : pieds du personnage)
    JPH::ShapeSettings* inner = nullptr;
    if (shape == Shape::Sphere) inner = new JPH::SphereShapeSettings(std::max(half.x, std::max(half.y, half.z)));
    else inner = new JPH::BoxShapeSettings(toJolt(half), radius);
    JPH::RotatedTranslatedShapeSettings placed(toJolt(center), JPH::Quat::sIdentity(), inner);
    JPH::ShapeSettings::ShapeResult result = placed.Create();
    if (result.HasError()) {
        std::cerr << "[physics] forme invalide : " << result.GetError().c_str() << std::endl;
        return;
    }

    JPH::BodyCreationSettings settings(result.Get(), JPH::RVec3(toJolt(position)), toJolt(rotation).Normalized(),
        dynamic ? JPH::EMotionType::Dynamic : JPH::EMotionType::Static,
        dynamic ? Layers::MOVING : Layers::STATIC);
    
    settings.mUserData = objectId;      // le rayon retrouvera l'objet touché 
    
    // la masse choisie ; Jolt en déduit l'inertie à partir de la forme
    if (dynamic) {
        settings.mOverrideMassProperties = JPH::EOverrideMassProperties::CalculateInertia;
        settings.mMassPropertiesOverride.mMass = std::max(mass, MIN_MASS);
    }
    
    JPH::BodyInterface& bodiesApi = impl->system.GetBodyInterface();
    const JPH::BodyID id = bodiesApi.CreateAndAddBody(settings, dynamic ? JPH::EActivation::Activate : JPH::EActivation::DontActivate);

    if (id.IsInvalid()) {
        if (!impl->reportedFull) std::cerr << "[physics] trop de corps (" << MAX_BODIES << " au plus)" << std::endl;
        impl->reportedFull = true;
        return;
    }
    impl->bodies[objectId] = id;
}

bool PhysicsWorld::getTransform(uint32_t objectId, glm::vec3& position, glm::quat& rotation) const {
    const auto c = impl->characters.find(objectId);
    if (c != impl->characters.end()) {
        const JPH::RVec3 p = c->second.character->GetPosition();
        position = glm::vec3(static_cast<float>(p.GetX()), static_cast<float>(p.GetY()), static_cast<float>(p.GetZ()));
        // la rotation n'est pas touchée : elle reste celle de l'objet, ce sont les scripts qui l'orientent
        return true;
    }

    const auto it = impl->bodies.find(objectId);
    if (it == impl->bodies.end()) return false;

    JPH::RVec3 p;
    JPH::Quat q;
    impl->system.GetBodyInterface().GetPositionAndRotation(it->second, p, q);
    position = glm::vec3(static_cast<float>(p.GetX()), static_cast<float>(p.GetY()), static_cast<float>(p.GetZ()));
    rotation = glm::quat(q.GetW(), q.GetX(), q.GetY(), q.GetZ());
    return true;
}

void PhysicsWorld::removeBody(uint32_t objectId) {
    impl->pendingForces.erase(objectId);
    impl->characters.erase(objectId);   // un personnage n'est pas dans "bodies"
    const auto it = impl->bodies.find(objectId);
    if (it == impl->bodies.end()) return;

    JPH::BodyInterface& bodiesApi = impl->system.GetBodyInterface();
    bodiesApi.RemoveBody(it->second);
    bodiesApi.DestroyBody(it->second);
    impl->bodies.erase(it);
}

void PhysicsWorld::clear() {
    JPH::BodyInterface& bodiesApi = impl->system.GetBodyInterface();
    for (const auto& [objectId, id] : impl->bodies) {
        bodiesApi.RemoveBody(id);       // retire de la simulation
        bodiesApi.DestroyBody(id);      // puis libère
    }
    impl->bodies.clear();
    impl->characters.clear();
}

void PhysicsWorld::addTerrain(const std::vector<float>& heights, int resX, int resY, float sizeX, float sizeY,
    const glm::vec3& position, const glm::quat& rotation, const glm::vec3& scale) {
    if (resX < 2 || resY < 2 || heights.size() < static_cast<size_t>(resX) * resY) return;
    removeBody(TERRAIN_ID);     // un seul terrain : l'ancien est remplacé

    // Jolt veut une grille carrée de n x n échantillons, n pair : on rééchantillonne 
    const int n = (std::max(resX, resY) + 1) & ~1;

    // hauteur du terrain à une position fractionnaire de sa grille (bilinéaire)
    auto sample = [&](float fx, float fy) {
        const int x0 = std::min(static_cast<int>(fx), resX - 2);
        const int y0 = std::min(static_cast<int>(fy), resY - 2);
        const float tx = fx - x0, ty = fy - y0;
        const float h00 = heights[y0 * resX + x0], h10 = heights[y0 * resX + x0 + 1];
        const float h01 = heights[(y0 + 1) * resX + x0], h11 = heights[(y0 + 1) * resX + x0 + 1];
        return (h00 * (1 - tx) + h10 * tx) * (1 - ty) + (h01 * (1 - tx) + h11 * tx) * ty;
    };

    /*
    le heightfield de Jolt est en Y-up : hauteur sur Y, grille sur X et Z
    on le tourne de +90 degrés autour de X pour le poser dans notre monde Z-up.
    cette rotation envoie Z de Jolt vers -Y du terrain : les rangées sont donc lues à l'envers
    */
    std::vector<float> samples(static_cast<size_t>(n) * n);
    for (int y = 0; y < n; ++y) {
        const  float fy = (resY - 1) * (1.0f - static_cast<float>(y) / (n - 1));    // rangée inversée
        for (int x = 0; x <n; ++x) {
            const float fx = (resX - 1) * static_cast<float>(x) / (n - 1);
            samples[static_cast<size_t>(y) * n + x] = sample(fx, fy);
        }
    }

    // l'échelle de l'objet terrain est intégrée à la forme (x, hauteur, y)
    const glm::vec3 s = glm::abs(scale);
    const JPH::Vec3 joltScale(sizeX / (n - 1) * s.x, s.z, sizeY / (n - 1) * s.y);
    const JPH::Vec3 joltOffset(-0.5f * sizeX * s.x, 0.0f, -0.5f * sizeY * s.y);

    JPH::HeightFieldShapeSettings shape(samples.data(), joltOffset, joltScale, static_cast<JPH::uint32>(n));
    JPH::ShapeSettings::ShapeResult result = shape.Create();
    if (result.HasError()) {
        std::cerr << "[physics] terrainInvalide : " << result.GetError().c_str() << std::endl;
        return;
    }

    const glm::quat yUpToZUp = glm::angleAxis(glm::radians(90.0f), glm::vec3(1.0f, 0.0f, 0.0f));
    JPH::BodyCreationSettings settings(result.Get(), JPH::RVec3(toJolt(position)), 
        toJolt(rotation * yUpToZUp).Normalized(), JPH::EMotionType::Static, Layers::STATIC);
    
    settings.mUserData = TERRAIN_ID;

    JPH::BodyInterface& bodiesApi = impl->system.GetBodyInterface();
    const JPH::BodyID id = bodiesApi.CreateAndAddBody(settings, JPH::EActivation::DontActivate);
    if (id.IsInvalid()) return;
    impl->bodies[TERRAIN_ID] = id;
}

void PhysicsWorld::addCharacter(uint32_t objectId, const glm::vec3& position, const glm::quat& rotation,
    float radius, float height, const glm::vec3& footOffset) {
    removeBody(objectId);

    // capsule = un cylindre et deux demi-sphères : sa hauteur totale vaut cylindre + 2 rayons
    radius = std::max(radius, MIN_CAPSULE_RADIUS);
    const float halfCylinder = std::max(0.5f * height - radius, MIN_HALF_CYLINDER);

    // la capsule de Jolt est orientée selon Y : on la redresse selon Z,
    // et on la remonte pour que son point le plus bas touche les pieds
    const glm::quat yToZ = glm::angleAxis(glm::radians(90.0f), glm::vec3(1.0f, 0.0f, 0.0f));
    const glm::vec3 offset = footOffset + glm::vec3(0.0f, 0.0f, halfCylinder + radius);
    JPH::RotatedTranslatedShapeSettings shape(toJolt(offset), toJolt(yToZ), 
        new JPH::CapsuleShapeSettings(halfCylinder, radius));
    JPH::ShapeSettings::ShapeResult result = shape.Create();
    if (result.HasError()) {
        std::cerr << "[physics] capsule invalide : " << result.GetError().c_str() << std::endl;
        return;
    }

    JPH::CharacterVirtualSettings settings;
    settings.mShape = result.Get();
    settings.mUp = JPH::Vec3::sAxisZ();     // monde en Z-up
    settings.mMaxSlopeAngle = JPH::DegreesToRadians(45.0f); // au-delà, il glisse
    // seul le bas de la capsule peut porter : un plafond touché par la tête n'est pas un sol
    settings.mSupportingVolume = JPH::Plane(JPH::Vec3::sAxisZ(), -(footOffset.z + radius));
    settings.mMass = 70.0f;     // kg, pour pousser les caisses
    settings.mMaxStrength = 400.0f;     // force de poussée max, en newtons

    // marge de départ : des pieds jusqu'à 50 cm sous le sol (sculpt, placement à l'œil)
    // remontent à la surface. Un sol plus haut que ça (un pont, un étage) n'est pas touché.
    constexpr float SPAWN_MARGIN = 0.5f;
    glm::vec3 start = position;
    const float feetZ = position.z + footOffset.z;
    const glm::vec3 rayFrom(position.x + footOffset.x, position.y + footOffset.y, feetZ + SPAWN_MARGIN);
    JPH::RRayCast ray(JPH::RVec3(toJolt(rayFrom)), JPH::Vec3(0.0f, 0.0f, -2.0f * SPAWN_MARGIN));    // longueur incluse
    JPH::RayCastResult hit;
    if (impl->system.GetNarrowPhaseQuery().CastRay(ray, hit, impl->system.GetDefaultBroadPhaseLayerFilter(Layers::MOVING),
        impl->system.GetDefaultLayerFilter(Layers::MOVING))) {
        const float groundZ = rayFrom.z - 2.0f * SPAWN_MARGIN * hit.mFraction;
        if (groundZ > feetZ) start.z += groundZ - feetZ;   // seulement si les pieds sont sous le sol
    }

    Impl::Character c;
    c.character = new JPH::CharacterVirtual(&settings, JPH::RVec3(toJolt(position)), JPH::Quat::sIdentity(), &impl->system);
    (void)rotation;     // un personnage reste debout : sa rotation ne regarde que l'objet
    impl->characters[objectId] = c;
}

void PhysicsWorld::setCharacterMove(uint32_t objectId, const glm::vec2& velocity) {
    const auto it = impl->characters.find(objectId);
    if (it != impl->characters.end()) it->second.move = velocity;
}

void PhysicsWorld::characterJump(uint32_t objectId, float speed) {
    const auto it = impl->characters.find(objectId);
    if (it != impl->characters.end()) it->second.jump = speed;
}

bool PhysicsWorld::isCharacter(uint32_t objectId) const {
    return impl->characters.count(objectId) > 0;
}

bool PhysicsWorld::isCharacterGrounded(uint32_t objectId) const {
    const auto it = impl->characters.find(objectId);
    return it != impl->characters.end() && it->second.character->GetGroundState() == JPH::CharacterVirtual::EGroundState::OnGround;
}

bool PhysicsWorld::getVelocity(uint32_t objectId, glm::vec3& velocity) const {
    JPH::Vec3 v;
    const auto c = impl->characters.find(objectId);
    if (c != impl->characters.end()) {
        v = c->second.character->GetLinearVelocity();
    } else {
        const auto b = impl->bodies.find(objectId);
        if (b == impl->bodies.end()) return false;
        v = impl->system.GetBodyInterface().GetLinearVelocity(b->second);
    }
    velocity = glm::vec3(v.GetX(), v.GetY(), v.GetZ());
    return true;
}

bool PhysicsWorld::isDynamic(uint32_t objectId) const {
    const auto it = impl->bodies.find(objectId);
    return it != impl->bodies.end() && impl->system.GetBodyInterface().GetMotionType(it->second) == JPH::EMotionType::Dynamic;
}

void PhysicsWorld::addForce(uint32_t objectId, const glm::vec3& force) {
    if (isDynamic(objectId)) impl->pendingForces[objectId] += force;    // plusieurs appels s'additionnent 
}

void PhysicsWorld::addImpulse(uint32_t objectId, const glm::vec3& impulse) {
    if (!isDynamic(objectId)) return;
    impl->system.GetBodyInterface().AddImpulse(impl->bodies.at(objectId), toJolt(impulse));     // le réveille aussi
}

void PhysicsWorld::setVelocity(uint32_t objectId, const glm::vec3& velocity) {
    if (!isDynamic(objectId)) return;
    impl->system.GetBodyInterface().SetLinearVelocity(impl->bodies.at(objectId), toJolt(velocity));
}

uint32_t PhysicsWorld::terrainId() { return TERRAIN_ID; }

PhysicsWorld::RayHit PhysicsWorld::raycast(const glm::vec3& origin, const glm::vec3& direction, float maxDistance,
                                           uint32_t ignoreObjectid) const {
    RayHit out;
    const float len = glm::length(direction);
    if (len < Math::MIN_DIRECTION_LENGTH || maxDistance <= 0.0f) return out;

    // chez Jolt, la direction du rayon contient sa longueur 
    const JPH::RRayCast ray(JPH::RVec3(toJolt(origin)), toJolt(direction / len * maxDistance));
    JPH::RayCastResult hit;
    // le corps à ignorer ; un BodyId vide n'ignore rien 
    JPH::BodyID ignored;
    const auto ig = impl->bodies.find(ignoreObjectid);
    if (ignoreObjectid != 0 && ig != impl->bodies.end()) ignored = ig->second;
    const JPH::IgnoreSingleBodyFilter bodyFilter(ignored);
    if (!impl->system.GetNarrowPhaseQuery().CastRay(ray, hit, 
        impl->system.GetDefaultBroadPhaseLayerFilter(Layers::MOVING),
        impl->system.GetDefaultLayerFilter(Layers::MOVING), bodyFilter)) 
        return out;
    
    const JPH::RVec3 p = ray.GetPointOnRay(hit.mFraction);
    out.hit = true;
    out.distance = hit.mFraction * maxDistance;
    out.point =glm::vec3(static_cast<float>(p.GetX()), static_cast<float>(p.GetY()), static_cast<float>(p.GetZ()));

    // la normale et l'objet : il faut lire le corps touché, verrouillé le temps de la lecture 
    JPH::BodyLockRead lock(impl->system.GetBodyLockInterface(), hit.mBodyID);
    if (lock.Succeeded()) {
        const JPH::Body& body = lock.GetBody();
        const JPH::Vec3 n = body.GetWorldSpaceSurfaceNormal(hit.mSubShapeID2, p);
        out.normal =glm::vec3(n.GetX(), n.GetY(), n.GetZ());
        out.objectId = static_cast<uint32_t>(body.GetUserData());
    }
    return out;
} 

void PhysicsWorld::updateCharacters() {
    const JPH::Vec3 gravity = impl->system.GetGravity();
    for (auto& [objectId, c] : impl->characters) {
        JPH::CharacterVirtual& ch = *c.character;
        const JPH::CharacterVirtual::EGroundState ground = ch.GetGroundState();
        JPH::Vec3 move(c.move.x, c.move.y, 0.0f);

        // pente trop raide : on retire la part du mouvement qui monte dedans, il ne peut que glisser
        if (ground == JPH::CharacterVirtual::EGroundState::OnSteepGround) {
            JPH::Vec3 n = ch.GetGroundNormal();
            n.SetZ(0.0f);       // direction de la descente, à plat 
            if (n.LengthSq() > MIN_SLOPE_DIR_SQ) {
                n = n.Normalized();
                const float into = move.Dot(n);     // négatif = vers le haut de la pente
                if (into < 0.0f) move -= into * n;
            }
        }

        // verticale : au sol, on s'y pose (vitesse nulle) sauf si on vient de sauter et qu'on monte encore ;
        // en l'air ou sur une pente trop raide, la gravité s'accumule
        float vz = ch.GetLinearVelocity().GetZ();
        const bool onGround = ground == JPH::CharacterVirtual::EGroundState::OnGround;
        if (onGround && vz <= 0.1f) vz = 0.0f;
        else vz += gravity.GetZ() * FIXED_STEP;

        // saut : seulement depuis un sol praticable, et une seule fois par demande
        if (c.jump > 0.0f && onGround) vz = c.jump;
        c.jump = 0.0f;

        ch.SetLinearVelocity(JPH::Vec3(move.GetX(), move.GetY(), vz));

        // ExtendedUpdate = update + monter les marches + rester colle au sol dans les descentes,
        // Ses réglages par défaut sont en Y-up : on les remet en Z-up.
        JPH::CharacterVirtual::ExtendedUpdateSettings ext;
        ext.mStickToFloorStepDown = JPH::Vec3(0.0f, 0.0f, -0.5f);   // suit le sol jusqu'à 50 cm plus bas 
        ext.mWalkStairsStepUp = JPH::Vec3(0.0f, 0.0f, 0.4f);    // monte des marches jusqu'à 40 cm
        ch.ExtendedUpdate(FIXED_STEP, gravity, ext, 
            impl->system.GetDefaultBroadPhaseLayerFilter(Layers::MOVING),
            impl->system.GetDefaultLayerFilter(Layers::MOVING),
            {}, {}, impl->tempAllocator);
    }
}