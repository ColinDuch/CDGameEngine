#pragma once
#include <string>

// Traduction : la CLÉ est le texte anglais. Sans fichier chargé, tr() renvoie la clé,
// donc l'anglais fonctionne toujours, même sans traduction.
namespace Lang {
    void load(const std::string& file);   // ex "lang/fr.txt" ; chaîne vide = anglais
    const char* tr(const char* key);
    // Messages composés : la clé porte les %s / %d, le texte traduit est formaté.
    std::string fmt(const char* key, ...);
    const std::string& current();
}