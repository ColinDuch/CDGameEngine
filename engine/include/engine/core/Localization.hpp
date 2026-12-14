#pragma once

#include <string>
#include <iterator>

// Traduction : la CLÉ est le texte anglais. Sans fichier chargé, tr() renvoie la clé,
// donc l'anglais fonctionne toujours, même sans traduction.
namespace Lang {
    void load(const std::string& file);   // ex "lang/fr.txt" ; chaîne vide = anglais
    const char* tr(const char* key);
    // Messages composés : la clé porte les %s / %d, le texte traduit est formaté.
    std::string fmt(const char* key, ...);
    const std::string& current();
    // Langues proposées. Pour en ajouter une : une ligne ici + son fichier lang/xx.txt.
    // Le nom s'écrit dans sa propre langue : on doit le reconnaaitre sans comprendre l'interface.
    struct Language { const char* name; const char* file; };    // file vide = anglais, sans fichier
    inline constexpr Language LANGUAGES[] = {
        { "English", ""             },
        { "Français", "lang/fr.txt" },
    };
    inline constexpr int LANGUAGE_COUNT = static_cast<int>(std::size(LANGUAGES));
}