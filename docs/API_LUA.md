# API Lua : la table Engine

_Généré par CDGameEngine depuis la liste de l'API (panneau Aide Lua) : ne pas modifier à la main._

## Objets

### `Engine.count()` -> `n`

Nombre d'objets dans la scène. Un objet détruit garde sa place.

```lua
for i = 0, Engine.count() - 1 do Engine.log(i) end
```

### `Engine.find("name")` -> `i ou nil`

Index du premier objet qui porte ce nom (celui affiché dans la Hiérarchie).

```lua
local player = Engine.find("Player")
```

### `Engine.getPosition(i)` -> `x, y, z`

Position de l'objet i, en mètres.

```lua
local x, y, z = Engine.getPosition(self)
```

### `Engine.setPosition(i, x, y, z)`

Déplace l'objet i.

```lua
Engine.setPosition(self, 0, 0, 2)
```

### `Engine.getRotation(i)` -> `x, y, z`

Rotation de l'objet i, en degrés (angles d'Euler).

```lua
local rx, ry, rz = Engine.getRotation(self)
```

### `Engine.setRotation(i, x, y, z)`

Tourne l'objet i, en degrés.

```lua
Engine.setRotation(self, 0, 0, 90)
```

### `Engine.spawn("prefab", x, y, z)` -> `i ou nil`

Fait apparaître un prefab et renvoie l'index du nouvel objet.

```lua
local ball = Engine.spawn("Ball", 0, 0, 5)
```

### `Engine.destroy(i)`

Retire l'objet i jusqu'au Stop. Sa place reste : les index des autres objets ne bougent pas.

```lua
Engine.destroy(self)
```

### `Engine.exists(i)` -> `booléen`

Faux si l'objet i a été détruit ou n'existe pas.

```lua
if not Engine.exists(enemy) then Engine.log("gone") end
```

## Entrées

### `Engine.isActionDown("action")` -> `booléen`

L'action est maintenue (clavier ou manette).

```lua
if Engine.isActionDown("sprint") then speed = 8 end
```

### `Engine.wasActionPressed("action")` -> `booléen`

L'action a été appuyée à cette image : une fois par appui.

```lua
if Engine.wasActionPressed("jump") then Engine.jump(self, 5) end
```

### `Engine.wasActionReleased("action")` -> `booléen`

L'action a été relâchée à cette image.

```lua
if Engine.wasActionReleased("attack") then Engine.log("released") end
```

### `Engine.getActionValue("action")` -> `0 à 1`

Valeur de 0 à 1, progressive au stick ou à la gâchette.

```lua
local throttle = Engine.getActionValue("sprint")
```

### `Engine.getAxis("negative", "positive")` -> `-1 à 1`

La seconde action moins la première : de -1 à 1.

```lua
local x = Engine.getAxis("move_left", "move_right")
```

### `Engine.wasSequenceDone("sequence")` -> `booléen`

Vrai à l'image où la dernière étape de la séquence est faite.

```lua
if Engine.wasSequenceDone("special") then Engine.log("combo!") end
```

## Animation

### `Engine.setBool(i, "name", value)`

Règle un paramètre Bool de la machine à états d'animation.

```lua
Engine.setBool(self, "running", true)
```

### `Engine.setFloat(i, "name", value)`

Règle un paramètre Float de la machine à états d'animation.

```lua
Engine.setFloat(self, "speed", 3.5)
```

### `Engine.setTrigger(i, "name")`

Déclenche un paramètre Trigger (remis à faux après usage).

```lua
Engine.setTrigger(self, "jump")
```

### `Engine.getAnimState(i)` -> `nom ou nil`

Nom de l'état d'animation courant.

```lua
Engine.log(Engine.getAnimState(self))
```

## Physique

### `Engine.move(i, vx, vy)`

Vitesse horizontale voulue d'un personnage, en m/s, dans les axes du monde.

```lua
Engine.move(self, 0, 4)
```

### `Engine.jump(i, speed)`

Saute si le personnage est au sol.

```lua
Engine.jump(self, 5)
```

### `Engine.isGrounded(i)` -> `booléen`

Le personnage est posé sur un sol praticable.

```lua
if Engine.isGrounded(self) then Engine.jump(self, 5) end
```

### `Engine.getVelocity(i)` -> `vx, vy, vz`

Vitesse en m/s (0, 0, 0 sans physique).

```lua
local vx, vy, vz = Engine.getVelocity(self)
```

### `Engine.setVelocity(i, vx, vy, vz)`

Impose la vitesse d'un corps dynamique, en m/s.

```lua
Engine.setVelocity(self, 0, 0, 0)
```

### `Engine.addForce(i, fx, fy, fz)`

Force en newtons, à redonner à chaque image (propulseur, vent).

```lua
Engine.addForce(self, 0, 0, 20)
```

### `Engine.addImpulse(i, ix, iy, iz)`

Poussée instantanée en N.s (vitesse gagnée = impulsion / masse).

```lua
Engine.addImpulse(self, 0, 0, 5)
```

### `Engine.raycast(ox, oy, oz, dx, dy, dz, maxDistance)` -> `touché, distance, x, y, z, nx, ny, nz, objet`

Lance un rayon. Rien de touché : false. L'objet -1 est le terrain.

```lua
local hit, dist = Engine.raycast(x, y, z, 0, 0, -1, 10)
```

## Caméra

### `Engine.getCameraYaw()` -> `degrés`

Direction horizontale de la caméra (0 = +X, 90 = +Y) : pour déplacer un personnage par rapport à la vue.

```lua
local yaw = math.rad(Engine.getCameraYaw())
```

### `Engine.setCameraMode("mode")`

"editor", "third_person", "first_person" ou "top_down".

```lua
Engine.setCameraMode("third_person")
```

### `Engine.setCameraTarget(i)`

L'objet que la caméra suit.

```lua
Engine.setCameraTarget(self)
```

### `Engine.setCameraDistance(meters)`

Distance entre la caméra et sa cible.

```lua
Engine.setCameraDistance(6)
```

### `Engine.setCameraYaw(degrees)`

Tourne la caméra, par exemple derrière le personnage.

```lua
Engine.setCameraYaw(90)
```

### `Engine.setCameraSensitivity(mouse, [stick])`

Souris en degrés par pixel, stick en degrés par seconde. Revient aux valeurs du panneau Caméra au Stop.

```lua
Engine.setCameraSensitivity(0.2)
```

### `Engine.getCameraSensitivity()` -> `souris, stick`

Sensibilités actuelles, pour un menu d'options.

```lua
local mouse, stick = Engine.getCameraSensitivity()
```

### `Engine.setCameraInvertY(bool)`

Pousser vers le haut fait regarder en bas.

```lua
Engine.setCameraInvertY(true)
```

## HUD

### `Engine.hudText(x, y, "text", [size], [r, g, b, a], [align])`

Texte, 32 px et blanc opaque par défaut. align : "left", "center" ou "right" par rapport à x.

```lua
Engine.hudText(960, 40, "Score: 10", 48, 1, 1, 1, 1, "center")
```

### `Engine.hudRect(x, y, width, height, [r, g, b, a], [rounding])`

Rectangle plein (barre de vie, fond), coins arrondis en option.

```lua
Engine.hudRect(40, 40, 300, 24, 0.8, 0.1, 0.1, 1, 6)
```

### `Engine.hudImage(x, y, width, height, "path", [r, g, b, a])`

Image du projet, teintée par la couleur.

```lua
Engine.hudImage(40, 80, 64, 64, "assets/ui/heart.png")
```

### `Engine.hudButton(x, y, width, height, "text", [size])` -> `cliqué, survolé`

Bouton utilisable à la souris, au clavier et à la manette.

```lua
if Engine.hudButton(860, 500, 200, 60, "Play") then Engine.setCursorVisible(false) end
```

## Jeu

### `Engine.setTimeScale(scale)`

1 normal, 0.3 ralenti, 0 pause. La physique, les animations et dt suivent. Revient à 1 au Stop.

```lua
Engine.setTimeScale(0)
```

### `Engine.getTimeScale()` -> `échelle`

Vitesse actuelle du temps.

```lua
local paused = Engine.getTimeScale() == 0
```

### `Engine.setCursorVisible(bool)`

Libère la souris pour cliquer sur des boutons (true), ou la recapture (false).

```lua
Engine.setCursorVisible(true)
```

### `Engine.quit()`

Termine le jeu. Dans l'éditeur : comme Stop, à la fin de l'image.

```lua
Engine.quit()
```

### `Engine.setShared("name", value)`

Range une valeur que tous les scripts peuvent lire : nombre, texte, true ou false. nil l'efface. Vidé au Stop.

```lua
Engine.setShared("score", Engine.getShared("score", 0) + 1)
```

### `Engine.getShared("name", [default])` -> `valeur`

Valeur rangée par setShared, dans ce script ou un autre. Celle par défaut s'il n'y en a pas.

```lua
local score = Engine.getShared("score", 0)
```

## Son

### `Engine.playSound("path", [options])`

Joue un effet sans position. Options : { volume, pitch, ui }.

```lua
Engine.playSound("assets/sons/jump.wav", { pitch = 1.1 })
```

### `Engine.playSoundAt("path", x, y, z, [options])`

Effet posé dans le monde, joué une fois. Options : { volume, pitch, minDistance, maxDistance, doppler, ui }.

```lua
Engine.playSoundAt("assets/sons/boom.wav", x, y, z)
```

### `Engine.playSoundOn(i, "path", [options])` -> `numéro ou nil`

Son qui suit l'objet i. Mêmes options, plus loop.

```lua
local id = Engine.playSoundOn(self, "assets/sons/motor.wav", { loop = true })
```

### `Engine.stopSound(id)`

Arrête un son lancé par playSoundOn.

```lua
Engine.stopSound(id)
```

### `Engine.playObjectSound(i)` -> `booléen`

Lance, depuis le début, la source sonore de l'objet i (réglée dans l'Inspecteur).

```lua
Engine.playObjectSound(self)
```

### `Engine.stopObjectSound(i)`

Arrête la source sonore de l'objet i, avec un fondu court.

```lua
Engine.stopObjectSound(self)
```

### `Engine.playMusic("path", [volume], [fade])`

Musique en boucle. La précédente s'efface pendant que celle-ci monte (1 s par défaut).

```lua
Engine.playMusic("assets/sons/theme.ogg", 0.6)
```

### `Engine.stopMusic([fade])`

Fait disparaître la musique en fondu, en secondes (0 : coupure nette).

```lua
Engine.stopMusic(2)
```

### `Engine.setVolume("group", volume)`

"master", "music" ou "effects", de 0 à 1. Ils se multiplient. Reviennent à 1 au Stop.

```lua
Engine.setVolume("music", 0.5)
```

### `Engine.getVolume("group")` -> `volume`

Volume actuel d'un groupe.

```lua
local v = Engine.getVolume("master")
```

### `Engine.setListenFromTarget(bool)`

Entendre depuis la tête du personnage suivi, et non depuis la caméra.

```lua
Engine.setListenFromTarget(true)
```

## Débogage

### `Engine.log("text")`

Écrit une ligne dans la console de script.

```lua
Engine.log("x = " .. x)
```

### `Engine.isKeyDown("key")` -> `booléen`

Touche du clavier, par sa lettre (AZERTY ou QWERTY). Pour le débogage : les actions sont préférables.

```lua
if Engine.isKeyDown("P") then Engine.log("P") end
```
