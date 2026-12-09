#pragma once 

#include <memory>
#include <string>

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

        void setVolume(Group g, float volume);
        float getVolume(Group g) const;

        void stopAll();     // au Stop : plus aucun son ni musique du jeu
        void update();      // libère les sons terminés, une fois par image

    private:
        struct Impl;
        std::unique_ptr<Impl> impl;
        std::string error;
};