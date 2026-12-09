#pragma once

#include <engine/renderer/AnimStateMachine.hpp>

#include <memory>
#include <string>

/*
format .animsm : du JSON lisible et modifiable à la main.
Dans le fichier, les paramètres et les états sont référencés par nom ;
ils sont convertis en index au chargement.
*/

namespace AnimStateMachineSerializer {
    // nom du fichier .animsm d'une machine, sans caractères interdits
    std::string fileNameFor(const std::string& machineName);

    // throw si le fichier ne peut pas être écrit
    void save(const AnimStateMachineAsset& sm, const std::string& path);

    // throw si le fichier est illisible
    // les références cassées ne bloquent pas : elles sont signalées dans warnings
    std::shared_ptr<AnimStateMachineAsset> load(const std::string& path, std::string& warnings);
}