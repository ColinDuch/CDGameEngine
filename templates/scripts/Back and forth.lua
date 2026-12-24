-- fait aller et revenir l'objet entre deux points (plateforme, ennemi...)
-- l'objet doit être sans physique (Inspecteur → Physique : Aucune)

local dx, dy, dz = 3, 0, 0      -- jusqu'où il va, en mètres depuis son départ
local duration = 2              -- secondes pour un aller

local x, y, z                   -- son point de départ
local time = 0

function start()
    x, y, z = Engine.getPosition(self)
end

function update(dt)
    time = time + dt
    -- t va de 0 à 1 puis revient à 0, en ralentissant aux deux bouts
    local t = (1 - math.cos(math.pi * time / duration)) / 2
    Engine.setPosition(self, x + dx * t, y + dy * t, z + dz * t)
end