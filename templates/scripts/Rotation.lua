-- fait tourner l'objet sur lui-même
-- l'objet doit être sans physique (Inspecteur → Physique : Aucune)

local speed = 90        -- degrés par seconde (négatif : dans l'autre sens)

local rx, ry, rz        -- la rotation en cours

function start()
    rx, ry, rz = Engine.getRotation(self)
end

function update(dt)
    -- dt : le temps depuis la dernière image, du coup la vitesse est la même sur tous les PC
    rz = (rz + speed * dt) % 360
    Engine.setRotation(self, rx, ry, rz)
end