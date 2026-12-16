#pragma once

#include <vector>
#include <cstdint>

// Génère une texture damier RGBA en mémoire.
// size = côté en pixels, checks = nombre de cases par côté.
inline std::vector<unsigned char> generateCheckerboard(int size, int checks) {
    std::vector<unsigned char> pixels(static_cast<size_t>(size) * size * 4);
    int cellSize = size / checks;

    for (int y = 0; y < size; y++) {
        for (int x = 0; x < size; x++) {
            bool isLight = (((x / cellSize) + (y / cellSize)) % 2) == 0;
            unsigned char c = isLight ? 220 : 60;

            size_t idx = (static_cast<size_t>(y) * size + x) * 4;
            pixels[idx + 0] = c;   // R
            pixels[idx + 1] = c;   // G
            pixels[idx + 2] = c;   // B
            pixels[idx + 3] = 255; // A
        }
    }
    return pixels;
}

// Damier de blockout : cells x cells cases en deux gris doux, et une ligne plu ssombre sur le bord.
// La texture se répète : son bord devient une ligne à chaque  tuile (chaque mètre, par défaut).
// La ligne est coupée en deux moitiés, une de chaque coté du bord, pour être centrée sur lui.
inline std::vector<unsigned char> generateBlockoutGrid(int size, int cells, int linePx,
                                                       unsigned char light, unsigned char dark,
                                                       unsigned char line) {
    std::vector<unsigned char> pixels(static_cast<size_t>(size) * size * 4);
    const int cellSize = size / cells;
    const int half = linePx / 2;

    for (int y = 0; y < size; ++y) {
        for (int x = 0; x < size; ++x) {
            const bool onLine = x < half || x >= size - half || y < half || y >= size - half;
            const bool isLight = ((x / cellSize) + (y / cellSize)) % 2 == 0;
            const unsigned char c = onLine ? line : (isLight ? light : dark);

            const size_t idx = (static_cast<size_t>(y) * size + x) * 4;
            pixels[idx + 0] = c;    // R
            pixels[idx + 1] = c;    // G
            pixels[idx + 2] = c;    // B
            pixels[idx + 3] = 255;  // A : opaque
        }
    }
    return pixels;
}