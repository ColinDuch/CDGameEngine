#pragma once 

#include <array>
#include <chrono>

/*
chronomètre des étapes d'une image, côté processeur.
Chaque mark() clôt une étape : le temps depuis le mark() précédent lui est compté.
Les moyennes sont refaites toutes les demi-secondes, pour qu'on puisse les lire.
*/
class FrameProfiler {
    public: 
        enum Stage { Input, Scripts, Physics, Animations, GpuWait, Interface, Recording, Submit, Count };

        static const char* name(int s) {
            static const char* names[Count] = {
                "Input and camera", "Scripts", "Physics", "Animations",
                "Waiting for the GPU", "Interface", "Command recording", "Submit and present" };
            return names[s];
        }

        void begin() { last = Clock::now(); }

        void mark(Stage s) {
            const Clock::time_point now = Clock::now();
            acc[s] += std::chrono::duration<double, std::milli>(now - last).count();
            last = now;
        }

        void endFrame() {
            ++frames;
            const Clock::time_point now = Clock::now();
            if (std::chrono::duration<double>(now - windowStart).count() < 0.5) return;
            for (int s = 0; s < Count; ++s) { avg[s] = acc[s] / frames; acc[s] = 0.0; }
            frames = 0;
            windowStart = now;
        }

        double average(int s) const { return avg[s]; }  // millisecondes par image
        double total() const {
            double t = 0.0;
            for (double v : avg) t += v;
            return t;
        }
    private: 
        using Clock = std::chrono::steady_clock;
        Clock::time_point last = Clock::now();
        Clock::time_point windowStart = Clock::now();
        std::array<double, Count> acc{};
        std::array<double, Count> avg{};
        int frames = 0;
};