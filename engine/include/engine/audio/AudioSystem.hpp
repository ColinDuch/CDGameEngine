#pragma once 

#include <memory>
#include <string>
#include <glm/vec3.hpp>

/*
le son du moteur, avec miniaudio ; effets sonores et musiques
miniaudio n'apparaît que dans AudioSystem.cpp (pimpl) : le reste du moteur ne le voit pas
Sans carte son, ou si l'init échoue, tout continue en silence.

Trois volumes : général (tout), musique, effets. Ils se multiplient :
effets à 0.5 avec un général à 0.5, ça fait donc 0.25
*/
class AudioSystem {
    public: 
        enum class Group { Master, Music, Effects };

        AudioSystem();
        ~AudioSystem();
        AudioSystem(const AudioSystem&) = delete;
        AudioSystem& operator=(const AudioSystem&) = delete;

        bool isReady() const;
        const std::string& getError() const { return error; }

        // effet sonore, joué une fois puis libéré. Les fichiers déjà lus restent en mémoire :
        // rejouer le même son ne relit pas le disque. false si le fichier est illisible
        bool playSound(const std::string& path, float volume = 1.0f, float pitch = 1.0f);

        // musique en boucle, lue en flux depuis le disque (pas toute en mémoire).
        // Une seule à la fois : la précédente s'efface pendant que la nouvelle monte.
        // Redemander la musique déjà en cours ne la relance pas.
        bool playMusic(const std::string& path, float volume = 1.0f, float fadeSeconds = 1.0f);
        void stopMusic(float fadeSeconds = 1.0f);

        // ---- Son 3D ----
        // l'oreille : où elle est et où elle regarde (monde en Z-up). A appeler à chaque image
        void setListener(const glm::vec3& position, const glm::vec3& forward);
        // effet posé à un endroit du monde, joué une fois : plus faible avec la distance,
        // à gauche ou à droite selon l'angle avec le regard. false si le fichier est illisible
        bool playSoundAt(const std::string& path, const glm::vec3& position,
                         float volume = 1.0f, float pitch = 1.0f);
        
        // son accroché à un objet : l'application le déplace à chaque image (setSoundPosition).
        // Redn un numéro (1, 2, 3 ...) pour le retrouver, 0 si le fichier est illisible
        int playSoundTracked(const std::string& path, const glm::vec3& position,
                             float volume = 1.0f, float pitch = 1.0f, bool loop = false);
        void setSoundPosition(int id, const glm::vec3& position);
        void stopSound(int id);             // avec un très court fondu, pour éviter un "clic"
        bool isSoundPlaying(int id) const;  // false une fois fini, arrêté, ou numéro inconnu

        void setVolume(Group g, float volume);
        float getVolume(Group g) const;

        void stopAll();     // au Stop : plus aucun son ni musique du jeu
        void update();      // libère les sons terminés, une fois par image

    private:
        struct Impl;
        std::unique_ptr<Impl> impl;
        std::string error;
};