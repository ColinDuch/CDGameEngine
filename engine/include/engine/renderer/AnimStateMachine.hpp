#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

/*
machine à états d'animation, façon Unreal mais sans le graphe : 
les états disent quels clips jouer, 
les transitions quand en changer, 
les paramètres sont poussés par le script Lua. 
Le gameplay reste dans le script, et la chorégraphie devient de la donnée. 

deux niveaux :
- AnimStateMachineAsset : la définition, partagée (comme un matériau)
- AnimStateMachineInstance : l'exécution, une par objet (état courant + valeurs)
*/

enum class AnimParamType { Bool, Float, Trigger };

struct AnimParamDef {

    std::string name;
    AnimParamType type = AnimParamType::Bool;
    float defaultValue = 0.0f;  // Bool / Trigger : 0 ou 1
    bool operator==(const AnimParamDef&) const = default;

};

struct AnimCondition {

    enum class Op { IsTrue, IsFalse, Greater, Less };
    int param = -1;     // index dans les params, -1 = paramètre supprimé
    Op op = Op::IsTrue;
    float value = 0.0f;
    bool operator==(const AnimCondition&) const = default;
};

struct AnimTransition {

    int from = -1;      // -1 = depuis n'importe quel état
    int to = 0;
    float fade = 0.2f;
    bool waitEnd = false;       // n'autorise la transition qu'une fois le clip fini 
    std::vector<AnimCondition> conditions;  // toutes vraies = ET
    bool operator==(const AnimTransition&) const = default;

};

struct AnimState {

    std::string name ="State";
    std::string clipName;       // par nom, comme la persistance des clips 
    bool loop = true;
    float speed = 1.0f;
    bool operator==(const AnimState&) const = default;

};

class AnimStateMachineAsset {

    public:

        std::string name = "State Machine";
        std::vector<AnimParamDef> params;
        std::vector<AnimState> states;
        std::vector<AnimTransition> transitions;
        int entry = 0;

        int findParam(const std::string& n) const;
        int findState(const std::string& n) const;

        // suppressions qui gardent les index cohérents 
        void removeParam(int index);

        // contenu identique (la révision n'est pas comparée)
        bool sameContent(const AnimStateMachineAsset& o) const;
        // copie le contenu de o en gardant sa révision, puis touch()
        void restoreFrom(const AnimStateMachineAsset& o);

        void removeState(int index);

        // à appeler après tout changement de structure (ajout / suppression / type)
        void touch() { ++revision; }
        uint32_t getRevision() const { return revision; }
    
    private:

        uint32_t revision = 0;

};

struct AnimStateMachineInstance {

    std::shared_ptr<const AnimStateMachineAsset> asset;

    // exécution, non sérialisée
    int current = -1;   // -1 = pas encore entré 
    std::vector<float> values;   // une valeur par paramètre de l'asset
    uint32_t seenRevision = 0;

    bool active() const { return asset && !asset->states.empty(); }
    void reset();       // retour à l'état d'entrée, valeurs par défaut 

    // false si le paramètre n'existe pas ou n'a pas ce type
    bool setBool(const std::string& n, bool v);
    bool setFloat(const std::string& n, float v);
    bool setTrigger(const std::string&n);

    const char* currentStateName() const;   // nullptr si aucun

};

class SceneObject;
struct AnimationClip;

// avance la machine d'une image. Rend true si l'état a changé
bool stepStateMachine(SceneObject& obj, const std::vector<AnimationClip>& clips);
