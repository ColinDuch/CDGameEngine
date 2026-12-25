#include <engine/ui/ThemeFile.hpp>

#include <algorithm>
#include <charconv>
#include <exception>
#include <filesystem>
#include <fstream>
#include <system_error>

namespace {
    constexpr const char* THEME_DIR = "themes";
    constexpr const char* COLOR_PREFIX = "color.";

    // « fcee0a » : deux lettres rouges, deux vert, deux bleu
    bool readColor(const std::string& value, ImU32& out) {
        if (value.size() != 6) return false;
        unsigned int rgb = 0;
        const char* end = value.data() + value.size();
        const auto result = std::from_chars(value.data(), end, rgb, 16);    // 16 : écrit en hexa
        if (result.ec != std::errc() || result.ptr != end) return false;
        out = IM_COL32((rgb >> 16) & 0xFF, (rgb >> 8) & 0xFF, rgb & 0xFF, 255);
        return true;
    }

    // un nb gardé entre lo et hi : un fichier abîmé ne doit pas rendre l'ui inutilisable 
    bool readNumber(const std::string& value, float lo, float hi, float& out) {
        try {
            out = std::clamp(std::stof(value), lo, hi);
            return true;
        } catch (const std::exception&) {
            return false;       // pas un nb : on garde la valeur d'avant 
        }
    }

    // « Button > -> ImGuiCol_Button, -1 si cette couleur n'existe pas 
    int colorIndex(const std::string& name) {
        for (int i = 0; i < ImGuiCol_COUNT; ++i) {
            if (name == ImGui::GetStyleColorName(i)) return i;
        }
        return -1;
    }

    // une ligne « clé=valeur » : false si on ne la comprends pas 
    // oui j'utilise «» partout je sui content d'avoir découvert comment les faire mdr 
    bool readLine(const std::string& key, const std::string& value, ThemeFile& out) {
        if (key == "background") return readColor(value, out.theme.background);
        if (key == "panel")      return readColor(value, out.theme.panel);
        if (key == "text")       return readColor(value, out.theme.text);
        if (key == "accent")     return readColor(value, out.theme.accent);
        if (key == "opacity")    return readNumber(value, 0.2f, 1.0f, out.theme.opacity);
        if (key == "rounding")   return readNumber(value, 0.0f, 12.0f, out.theme.rounding);
        if (key == "spacing")    return readNumber(value, 2.0f, 16.0f, out.theme.spacing);

        if (key.starts_with(COLOR_PREFIX)) {
            ThemeColor chosen{};
            chosen.index = colorIndex(key.substr(std::string(COLOR_PREFIX).size()));
            if (chosen.index < 0 || !readColor(value, chosen.color)) return false;
            out.colors.push_back(chosen);
            return true;
        }
        return false;
    }
}

bool loadThemeFile(const std::string& name, ThemeFile& out) {
    std::ifstream file(std::filesystem::path(THEME_DIR) / (name + ".txt"));
    if (!file) return false;

    out = ThemeFile{};      // on repart de zéro
    bool understood = false;
    std::string line;
    while (std::getline(file, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();  // fichiers Windows (bah windows c'est nul)
        if (line.empty() || line[0] == '#') continue;
        const size_t eq = line.find('=');
        if (eq == std::string::npos) continue;
        // une ligne incomprise bah on passe a la suite parce que fait pas chier et les autres fonctionnent
        if (readLine(line.substr(0, eq), line.substr(eq + 1), out)) understood = true;
    }
    return understood;
}

std::vector<std::string> listThemeFiles() {
    std::vector<std::string> names;
    std::error_code ec;     // pas de dossier : la liste est donc ... VIDE ! (oui je suis en roue libre mais c'est rien c'est la fatigue)
    for (const auto& entry : std::filesystem::directory_iterator(THEME_DIR, ec)) {
        if (entry.path().extension() == ".txt") names.push_back(entry.path().stem().string());
    }
    std::sort(names.begin(), names.end());
    return names;
}