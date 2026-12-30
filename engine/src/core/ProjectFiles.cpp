#include <engine/core/ProjectFiles.hpp>
#include <engine/core/FileUtils.hpp>

#include <engine/scene/JsonParser.hpp>

#include <algorithm>
#include <exception>
#include <fstream>
#include <iterator>
#include <system_error>
#include <utility>

namespace fs = std::filesystem;

namespace {
    // les deux fichiers sont-ils pareils ? la taille d'abord
    bool sameContent(const fs::path& a, const fs::path& b) {
        if (fs::file_size(a) != file_size(b)) return false;
        std::ifstream fa(a, std::ios::binary);
        std::ifstream fb(b, std::ios::binary);
        const std::istreambuf_iterator<char> end;
        return std::equal(std::istreambuf_iterator<char>(fa), end, std::istreambuf_iterator<char>(fb), end);
    }

    // déjà quelque part dans ce dossier, sous dossier compris 
    bool isInside(const fs::path& file, const fs::path& folder) {
        std::error_code ec;
        const fs::path rel = fs::relative(file, folder, ec);
        return !ec && !rel.empty() && *rel.begin() != "..";
    }

    // dans un gltf, un espace s'écrit %20 : on remet les vrais lettres 
    std::string decodeUri(const std::string& uri) {
        std::string out;
        for (size_t i = 0; i < uri.size(); ++i) {
            if (uri[i] == '%' && i + 2 < uri.size()) {
                out += static_cast<char>(std::stoi(uri.substr(i + 1, 2), nullptr, 16));
                i += 2;
            } else {
                out += uri[i];
            }
        }
        return out;
    }

    // les fichiers à emmener avec le modèle : ou il est, puis sa place à coté de la copie
    std::vector<std::pair<fs::path, fs::path>> sideFiles(const fs::path& model, const std::vector<std::string>& images) {
        const fs::path dir = model.parent_path();
        std::vector<std::pair<fs::path, fs::path>> files;
        const auto addTo = [&](const fs::path& from, const fs::path& to) {
            const bool known = std::any_of(files.begin(), files.end(), [&](const auto& f) { return f.second == to; });
            if (!known && fs::exists(from)) files.push_back({ from, to });
        };
        const auto add = [&](const fs::path& rel) {
            // plus haut que le modèle (..) : on le prends pas car il sortirait du projet
            if (rel.empty() || rel.is_absolute() || *rel.begin() == "..") return;
            addTo(dir / rel, rel);
        };
        for (const auto& image : images) {
            if (image.empty()) continue;
            const fs::path rel = fs::path(image).lexically_normal().lexically_relative(dir.lexically_normal());
            // rangée ailleurs (../textures) : on la met juste à coté du modèle car il la cherchera là 
            if (rel.empty() || *rel.begin() == "..") addTo(image, fs::path(image).filename());
            else                                     add(rel);
        }

        // les textures d'un .obj sont décrites dans le .mtl
        if (model.extension() == ".obj") add(model.stem().string() + ".mtl");

        // un .gltf est du texte : la géométrie est souvent dans un .bin à coté
        std::string text;
        if (model.extension() != ".gltf" || !readTextFile(model, text)) return files;
        try {
            const JsonValue root = JsonParser::parse(text);
            if (!root.has("buffers")) return files;
            for (const auto& buffer : root["buffers"].asArray()) {
                if (!buffer.has("uri")) continue;
                const std::string& uri = buffer["uri"].asString();
                if (uri.starts_with("data:")) continue;  // déjà dans le .gltf
                add(uri);   // tel quel, ou avec ses %20 : on prends celui qui existe
                add(decodeUri(uri));
            }
        } catch (const std::exception&) {
            // illisible : on copie déjà ce qu'on a trouvé 
        }
        return files;
    }

    // vrai si autre chose porte déjà ce nom dans le dossier : exemple.fbx, ou le dossier exemple
    bool nameTaken(const fs::path& folder, const std::string& name, const fs::path& mine) {
        std::error_code ec;     // pas de dossier : rien n'est pris
        for (const auto& entry : fs::directory_iterator(folder, ec)) {
            if (entry.path().stem() == name && entry.path() != mine) return true;
        }
        return false;
    }

    // « couleur », puis « couleur_1», et ainsi de suite 
    std::string numbered(const std::string& name, int n) {
        return n == 0 ? name : name + "_" + std::to_string(n);
    }
}

std::string copyImage(const std::string& src, const fs::path& folder) {
    if (isInside(src, folder)) return src;
    const fs::path file = src;
    for (int n = 0; ; ++n) {        // ce n'est pas dangereux mais faites attention au boucles sans condition de sorties écrites
        const fs::path target = folder / (numbered(file.stem().string(), n) + file.extension().string());
        if (!fs::exists(target)) {
            fs::create_directories(folder);
            fs::copy_file(file, target);
            return target.string();
        }
        if (sameContent(file, target)) return target.string();
    }
}

std::string copyModel(const std::string& src, const fs::path& folder,
                      const std::vector<std::string>&images, const std::string& newName) {
    const fs::path file = src;
    const std::string stem = newName.empty() ? file.stem().string() : newName;
    if (isInside(file, folder) && file.stem() == stem) return src;

    const auto sides = sideFiles(file, images);
    for (int n = 0; ; ++n) {        // ce n'est pas dangereux mais faites attention au boucles sans condition de sorties écrites
        const std::string name = numbered(stem, n);
        // un fichier seul va directement dans folder, sinon ils vont tous dans un dossier à eux
        const bool alone = sides.empty() && n == 0;
        const fs::path place = alone ? folder : folder / name;
        const fs::path target = place / (stem + file.extension().string());
        if (nameTaken(folder, name, alone ? target : place)) continue;

        std::vector<std::pair<fs::path, fs::path>> copies = { { file, target } };   // de -> vers
        for (const auto& [from, to]: sides) copies.push_back({ from, place / to });

        // un de ces fichiers existe déjà et il est différent : on esssaie le numéro suivant 
        const bool different = std::any_of(copies.begin(), copies.end(), [](const auto& c) {
            return fs::exists(c.second) && !sameContent(c.first, c.second);
        });
        if (different) continue;

        for (const auto& [from, to] : copies) {
            if (fs::exists(to)) continue;       // le même est déjà là
            fs::create_directories(to.parent_path());
            fs::copy_file(from, to);
        }
        return target.string();
    }
}

std::string modelName(const std::string& path) {
    const std::string stem = fs::path(path).stem().string();
    const std::string folder = fs::path(path).parent_path().filename().string();
    return folder.starts_with(stem + "_") ? folder : stem;
}