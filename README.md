# CDGameEngine

Moteur de jeu vidéo 3D en **C++ / Vulkan** avec éditeur intégré, développé sous Linux (cross-platform visé : Linux / Windows / macOS). Monde en **Z-up** (convention Blender).

## Fonctionnalités

### Rendu

- Vulkan, éclairage **PBR** complet (BRDF Cook-Torrance : GGX, Smith, Fresnel-Schlick)
- **Ombres portées** : shadow map en profondeur avec filtrage PCF, zone d'ombre ancrée sur le regard et sur la grille des texels (pas de scintillement), rayon adaptatif selon l'altitude
- **Environnement HDR** : chargement de fichiers `.hdr` flottants, reflets mipmappés, affichage du ciel en fond
- Contrôle d'**exposition** séparé (façon appareil photo) avec tone mapping
- **Transparence** : pipeline en fusion alpha avec tri des objets de l'arrière vers l'avant
- **Frustum culling** par objet, désactivable, avec compteur d'objets cachés dans le Profileur
- Chargement de modèles via Assimp (`.obj`, `.fbx`, `.gltf`, `.glb`, `.dae`, `.stl`), multi-matériaux par sous-mesh
- Modes de rendu de diagnostic : damier gris/blanc (texture manquante), magenta (UV absentes), couleur unie du matériau
- **Texture projetée** (triplanaire, dans le repère de l'objet) pour le blockout : le damier tourne avec l'objet, et étirer un cube n'étire pas ses cases de 0,5 m ; décochée, le modèle reprend ses propres UV (avec le damier « texture manquante » s'il n'a pas de texture)
- **Textures** : mipmaps pour toutes, couleurs en sRGB et cartes de données (normale, rugosité…) en linéaire, **filtrage anisotrope** réglable (16x par défaut) pour des sols nets vus de biais

### Animation squelettique

- Import du squelette et des poids par sommet (jusqu'à 4 os par sommet, normalisés)
- **Skinning sur GPU** via un pipeline et un buffer de sommets dédiés — la géométrie des objets non animés n'est pas alourdie
- Import de **clips d'animation** depuis le modèle lui-même ou depuis des fichiers séparés (`.fbx`, `.gltf`, `.glb`, `.dae`, compatible Mixamo)
- Association des os **par nom**, insensible aux espaces de noms des FBX (`mixamorig:`, `Character1:`…)
- **Fondu entre clips** (cross-fade) : la pose précédente est mélangée à la nouvelle, durée réglable
- **Ombres animées** : la passe d'ombre suit le mouvement, elle aussi skinnée
- **Notifies** : des événements nommés posés sur la timeline (clic droit), déplaçables à la souris, déclenchés en jeu et transmis aux scripts Lua via `onNotify`
- **Machine à états d'animation** : asset partagé entre personnages (fichier `.animsm`), avec paramètres Bool / Float / Trigger pilotés depuis Lua, états, transitions conditionnelles ordonnées et attente de fin de clip
- **Panneau Machine à états** : création, renommage, suppression, édition complète ; pendant le Play, l'état courant et la valeur des paramètres s'affichent en direct
- **Mode Éditeur d'animation** en plein écran : aperçu du personnage isolé, liste des clips, et **timeline** avec lecture, boucle, vitesse, et positionnement au clic image par image
- Clips, notifies et état de lecture enregistrés dans le projet

### Entrées

- **Deux niveaux de contrôles** : ceux de l'**éditeur** (caméra, sélection), personnels et mémorisés dans `preferences.txt`, et les **actions de jeu**, définies par le projet dans `input.json` et lues par les scripts
- **Actions de jeu entièrement configurables** : nom libre, deux touches, un bouton et un stick ou une gâchette par action ; assignation à la volée (« appuie sur une touche… »), clic droit pour effacer
- **Manettes** prises en charge (Xbox, PlayStation, Switch et compatibles) via le mapping standard de GLFW
- Axes analogiques : le stick donne une valeur progressive, pas du tout-ou-rien ; un même script fonctionne au clavier et à la manette
- **Combinaisons** : une touche ou un bouton à maintenir en plus de l'entrée principale (`Maj` + `E`, `RT` + `Y`…)
- **Séquences** façon jeu de combat : une suite d'étapes à enchaîner dans un délai réglable, chaque étape pouvant demander plusieurs actions à la fois ; une séquence réussie absorbe l'appui de sa dernière étape (le coup spécial part, pas aussi le coup normal)

### Physique

- Moteur **Jolt Physics**, simulé à pas fixe (60 Hz) pendant le Play
- Corps **Statique**, **Dynamique** (avec sa masse) ou **Personnage**, choisis dans l'Inspecteur
- Formes **Boîte** ou **Sphère**, ajustées automatiquement au mesh et à son échelle
- **Personnage** : capsule debout déduite du modèle, déplacée par le script, qui monte les pentes et les marches et reste au sol
- **Terrain solide** en Play (heightfield), sans configuration
- **Lancer de rayon** depuis Lua : distance, point, normale et objet touché
- Formes physiques affichées en **fil de fer** dans l'éditeur (vert : dynamique, bleu : statique, violet : personnage, orange : ignoré)

### Caméra de jeu

- Modes **troisième personne**, **première personne** et **vue de dessus**, ou caméra de l'éditeur
- Cible, distance, hauteur et inclinaison réglables dans le panneau Caméra, pilotables depuis Lua
- **Bras à ressort** : un obstacle entre la cible et la caméra la ramène devant lui
- À la première personne, le corps du personnage est caché mais garde son ombre
- Souris capturée pendant le Play pour regarder autour (`Tab` la libère), plus les actions `look_*` (flèches, stick droit)
- **Sensibilité** de la souris et vitesse du stick réglables, **axe vertical inversable**, depuis le panneau Caméra ou depuis Lua (pour un menu d'options en jeu)

### Matériaux

- **Assets partagés et réutilisables** : un matériau défini une fois, assignable à plusieurs objets
- **8 cartes PBR** par matériau : couleur de base, normale, rugosité, métallique, occlusion ambiante, hauteur (parallax), émissif, opacité
- Facteurs réglables en direct : teinte, opacité, métallique, rugosité, forces d'occlusion et de normale, couleur et intensité d'émission, amplitude du relief, répétition des UV
- **Mode éditeur de matériaux** en plein écran, avec sphère de prévisualisation sur l'environnement HDR

### Terrain

- Heightfield entièrement paramétrable (taille monde et résolution de grille)
- Géométrie en mémoire vidéo dédiée, mise à jour par transfert — les hautes résolutions restent fluides
- Grille allégée pour la passe d'ombre (facteur réglable), invisible à l'œil et bien moins coûteuse
- Sculpt au pinceau : monter/descendre, lisser, aplanir
- Génération procédurale par bruit de Perlin / FBM, cohérente quelle que soit la résolution
- Import de heightmap depuis une image (8 et 16 bits)
- **4 couches de matériaux PBR** mélangées automatiquement selon l'altitude et la pente, avec largeur de fondu réglable
- Transformable comme un objet ; le sculpt suit la transformation

### Éditeur

- Interface ImGui dockable : Hiérarchie, Inspecteur, Éclairage, Terrain, Matériaux, Caméra, Audio, Contrôles du jeu, Animation, Timeline, Machine à états, Prefabs, Console de script, Aide Lua
- Quatre modes : **Scène**, **Éditeur de matériaux**, **Éditeur d'animation** et **Éditeur de scripts**
- **Bibliothèque de primitives de blockout** disponible au démarrage : cube, sphère, cylindre, cône, pyramide, rampe, plan, et une **capsule** de personnage (2 m de haut, 0,5 m de rayon, pieds à l'origine)
- **Menu Ajouter** : objet vide, source sonore, primitives, modèles déjà importés et import d'un modèle ; tout ajout arrive au centre de la vue, sélectionné, et s'annule avec `Ctrl+Z`
- **Objets vides** (comme l'Empty de Blender) : un repère sans forme, pour un son, un point d'apparition, une cible de caméra ou un parent ; affichés dans la vue par une **icône** cliquable, choisie dans l'Inspecteur (pack Kenney ou ses propres PNG)
- **Hiérarchie en arbre** avec parentage par glisser-déposer ; la position monde est conservée au reparentage (comportement Blender)
- **Sélection multiple** (Ctrl+clic, Maj+clic) et **duplication** de la sélection avec ses descendants
- Caméra style Blender : orbite, panoramique, zoom, centrage sur la sélection, plus un vol libre (`Tab`, ou en tenant un bouton de souris)
- **Page Paramètres** en plein écran, rangée en rubriques, avec **tous les réglages enregistrés** dans `preferences.txt`, y compris les panneaux ouverts (voir [Paramètres](#paramètres))
- **Gestes de souris réglables** : tourner, déplacer, zoomer et voler, chacun sur le bouton et les `Ctrl` / `Maj` / `Alt` de son choix, avec leurs vitesses ; **mode pavé tactile** et émulation d'une souris à trois boutons (`Alt` + clic gauche) pour les portables
- **Raccourcis de l'éditeur réassignables**, avec des **préréglages** qui reprennent d'un coup les habitudes de **Blender**, **Maya**, **Unity**, **Unreal Engine** ou **Godot** ; les raccourcis retenus par leur lettre suivent la disposition du clavier (AZERTY compris)
- **Choix de la carte graphique**, avec un bouton pour redémarrer le moteur et l'appliquer (utile sur un portable à deux GPU)
- **Agrandir en Play** : les panneaux de l'éditeur, la grille et les collisions se cachent, il ne reste que le jeu et son HUD
- Plans de coupe (near/far), vitesse de vol et rayon d'ombre réglables
- Gizmos de manipulation (translation / rotation / échelle) avec alignement et repère **Global / Local** ; rotation interne en quaternions
- Gizmo du soleil orientable, widget d'axes du monde, grille de repère paramétrable
- **Thèmes personnalisables** : sept fournis (dont Blender, Unity, Unreal Engine et Contraste élevé), réglables en direct, et les siens dans un simple fichier texte à partager (voir [Thèmes](#thèmes))
- **Couleurs de l'éditeur adaptées aux daltoniens** (axes, collisions, sons, sélection) et verrouillage de la disposition des panneaux
- **Interface modifiable** : une disposition par défaut est fournie (`assets/editor_layout.ini`), chaque panneau se déplace par son onglet une fois l'interface déverrouillée (Paramètres → Apparence)
- Compteur FPS, profileur et axes du monde placés **dans la vue 3D**, jamais sous un panneau
- **Annuler / Rétablir** global (ajouts et suppressions d'objets, leurs réglages d'animation, terrain, relief, matériaux, éclairage, machines à états, contrôles du jeu)
- Objets nommables, avec un **identifiant unique et stable** (affiché dans l'Inspecteur, conservé à l'enregistrement et à l'annulation)
- Interface **multilingue** (français / anglais), extensible par un fichier texte et une ligne de code

### Gameplay

- Mode **Play / Stop** avec restauration de l'état d'édition
- **Scripting Lua** : un script de scène et un script par objet, chacun dans son propre état Lua
- API `Engine` : transformations, actions de jeu, physique, caméra, création et destruction d'objets, machine à états d'animation, HUD et son (voir [Scripting](#scripting) et la liste complète dans [docs/API_LUA.md](docs/API_LUA.md))
- **Éditeur de scripts** intégré : arborescence du dossier `code/`, onglets, coloration Lua, **autocomplétion** et explication des fonctions `Engine`, **erreurs signalées sur la ligne**, **scripts modèles**, recherche et remplacement, enregistrement automatique en option (voir [Éditeur de scripts](#éditeur-de-scripts))
- **Aide Lua** dans l'éditeur : toutes les fonctions par catégorie, avec une recherche et des exemples à copier
- **Prefabs** : un objet enregistré comme modèle réutilisable, à placer dans l'éditeur ou à faire apparaître en jeu avec `Engine.spawn` (voir [Prefabs](#prefabs))
- Les objets créés ou détruits pendant le Play reviennent à leur état d'édition au Stop
- Erreurs explicites dans la Console : paramètre ou action inconnus signalés avec le numéro de ligne ; un clic ouvre le script au bon endroit
- **Recharger** un script modifié sans arrêter le Play
- Callbacks `start`, `update(dt)` et `onNotify(name, objectIndex)`
- **Pause et ralenti** : une échelle de temps (`Engine.setTimeScale`) qui ralentit ou fige la physique, les animations et le `dt` des scripts
- **Fin du jeu** depuis un script (`Engine.quit`), qui revient à l'éditeur dans le moteur

### HUD et menus

- Dessin en mode immédiat depuis Lua : **textes**, **rectangles** (barres de vie, fonds) et **images**, redessinés à chaque image, dans l'ordre des appels
- Un **écran virtuel de 1920 × 1080** adapté à la taille de la fenêtre : le HUD garde sa disposition quelle que soit la résolution
- **Boutons** cliquables à la souris, et navigables au clavier (flèches, Entrée) et à la manette (croix, stick gauche, A) sans code supplémentaire
- De quoi faire un écran titre, un menu pause ou un écran de fin (voir [HUD et menus](#hud-et-menus-1))

### Son

- Bibliothèque **miniaudio** : WAV, MP3, FLAC et OGG
- **Effets sonores** joués d'un appel, avec volume et hauteur (vitesse de lecture) ; plusieurs peuvent se superposer
- **Son 3D** : un son posé dans le monde ou accroché à un objet baisse avec la distance (distances réglables par son) et change de hauteur en mouvement (**effet Doppler**) ; on entend depuis la caméra ou depuis la tête du personnage suivi
- **Sources sonores** réglées dans l'Inspecteur (en boucle, lancées au Play ou par un script), avec écoute dans l'éditeur et sphères de portée dans la vue ; **Ajouter → Source sonore** en pose une seule, sous forme d'objet vide
- **Musique** lue en continu depuis le disque (pas de gros fichier en mémoire), avec **fondu enchaîné** d'un morceau à l'autre
- Trois **volumes** qui se multiplient : général, musique et effets, réglables depuis Lua et remis à 1 au Stop
- Les sons suivent la **pause et le ralenti** du jeu (réglable dans le panneau Audio), sauf les sons d'interface

### Import / export

- **Export de la scène en glTF** (`.gltf`, géométrie et textures embarquées) depuis le menu Fichier

### Performances

- **Cache de géométrie** au format binaire `.emesh` : un modèle importé une fois se recharge sans repasser par Assimp (de l'ordre de cinq fois plus rapide)
- **Cache de textures** partagé : un même fichier utilisé par cinquante sous-meshes n'est chargé et stocké qu'une seule fois
- Cache d'import global dans `~/.cache/CDGameEngine/`, jetable à tout moment (`rm -rf`)
- Compilation **optimisée par défaut** (RelWithDebInfo) et validation Vulkan désactivée hors débogage : environ sept fois plus d'images par seconde qu'en Debug
- **Profileur d'image** (**Paramètres → Affichage → Profileur**) : temps passé dans les entrées, les scripts, la physique, l'enregistrement des commandes, l'interface et l'attente du GPU
- Physique dimensionnée pour plusieurs milliers d'objets (65 536 corps)

### Projets

- Une sauvegarde = un **dossier de projet** créé à l'emplacement et au nom de votre choix
- Projet autonome : modèles, textures, matériaux et animations copiés dedans, chemins relatifs dans le `scene.json`
- Le relief du terrain est stocké à part en binaire (`terrain.bin`)
- Machines à états dans `assets/anims/*.animsm`, prefabs dans `assets/prefabs/*.prefab` et actions de jeu dans `input.json`, en JSON lisible
- Enregistrement atomique (fichier temporaire puis renommage) : un plantage pendant la sauvegarde ne laisse jamais de fichier à moitié écrit
- Ouverture directe d'un projet en argument de ligne de commande
- **Projets récents** dans la fenêtre de démarrage et dans le menu Fichier, avec une option pour rouvrir le dernier au lancement
- **Un fichier manquant ne fait rien perdre** : un objet dont le modèle est introuvable reste dans la scène, signalé en rouge, et une texture, un ciel, une animation ou ses notifies absents sont gardés aussi ; tout revient quand le fichier est remis à sa place, ou avec le bouton **Choisir le fichier…** de l'Inspecteur s'il a été déplacé ou renommé
- Un `scene.json` illisible laisse le projet en cours ouvert, avec un message
- Enregistrer ou ouvrir un projet pendant le Play arrête d'abord le jeu : c'est la scène d'origine qui est enregistrée
- Ouvrir ou créer un autre projet demande d'abord s'il faut enregistrer ; **Enregistrer sous** copie tout le projet, scripts et sons compris

## Prérequis

### Dépendances système

Sur **Arch Linux** :

```bash
sudo pacman -S --needed base-devel cmake git assimp lua vulkan-icd-loader vulkan-intel nvidia-utils
```

Détail :

- `base-devel`, `cmake`, `git` — outils de compilation (`git` est **indispensable** : voir plus bas)
- `assimp` — chargeur de modèles 3D
- `lua` — moteur de script
- `vulkan-icd-loader` — loader Vulkan
- `vulkan-intel`, `nvidia-utils` — pilotes GPU (adapter selon la carte : `vulkan-radeon` pour AMD, etc.)

Recommandé pour le développement : `vulkan-validation-layers`, qui signale les erreurs Vulkan dans le terminal. Elles ne sont actives qu'avec `CDGE_VALIDATION=1` (voir plus bas) ou dans un build Debug.

Il faut aussi le **SDK Vulkan** (headers + `glslc` pour compiler les shaders) : soit le SDK officiel installé à la main avec son environnement sourcé, soit `sudo pacman -S --needed vulkan-headers shaderc`.

Optionnel : `clang`, pour le script d'analyse des avertissements (voir plus bas).

### Dépendances gérées automatiquement (rien à installer)

- **GLFW**, **GLM**, **Jolt Physics** et **miniaudio** sont téléchargés et compilés par CMake (via `FetchContent`) — c'est pour ça que `git` est requis. La toute première configuration prend donc un peu plus de temps.
- **ImGui** (branche docking), **ImGuizmo**, **ImGuiFileDialog**, **ImGuiColorTextEdit** (la version de Johan A. Goossens) et **stb_image** sont embarqués dans `engine/third_party/`.

## Compilation et lancement

### Méthode rapide

```bash
./run.sh                      # compile les shaders, construit, lance
./run.sh ~/Desktop/MonNiveau  # ... et ouvre directement un projet
```

Le script configure CMake s'il n'existe pas encore de dossier `build/`, compile automatiquement **tous** les shaders du dossier `shaders/`, journalise la sortie dans `logs/` (un fichier horodaté par lancement) et s'arrête en affichant l'erreur si quelque chose échoue. Lancé par double-clic, il s'ouvre de lui-même dans un terminal.

### Méthode manuelle

**1. Compiler les shaders en SPIR-V** — CMake ne le fait pas :

```bash
cd shaders
for f in *.vert *.frag; do
    case "$f" in
        shader.vert) glslc "$f" -o vert.spv ;;
        shader.frag) glslc "$f" -o frag.spv ;;
        *)           glslc "$f" -o "${f%.*}_${f##*.}.spv" ;;
    esac
done
cd ..
```

> À refaire à chaque modification d'un shader. Un oubli = les changements n'apparaissent pas.

**2. Construire et lancer :**

```bash
cmake -S . -B build
cmake --build build
./build/bin/game            # ou : ./build/bin/game ~/Desktop/MonNiveau
```

> Après une réinstallation système, un renommage du dossier ou un clonage du dépôt, supprimer d'abord un éventuel ancien dossier de build : `rm -rf build`. CMake y mémorise des chemins absolus.

Les grosses bibliothèques (Vulkan, GLM, ImGui, bibliothèque standard) passent par un **en-tête précompilé**, `engine/src/pch.hpp`. On n'y met jamais d'en-tête du moteur : le modifier recompilerait tout.

### Options de lancement

| Variable | Effet |
|---|---|
| `CDGE_VALIDATION=1 ./run.sh` | Active les couches de validation Vulkan : chaque erreur d'utilisation de Vulkan est signalée dans le terminal. Plus lent, à réserver au débogage |
| `CDGE_GPU="RX 7700" ./run.sh` | Force une carte graphique pour ce lancement (un morceau de son nom suffit, sans tenir compte des majuscules). Prioritaire sur le choix des Paramètres |

Les cartes détectées sont listées au démarrage, après `GPU trouves :`. Le plus simple reste **Paramètres → Graphismes → Carte graphique**, qui mémorise le choix.

Le build par défaut est optimisé (RelWithDebInfo) tout en gardant les noms de fonctions pour les plantages : `gdb -batch -ex run -ex bt ./build/bin/game` affiche la fonction et la ligne en cause. Pour un vrai build Debug, dans un dossier séparé :

```bash
cmake -S . -B build-debug -DCMAKE_BUILD_TYPE=Debug
cmake --build build-debug
```

Sur un PC portable hybride, choisir le GPU dédié dans les Paramètres (ou `prime-run ./build/bin/game` pour une carte NVIDIA). Le GPU intégré fonctionne, mais l'image doit alors être recopiée vers l'écran relié à l'autre carte, ce qui peut la ralentir fortement et provoquer des défauts d'affichage.

### Tests automatiques

```bash
./run.sh --test
```

Le moteur s'ouvre, joue une série de scénarios dans un dossier temporaire (enregistrer et rouvrir un projet, fichiers manquants, annuler, prefabs, thèmes, projets récents…), affiche ce qui a réussi ou raté, puis se ferme. Ni les projets ni les préférences ne sont touchés. À lancer avant un commit qui touche aux projets ou au chargement. L'interface, elle, se vérifie toujours à la main.

Les scénarios sont dans `engine/src/core/ApplicationTests.cpp`, et les fichiers dont ils ont besoin dans `tests/`.

### Analyse avec Clang

```bash
./clang-warning.sh          # recompile tout avec Clang et résume les avertissements
./clang-warning.sh --quick  # ne recompile que ce qui a changé
```

Clang repère des choses que GCC ignore, comme les membres de classe jamais utilisés. Le build vit dans `build-clang/`, jetable, et n'affecte pas `./run.sh`.

## Premiers pas

Au lancement, une fenêtre demande de **créer ou ouvrir un projet** : les scripts et la sauvegarde en dépendent. Les dix derniers projets ouverts y sont listés, un clic suffit ; un projet dont le dossier est introuvable reste en gris, et peut être retiré de la liste. Un nouveau projet crée l'arborescence suivante :

```
MonNiveau/
├── assets/
│   ├── models/       # géométrie cuite en .emesh
│   ├── textures/
│   ├── materiaux/
│   ├── anims/        # fichiers d'animation et machines à états (.animsm)
│   ├── sons/         # effets et musiques
│   └── prefabs/      # modèles d'objets réutilisables (.prefab)
├── code/
│   └── main.lua      # script de scène (start / update)
├── scene.json
├── input.json        # actions de jeu
└── terrain.bin       # relief du terrain
```

## Contrôles

Les touches de l'éditeur ci-dessous sont celles du préréglage **Moteur**. Elles sont **réassignables** dans **Paramètres → Contrôles**, au clavier comme à la manette, et les gestes de souris dans **Paramètres → Navigation**. Un **préréglage** change tout d'un coup (voir [Préréglages](#préréglages)). Celles du jeu se règlent à part, dans **Contrôles du jeu** (voir [Contrôles du jeu](#contrôles-du-jeu)).

### Navigation

| Action | Commande |
|---|---|
| Tourner autour | Clic molette (ou clic droit) + souris |
| Déplacer (panoramique) | `Maj` + clic molette + souris |
| Zoomer | Molette, ou `Ctrl` + clic molette glissé |
| Centrer sur la sélection | `F` ou `.` du pavé numérique |
| Voler (caméra libre) | `Tab` pour entrer et sortir |
| Se déplacer en vol | `Z` `Q` `S` `D` (par leur place : `W` `A` `S` `D` en QWERTY), `Espace` / `Maj` pour monter / descendre |
| Aller plus vite en vol | `Ctrl` |
| Sans souris à trois boutons | `Alt` + clic gauche remplace le clic molette (`Alt` + `Ctrl` + clic gauche glissé : zoom) |

Chaque geste (tourner, déplacer, zoomer, **voler en tenant un bouton**) se règle dans **Paramètres → Navigation** : un bouton de souris, avec exactement les `Ctrl` / `Maj` / `Alt` cochés. Le vol au geste fonctionne comme dans Unity ou Unreal : tant que le bouton est tenu dans la vue, on vole avec `Z` `Q` `S` `D` ; au relâchement, la souris revient où elle était. Le **mode pavé tactile** fait orbiter la vue au défilement à deux doigts (`Maj` : panoramique, `Ctrl` ou pincement : zoom).

### Édition

| Action | Commande |
|---|---|
| Ajouter un objet | Menu **Ajouter** |
| Sélectionner dans la vue | Clic sur l'objet, ou sur l'icône d'un objet vide ; `Ctrl` + clic pour ajouter à la sélection |
| Translation / Rotation / Échelle | `W` / `E` / `R` (par leur place : `Z` / `E` / `R` en AZERTY) |
| Basculer Global / Local | `X` |
| Aligner pendant la manipulation | Maintenir `Maj` |
| Ajouter à la sélection | `Ctrl` + clic dans la Hiérarchie |
| Sélectionner une plage | `Maj` + clic dans la Hiérarchie |
| Dupliquer la sélection | `Ctrl+D` |
| Supprimer la sélection | `Suppr` |
| Parenter un objet | Le glisser sur un autre dans la Hiérarchie |
| Détacher un objet | Le glisser dans la zone vide en bas de la Hiérarchie |
| Tout désélectionner | `Échap` |
| Annuler / Rétablir | `Ctrl+Z` / `Ctrl+Y` |
| Saisir une valeur dans un curseur | `Ctrl` + clic |
| Quitter | Menu **Fichier**, ou la croix de la fenêtre |

Les raccourcis se reconnaissent par leur **lettre** : `Ctrl+Z` est la touche marquée Z, sur un clavier AZERTY comme QWERTY. Seuls les outils `W` / `E` / `R` et le déplacement en vol suivent la **place** des touches, pour rester sous la main. Pendant un vol, les raccourcis d'édition sont coupés.

### Préréglages

La liste **Préréglage**, dans **Paramètres → Contrôles** et **Paramètres → Navigation**, reprend les habitudes d'un autre logiciel : touches du clavier et gestes de souris. La manette et les vitesses ne changent pas. Modifier ensuite une touche affiche **Personnalisé**.

| Préréglage | Outils | Dupliquer | Supprimer | Souris |
|---|---|---|---|---|
| Moteur | `W` / `E` / `R` | `Ctrl+D` | `Suppr` | Clic molette pour tourner, `Maj` / `Ctrl` + clic molette pour déplacer / zoomer |
| Blender | `G` / `R` / `S` | `Maj+D` | `X` ou `Suppr` | Comme le Moteur |
| Maya | `W` / `E` / `R` | `Ctrl+D` | `Suppr` | `Alt` + clic gauche / molette / droit pour tourner / déplacer / zoomer |
| Unity | `W` / `E` / `R` | `Ctrl+D` | `Suppr` | `Alt` + clic gauche / droit pour tourner / zoomer, clic molette pour déplacer, vol au clic droit |
| Unreal Engine | `W` / `E` / `R` | `Ctrl+W` | `Suppr` | Comme Unity |
| Godot | `W` / `E` / `R` | `Ctrl+D` | `Suppr` | Comme le Moteur, plus le vol au clic droit |

Avec Unity, Unreal Engine et Godot, `E` monte et `A` descend pendant le vol (leurs `E` / `Q`, par la place). Sous Linux, le bureau peut réserver `Alt` + glisser au déplacement des fenêtres : à désactiver dans ses réglages pour utiliser Maya, Unity ou Unreal Engine.

### Timeline d'animation

| Action | Commande |
|---|---|
| Positionner la tête de lecture | Clic gauche dans la piste |
| Poser un notify | Clic droit dans la piste (avec le nom saisi dans *Notify name*) |
| Déplacer un notify | Le glisser |
| Régler ou supprimer un notify | Le sélectionner, puis *Notify time* / *Delete notify* |

### Sculpt du terrain

Cocher *Activer le sculpt* dans le panneau Terrain, puis : **clic gauche** pour lever la matière, **clic droit** pour creuser (mode Monter/Descendre), **molette** pour le rayon du pinceau.

## Paramètres

Le bouton **Paramètres**, à droite de la barre de menus, ouvre une page qui recouvre tout l'éditeur. **Fermer**, `Échap` ou un nouveau clic sur le bouton la referment. Tant qu'elle est ouverte, les raccourcis et la caméra de l'éditeur sont coupés. Elle n'est pas disponible pendant le Play.

| Rubrique | Contenu |
|---|---|
| Général | Langue, Agrandir en Play, rouvrir le dernier projet au lancement |
| Navigation | Orbite autour de la sélection, mode pavé tactile, préréglage, gestes de souris (tourner, déplacer, zoomer, voler), souris à trois boutons émulée, vitesses de la caméra, plans de coupe, vitesse de vol |
| Contrôles | Préréglage, touches et boutons de manette de l'éditeur |
| Affichage | Grille de repère, axes du monde, gizmo du soleil, compteur FPS, profileur, collisions |
| Graphismes | Carte graphique (avec redémarrage), VSync et plafond d'images, filtrage anisotrope, rayon de la zone d'ombre |
| Édition | Pas d'alignement en translation, rotation et échelle, enregistrement automatique des scripts |
| Apparence | Thème et ses réglages (voir [Thèmes](#thèmes)), couleurs de l'éditeur (standard ou adaptées aux daltoniens), verrouillage des panneaux |

Tout est enregistré dans `preferences.txt`, dans le dossier d'où le moteur est lancé, quand on referme la page et quand on quitte. Le fichier garde aussi la liste des panneaux ouverts (menu **Fenêtres**). C'est un fichier texte lisible, une ligne `clé=valeur` par réglage ; une valeur absente ou illisible reprend sa valeur par défaut. Les réglages qui appartiennent à la scène (exposition, lumière, caméra de jeu) restent enregistrés avec le projet, dans `scene.json`.

### Thèmes

**Paramètres → Apparence** propose sept thèmes : Sombre, Clair, Classique, Blender, Unity, Unreal Engine et Contraste élevé. Ceux qui portent le nom d'un logiciel s'en inspirent, sans en être une copie exacte.

Quatre couleurs (fond, panneaux, texte, accent) et trois curseurs (opacité, arrondi, espacement) suffisent à régler un thème : toutes les autres couleurs en sont calculées, et le résultat se voit tout de suite. **Couleurs détaillées** permet d'en choisir une à la main (boutons, onglets, champs, bordures…) ; les autres restent en **auto**.

Un thème fourni ne change jamais : modifier un réglage crée une copie, **Personnalisé**. Un thème à soi peut être dupliqué, renommé ou supprimé.

Chaque thème personnel est un fichier texte dans `themes/`, enregistré dès que la souris est relâchée. Pour en partager un, il suffit de donner le fichier ; pour en installer un, de le poser dans ce dossier.

```
background=08080d
panel=12121a
text=8ff4ff
accent=c4002f
opacity=0.8
rounding=0
spacing=8
color.CheckMark=fcee0a
```

Les lignes `color.` sont les couleurs choisies à la main, sous leur nom dans ImGui. Une ligne incomprise est ignorée, et une valeur absente est remplacée par celle du thème Blender.

## Matériaux

Le mode **Éditeur de matériaux** (barre de menus) affiche une sphère de prévisualisation sur l'environnement HDR. On y crée un matériau, on lui charge ses cartes, on règle ses facteurs, et on coche les objets auxquels l'appliquer.

Les textures doivent être **tileables** — [ambientCG](https://ambientcg.com) et [Poly Haven](https://polyhaven.com) en proposent de bonnes gratuitement. Dans une archive ambientCG, le fichier `_Color` correspond à la couleur de base, `_NormalGL` à la normale, `_Roughness` à la rugosité et `_AmbientOcclusion` à l'occlusion.

Pour l'environnement, il faut une image **équirectangulaire** ; privilégier un `.hdr` en 1K ou 2K (en flottant, chaque pixel pèse 16 octets, donc un 8K occuperait plus de 500 Mo de mémoire vidéo).

## Animation

Le mode **Éditeur d'animation** isole le personnage sélectionné et affiche sa timeline.

1. Sélectionner un objet **doté d'un squelette** en mode Scène, puis basculer dans l'éditeur d'animation.
2. **Charger une animation** depuis le panneau Animation.
3. Choisir le clip dans la liste, puis contrôler la lecture depuis la timeline. Un clic dans la piste positionne la tête de lecture image par image. La durée du fondu entre deux clips se règle avec *Blend time*.

Les animations gratuites de [Mixamo](https://www.mixamo.com) fonctionnent directement. Exporter en **FBX Binary**, 30 images par seconde, sans réduction de clés ; choisir *With Skin* pour le personnage et *Without Skin* pour les animations suivantes. Cocher *In Place* tant que le moteur ne gère pas le déplacement issu de l'animation.

Le personnage et ses animations doivent partager la même nomenclature d'os : le moteur associe les canaux **par nom**, sans retargeting.

### Notifies

Un notify est un événement nommé placé à un instant précis d'un clip : un pas, un coup qui touche, le début d'une fenêtre d'invincibilité… En mode Play, chaque notify franchi par la lecture appelle `onNotify` dans le script de l'objet **et** dans le script de scène, qui reçoit ainsi les notifies de tous les objets. Les notifies sont enregistrés avec le clip dans le projet.

### Machine à états

La machine à états décide quel clip jouer ; le script se contente de lui fournir des paramètres. Le gameplay reste dans le code, la chorégraphie devient de la donnée.

- Un **état** désigne un clip par son nom, avec sa vitesse et son mode boucle.
- Une **transition** relie deux états (ou part de n'importe quel état) avec une durée de fondu. Elle se déclenche quand **toutes** ses conditions sont vraies, éventuellement seulement à la fin du clip en cours.
- Un **paramètre** est un booléen, un flottant ou un trigger (un booléen remis à faux après usage).

Une machine est un **asset partagé**, comme un matériau : plusieurs personnages peuvent l'utiliser, et la modifier les met tous à jour. Chacun garde son propre état courant et ses propres valeurs de paramètres. `Ctrl+D` sur un personnage donne une copie qui partage sa machine.

Pour en créer une : en mode Éditeur d'animation, sélectionner le personnage, puis dans le panneau **Machine à états**, cliquer sur **Nouveau**. On y ajoute ensuite :

1. les **paramètres** que le script pilotera (`speed` en Float, par exemple) ;
2. les **états**, chacun avec son clip, choisi dans la liste des clips du personnage ; le bouton radio désigne l'état d'entrée ;
3. les **transitions** et leurs conditions. Elles sont testées **de haut en bas** et la première valide l'emporte : les flèches ↑ ↓ règlent leur priorité.

La machine n'avance qu'en mode Play ; l'état courant s'y allume en vert. Un clip introuvable ou une condition dont le paramètre a été supprimé s'affichent en rouge. Une condition orpheline est toujours **fausse** : la transition est bloquée plutôt que déclenchée par erreur.

Chaque machine est enregistrée dans `assets/anims/<nom>.animsm`, un JSON lisible où états et paramètres sont désignés par leur nom. Une machine supprimée ou renommée ne voit son ancien fichier effacé qu'au prochain enregistrement.

## Contrôles du jeu

Le panneau **Fenêtres → Contrôles du jeu** définit les actions que les scripts utilisent. Un nouveau projet reçoit `move_forward`, `move_backward`, `move_left`, `move_right`, `jump`, `sprint`, `interact`, `attack`, `pause` et les quatre actions `look_*` de la caméra, mais ce ne sont que des valeurs de départ : on peut en ajouter, les renommer ou les supprimer librement.

Chaque action accepte une touche, une seconde touche, un bouton de manette et un stick ou une gâchette. **Clic** sur une liaison pour l'assigner, **clic droit** pour l'effacer. Les touches désignent une **position** sur le clavier : la touche `W` par défaut est le `Z` d'un clavier AZERTY.

Une action peut aussi demander une **combinaison** : une touche ou un bouton à maintenir en plus de l'entrée principale. Les **séquences**, définies dans le même panneau, enchaînent plusieurs étapes dans un délai réglable (0,35 s par défaut) ; le script les teste avec `Engine.wasSequenceDone("nom")`.

Le script n'utilise que le **nom** de l'action, si bien qu'il fonctionne au clavier comme à la manette sans modification. Renommer une action impose donc de mettre à jour les scripts qui l'utilisent ; un nom inconnu est signalé dans la Console.

Les actions sont enregistrées dans `input.json`. `Échap` sert à annuler une assignation et ne peut donc pas être capturé : il est déjà affecté à `pause` par défaut.

## Physique

Dans l'Inspecteur, la rubrique **Physique** donne un corps à l'objet :

| Type | Comportement |
|---|---|
| Aucun | Décor sans collision (par défaut) |
| Statique | Solide, ne bouge jamais : sol, murs, rochers |
| Dynamique | Tombe, roule et entre en collision ; sa **masse** se règle en kg |
| Personnage | Capsule debout, déplacée par le script avec `Engine.move` et `Engine.jump` |

Les corps statiques et dynamiques ont une **forme** : **Boîte** ou **Sphère**. Les deux s'ajustent au mesh et à l'échelle de l'objet ; une sphère prend la plus grande dimension comme rayon. La capsule d'un personnage est déduite de son modèle.

Le terrain devient solide au Play. Les objets **enfants** n'ont pas encore de physique : ils sont signalés en orange et ignorés. Les formes s'affichent en fil de fer, ce qui se désactive dans **Paramètres → Affichage → Afficher les collisions**.

## Caméra de jeu

La rubrique **Caméra de jeu** du panneau Caméra choisit ce que voit le joueur pendant le Play :

- **Caméra de l'éditeur** : rien ne change, pratique pour observer une scène ;
- **Troisième personne** : la caméra suit la cible à la distance et à la hauteur choisies ;
- **Première personne** : la caméra est dans les yeux de la cible, dont le corps est caché ;
- **Vue de dessus** : angle fixe, la caméra suit la cible de haut.

Sans cible, la caméra de l'éditeur reste active. La souris tourne la caméra et `Tab` la libère pour accéder à l'interface ; les actions `look_left`, `look_right`, `look_up` et `look_down` font de même au clavier et au stick droit. Pour déplacer un personnage par rapport à ce que voit le joueur, le script lit l'orientation de la caméra avec `Engine.getCameraYaw()`. Les réglages modifiés par un script pendant le Play sont rétablis au Stop.

La **sensibilité de la souris** (en degrés par pixel), la **vitesse du stick** (en degrés par seconde) et l'**inversion de l'axe vertical** se règlent dans la même rubrique et sont enregistrées avec la scène. Un menu d'options en jeu peut les changer avec `Engine.setCameraSensitivity` et `Engine.setCameraInvertY`.

## Prefabs

Un prefab est un objet enregistré comme modèle : une caisse, une balle, un ennemi, avec ses réglages, sa physique, sa machine à états et son script.

- **Créer** : sélectionner l'objet, puis **Créer un prefab** dans l'Inspecteur. Le projet est enregistré d'abord, et le prefab est écrit dans `assets/prefabs/<nom>.prefab`.
- **Placer** : double-clic sur son nom dans le panneau **Prefabs** ; il apparaît au centre de la vue.
- **Mettre à jour** : modifier un objet issu du prefab, puis **Mettre à jour le prefab** dans l'Inspecteur.
- **Supprimer** : clic droit sur son nom dans le panneau Prefabs. Les objets déjà placés restent dans la scène.
- **En jeu** : `Engine.spawn("Balle", x, y, z)` le fait apparaître avec son corps physique et son script. Son `start()` est appelé tout de suite, son `update(dt)` à partir de l'image suivante.

Pour l'instant, un objet placé est une **copie** : mettre à jour le prefab ne change pas les objets déjà dans la scène, et un prefab ne contient qu'un objet, sans ses enfants.

```lua
-- code/main.lua : une balle à chaque appui sur l'action "attack"
function update(dt)
    if Engine.wasActionPressed("attack") then
        Engine.spawn("Balle", 0, 0, 5)
    end
end
```

```lua
-- code/balle.lua, le script du prefab : part en avant et disparaît après 3 secondes
local life = 0

function start()
    Engine.setVelocity(self, 0, 8, 4)
end

function update(dt)
    life = life + dt
    if life > 3 then Engine.destroy(self) end
end
```

Chaque script a son propre état Lua : chaque balle a donc son propre compteur `life`. Attention à un `start()` qui ferait apparaître son propre prefab : il tournerait en boucle.

## HUD et menus

Le HUD se dessine depuis Lua, **à chaque image** : on ne crée pas d'éléments qui restent à l'écran, on redessine ce qu'on veut voir dans `update`. Un élément non redessiné disparaît. Les éléments s'empilent dans l'ordre des appels : le premier est derrière.

Les coordonnées sont celles d'un **écran virtuel de 1920 × 1080**, origine en haut à gauche, adapté à la taille réelle de la fenêtre. Les couleurs vont de 0 à 1. Les chemins d'images sont relatifs au dossier du projet.

```lua
-- code/main.lua : une barre de vie et un menu pause
local vie, enPause = 0.7, false

function update(dt)
    -- barre de vie : un fond sombre, puis la partie remplie
    Engine.hudRect(40, 40, 400, 28, 0.1, 0.1, 0.1, 0.8, 6)
    Engine.hudRect(40, 40, 400 * vie, 28, 0.85, 0.2, 0.2, 1, 6)
    Engine.hudText(50, 42, "Vie", 22)

    if Engine.wasActionPressed("pause") then
        enPause = not enPause
        Engine.setTimeScale(enPause and 0 or 1)     -- 0 : tout se fige
        Engine.setCursorVisible(enPause)            -- la souris pour cliquer
    end

    if enPause then
        Engine.hudRect(0, 0, 1920, 1080, 0, 0, 0, 0.6)
        Engine.hudText(960, 300, "Pause", 72, 1, 1, 1, 1, "center")
        if Engine.hudButton(810, 450, 300, 70, "Reprendre") then
            enPause = false
            Engine.setTimeScale(1)
            Engine.setCursorVisible(false)
        end
        if Engine.hudButton(810, 550, 300, 70, "Quitter") then Engine.quit() end
    end
end
```

Les boutons se choisissent à la souris, aux flèches haut / bas, à la croix ou au stick gauche, et se valident d'un clic, avec `Entrée` ou avec `A` (croix sur PlayStation). Le choix au clavier suit l'ordre des appels à `hudButton`. Le script n'a rien à faire de plus.

En pause (`setTimeScale(0)`), le `dt` des scripts vaut 0 mais `update` est toujours appelé : les menus et les actions de jeu continuent de fonctionner.

## Son

Les sons se jouent depuis Lua avec un chemin relatif au dossier du projet, par exemple `assets/sons/saut.wav`. Le moteur lit le **WAV**, le **MP3**, le **FLAC** et l'**OGG**.

```lua
function start()
    Engine.playMusic("assets/sons/theme.ogg", 0.6)      -- volume 0.6, fondu d'une seconde
end

function update(dt)
    if Engine.wasActionPressed("jump") then
        -- hauteur un peu variée à chaque saut
        Engine.playSound("assets/sons/saut.wav", { pitch = 0.9 + math.random() * 0.2 })
    end
end
```

- Un **effet** (`playSound`) est chargé en entier puis joué ; plusieurs peuvent se superposer. Ses réglages passent par une table d'options, toutes facultatives : `volume`, `pitch` (la hauteur : 1 est la vitesse normale, 2 une octave au-dessus et plus rapide) et `ui`.
- La **musique** (`playMusic`) est lue au fil de l'eau depuis le disque. Lancer un autre morceau fait un fondu enchaîné : l'ancien s'efface pendant que le nouveau monte.
- Les **volumes** `master`, `music` et `effects` se multiplient : `master` agit sur tout. Ils sont remis à 1 au Stop.
- Un fichier introuvable est signalé une seule fois dans la Console, sans arrêter le script.

### Son 3D

Un son peut avoir une **position** : il est alors plus fort près de l'oreille et plus faible au loin.

- `Engine.playSoundAt("chemin", x, y, z, [options])` pose un effet dans le monde, joué une fois (une explosion, un impact).
- `Engine.playSoundOn(i, "chemin", [options])` accroche un son à l'objet `i`, qu'il suit dans ses déplacements ; avec `loop = true`, il tourne jusqu'à `Engine.stopSound(numéro)`.
- `minDistance` (1 m par défaut) : jusqu'à cette distance, le son est à plein volume. `maxDistance` (50 m) : au-delà, il ne baisse plus.
- `doppler` : le son monte quand la source ou l'oreille s'approchent vite, et descend quand elles s'éloignent. 1 est réaliste, 0 le désactive (pour une musique), 2 l'exagère.

L'**oreille** est la caméra. Cocher **Écouter depuis la cible** dans le panneau Caméra (ou `Engine.setListenFromTarget(true)`) la place sur la tête du personnage suivi, ce qui convient mieux à une caméra à la troisième personne.

### Sources sonores

Sans écrire de script, l'Inspecteur donne une **source sonore** à un objet : **Choisir un son…**, puis le volume, la hauteur, les distances, le Doppler et trois cases : **Boucler**, **Jouer au démarrage** (sinon, un script la lance avec `Engine.playObjectSound(i)`) et **Son d'interface**. Par défaut, une source est une ambiance : en boucle et lancée au Play (un feu, une rivière, une machine).

- **Écouter** joue la source dans l'éditeur, avec ses réglages du moment.
- Deux **sphères** montrent sa portée dans la vue : la distance minimale et la distance maximale.
- **Ajouter → Source sonore…** pose une source seule : un objet vide, affiché avec une icône de haut-parleur, nommé comme le fichier choisi.

### Pause et ralenti

Avec `Engine.setTimeScale`, les **effets** sont mis en pause avec le jeu, puis reprennent là où ils en étaient ; au ralenti, ils jouent plus lentement et plus grave. Le panneau **Audio** règle ce comportement pour la scène : **Les effets suivent le temps du jeu** (coché par défaut) et **La musique suit le temps du jeu** (décoché : la musique continue dans le menu pause). Un son lancé avec `ui = true`, ou une source cochée **Son d'interface**, n'est jamais touché : c'est pour les sons des menus.

## Scripting

Chaque objet peut recevoir un script depuis l'Inspecteur, et **Modifier le script** l'ouvre dans l'[éditeur de scripts](#éditeur-de-scripts). Un script reçoit `self`, l'index de son objet (`-1` pour le script de scène), et peut définir trois fonctions, toutes facultatives :

```lua
function start()
    Engine.log("Objet " .. self .. " pret")
end

function update(dt)
    -- -1..1 : progressif au stick, tout-ou-rien au clavier
    local ix = Engine.getAxis("move_left", "move_right")
    local iy = Engine.getAxis("move_backward", "move_forward")

    -- relatif à la caméra : "avancer" va là où regarde le joueur
    local yaw = math.rad(Engine.getCameraYaw())
    local fx, fy = math.cos(yaw), math.sin(yaw)    -- devant
    local rx, ry = fy, -fx                         -- à droite
    local speed = 5
    Engine.move(self, (fx * iy + rx * ix) * speed, (fy * iy + ry * ix) * speed)   -- objet de type Personnage

    Engine.setFloat(self, "speed", math.sqrt(ix * ix + iy * iy) * speed)

    if Engine.wasActionPressed("jump") and Engine.isGrounded(self) then
        Engine.jump(self, 5)
        Engine.setTrigger(self, "jump")   -- la machine doit avoir un trigger "jump"
    end
end

function onNotify(name, objectIndex)
    if name == "hit" then
        Engine.log("Coup porte par l'objet " .. objectIndex)
    end
end
```

### Éditeur de scripts

Le mode **Éditeur de scripts** (barre de menus) réunit les scripts du projet, l'éditeur de texte, la Console de script et l'Aide Lua.

- **À gauche**, l'arborescence du dossier `code/`, sous-dossiers compris. Un clic ouvre le script dans un onglet. **Nouveau script** crée `code/<nom>.lua`, vide ou à partir d'un [modèle](#scripts-modèles) ; s'il n'y a pas de script de scène (`code/main.lua`), un bouton propose de le créer ; **Actualiser** relit le dossier après un ajout fait en dehors du moteur.
- **Au centre**, un onglet par fichier. Un `*` après le nom signale un script pas encore écrit sur le disque, une **pastille rouge** un script qui contient une erreur.

| Action | Commande |
|---|---|
| Enregistrer le script affiché | `Ctrl+S` |
| Annuler / Rétablir dans le texte | `Ctrl+Z` / `Ctrl+Y` |
| Rechercher et remplacer | `Ctrl+F` |
| Commenter ou décommenter les lignes | `Ctrl+/` (`Ctrl+!` en AZERTY) |
| Sélectionner aussi l'occurrence suivante du mot | `Ctrl+D` |
| Ouvrir la liste des propositions | `Ctrl+Espace` |
| Choisir une proposition | Flèches, puis `Tab` ou `Entrée` (`Échap` pour fermer) |

Dans ce mode, le clavier sert au texte : les raccourcis de la scène sont coupés.

Les scripts modifiés sont enregistrés au **Play**, en quittant le mode, avec **Fichier → Enregistrer** et au changement de projet. Fermer un onglet modifié demande s'il faut l'enregistrer, et la fenêtre **Quitter ?** liste les scripts concernés. L'option **Paramètres → Édition → Enregistrer les scripts automatiquement**, décochée par défaut, écrit le fichier une seconde après la dernière touche.

**Autocomplétion.** Taper `Engine.` ouvre la liste des fonctions avec leurs paramètres. Elle se réduit à chaque lettre, et la recherche marche aussi au milieu du nom : `sound` trouve `playSound`.

**Explication au survol.** Poser la souris sur une fonction `Engine` affiche ses paramètres, ce qu'elle renvoie, son explication et un exemple.

**Erreurs.** La syntaxe est vérifiée une demi-seconde après la dernière touche, sans lancer le script. La ligne passe en rouge, le début du bloc concerné en orange, et le message s'affiche sous le texte. Lua s'arrête à la première erreur : il peut en rester d'autres. Une erreur pendant le Play apparaît dans la Console de script ; un clic dessus ouvre le script à la bonne ligne.

**Modifier un script pendant le Play.** Le jeu garde l'ancienne version, et la barre de menus indique les scripts modifiés. **Recharger** relance seulement ceux-là : leurs variables repartent de zéro et `start` est rappelé, donc ce qu'il fait apparaître est créé une deuxième fois. Si le nouveau script a une faute de syntaxe, l'ancien continue de tourner. Sans recharger, le changement est pris en compte au prochain Play.

**Avec un autre éditeur** (VSCodium, Kate…). Un fichier modifié ailleurs est relu tout seul dans l'onglet ouvert. S'il a aussi été modifié dans le moteur, l'éditeur demande quelle version garder et n'écrit rien en attendant.

### Scripts modèles

**Nouveau script**, dans l'éditeur de scripts, et **Créer un script pour cet objet**, dans l'Inspecteur, proposent la même liste :

| Modèle | Ce qu'il fait |
|---|---|
| Script vide | `start` et `update` déjà écrits, rien dedans |
| Rotation | Fait tourner l'objet sur lui-même |
| Aller-retour | Fait aller et revenir l'objet entre deux points (plateforme, ennemi…) |

Le script créé est une copie : le modifier ne change pas le modèle. Les réglages (vitesse, distance, durée) sont en haut du fichier. **Rotation** et **Aller-retour** demandent un objet sans physique (Inspecteur → Physique : Aucune). Un script qui existe déjà n'est jamais écrasé.

Les modèles sont des fichiers `.lua` dans `templates/scripts/`, dans le dossier du moteur : un fichier ajouté là apparaît dans la liste, sous son nom de fichier.

### API `Engine`

La liste complète des 58 fonctions, avec leurs paramètres, ce qu'elles renvoient, une description et un exemple, est dans **[docs/API_LUA.md](docs/API_LUA.md)**. Elle est aussi consultable dans l'éditeur, avec une recherche : **Fenêtres → Aide Lua**, d'où l'on copie chaque exemple d'un clic.

Les fonctions sont rangées en catégories : **Objets** (recherche par nom, position, rotation, apparition et destruction), **Entrées** (actions de jeu, axes, séquences), **Animation** (paramètres de la machine à états), **Physique** (personnage, forces, lancer de rayon), **Caméra**, **HUD**, **Jeu** (pause, ralenti, souris, fin du jeu, valeurs partagées entre les scripts), **Son** et **Débogage**.

Ce fichier est généré par le moteur depuis la même liste que celle qui enregistre les fonctions dans Lua (bouton **Exporter vers docs/API_LUA.md** du panneau Aide Lua) : il ne se modifie pas à la main, et il ne peut pas oublier une fonction.

Les scripts sont relus à chaque **Play**. Un script en erreur est désactivé jusqu'au prochain Play, ou jusqu'à ce qu'on le corrige puis qu'on clique sur **Recharger**.

## Traductions

L'interface démarre en anglais ; **Paramètres → Général → Langue** charge `lang/fr.txt`. Le choix est mémorisé dans `preferences.txt`.

Le format est volontairement simple — une ligne `texte_anglais=traduction`, `#` pour un commentaire. La clé est le texte anglais exact, majuscules comprises ; un `=` qui en fait partie s'écrit `\=`. Une clé absente du fichier s'affiche telle quelle en anglais, jamais d'erreur.

Ajouter une langue demande deux choses : déposer son fichier `lang/xx.txt`, et ajouter une ligne à la liste `Lang::LANGUAGES` dans `engine/include/engine/core/Localization.hpp`, avec le nom de la langue écrit dans cette langue (« Español », « Deutsch »…). Après recompilation, elle apparaît dans la liste des Paramètres.

## Structure du projet

```
CDGameEngine/
├── engine/
│   ├── include/
│   ├── src/          # audio, core, physics, renderer, scene, script, ui
│   └── third_party/  # ImGui, ImGuizmo, ImGuiFileDialog, ImGuiColorTextEdit, stb_image
├── game/             # exécutable
├── shaders/          # sources GLSL + .spv générés
├── templates/        # scripts modèles
├── lang/             # fichiers de traduction
├── docs/             # API_LUA.md, généré par le moteur
├── tests/            # fichiers utilisés par ./run.sh --test
├── assets/           # primitives, textures de base et icônes de l'éditeur (pack Kenney)
├── run.sh
├── clang-warning.sh
└── CMakeLists.txt
```

## Feuille de route

1. **Lua**, la suite : d'autres scripts modèles (personnage, apparition d'objets, menu pause, porte, objet à ramasser, score)
2. **Niveaux et sauvegarde** : changer de scène en jeu, enregistrer la partie
3. **Export du jeu** : un exécutable autonome, sans l'éditeur, avec les versions **Windows** et **macOS**
4. **Prefabs liés** : instances mises à jour avec leur prefab, prefabs avec enfants
5. **Navigateur d'assets** : dossiers, groupes et onglets par type
6. **Lumières** ponctuelles et projecteurs, **végétation** et **peinture de texture** au pinceau sur le terrain, **effets** et particules
7. **Cinématiques**, puis une **fenêtre de démarrage** dédiée et, à plus long terme, les jeux 2D

Physique, plus tard : zones de déclenchement et événements de collision dans Lua, formes issues du mesh, matériaux physiques (rebond, friction), physique des objets enfants. Son, plus tard : les murs qui étouffent le son et la réverbération des pièces. Aussi : le déplacement issu de l'animation (root motion), les cascaded shadow maps pour les grands terrains, et une barre de chargement pour les gros projets.

## Licence

Copyright © 2026 Colin Duchamp et les contributeurs de CDGameEngine.

Le code du moteur est distribué sous **Mozilla Public License 2.0** (voir `LICENSE`) : on peut l'utiliser librement, y compris pour des jeux commerciaux fermés, mais toute modification des fichiers du moteur doit rester ouverte. Les bibliothèques embarquées ou téléchargées conservent leurs propres licences, toutes permissives (MIT, BSD, zlib…).
Les icônes de l'éditeur (`assets/icons/kenney_game-icons/`) viennent du pack « Game Icons » de Kenney (www.kenney.nl), sous licence CC0 (domaine public).

Les contributions sont acceptées sous la même licence, la MPL 2.0. Chaque contributeur garde les droits sur ce qu'il a écrit.

## Notes

- `build/`, `build-release/`, `build-clang/`, les `.spv`, `logs/`, `imgui.ini`, `preferences.txt` et `themes/` sont régénérables ou personnels : ils ne sont pas versionnés (voir `.gitignore`).
- GLFW, GLM, Jolt Physics et miniaudio étant récupérés par CMake, une connexion Internet est nécessaire à la première configuration.
- Les assets fournis avec un moteur doivent être librement redistribuables. Le contenu créé par Epic (mannequin d'Unreal, MetaHumans, Megascans) est licencié pour un usage avec Unreal Engine uniquement et n'a donc pas sa place ici.
- Le personnage de test venait de Mixamo et appartient à Adobe : il a été retiré du dépôt et remplacé par la **capsule** des primitives. On peut toujours importer un personnage Mixamo dans un projet, pour un usage personnel.

Ce README est rédigé avec l'aide d'une IA.