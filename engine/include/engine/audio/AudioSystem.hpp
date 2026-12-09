#pragma once 

#include <memory>
#include <string>

/*
le son du moteur, avec miniaudio ; effets sonores et musiques
miniaudio n'apparait que dans AudioSystem.cpp (pimpl) : le reste du moteur ne le voit pas
Sans carte son, ou si l'init échoue, tout continue en silence.
*/
class AudioSystem {
    public:
        AudioSystem();
        ~AudioSystem();
        AudioSystem(const AudioSystem&) = delete;
        AudioSystem& operator=(const AudioSystem&) = delete;

        bool isReady() const;
        const std::string& getError() const { return error; }

        // effet sonore, joué une fois puis libéré. Les fichiers déjà lus restent en mémoire :
        // rejouer le même son ne relit pas le disque. false si le fichier est illisible
        bool playSound(const std::string& path, float volume = 1.0f, float pitch = 1.0f);

        void stopAll();     // au Stop : plus aucun son du jeu
        void update();      // libére les sons terminés, une fois par image
    
    private:
        struct Impl;
        std::unique_ptr<Impl> impl;
        std::string error;
};