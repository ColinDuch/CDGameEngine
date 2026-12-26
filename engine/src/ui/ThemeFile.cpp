#include <engine/ui/ThemeFile.hpp>

#include <algorithm>
#include <charconv>
#include <exception>
#include <filesystem>
#include <fstream>
#include <system_error>
#include <cstdio>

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

    // l'inverse de readColor : une couleur -> « fcee0a » (si vous vous posez la question c'est un jolie jaune)
    // on fait ça car le moteur et le fichier ils ont différentes manières d'écrire les couleurs donc sinon 
    // sa serait globalament pas ce que tu aurais choisi  
    std::string writeColor(ImU32 color) {
        const unsigned int r = (color >> IM_COL32_R_SHIFT) & 0xFF;
        const unsigned int g = (color >> IM_COL32_G_SHIFT) & 0xFF;
        const unsigned int b = (color >> IM_COL32_B_SHIFT) & 0xFF;
        char text[7];       // 6 lettres et le zéro de fin 
        std::snprintf(text, sizeof(text), "%02x%02x%02x", r, g, b);
        return text;
    }

    std::filesystem::path themePath(const std::string& name) {
        return std::filesystem::path(THEME_DIR) / (name + ".txt");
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
        if (key == "opacity")    return readNumber(value, Themes::MIN_OPACITY, 1.0f, out.theme.opacity);
        if (key == "rounding")   return readNumber(value, 0.0f, Themes::MAX_ROUNDING, out.theme.rounding);
        if (key == "spacing")    return readNumber(value, Themes::MIN_SPACING, Themes::MAX_SPACING, out.theme.spacing);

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
    std::ifstream file(themePath(name));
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

bool saveThemeFile(const std::string& name, const ThemeFile& file) {
    std::error_code ec;
    std::filesystem::create_directories(THEME_DIR, ec);
    std::ofstream out(themePath(name));
    out << "background=" << writeColor(file.theme.background) << '\n'
        << "panel="      << writeColor(file.theme.panel) << '\n'
        << "text="       << writeColor(file.theme.text) << '\n'
        << "accent="     << writeColor(file.theme.accent) << '\n'
        << "opacity="    << file.theme.opacity << '\n'
        << "rounding="   << file.theme.rounding << '\n'
        << "spacing="    << file.theme.spacing << '\n';
    for (const ThemeColor& chosen : file.colors) {
        out << COLOR_PREFIX << ImGui::GetStyleColorName(chosen.index) << '=' << writeColor(chosen.color) << '\n';
    }
    out.close();
    return !out.fail();
}

std::string freeThemeName(const std::string& wanted) {
    std::error_code ec;
    std::string name = wanted;
    for (int i = 2; std::filesystem::exists(themePath(name), ec); ++i) {
        name = wanted + " " + std::to_string(i);
    }
    return name;
}

bool validThemeName(const std::string& name) {
    if (name.empty()) return false;
    if (name.find_first_of("/\\:*?\"<>|") != std::string::npos) return false;    // tout les signes qui ne sont pas autorisé dans un nom de fichier
    // un espace ou un point au bout : Windows les enlève, on ne trouverait plus le fichier 
    return name.front() != ' ' && name.front() != '.' && name.back() != ' ' && name.back() != '.';
}

bool renameThemeFile(const std::string& from, const std::string& to) {
    std::error_code ec;     
    // pourquoi un ec par fonction et pas un général ? 
    // parce que sinon on ne serait de quel fonction vient l'erreur 
    std::filesystem::rename(themePath(from), themePath(to), ec);
    return !ec;
}

bool deleteThemeFile(const std::string& name) {
    std::error_code ec;
    return std::filesystem::remove(themePath(name), ec);
}