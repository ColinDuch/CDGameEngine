#pragma once 

#include <TextEditor.h>

#include <string>

// un fichier Lua ouvert dans l'éditeur de script : un onglet
struct ScriptTab {
    std::string path;           // relatif au projet, ex code/main.lua
    TextEditor editor;          // le texte, sa couleur et son propre ctrl+z et ctrl+y
    std::string savedText;      // le texte du dernier enregistrment 
    bool textChanged = false;   // le texte a changer on vérifie
    bool modified = false;      // le texte est différent de la sauvegarde précédente 
    double lastEdit = 0.0;      // l'heure du dernier enregistrement, en s

    // si on a écrit depuis le dernier enregistrement on affiche * devant le fichier
    bool isModified() const { return modified; }

    // le texte affiché est maintenant celui enregistré 
    void markSaved() {
        savedText = editor.GetText();
        textChanged = false;
        modified = false;
    }
};