#include <engine/core/Application.hpp>
#include <iostream>
#include <cstdlib>
#include <string>
#include <vector>

#ifdef __linux__
#include <unistd.h>
#endif

int main(int argc, char** argv) {
    bool restart = false;
    std::string project = (argc > 1) ? argv[1] : "";
    try {
        Application app;
        if (project == "--test") return app.runTests() == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
        if (!project.empty()) app.setStartupProject(project);
        app.run();
        restart = app.wantsRestart();
        if (!app.getProjectDir().empty()) project = app.getProjectDir();    // le projet ouvert en dernier
    } catch (const std::exception& e) {
        std::cerr << "Erreur : " << e.what() << std::endl;
        return EXIT_FAILURE;
    }
    // ici, l'application est détruite : fenêtre, Vulakn et son sont libérés

    if (restart) {
#ifdef __linux__
        // le choix de Parametres doit l'emporter : on oublie le CDGE_GPU du lancement précédent
        unsetenv("CDGE_GPU");
        std::vector<char*> args = { argv[0] };
        if (!project.empty()) args.push_back(project.data());
        args.push_back(nullptr);
        // /proc/self/exe : le fichier de ce programme. execv le remplace par une copie neuve de lui-même
        execv("/proc/self/exe", args.data());
        std::cerr << "Erreur : redemarrage impossible, relance le moteur a la main" << std::endl;
#else
        std::cerr << "Redemarrage automatique pas encore disponnible ici : relance le moteur a la main" << std::endl;
#endif
    }
    return EXIT_SUCCESS;
}