#pragma once 

#include <cstdio>
#include <string>
#include <vector>

// Retient ce que les tests ont trouvé, et l'affiche à la fin :
// car pendant les tests, le chargement écrit bcp de lignes et on ne verrait rien 
class TestReport {
    public:
        // le nom du scénario : un titre au dessus des vérifs 
        void scenario(const std::string& name) { lines.push_back("\n" + name); }

        // oNote si c'est réussit (ok) ou raté, puis rend ok à celui qui appelle,
        // il peut donc arrêter le scénario si c'est raté comme ça ça ne plante pas 
        bool check(bool ok, const std::string& what) {
            lines.push_back((ok ? "  [OK]    " : "  [RATE]  ")+ what);
            if (ok) ++passed;
            else    ++failed;
            return ok;
        }

        // revoie le nb de vérifs ratées : 0 = tout est bon
        int print() const {
            std::printf("\n=== Tests ===\n");
            for (const auto& line : lines) std::printf("%s\n", line.c_str());
            std::printf("\n%d reussis, %d rates\n", passed, failed);
            return failed;
        }
        
    private:
        std::vector<std::string> lines;
        int passed = 0;
        int failed = 0;
};