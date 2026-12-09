#include <engine/audio/AudioSystem.hpp>

// OGG Vorbis : stb_vorbis, fournis avec miniaudio, doit être vu avant et après miniaudio
#define STB_VORBIS_HEADER_ONLY
#include <extras/stb_vorbis.c>

#define MINIAUDIO_IMPLEMENTATION
#define MA_NO_GENERATION        // pas de générateurs de signaux : on ne joue que des fichiers
#include <miniaudio.h>

#undef STB_VORBIS_HEADER_ONLY
#include <extras/stb_vorbis.c>

#include <algorithm>
#include <iostream>
#include <list>

struct AudioSystem::Impl {
    ma_engine engine{};
    bool ready = false;
    std::list<ma_sound> voices;     // une liste : un ma_sound ne doit jamais changer
};

AudioSystem::AudioSystem() : impl(std::make_unique<Impl>()) {
    if (ma_engine_init(nullptr, &impl->engine) != MA_SUCCESS) {
        error = "audio: no output device";
        std::cerr << "[audio] " << error << std::endl;
        return;
    }
    impl->ready = true;
}

AudioSystem::~AudioSystem() {
    if (!impl->ready) return;
    stopAll();
    ma_engine_uninit(&impl->engine);
}

bool AudioSystem::isReady() const { return impl->ready; }

bool AudioSystem::playSound(const std::string& path, float volume, float pitch) {
    if (!impl->ready) return true;      // pas de carte son : silence, ce n'est pas une erreur du script
    
    impl->voices.emplace_back();
    ma_sound& s = impl->voices.back();
    // DECODE : le fichier est décodé une fois en mémoire et partagé par tous ceux qui le jouent
    if  (ma_sound_init_from_file(&impl->engine, path.c_str(), MA_SOUND_FLAG_DECODE, nullptr, nullptr, &s) != MA_SUCCESS) {
        impl->voices.pop_back();
        return false;
    }
    ma_sound_set_volume(&s, std::max(0.0f, volume));
    ma_sound_set_pitch(&s, std::max(0.01f, pitch));
    ma_sound_set_spatialization_enabled(&s, MA_FALSE);      // son "dans la tête" : pas de position 3D
    ma_sound_start(&s);
    return true;
}

void AudioSystem::stopAll() {
    for (auto& s : impl->voices) ma_sound_uninit(&s);
    impl->voices.clear();
}

void AudioSystem::update() {
    for (auto it = impl->voices.begin(); it != impl->voices.end(); ) {
        if (ma_sound_at_end(&*it)) {
            ma_sound_uninit(&*it);
            it = impl->voices.erase(it);
        } else {
            ++it;
        }
    }
}