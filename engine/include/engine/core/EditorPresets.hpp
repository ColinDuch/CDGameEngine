#pragma once

#include <engine/core/EditorNavigation.hpp>
#include <engine/core/InputMap.hpp>

/*
Préréglages de l'éditeur : les habitudes d'un autre logiciel d'un seul coup.
Un préréglage remplit les touches du clavier (raccourcis et caméra) et les gestes de souris.
Il ne touche ni à la manette ni aux vitesses : elles dépendent du matériel, pas du logiciel.

Rien n'est enregistré : le préréglage affiché est retrouvé en comparant les réglages actuels
à chaque préréglage. Une touche changée à la main donne « Personnalisé », et la remettre
comme avant fait revenir le nom du préréglage.
*/

enum class EditorPreset {
    Engine = 0,
    Blender,
    Maya,
    Unity, 
    Unreal,
    Godot, 
    Count,              // le nombre de préréglages : à laisser en dernier
    Custom = Count      // ne correspond à aucun préréglages
};

// le nom anglais, à passer dans Lang::tr
const char* editorPresetName(EditorPreset preset);

// remplace les touches du clavier et les gestes de souris , garde la manette et les vitesses 
void applyEditorPreset(EditorPreset preset, InputMap& input, EditorNavigation& nav);

// le préréglage qui correspond exactement aux réglages actuels, Custom si aucun
EditorPreset detectEditorPreset(const InputMap& input, const EditorNavigation& nav);
