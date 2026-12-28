--!native
local Surfaces, Skies = require("./Surfaces"), require("./Skies")
local V = Vector3.new
local clamp, noise, sqrt, sin, cos = math.clamp, math.noise, math.sqrt, math.sin, math.cos
local Land = { day = 0.4, seed = tonumber(Host.arg("seed") or "") or os.time() % 100000 }
local CELLS, STEP, TILES = 32, 4, 3
local shift = Land.seed % 977

function Land.height(x, z)
	local far = sqrt(x * x + z * z)
	local hills = 9 + noise(x / 90 + shift, z / 90, 1) * 14 + noise(x / 28, z / 28 + shift, 2) * 3
	local middle = clamp((far - 60) / 50, 0, 1)
	return (8 + (hills - 8) * middle) - clamp((far - 230) / 90, 0, 1) ^ 2 * 40
end
local function tile(cx, cz)
	local x0, z0, side = cx * CELLS * STEP, cz * CELLS * STEP, CELLS + 3
	local heights, ground = buffer.create(side * side * 4), buffer.create((CELLS + 1) ^ 2 * 8)
	for i = 0, side - 1 do for j = 0, side - 1 do buffer.writef32(heights, (i * side + j) * 4, Land.height(x0 + (i - 1) * STEP, z0 + (j - 1) * STEP)) end end
	for i = 0, CELLS do
		for j = 0, CELLS do
			local x, z = x0 + i * STEP, z0 + j * STEP
			local y = Land.height(x, z)
			local steep = sqrt((Land.height(x + 2, z) - y) ^ 2 + (Land.height(x, z + 2) - y) ^ 2) / 2
			local sand, rock = clamp((4 - y) / 2, 0, 1), clamp((steep - 0.45) * 4, 0, 1)
			local at = (i * (CELLS + 1) + j) * 8
			buffer.writeu8(ground, at, 255 * (1 - sand) * (1 - rock))
			buffer.writeu8(ground, at + 1, 255 * sand * (1 - rock))
			buffer.writeu8(ground, at + 6, 255 * rock)
		end
	end
	Host.terrain((cx + 500) * 1000 + cz + 500, x0, z0, STEP, CELLS, heights, ground)
end
function Land.start(seed)
	Land.seed, shift = seed, seed % 977
	for cx = -TILES, TILES - 1 do for cz = -TILES, TILES - 1 do tile(cx, cz) end end
end
function Land.build()
	Surfaces.build()
	for k, q in Skies do Host.sky(k, `assets/sky/{q.name}.jpg`, q.peak, q.sh) end
	Land.start(Land.seed)
	Host.mirror(0)
	Host.play("wind", nil, 0.12, 1, true)
end
function Land.update(dt)
	Land.day = (Land.day + dt / 900) % 1
	local a = (Land.day - 0.25) * 2 * math.pi
	local up = sin(a)
	local light, evening = clamp(up * 4 + 0.4, 0, 1), clamp(1 - math.abs(up) * 4, 0, 1)
	local sky = Skies[up > 0.25 and 1 or up > 0 and 3 or up > -0.2 and 4 or 5]
	local day, sunset, night = clamp((up - 0.05) * 5, 0, 1), 0, clamp((-up - 0.05) * 5, 0, 1)
	sunset = 1 - day - night
	Host.env({
		sun = (up > -0.05 and V(cos(a) * 0.86, math.max(up, 0.05), 0.42) or V(-cos(a) * 0.7, math.max(-up, 0.12), -0.4)).Unit,
		sunPower = 5.4 * light + 1.2 * (1 - light), sunColor = V(1, 0.93, 0.81):Lerp(V(1, 0.56, 0.27), evening):Lerp(V(0.42, 0.56, 0.95), night),
		top = sky.top, horizon = sky.hor, ground = V(0.21, 0.185, 0.15) * (0.3 + 0.7 * light), ambient = 1 + night, fogColor = sky.hor, fog = 0.0005, mist = 0.0006,
		exposure = 1.1 + night * 0.7, saturation = 1.1, contrast = 0.3, lamps = night, wind = V(1, 0, 0.4), skyA = V(day, 0, sunset), skyB = V(0, night, 0), skyTurn = V(cos(a) * 0.86, 0, 0.42),
	})
end
return Land
