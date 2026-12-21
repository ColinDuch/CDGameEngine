#pragma once 

#include <TextEditor.h>

#include <string>

// un fichier Lua ouvert dans l'éditeur de script : un onglet
struct ScriptTab {
    std::string path;           // relatif au projet, ex code/main.lua
    TextEditor editor;          // le texte, sa couleur et son propre ctrl+z et ctrl+y
    size_t savedUndoIndex = 0;  // le numéro de l'historique au dernier enregistrement

    // si on a écrit depuis le dernier enregistrement on affiche * devant le fichier 
    bool isModified() const { return editor.GetUndoIndex() != savedUndoIndex; }
};