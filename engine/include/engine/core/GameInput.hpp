# pragma once 

#include <engine/core/InputMap.hpp>

#include <string>
#include <vector>

/*
actions de jeu : définies par le projet (input.json) et lues par les scripts Lua
à ne pas confondre avec InputMap, qui contient les contrôles de l'éditeur,
propres à chaque utilisateur (preferences.txt)
*/

struct GameAction {
    std::string name;   // clé utilisée en Lua : Engine.isActionDown("jump")
    InputBinding binding;   // mêmes champs que l'éditeur (id et label inutilisés)
};

/*
séquence : des actions l'une après l'autre, façon jeu de combat 
une étape peut demander plusieurs actions en même temps (bas + avant = diagonale)
les actions sont désignées par leur nom : une action supprimée rend l'étape impossible
*/
struct GameSequence {
    std::string name = "sequence";    // clé Lua : Engine.wasSequenceDone("exemple")
    float window = 0.35f;       // délai max entre deux étapes, en secondes
    std::vector<std::vector<std::string>> steps;    // chaque étape : actions à tenir ensemble
};

class GameInput {
    public:
        GameInput() { resetDefaults(); }

        // après InputMap::update : réutilise l'état de la manette déjà lu cette image 
        void update(GLFWwindow* window, const GLFWgamepadstate* pad);

        int find(const std::string& name) const;    // -1 si inconnue

        bool isDown(int a) const { return values[a] > 0.5f; }
        // une séquence terminée "consomme" l'appui de sa dernière étape :
        // le coup spécial part, sans que le coup normal parte aussi
        bool wasPressed(int a) const { return pressedRaw(a) && !consumed[a]; }
        bool wasReleased(int a) const { return values[a] <= 0.5f && previous[a] > 0.5f; }
        float value(int a) const { return values[a]; } // 0..1, analogique au stick

        std::vector<GameAction>& getActions() { return actions; }
        const std::vector<GameAction>& getActions() const { return actions; }

        // --- séquences ---
        std::vector<GameSequence>& getSequences() { return sequences; }
        const std::vector<GameSequence>& getSequences() const { return sequences; }
        int findSequence(const std::string& name) const;    // -1 si inconnue
        bool sequenceDone(int s) const { return s < static_cast<int>(seqState.size()) && seqState[s].done; }
        int sequenceProgress(int s) const { return s < static_cast<int>(seqState.size()) ? seqState[s].progress : 0; }
        // renommer une action met à jour les séquences qui l'utilisent 
        void renameAction(const std::string& from, const std::string& to);

        void resetDefaults();

        // input.json à la racine du projet. throw si le fichier est illisible
        void save(const std::string& path) const;
        void load(const std::string& path);

    private:
        struct SequenceState {
            int progress = 0;   // étapes déjà validées
            float timer = 0.0f;     // temps depuis la dernière étape 
            bool done = false;  // terminée à cette image
        };

        bool pressedRaw(int a) const { return values[a] > 0.5f && previous[a] <= 0.5f; }
        bool stepMatched(const std::vector<std::string>& step) const;
        void updateSequences(float dt);
        void resizeState();
        
        std::vector<GameAction> actions;
        std::vector<float> values;      // une valeur par action, cette image
        std::vector<float> previous;    // et à l'image précédente (pour les fronts)
        std::vector<char> consumed;     // appui absorbé par une séquence cette image

        std::vector<GameSequence> sequences;
        std::vector<SequenceState> seqState;
        double lastTime = -1.0;     // pour le délai entre les étapes 
};