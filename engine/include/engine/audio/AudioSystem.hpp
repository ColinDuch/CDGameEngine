#pragma once 

#include <memory>
#include <string>
#include <glm/vec3.hpp>

// Réglages audio du jeu propres à une scène (panneau Audio, enregistré dans scene.json).
// Le « temps du jeu » est celui d'Engine.setTimeScale : 0 = pause, 0.3 = ralenti, 2 = accéléré
struct GameAudio {
    bool effectsFollowTime = true;      // les effets se suspendent en pause, ralentissement au ralenti
    bool musicFollowsTime = false;       // la musique aussi (non par défaut : elle continue dans le manu pause)
};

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

        // musique en boucle, lue en flux depuis le disque (pas toute en mémoire).
        // Une seule à la fois : la précédente s'efface pendant que la nouvelle monte.
        // Redemander la musique déjà en cours ne la relance pas.
        bool playMusic(const std::string& path, float volume = 1.0f, float fadeSeconds = 1.0f);
        void stopMusic(float fadeSeconds = 1.0f);

        // ---- Son 3D ----
        // atténuation par défaut (mètres) : plein volume jusqu'à MIN, puis le son baisse avec la distance
        // (2 * + loin = 2 * - fort) et arête de baisser à MAX, où il reste environ 2 %
        static constexpr float DEFAULT_MIN_DISTANCE = 1.0f;
        static constexpr float DEFAULT_MAX_DISTANCE = 50.0f;

        // réglages d'un son 3D ; les valeurs par défaut conviennent à un bruit ordinaire
        struct SoundOptions {
            float volume = 1.0f;
            float pitch = 1.0f;                         // 1.2 = plus aidgu, et plus rapide
            bool loop = false;                          // playSoundTracked seulement (voir playSoundAt)
            float minDistance = DEFAULT_MIN_DISTANCE;   // mètres : plein volume en dessous
            float maxDistance = DEFAULT_MAX_DISTANCE;   // mètres : le son ne baisse plus au-delà
            float doppler = 1.0f;                       // effet Doppler : 0 = aucun, 1 = réaliste, 2 = éxagéré
            bool ui = false;                            // son de l'interface : ignore la pause et le relenti du jeu 
        };

        // effet sonore « dans la tête » (sans position), joué une fois puis libéré. Les fichiers déjà lus
        // restent en mémoire : rejouer le même son ne relit pas le disque. false si le fichier est illisible 
        // Seuls volume, pitch et ui comptent ici 
        bool playSound(const std::string& path, const SoundOptions& options);

        // le temps du jeu, à chauqe image : suspend, ralentit ou accélère les effets (et la musique) 
        // selon les réglages de la scène. timeScale = 1 hors Play : tout joue normalement 
        void setGameTime(float timeScale, const GameAudio& settings);

        // l'oreille : où elle est et où elle regarde (monde en Z-up). A appeler à chaque image
        // dt : durée de l'image (secondes), pour en déduire la vitesse du son effet doppler  
        // dt = 0: l'oreille est considérée immobile (caméra de l'éditeur hors play)
        void setListener(const glm::vec3& position, const glm::vec3& forward, float dt);
        // effet posé à un endroit du monde, joué une fois : plus faible avec la distance,
        // à gauche ou à droite selon l'angle avec le reagard. false si le ficher et illisible.
        // options.loop est ignoré : sans numéro, un son en boucle ne pourrait plus être arrêté 
        bool playSoundAt(const std::string& path, const glm::vec3& position, const SoundOptions& options);

        // son accroché à un objet : l'application le déplace à chaque image ( setSoundPosition).
        // Rend un numéro (1, 2, 3 ...) pour retrouver, 0 si le fichier est illisible 
        int playSoundTracked(const std::string& path, const glm::vec3& position, const SoundOptions& options);

        // dt : durée de l'image (secondes), pour en déduire la vitesse du son effet doppler    
        void setSoundPosition(int id, const glm::vec3& position, float dt);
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