#include <engine/audio/AudioSystem.hpp>

#include <algorithm>
#include <iostream>
#include <list>
#include <cmath>
#include <glm/glm.hpp>

// OGG Vorbis : stb_vorbis, fourni avec miniaudio, doit être vu avant et après miniaudio
#define STB_VORBIS_HEADER_ONLY
#include <extras/stb_vorbis.c>

#define MINIAUDIO_IMPLEMENTATION
#define MA_NO_GENERATION        // pas de générateurs de signaux : on ne joue que des fichiers
#include <miniaudio.h>

#undef STB_VORBIS_HEADER_ONLY
#include <extras/stb_vorbis.c>


namespace {
    // Vitesse de lecture minimale (1 = normale). 0 figerait le son, négatif n'a pas de sens
    constexpr float MIN_PITCH = 0.01f;      // 1 % de la vitesse normale
    ma_uint64 toMs(float seconds) { return static_cast<ma_uint64>(std::max(0.0f, seconds) * 1000.0f); }

    // miniaudio peut gérer plusieurs oreilles (écran partagé) : on en a qu'une , la n°0
    constexpr ma_uint32 LISTENER = 0;
    // distance minimale d'attenuation (mètres) : à 0, le son serait muet partout,
    // car l'atténuation inverse vaut à peu près min / distance 
    constexpr float MIN_ATTENUATION_DISTANCE = 0.01;

    // arrêt d'un son accroché : un fondu très court plutôt qu'une coupure nette, qui ferait un "clic"
    constexpr float STOP_FADE_MS = 30.0f;

    // un son 3D : placé dans le monde, avec ses distances d'atténuation, et son effet Doppler
    void makeSpatial(ma_sound& s, const glm::vec3& position, const AudioSystem::SoundOptions& o) {
        const float minDistance = std::max(o.minDistance, MIN_ATTENUATION_DISTANCE);
        ma_sound_set_position(&s, position.x, position.y, position.z);
        ma_sound_set_doppler_factor(&s, std::max(o.doppler, 0.0f));             // négatif n'aurait pas de sens donc on limite a 0
        ma_sound_set_min_distance(&s, minDistance);
        ma_sound_set_max_distance(&s, std::max(o.maxDistance, minDistance));    // jamais plus petite que la distance min
    }
}

namespace {
    // ---- Effet Doppler : la vitesse se déduit des positions successives ----
    // La physique avance par pas de 1/60 s alors que l'écran peut afficher 165 images par seconde :
    // un objet bouge sur une image, puis pas sur les deux suivantes. Sa vitesse brute irait donc
    // par à-coups (0, 0, 12, 0, 0, 12...) et le son trémolerait. On la lisse sur ce temps (secondes)
    constexpr float VELOCITY_SMOOTHING = 0.1f;
    // au delà (m/s), c'est un saut (téléportation, setPosition) et non un vrai mouvement 
    constexpr float MAX_PLAUSIBLE_SPEED = 200.0f;

    struct VelocityTracker {
        glm::vec3 lastPosition{ 0.0f };
        glm::vec3 velocity{ 0.0f };         // m/s lisée

        // nouvelle position après dt secondes ; rendsd la vitesse lissée. dt = 0 : immobile 
        glm::vec3 update(const glm::vec3& position, float dt) {
            if (dt <= 0.0f) {
                velocity = glm::vec3(0.0f);
            } else {
                const glm::vec3 raw = (position - lastPosition) / dt;
                if (glm::length(raw) > MAX_PLAUSIBLE_SPEED) {
                    velocity = glm::vec3(0.0f);     // un saut : on repart de zéro
                } else {
                    // lissage exponentiel : la poart de la nouvelle mesure dépend de dt, pour que
                    // le résultat soit le même à 60 ou à 165 FPS
                    const float k = 1.0f - std::exp(-dt / VELOCITY_SMOOTHING);
                    velocity += (raw - velocity) * k;
                }
            }
            lastPosition = position;
            return velocity;
        }
    };
}

struct AudioSystem::Impl {
    ma_engine engine{};
    ma_sound_group musicGroup{};
    ma_sound_group effectsGroup{};
    ma_sound_group uiGroup{};       // sons d'interface : ni pause ni ralenti, volume des effets
    bool ready = false;

    // une voix d'effet. id : 0 pour un son libre, sinon le numéro rendu au script (son suivi)
    struct Voice {
        ma_sound sound{};
        int id = 0;
        bool stopping = false;      // arrêt demandé : libérée à la fin de son fondu
        VelocityTracker motion;     // sa vitesse, pour l'effet Doppler (sons suivis)
    };

    VelocityTracker listenerMotion; // la vitesse de l'oreille 

    // des listes : un ma_sound ne doit jamais changer d'adresse
    std::list<Voice> voices;
    std::list<ma_sound> musics;     // la musique courante (la dernière) et celles qui s'effacent
    ma_sound* music = nullptr;      // la musique courante, nullptr si aucune 
    std::string musicPath;
    int nextId = 1;                 // numéro du prochain son suivi (0 voudrait dire "échec")

    // une nouvelle voix d'effet, réglée mais pas encore lancée. nullptr si le fichier est illisible 
    Voice* newVoice(const std::string& path, const SoundOptions& o) {
        voices.emplace_back();
        ma_sound& s = voices.back().sound;
        // un son d'interface va dans son propre groupe : la pause du jeu ne le suspend pas
        ma_sound_group* group = o.ui ? &uiGroup : &effectsGroup;
        // DECODE : le fichier est décodé une fois en mémoire et partagé par tous ceux qui le jouent
        if (ma_sound_init_from_file(&engine, path.c_str(), MA_SOUND_FLAG_DECODE,
                                    group, nullptr, &s) != MA_SUCCESS) {
            voices.pop_back();
            return nullptr;
        }
        ma_sound_set_volume(&s, std::max(0.0f, o.volume));
        ma_sound_set_pitch(&s, std::max(o.pitch, MIN_PITCH));
        return &voices.back();
    }

    // le son suivi qui porte ce numéro, nullptr s'il n'existe plus ou s'il est en train de s'arrêter
    Voice* find(int id) {
        for (Voice& v : voices) {
            if (v.id == id && !v.stopping) return &v;
        }
        return nullptr;
    }
};


AudioSystem::AudioSystem() : impl(std::make_unique<Impl>()) {
    if (ma_engine_init(nullptr, &impl->engine) != MA_SUCCESS) {
        error = "audio: no output device";
        std::cerr << "[audio] " << error << std::endl;
        return;
    }
    ma_sound_group_init(&impl->engine, 0, nullptr, &impl->musicGroup);
    ma_sound_group_init(&impl->engine, 0, nullptr, &impl->effectsGroup);
    ma_sound_group_init(&impl->engine, 0, nullptr, &impl->uiGroup);
    // miniaudio croit par défaut que le haut est Y : le monde est présentement en Z-up (donc gauche et droite seraient mélanger)
    ma_engine_listener_set_world_up(&impl->engine, LISTENER, 0.0f, 0.0f, 1.0f);
    impl->ready = true;
}

AudioSystem::~AudioSystem() {
    if (!impl->ready) return;
    stopAll();
    ma_sound_group_uninit(&impl->uiGroup);          // les sons d'abord, puis les groupes, puis le moteur
    ma_sound_group_uninit(&impl->effectsGroup);
    ma_sound_group_uninit(&impl->musicGroup);
    ma_engine_uninit(&impl->engine);
}

bool AudioSystem::isReady() const { return impl->ready; }

bool AudioSystem::playSound(const std::string& path, const SoundOptions& options) {
    if (!impl->ready) return true;      // pas de carte son : silence, c'est voulu
    Impl::Voice* v = impl->newVoice(path, options);
    if (!v) return false;
    ma_sound_set_spatialization_enabled(&v->sound, MA_FALSE);   // son "dans la tête" : pas de position 3D
    ma_sound_start(&v->sound);
    return true;
}

bool AudioSystem::playSoundAt(const std::string& path, const glm::vec3& position, const SoundOptions& options) {
    if (!impl->ready) return true;
    Impl::Voice* v = impl->newVoice(path, options);
    if (!v) return false;
    makeSpatial(v->sound, position, options);
    ma_sound_start(&v->sound);
    return true;
}

int AudioSystem::playSoundTracked(const std::string& path, const glm::vec3& position, const SoundOptions& options) {
    if (!impl->ready) return 0;
    Impl::Voice* v = impl->newVoice(path, options);
    if (!v) return 0;
    makeSpatial(v->sound, position, options);
    v->motion.update(position, 0.0f);       // point de départ : pas encore de vitesse 
    ma_sound_set_looping(&v->sound, options.loop ? MA_TRUE : MA_FALSE);
    v->id = impl->nextId++;
    ma_sound_start(&v->sound);
    return v->id;
}

void AudioSystem::setSoundPosition(int id, const glm::vec3& position, float dt) {
    Impl::Voice* v = impl->find(id);
    if (!v) return;
    ma_sound_set_position(&v->sound, position.x, position.y, position.z);
    const glm::vec3 velocity = v->motion.update(position, dt);
    ma_sound_set_velocity(&v->sound, velocity.x, velocity.y, velocity.z);
}

void AudioSystem::stopSound(int id) {
    Impl::Voice* v = impl->find(id);
    if (!v) return;
    ma_sound_stop_with_fade_in_milliseconds(&v->sound, static_cast<ma_uint64>(STOP_FADE_MS));
    v->stopping = true;     // update() la libérera une fois le fondu terminé
}

bool AudioSystem::isSoundPlaying(int id) const {
    for (const Impl::Voice& v : impl->voices) {
        if (v.id == id && !v.stopping) return !ma_sound_at_end(&v.sound);
    }
    return false;
}

void AudioSystem::setListener(const glm::vec3& position, const glm::vec3& forward, float dt) {
    if (!impl->ready) return;
    ma_engine_listener_set_position(&impl->engine, LISTENER, position.x, position.y, position.z);
    ma_engine_listener_set_direction(&impl->engine, LISTENER, forward.x, forward.y, forward.z);
    const glm::vec3 velocity = impl->listenerMotion.update(position, dt);
    ma_engine_listener_set_velocity(&impl->engine, LISTENER, velocity.x, velocity.y, velocity.z);
}

bool AudioSystem::playMusic(const std::string& path, float volume, float fadeSeconds) {
    if (!impl->ready) return true;

    // déjà en cours : on ajoute seulement le volume (un script peut l'appeler à chaque image)
    if (impl->music && impl->musicPath == path) {
        ma_sound_set_volume(impl->music, std::max(0.0f, volume));
        return true;
    }

    impl->musics.emplace_back();
    ma_sound& m = impl->musics.back();
    // STREAM : lue petit à petit pendant qu'elle joue, une musique de 5 min ne prend pas 50 Mo
    if (ma_sound_init_from_file(&impl->engine, path.c_str(), MA_SOUND_FLAG_STREAM,
                                &impl->musicGroup, nullptr, &m) != MA_SUCCESS) {
        impl->musics.pop_back();
        return false;
    }

    stopMusic(fadeSeconds);     // l'ancienne s'efface pendant que la nouvelle monte

    ma_sound_set_looping(&m, MA_TRUE);
    ma_sound_set_volume(&m, std::max(0.0f, volume));
    ma_sound_set_spatialization_enabled(&m, MA_FALSE);
    ma_sound_set_fade_in_milliseconds(&m, 0.0f, 1.0f, toMs(fadeSeconds));
    ma_sound_start(&m);
    impl->music = &m;
    impl->musicPath = path;
    return true;
}

void AudioSystem::stopMusic(float fadeSeconds) {
    if (!impl->ready || !impl->music) return;
    // elle reste dans la liste le temps de s'effacer : update() la libérera une fois arrêtée
    ma_sound_stop_with_fade_in_milliseconds(impl->music, toMs(fadeSeconds));
    impl->music = nullptr;
    impl->musicPath.clear();
}

namespace {
    // le temps du jeu appliqué à un goupe : 0 = suspendu (chauqe son reprendra là ou il en était),
    // sinon plus lent et grave (ralenti) ou plsu rapide et plus aigu (accéléré)
    void applyTimeScale(ma_sound_group& g, float scale) {
        if (scale <= 0.0f) {
            ma_sound_group_stop(&g);        // un groupe arrêté ne fait plus avancer ses sons
            return;
        }
        ma_sound_group_start(&g);
        ma_sound_group_set_pitch(&g, std::max(scale, MIN_PITCH));
    }
}

void AudioSystem::setGameTime(float timeScale, const GameAudio& settings) {
    if (!impl->ready) return;
    applyTimeScale(impl->effectsGroup, settings.effectsFollowTime ? timeScale : 1.0f);
    applyTimeScale(impl->musicGroup, settings.musicFollowsTime ? timeScale : 1.0f);
    // uigoup ; jamais touché, les sons d'interface jouent toujours normalement 
}

void AudioSystem::setVolume(Group g, float volume) {
    if (!impl->ready) return;
    volume = std::clamp(volume, 0.0f, 1.0f);
    switch (g) {
        case Group::Master:  ma_engine_set_volume(&impl->engine, volume); break;
        case Group::Music:   ma_sound_group_set_volume(&impl->musicGroup, volume); break;
        case Group::Effects:        // les sons d'interface suivent le volume des effets 
            ma_sound_group_set_volume(&impl->effectsGroup, volume);
            ma_sound_group_set_volume(&impl->uiGroup, volume);
            break;
    }
}

float AudioSystem::getVolume(Group g) const {
    if (!impl->ready) return 1.0f;
    switch (g) {
        case Group::Master:  return ma_engine_get_volume(&impl->engine);
        case Group::Music:   return ma_sound_group_get_volume(&impl->musicGroup);
        case Group::Effects: return ma_sound_group_get_volume(&impl->effectsGroup);
    }
    return 1.0f;
}

void AudioSystem::stopAll() {
    for (auto& v : impl->voices) ma_sound_uninit(&v.sound);
    impl->voices.clear();
    for (auto& m : impl->musics) ma_sound_uninit(&m);
    impl->musics.clear();
    impl->music = nullptr;
    impl->musicPath.clear();
}

void AudioSystem::update() {
    // it est un "curseur" sur un élément de la liste ; *it est l'élément lui-même (un ma_sound).
    // miniaudio, écrit en C, veut l'ADRESSE du son : d'où &it->sound
    for (auto it = impl->voices.begin(); it != impl->voices.end(); ) {
        const bool finished = ma_sound_at_end(&it->sound)                               // joué jusqu'au bout
                            || (it->stopping && !ma_sound_is_playing(&it->sound));      // fondu d'arrêt fini
        if (finished) {
            ma_sound_uninit(&it->sound);
            it = impl->voices.erase(it);    // erase rend le curseur de l'élément suivant
        } else {
            ++it;
        }
    }
    // les musiques remplacées, une fois leur fondu terminé (jamais la musique courante)
    for (auto it = impl->musics.begin(); it != impl->musics.end(); ) {
        ma_sound& music = *it;
        if (&music != impl->music && !ma_sound_is_playing(&music)) {
            ma_sound_uninit(&music);
            it = impl->musics.erase(it);
        } else {
            ++it;
        }
    }
}