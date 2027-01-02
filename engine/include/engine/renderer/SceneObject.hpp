#pragma once

#include <engine/renderer/Mesh.hpp>
#include <engine/renderer/AnimStateMachine.hpp>

#include <engine/audio/AudioSystem.hpp>

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>
#include <memory>
#include <vector>
#include <string>

// Source sonore d'un objet : un son réglé dans l'inspecteur, qui part de l'objet et le suit.
// Une seule part objet ; pour plusieurs sons : des objets enfants, ou Lua (Engine.playSoundOn)
struct SoundSource {
    std::string path;                                   // relatif au projet ; vide = pas de source
    AudioSystem::SoundOptions options{ .loop = true };  // en boucle par défaut : une ambience (feu, eau, machine)
    bool playOnStart = true;                            // démarre au Play ; sinon, c'est un script qui la lance
    bool empty() const { return path.empty(); }
};

// Lumière d'un obj : elle part de lui et le suit comme le son (exmples phares de voitures)
struct LightSource {
    enum class Type { None, Point, Spot };        // None = pas de lumière, Point = une ampoule, un torche, ...
    Type type = Type::None;
    glm::vec3 color{ 1.0f, 0.85f, 0.6f };   // orangée style ampoule
    float intensity = 5.0f;
    float range = 10.0f;                    // en mètres, plus on est loin moins ça éclaire, puis à « range » distance ça s'arrête
    float angle = 45.0f;                    // pour le projecteur/spot, l'ouverture du cone en dégrés
    bool on = true;                         // allumée 
    bool empty() const { return type == Type::None; }

    // un nom du type dans scene.json
    static const char* typeName(Type t) {
        if (t == Type::Point) return "point";
        if (t == Type::Spot)  return "spot";
        return "none";
    }
    static Type typeFromName(const std::string& n) {
        if (n == "point") return Type::Point;
        if (n == "spot")  return Type::Spot;
        return Type::None;
    }
};

// Ce qu'un objet devait charger, quand son modèle est introuvable 
// on le réécrit tel quel dasn scene.json : si le fichier revient, l'objet revient aussi 
struct MissingModel { 
    std::string modelPath;      // vide = rien ne manque 
    std::string texturePath;
    bool yUpToZUp = false;
    std::string animClip;       // le nom du clip : sans mesh, il n'y a plus de liste ou le chercher
    bool empty() const { return modelPath.empty(); }
};

class SceneObject {
public:
    SceneObject(std::shared_ptr<Mesh> mesh);

    // Transformation LOCALE (relative au parent).
    glm::mat4 getLocalMatrix() const;
    // Transformation MONDE : le cache, recalculé par Application::updateWorldMatrices().
    glm::mat4 getModelMatrix() const { return worldMatrix; }

    VkBuffer getVertexBufferHandle() const { return mesh->getVertexBufferHandle(); }
    VkBuffer getSkinBufferHandle() const { return mesh ? mesh->getSkinBufferHandle() : VK_NULL_HANDLE; }
    VkBuffer getIndexBufferHandle() const { return mesh->getIndexBufferHandle(); }
    uint32_t getIndexCount() const { return mesh->getIndexCount(); }
    VkDescriptorSet getDescriptorSetHandle() const { return mesh->getDescriptorSetHandle(); }

    // Sous-meshes à dessiner (chacun sa texture/damier + normal map).
    const std::vector<Mesh::SubMeshRender>& getSubMeshes() const { return mesh->getSubMeshes(); }

    // Mesh partagé (nécessaire au frustum culling : boîte englobante).
    const std::shared_ptr<Mesh>& getMesh() const { return mesh; }
    void setMesh(std::shared_ptr<Mesh> m) { mesh = std::move(m); }      // modèle rechargé
    // un objet vide n'a pas de mesh : rien à dessiner 
    // il sert de rpère dans la scene (son, point d'apparition, ...)
    bool isEmpty() const { return mesh == nullptr; }
    // le mot écrit dans scene.json à la place du modèle d'un objet vide
    static constexpr const char* EMPTY_MODEL_PATH = "empty:";
    // son modèle n'a pas pu se charger : pas de mesh non plus, mais on sait ce qu'il devait avoir
    bool isMissing() const { return !missing.empty(); }

    glm::vec3 position{0.0f, 0.0f, 0.0f};
    glm::quat orientation{1.0f, 0.0f, 0.0f, 0.0f};   // rotation = VÉRITÉ (pas de gimbal)
    glm::vec3 scale{1.0f, 1.0f, 1.0f};
    int meshIndex = 0;
    int parent = -1;                 // index dans sceneObjects (-1 = racine)
    glm::mat4 worldMatrix{1.0f};     // CACHE, recalculé une fois par frame
    std::string scriptPath;   // relatif au projet, ex "code/objet_0.lua" (vide = aucun)
    std::string prefab;     // prefab dont il vient (vide = aucun) ; simple information pour l'instant
    SoundSource sound;      // source sonore (sound.path vide = aucune)
    LightSource light;      // lumière (type None = aucune)
    std::string iconPath;   // icone dans la vue 
    MissingModel missing;   // vide = tout va bien

    // Euler (degrés) uniquement pour les sliders et la sauvegarde .scene.
    glm::vec3 getEulerDegrees() const;
    void setEulerDegrees(const glm::vec3& deg);

    float metallic  = 0.0f;
    float roughness = 0.5f;

    // > 0 : texture projetée dans le repère de l'objet (blockout), valeur = taille d'une tuile en mètres.
    float boxUvScale = 0.0f;

    int materialIndex = -1;   // -1 = aucun matériau assigné
    
    std::string name = "Object";

    // un identifiant unique et stable : ne change jamais, même si l'ordre de la scène change
    uint32_t id = 0;    // 0 = pas encore attribué

    // --- physique ---
    enum class BodyType { None, Static, Dynamic, Character }; // nouveaux types : toujours à la fin
    BodyType bodyType = BodyType::None;     // aucun corps par défaut : décor sans collision
    float mass = 1.0f;      // kg, pour un corps dynamique 
    enum class Collider { Box, Sphere };    // forme du corps (pas du personnage) : nouvelles à la fin
    Collider collider = Collider::Box;
    // caché à l'écran pendant le play (caméra à la première personne) ; son ombre reste 
    bool hiddenInView = false;

    // false = détruit pendant le Play (Engine.destroy) : ni dessin, ni physique, ni script.
    // Sa place dans la liste reste occupée, pour ne pas décaler les autres objets.
    bool active = true;

    // nom du type dans scene.json : un texte reste lisible et ne dépend pas de l'ordre de l'enum
    static const char* bodyTypeName(BodyType t) {
        switch (t) {
            case BodyType::Static: return "static";
            case BodyType::Dynamic: return "dynamic";
            case BodyType::Character: return "character";
            default : return "none";
        }
    }
    static BodyType bodyTypeFromName(const std::string& n) {
        if (n == "static") return BodyType::Static;
        if (n == "dynamic") return BodyType::Dynamic;
        if (n == "character") return BodyType::Character;
        return BodyType::None;
    }

    static const char* colliderName(Collider c) {
        return c == Collider::Sphere ? "sphere" : "box";
    }
    static Collider colliderFromName(const std::string& n) {
        return n == "sphere" ? Collider::Sphere : Collider::Box;
    }

    int animClip = -1;
    float animTime = 0.0f;
    float animSpeed = 1.0f;
    bool animPlaying = true;
    bool animLoop = true;

    int animPrevClip = -1;
    float animPrevTime = 0.0f;
    float animBlend = 1.0f;
    float animBlendDuration = 0.2f;
    float animLastTime = 0.0f;  // temps de l'image précédente 
    bool animJustEnded = false;
    AnimStateMachineInstance stateMachine;

    void playClip(int clip, float fade = 0.2f) {
        if (clip == animClip) return;
        if (animClip >= 0 && fade > 0.0f) {
            animPrevClip = animClip;
            animPrevTime = animTime;
            animBlend = 0.0f;
            animBlendDuration = fade;
        } else {
            animPrevClip = -1;
            animBlend = 1.0f;
        }
        animClip = clip;
        animTime = 0.0f;
        animLastTime = 0.0f;
        animJustEnded = false;
    }

private:
    std::shared_ptr<Mesh> mesh;
};