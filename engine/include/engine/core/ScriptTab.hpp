#pragma once 

#include <TextEditor.h>

#include <string>

// un fichier Lua ouvert dans l'éditeur de script : un onglet
struct ScriptTab {
    std::string path;           // relatif au projet, ex code/main.lua
    TextEditor editor;          // le texte, sa couleur et son propre ctrl+z et ctrl+y
    std::string savedText;      // le texte du dernier enregistrment 
    std::string diskText;       // le texte du fichier la dernière fois qu'on l'a lu
    bool diskChanged = false;   // modifié ici et dans un autre logiciel, on attend la réponse 
    bool textChanged = false;   // le texte a changer on vérifie
    bool modified = false;      // le texte est différent de la sauvegarde précédente 
    double lastEdit = 0.0;      // l'heure du dernier enregistrement, en s
    bool needsCheck = true;     // la synatxe est à vérifier
    int errorLine = 0;          // la ligne de l'erreur, 0 = pas de ligne
    std::string errorMessage;   // vide = pas d'erreurs 

    // si on a écrit depuis le dernier enregistrement on affiche * devant le fichier
    bool isModified() const { return modified; }
    // une erreur dasn le script : on affiche une pastille rouge 
    bool hasError() const { return !errorMessage.empty(); }

    // le texte affiché est maintenant celui enregistré 
    void markSaved() {
        savedText = editor.GetText();
        textChanged = false;
        modified = false;
    }
};