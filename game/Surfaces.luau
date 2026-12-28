--!native
--!optimize 2
local Surfaces = { map0 = 1, map1 = 2 }
local VERSION, N = 18, 512
local floor, clamp, abs, sin, cos, pi, min, max, sqrt = math.floor, math.clamp, math.abs, math.sin, math.cos, math.pi, math.min, math.max, math.sqrt
local get, put = buffer.readf32, buffer.writef32

local lattice = {}
do
	local r = Random.new(77)
	for i = 0, 4095 do lattice[i] = r:NextNumber() end
end
local function cell(x, y, per, seed)
	return lattice[((x % per) * 127 + (y % per) * 311 + seed * 709) % 4096]
end
local function smooth(a, b, x)
	x = clamp((x - a) / (b - a), 0, 1)
	return x * x * (3 - 2 * x)
end
local function raw(u, v, per, seed)
	local x, y = u * per, v * per
	local ix, iy = floor(x), floor(y)
	local fx, fy = x - ix, y - iy
	fx, fy = fx * fx * (3 - 2 * fx), fy * fy * (3 - 2 * fy)
	local a = cell(ix, iy, per, seed) * (1 - fx) + cell(ix + 1, iy, per, seed) * fx
	local b = cell(ix, iy + 1, per, seed) * (1 - fx) + cell(ix + 1, iy + 1, per, seed) * fx
	return a * (1 - fy) + b * fy
end
local fields = {}
local function field(key, f)
	local b = buffer.create(N * N * 4)
	for y = 0, N - 1 do for x = 0, N - 1 do put(b, (y * N + x) * 4, f(x / N, y / N)) end end
	fields[key] = b
	return b
end
local function at(b, u, v, seed)
	return get(b, ((floor(v * N) + seed * 149) % N * N + (floor(u * N) + seed * 263) % N) * 4)
end
local function noise(u, v, per, seed)
	return at(fields[per] or field(per, function(a, b) return raw(a, b, per, per) end), u, v, seed)
end
local function fbm(u, v, per, seed)
	return at(fields[-per] or field(-per, function(a, b) return raw(a, b, per, 5) * 0.5 + raw(a, b, per * 2, 6) * 0.26 + raw(a, b, per * 4, 7) * 0.15 + raw(a, b, per * 8, 8) * 0.09 end), u, v, seed)
end
local function drawn(u, v, across, along, seed)
	local key = across * 4096 + along
	return at(fields[key] or field(key, function(a, b)
		local x, y = a * across, b * along
		local ix, iy = floor(x), floor(y)
		local f, g = x - ix, y - iy
		f, g = f * f * (3 - 2 * f), g * g * (3 - 2 * g)
		local p = cell(ix % across, iy % along, 512, 21) * (1 - f) + cell((ix + 1) % across, iy % along, 512, 21) * f
		local q = cell(ix % across, (iy + 1) % along, 512, 21) * (1 - f) + cell((ix + 1) % across, (iy + 1) % along, 512, 21) * f
		return p * (1 - g) + q * g
	end), u, v, seed)
end
local function stripes(u, v, per, seed) return drawn(u, v, per, 3, seed) end
local function pebbles(u, v, per, seed)
	local key = per * 1000
	if not fields[key] then
		local d1, d2, id = buffer.create(N * N * 4), buffer.create(N * N * 4), buffer.create(N * N * 4)
		for j = 0, N - 1 do
			for i = 0, N - 1 do
				local x, y = i / N * per, j / N * per
				local ix, iy = floor(x), floor(y)
				local a, b, who = 9, 9, 0
				for p = -1, 1 do
					for q = -1, 1 do
						local d = (ix + p + cell(ix + p, iy + q, per, 31) - x) ^ 2 + (iy + q + cell(ix + p, iy + q, per, 32) - y) ^ 2
						if d < a then a, b, who = d, a, cell(ix + p, iy + q, per, 33) elseif d < b then b = d end
					end
				end
				local o = (j * N + i) * 4
				put(d1, o, sqrt(a)) put(d2, o, sqrt(b)) put(id, o, who)
			end
		end
		fields[key], fields[key + 1], fields[key + 2] = d1, id, d2
	end
	return at(fields[key], u, v, seed), at(fields[key + 1], u, v, seed), at(fields[key + 2], u, v, seed)
end
local function strewn(u, v, per, long, wide, seed)
	local key = `{per}:{long}:{wide}`
	if not fields[key] then
		local top, id, side = buffer.create(N * N * 4), buffer.create(N * N * 4), buffer.create(N * N * 4)
		for j = 0, N - 1 do
			for i = 0, N - 1 do
				local x, y = i / N * per, j / N * per
				local ix, iy = floor(x), floor(y)
				local best, h, who, across = -1, 0, 0, 0
				for p = -1, 1 do
					for q = -1, 1 do
						for k = 0, 1 do
							local dx, dy = ix + p + cell(ix + p, iy + q, per, 41 + k) - x, iy + q + cell(ix + p, iy + q, per, 43 + k) - y
							local w = cell(ix + p, iy + q, per, 45 + k)
							if w <= best then continue end
							local t = cell(ix + p, iy + q, per, 47 + k) * pi * 2
							local c, n = cos(t), sin(t)
							local along, off = (dx * c + dy * n) / long, (dy * c - dx * n) / wide
							local edge = 1 - along * along
							if edge > 0 and abs(off) < edge then best, h, who, across = w, 1 - abs(off) / edge, w, off end
						end
					end
				end
				local o = (j * N + i) * 4
				put(top, o, best < 0 and -1 or h) put(id, o, who) put(side, o, across)
			end
		end
		fields[key], fields[key .. "i"], fields[key .. "s"] = top, id, side
	end
	return at(fields[key], u, v, seed), at(fields[key .. "i"], u, v, seed), at(fields[key .. "s"], u, v, seed)
end
local function blocks(u, v, rows, cols, joint, seed, rough)
	local row = floor(v * rows)
	local x = u * cols + (row % 2) * 0.5
	local fx, fy = x % 1, (v * rows) % 1
	local edge = min(min(fx, 1 - fx) * rows / cols, min(fy, 1 - fy)) - (noise(u, v, 64, seed) - 0.4) * rough
	return clamp((edge - joint) / 0.07, 0, 1), cell(floor(x) % cols, row, 64, seed), edge
end
local function rust(n) return 112 - n * 46, 58 - n * 22, 30 - n * 10 end

local recipes = {
	brick = { 4, function(u, v)
		local k, id = blocks(u, v, 16, 8, 0.05, 3, 0.07)
		local n, big = fbm(u, v, 24, 9), fbm(u, v, 4, 14)
		local pit = smooth(0.8, 0.9, noise(u, v, 128, 5)) * 0.6
		local salt = smooth(0.62, 0.8, big) * noise(u, v, 32, 4) * 0.4
		if k < 0.45 then return 0.2 + n * 0.16, 146 - big * 40, 136 - big * 40, 122 - big * 38, 0.72, 0.96, 0 end
		local e = 0.66 + k * 0.14 + id * 0.07 + n * 0.12 - pit * 0.22
		if id > 0.84 then return e, 186, 142, 104, 0.2 + n * 0.3 + salt, 0.9, 0 end
		if salt > 0.12 then return e, 206, 194, 178, salt, 0.95, 0 end
		return e, 34, 20, 18, clamp((id < 0.14 and 0.42 or id * 0.24) + (1 - n) * 0.3 - 0.06 + pit * 0.2, 0, 0.7), 0.84 + n * 0.1, 0
	end },
	plaster = { 1.6, function(u, v)
		local n, soft = fbm(u, v, 24, 21), fbm(u, v, 4, 23)
		local swipe = drawn(u, v, 64, 24, 25) * 0.5 + drawn(u, v, 24, 64, 26) * 0.5
		local pit = smooth(0.86, 0.96, noise(u, v, 128, 27)) * smooth(0.5, 0.64, soft)
		local tone = (soft - 0.5) * 0.5 + (n - 0.5) * 0.2
		local e = 0.6 + n * 0.16 + swipe * 0.14 - pit * 0.12
		if tone > 0 then return e, 255, 250, 238, tone * 0.7, 0.9, 0 end
		return e, 84, 70, 56, -tone * 0.8 + pit * 0.25, 0.92, 0
	end },
	sandstone = { 4, function(u, v)
		local k, id, edge = blocks(u, v, 8, 4, 0.016, 5, 0.05)
		local n, big = fbm(u, v, 12, 51), fbm(u, v, 4, 53)
		local chisel = noise(u, v, 128, 57) * 0.5 + noise(u, v, 64, 58) * 0.5
		local layer = drawn(u, v, 4, 32, 55)
		local e = (0.5 + id * 0.1 + n * 0.24 + chisel * 0.12) * (0.4 + k * 0.6)
		if k < 0.5 then return e, 132, 114, 90, 0.5 + (1 - n) * 0.2, 0.96, 0 end
		local tone = (id - 0.5) * 0.34 + (n - 0.5) * 0.4 + (layer - 0.5) * 0.18 + (big - 0.5) * 0.4 - (1 - smooth(0.02, 0.2, edge)) * 0.1
		if tone > 0 then return e, 250, 238, 214, tone * 0.7, 0.88, 0 end
		return e, 96, 68, 44, -tone * 0.9, 0.93, 0
	end },
	planks = { 3, function(u, v)
		local row = floor(v * 8)
		local f = (v * 8) % 1
		local x = (u + cell(row, 7, 64, 2)) % 1
		local id = cell(row, 3, 64, 6)
		local grain = drawn(x, v, 4, 128, 61 + row) * 0.6 + drawn(x, v, 6, 64, 64 + row) * 0.4
		local seam = f > 0.94 and 1 or 0
		local butt = min(x, 1 - x) < 0.003 and 1 or 0
		local nx = min(abs(x - 0.03), abs(x - 0.97))
		local nail = nx * nx * 64 + (f - 0.5) ^ 2 < 0.0016 and 1 or 0
		local worn = smooth(0.56, 0.68, fbm(u, v, 6, 67) * 0.7 + grain * 0.42 + (f > 0.8 and 0.05 or 0))
		local e = 0.3 + f * 0.42 + grain * 0.14 - seam * 0.3 - butt * 0.3 - worn * 0.08
		if seam + butt + nail > 0 then return e, 30, 24, 20, 0.6, 0.8, 0 end
		if worn > 0.3 then return e, 132 - grain * 54, 108 - grain * 50, 84 - grain * 44, worn * 0.72, 0.92, 0 end
		return e, 40, 32, 26, clamp(id * 0.16 + (1 - grain) * 0.26 - 0.04, 0, 0.7), 0.72 + grain * 0.12, 0
	end },
	metal = { 6, function(u, v)
		local wave = cos(u * 16 * pi * 2) * 0.5 + 0.5
		local lap = v % 0.5
		local bx, by = (u * 8) % 1 - 0.5, lap - 0.03
		local bolt = bx * bx + (by * 8) ^ 2 < 0.01 and 1 or 0
		local run = smooth(0.24, 0, abs(bx)) * smooth(0.42, 0.02, by) * (by > 0 and 1 or 0) * cell(floor(u * 8), floor(v * 2), 8, 72)
		local n = fbm(u, v, 24, 74)
		local rusty = smooth(0.5, 0.75, fbm(u, v, 4, 71) * 0.7 + run * 0.5 + n * 0.25 + (lap > 0.47 and 0.12 or 0))
		local r, g, b = rust(n)
		return wave * 0.8 + n * 0.05 + rusty * n * 0.15 - (lap < 0.012 and 0.3 or 0) + bolt * 0.3, r, g, b, rusty * 0.9, 0.38 + rusty * 0.5 + n * 0.12, 0.8 * (1 - rusty)
	end },
	asphalt = { 1.1, function(u, v)
		local p, id = pebbles(u, v, 128, 81)
		local n, big, worn = noise(u, v, 128, 83), fbm(u, v, 6, 87), smooth(0.42, 0.66, fbm(u, v, 4, 89))
		local stone = smooth(0.56, 0.36, p) * (id > 0.3 and 1 or 0.35)
		local tone = 54 + stone * (id - 0.25) * (40 + worn * 46) + n * 20 + (big - 0.5) * 26 + worn * 9
		return 0.4 + stone * (0.12 + worn * 0.16) + n * 0.12 + big * 0.12, tone + 2, tone, tone - 3, 0.62, 0.93 - stone * 0.12 - (1 - worn) * 0.06, 0
	end },
	paving = { 3, function(u, v)
		local k, id, edge = blocks(u, v, 4, 4, 0.012, 7, 0.028)
		local n, big = fbm(u, v, 24, 95), fbm(u, v, 6, 97)
		local speck = noise(u, v, 128, 98)
		local e = (0.56 + id * 0.08 + n * 0.14 + speck * 0.06) * (0.4 + k * 0.6)
		if k < 0.6 then return e, 62, 58 + big * 16, 46, 0.62, 0.97, 0 end
		local gum = smooth(0.79, 0.82, noise(u, v, 24, 96)) * 0.4
		local tone = (id - 0.5) * 0.3 + (n - 0.5) * 0.3 + (big - 0.5) * 0.5 + (speck - 0.5) * 0.22 - (1 - smooth(0.012, 0.09, edge)) * 0.16 - gum
		if tone > 0 then return e, 246, 240, 230, tone * 0.6, 0.86, 0 end
		return e, 52, 47, 42, -tone, 0.9, 0
	end },
	paint = { 0.1, function(u, v)
		return noise(u, v, 64, 101) * 0.3, 255, 255, 255, 0.02, 0.06, 0.5
	end },
	mark = { 0.9, function(u, v)
		local p, id = pebbles(u, v, 128, 81)
		local worn = smooth(0.47, 0.6, fbm(u, v, 6, 103) * 0.62 + noise(u, v, 128, 104) * 0.24 + id * 0.18)
		return 0.7 - worn * 0.4 + p * 0.1, 66 + id * 24, 65 + id * 24, 63 + id * 24, 0.12 + worn * 0.86, 0.7 + worn * 0.2, 0
	end },
	a_facade = { 0.6, function(u, v)
		local i, j = floor(u * 4), floor(v * 4)
		local x, y = u * 4 - i - 0.5, v * 4 - j
		local n, run = fbm(u, v, 12, 161), stripes(u, v, 64, 163)
		if y < 0.074 then return 0.72, 214, 206, 190, 0.5 + run * 0.14, 0.75, 0 end
		local wide, who, kind = abs(x), cell(i, j, 16, 165), cell(i, j, 16, 167)
		if wide < 0.2375 and y > 0.278 and y < 0.796 then
			if wide < 0.012 or abs(y - 0.45) < 0.008 or wide > 0.222 then return 0.55, 214, 208, 196, 0.9, 0.6, 0 end
			local on = who > 0.62 and 0.3 + who * 0.7 or 0
			if kind < 0.24 and y < 0.4 + kind then return 0.2, 196, 184, 160, 0.9, 0.6, 0, on * 0.5 end
			if kind > 0.6 and wide > 0.1 + (kind - 0.6) * 0.2 then return 0.2, 150 - (kind - 0.6) * 160, 132 - (kind - 0.6) * 210, 108 - (kind - 0.6) * 150, 0.9, 0.7, 0, on * 0.6 end
			local sky = clamp((0.8 - y) * 1.8, 0, 1)
			return 0.1, 34 + sky * 34, 44 + sky * 40, 54 + sky * 48, 0.96, 0.14, 0.5, on
		end
		if wide < 0.285 and y > 0.23 and y < 0.84 then return 0.85, 218, 210, 196, y > 0.8 and 0.86 or 0.7, 0.75, 0 end
		local damp = wide < 0.27 and y >= 0.84 and run * 0.4 or run * 0.14
		return 0.5 + n * 0.12, 74, 64, 54, clamp((1 - n) * 0.2 + damp + (y < 0.1 and 0.25 or 0), 0, 0.7), 0.9, 0
	end },
	a_tower = { 0.6, function(u, v)
		local i, j = floor(u * 4), floor(v * 4)
		local x, y = u * 4 - i, v * 4 - j
		local run = stripes(u, v, 64, 173)
		if y < 0.074 then return 0.9, 92 - run * 24, 90 - run * 24, 88 - run * 24, 0.5, 0.8, 0 end
		y = (y - 0.074) / 0.926
		local k = x * 3 % 1
		if y < 0.07 or y > 0.93 or abs(y - 0.5) < 0.035 or k < 0.07 or k > 0.93 then return 0.7, 84, 78, 70, run * 0.2 + (y < 0.06 and 0.2 or 0), 0.85, 0 end
		local who, kind, pane = cell(i, j, 16, 171), cell(i, j, 16, 175), cell(floor(x * 3), i * 4 + j, 16, 177)
		local on = who > 0.6 and 0.3 + who * 0.7 or 0
		if kind > 0.6 and y < (kind - 0.6) * 1.5 + pane * 0.12 then return 0.2, 188, 176, 152, 0.9, 0.6, 0, on * 0.5 end
		local sky = (1 - y) * 24 + pane * 14
		return 0.1, 30 + sky, 36 + sky * 1.1, 42 + sky * 1.25, 0.86, 0.12, 0.5, on * (0.8 + pane * 0.2)
	end },
	glass = { 0.6, function(u, v)
		local streak = fbm(u, v, 6, 111)
		return streak * 0.3, 20, 34, 48, 0.55, 0.05 + streak * 0.05, 0.9
	end },
	lit = { 0.6, function(u, v)
		local x, y = u * 1.3 % 1, v * 1.3 % 1
		local blind = (floor(v * 40) % 2 == 0) and 1 or 0.72
		local glow = clamp(1.15 - ((x - 0.5) ^ 2 + (y - 0.4) ^ 2) * 2, 0.35, 1) * blind
		return 0.2, 255, 206, 134, 0.95, 0.12, 0, glow
	end },
	armour = { 0.9, function(u, v)
		local a, b = smooth(0.52, 0.55, fbm(u, v, 3, 141)), smooth(0.58, 0.61, fbm(u, v, 4, 147))
		local n, chip = fbm(u, v, 24, 151), smooth(0.66, 0.7, fbm(u, v, 12, 153) * 0.6 + noise(u, v, 64, 155) * 0.42)
		local dust = clamp((fbm(u, v, 6, 157) - 0.44) * 2.6, 0, 1)
		local run = smooth(0.62, 0.9, stripes(u, v, 64, 159)) * 0.3
		if chip > 0.5 then return 0.1, 104, 96, 86, 0.6, 0.5, 0.6 end
		if b > 0.5 then return n * 0.4, 34, 34, 26, 0.62 - dust * 0.14, 0.7 + n * 0.16, 0 end
		if a > 0.5 then return n * 0.4, 70 + dust * 52, 66 + dust * 44, 44 + dust * 32, 0.48, 0.74 + n * 0.16, 0 end
		return n * 0.4, 104, 94, 74, dust * 0.24 + run, 0.7 + n * 0.18, 0
	end },
	camo = { 2, function(u, v)
		local weave = (sin(u * 128 * pi) * sin(v * 128 * pi)) * 0.5 + 0.5
		local fold = fbm(u, v, 8, 133)
		return weave * 0.4 + fold * 0.5, 20, 22, 16, clamp(smooth(0.5, 0.56, fbm(u, v, 5, 131)) * 0.4 + (0.5 - fold) * 0.5, 0, 0.7), 0.95, 0
	end },
}

local ground = {
	{ "ground_grass", 4, function(u, v)
		local h, id, side = strewn(u, v, 40, 0.95, 0.12, 201)
		local g, jd = strewn(u, v, 40, 0.95, 0.12, 337)
		if g > h or h < 0 then h, id = g, jd end
		local n = fbm(u, v, 8, 203)
		if h < 0 then return n * 0.2, 54 + n * 30, 58 + n * 28, 30 + n * 14, 0.9, 0.96, 0 end
		local dry = id > 0.86 and 40 or 0
		return 0.35 + h * 0.3 + id * 0.35, 58 + id * 44 + n * 22 + dry, 84 + id * 52 + n * 22 + dry * 0.5, 30 + id * 20 + n * 8, 0.86, 0.86 + side * 0.05, 0
	end },
	{ "ground_sand", 2.4, function(u, v)
		local w = sin((v * 10 + fbm(u, v, 4, 211) * 3.2) * pi * 2) * 0.5 + 0.5
		local w2 = sin((v * 22 + u * 4 + fbm(u, v, 6, 212) * 3) * pi * 2) * 0.5 + 0.5
		local calm = smooth(0.4, 0.62, fbm(u, v, 3, 214))
		local g, n = noise(u, v, 128, 213), fbm(u, v, 24, 216)
		w = (w * 0.65 + w2 * 0.35) * calm + 0.4 * (1 - calm)
		local e = w * 0.4 + n * 0.2 + g * 0.14
		return e, 198 + w * 20 + g * 16 + n * 14, 166 + w * 18 + g * 14 + n * 12, 118 + w * 12 + g * 12 + n * 8, 0.85, 0.95, 0
	end },
	{ "ground_jungle", 5, function(u, v)
		local h, id, side = strewn(u, v, 16, 0.75, 0.3, 221)
		local n, g = fbm(u, v, 12, 223), noise(u, v, 128, 225)
		if h < 0 then return n * 0.2, 44 + n * 34 + g * 10, 40 + n * 30 + g * 10, 24 + n * 16, 0.92, 0.95, 0 end
		local rib = abs(side) < 0.05 and 24 or 0
		if id > 0.7 then return 0.4 + h * 0.2 + id * 0.3, 96 + id * 40 - h * 20 + rib, 72 + n * 24 + rib, 34 + rib, 0.9, 0.7, 0 end
		return 0.4 + h * 0.2 + id * 0.3, 40 + id * 34 + rib, 66 + id * 44 + n * 16 + rib, 28 + n * 12 + rib, 0.9, 0.62, 0
	end },
	{ "ground_snow", 1.6, function(u, v)
		local n, g, w = fbm(u, v, 6, 231), noise(u, v, 128, 233), fbm(u, v, 24, 235)
		return n * 0.7 + w * 0.2 + g * 0.08, 224 + n * 26, 232 + n * 20, 246 + n * 9, 0.9, 0.6 + g * 0.3, 0
	end },
	{ "ground_taiga", 4.5, function(u, v)
		local h, id = strewn(u, v, 40, 0.95, 0.12, 241)
		local n, g = fbm(u, v, 8, 243), noise(u, v, 128, 245)
		local moss = smooth(0.5, 0.62, fbm(u, v, 6, 247))
		if h > 0 and moss < 0.6 then return 0.35 + h * 0.2 + id * 0.2, 104 + id * 50, 80 + id * 38, 46 + id * 20, 0.9, 0.9, 0 end
		return n * 0.4 + g * 0.16 + moss * 0.2, 76 - moss * 18 + g * 28 + n * 10, 66 + moss * 28 + g * 24 + n * 14, 44 - moss * 10 + g * 14, 0.9, 0.95, 0
	end },
	{ "ground_savanna", 4, function(u, v)
		local h, id = strewn(u, v, 40, 0.95, 0.12, 251)
		local n, g = fbm(u, v, 8, 253), noise(u, v, 128, 255)
		local tuft = smooth(0.44, 0.56, fbm(u, v, 6, 257))
		if h > 0 and tuft > id then return 0.4 + h * 0.2 + id * 0.3, 168 + id * 46, 138 + id * 40, 74 + id * 26, 0.88, 0.9, 0 end
		local p, _, q = pebbles(u, v, 10, 259)
		local crack = smooth(0.05, 0.015, q - p) * (1 - tuft)
		return n * 0.3 + g * 0.14 - crack * 0.3, 158 + n * 30 + g * 18 - crack * 70, 124 + n * 26 + g * 14 - crack * 58, 82 + n * 16 + g * 8 - crack * 40, 0.86, 0.96, 0
	end },
	{ "ground_rock", 5, function(u, v)
		local n, g, fine = fbm(u, v, 6, 263), noise(u, v, 128, 265), fbm(u, v, 24, 267)
		local t = (fbm(u, v, 3, 261) * 0.55 + drawn(u, v, 3, 12, 262) * 0.3 + fine * 0.15) * 11
		local f = t % 1
		local ledge = (t - f + smooth(0.5, 0.95, f)) / 11
		local split = smooth(0.018, 0.004, abs(fbm(u, v, 5, 268) - 0.5)) * smooth(0.45, 0.6, n)
		local shade = smooth(0, 0.3, f)
		local moss = smooth(0.6, 0.74, fbm(u, v, 5, 269)) * 0.6
		local tone = 60 + ledge * 80 + n * 40 + fine * 30 + g * 10 - (1 - shade) * 22 - split * 46
		return clamp(ledge * 0.9 + n * 0.16 + fine * 0.16 - split * 0.3, 0, 1), tone + 9 - moss * 26, tone + 1 - moss * 2, tone - 11 - moss * 32, 0.92, 0.84 + g * 0.12, 0
	end },
	{ "ground_burnt", 5, function(u, v)
		local n, g = fbm(u, v, 8, 271), noise(u, v, 128, 273)
		local fine = fbm(u, v, 32, 278)
		local p, id, q = pebbles(u, v, 13, 275)
		local a, jd, b = pebbles(u, v, 44, 276)
		local lump = smooth(0.03, 0.2, (q - p) * (0.5 + fine)) * (id > 0.4 and id or 0)
		local grit = smooth(0.04, 0.22, (b - a) * (0.4 + fine)) * (jd > 0.55 and jd or 0) * (1 - lump)
		local ash = smooth(0.56, 0.72, fbm(u, v, 6, 277)) * 30
		local tone = n * 26 + fine * 22 + lump * 26 + grit * 22 + g * 12 + ash
		return n * 0.3 + fine * 0.16 + g * 0.08 + lump * 0.42 + grit * 0.2, 36 + tone, 30 + tone * 0.9, 24 + tone * 0.76, 0.9, 0.96, 0
	end },
}

local more = {
	gravel = { 5, function(u, v)
		local p, id, q = pebbles(u, v, 24, 331)
		local a, jd = pebbles(u, v, 64, 337)
		local n = fbm(u, v, 8, 333)
		local gap = smooth(0.14, 0.03, q - p)
		return 0.4 + (1 - gap) * (0.16 + id * 0.3) + clamp(1 - a * 1.5, 0, 1) * 0.08 + n * 0.1, 46, 40, 34, clamp(gap * 0.3 + id * 0.5 + jd * 0.16 + (1 - n) * 0.2 - 0.24, 0, 0.66), 0.95, 0
	end },
	concrete = { 2.4, function(u, v)
		local n, g, big = fbm(u, v, 12, 281), noise(u, v, 128, 283), fbm(u, v, 3, 285)
		local fx, fy = u * 2 % 1, v * 2 % 1
		local seam = min(fx, 1 - fx, fy, 1 - fy) < 0.008 and 1 or 0
		local hx, hy = abs(fx - 0.5) - 0.3, abs(fy - 0.5) - 0.3
		local hole = hx * hx + hy * hy < 0.0006 and 1 or 0
		local pit = smooth(0.84, 0.92, g) * smooth(0.5, 0.62, big)
		local run = smooth(0.6, 0.9, stripes(u, v, 64, 287))
		local tone = (n - 0.5) * 0.4 + (big - 0.5) * 0.5 - run * 0.14
		local e = 0.6 + n * 0.16 + g * 0.05 - seam * 0.3 - hole * 0.4 - pit * 0.08
		if seam + hole > 0 then return e, 44, 40, 36, 0.5, 0.95, 0 end
		if tone > 0 then return e, 244, 240, 232, tone * 0.6, 0.86, 0 end
		return e, 56, 50, 44, -tone + pit * 0.2, 0.9, 0
	end },
	tiles = { 5, function(u, v)
		local row = floor(v * 8)
		local f, x = v * 8 % 1, (u * 12 + row % 2 * 0.5) % 1
		local id = cell(floor(u * 12 + row % 2 * 0.5) % 12, row, 64, 9)
		local n, moss = fbm(u, v, 24, 311), smooth(0.6, 0.72, fbm(u, v, 6, 313))
		local curve = sin(x * pi)
		local e = curve * 0.5 + f * 0.5 + n * 0.08
		if moss > 0.5 and curve < 0.8 then return e, 78, 84, 48, moss * 0.6, 0.95, 0 end
		if id > 0.8 then return e, 232, 176, 140, 0.24, 0.78, 0 end
		return e, 40, 22, 18, clamp((1 - curve) * 0.4 + id * 0.24 + (f < 0.08 and 0.45 or 0) + (0.5 - n) * 0.3, 0, 0.75), 0.76, 0
	end },
	tread = { 5, function(u, v)
		local x, y = u * 12 % 1, v * 12 % 1
		local a = abs(x + y - 1) < 0.14 and abs(x - y) < 0.62 and (floor(u * 12) + floor(v * 12)) % 2 == 0 and 1 or 0
		local b = abs(x - y) < 0.14 and abs(x + y - 1) < 0.62 and (floor(u * 12) + floor(v * 12)) % 2 == 1 and 1 or 0
		local n = fbm(u, v, 12, 291)
		local worn = max(a, b)
		return worn * 0.6 + n * 0.05, 40, 34, 30, clamp((1 - n) * 0.5 - 0.05 - worn * 0.2, 0, 0.6), 0.4 + n * 0.3 - worn * 0.1, 0.8
	end },
	sandbag = { 4, function(u, v)
		local weave = sin(u * 256 * pi) * sin(v * 256 * pi) * 0.5 + 0.5
		local n, fold, big = fbm(u, v, 24, 295), fbm(u, v, 8, 297), fbm(u, v, 3, 299)
		local thread = stripes(u, v, 128, 301)
		return fold * 0.9 + n * 0.3 + weave * 0.05 + thread * 0.04, 62, 50, 32, clamp((0.62 - fold) * 0.7 + (0.5 - big) * 0.7 + (1 - weave) * 0.12 + thread * 0.14, 0, 0.6), 0.95, 0
	end },
	marble = { 0.5, function(u, v)
		local vein = smooth(0.03, 0, abs(fbm(u, v, 4, 301) - 0.5)) * 0.6 + smooth(0.02, 0, abs(fbm(u, v, 6, 305) - 0.5)) * 0.3
		local fx, fy = u * 2 % 1, v * 2 % 1
		local seam = min(fx, 1 - fx, fy, 1 - fy) < 0.006 and 1 or 0
		local slab = cell(floor(u * 2), floor(v * 2), 8, 307)
		return 0.5 - seam * 0.2, 66, 62, 62, clamp(vein * 0.36 + seam * 0.5 + slab * 0.08 + (0.5 - fbm(u, v, 3, 309)) * 0.3, 0, 0.7), 0.14 + seam * 0.4, 0
	end },
	broken = { 3, function(u, v)
		local p, id = pebbles(u, v, 48, 351)
		local a, jd = pebbles(u, v, 128, 353)
		local n, big, low = fbm(u, v, 16, 355), fbm(u, v, 5, 357), fbm(u, v, 3, 359)
		local stone = smooth(0.34, 0.16, p) * smooth(0.4, 0.6, big) * (id > 0.4 and 1 or 0)
		local hole = smooth(0.12, 0.05, a) * (jd > 0.82 and 1 or 0)
		local tone = 172 + (n - 0.5) * 50 + (low - 0.5) * 44 + (jd - 0.5) * 16 + stone * (id - 0.76) * 90 - hole * 46
		return 0.4 + n * 0.6 + big * 0.3 + stone * 0.12 - hole * 0.2, tone + 1, tone, tone - 5, 0.9, 0.95, 0
	end },
	burnt = { 2.4, function(u, v)
		local n, big = fbm(u, v, 24, 361), fbm(u, v, 5, 363)
		local rusty = smooth(0.46, 0.7, big * 0.6 + n * 0.4) * 0.85
		local ash = smooth(0.56, 0.74, fbm(u, v, 6, 365) * 0.7 + n * 0.3) * 0.7
		local p, id = pebbles(u, v, 48, 367)
		local blister = smooth(0.3, 0.1, p) * (id > 0.7 and 1 or 0) * (1 - rusty)
		local r, g, b = rust(n)
		r, g, b = r * 0.84, g * 1.04, b * 1.2
		local s = 40 + n * 24
		r, g, b = s + 2 + (r - s) * rusty, s + (g - s) * rusty, s - 2 + (b - s) * rusty
		return 0.4 + n * 0.3 + rusty * n * 0.4 + blister * 0.2, r + (124 - r) * ash, g + (118 - g) * ash, b + (112 - b) * ash, 0.72 + rusty * 0.2 + ash * 0.1, 0.8 + rusty * 0.15, 0.25 * (1 - rusty) * (1 - ash)
	end },
	felt = { 2, function(u, v)
		local p, id = pebbles(u, v, 64, 341)
		local n, big = fbm(u, v, 12, 343), fbm(u, v, 3, 345)
		local f = v * 4 % 1
		local seam = f < 0.03 and 1 or 0
		local stone = smooth(0.4, 0.2, p) * id
		local tone = 84 + stone * 26 + (n - 0.5) * 40 + (big - 0.5) * 46 - seam * 34
		return 0.4 + stone * 0.14 + n * 0.2 + f * 0.16 - seam * 0.2, tone + 3, tone, tone - 4, 0.86, 0.94, 0
	end },
	canvas = { 1.4, function(u, v)
		local weave = (sin(u * 256 * pi) + sin(v * 256 * pi)) * 0.25 + 0.5
		local n, big = fbm(u, v, 6, 351), fbm(u, v, 3, 353)
		local band = floor(u * 8) % 2 == 0
		local e = 0.5 + weave * 0.1 + n * 0.3
		if band then return e, 236 - (1 - big) * 60, 228 - (1 - big) * 62, 210 - (1 - big) * 64, 0.92, 0.95, 0 end
		return e, 40, 32, 26, clamp((0.62 - n) * 0.5 + (0.5 - big) * 0.4, 0, 0.5), 0.95, 0
	end },
	banner = { 0.8, function(u, v)
		local weave = (sin(u * 256 * pi) + sin(v * 256 * pi)) * 0.25 + 0.5
		local x, y = u - 0.5, v - 0.35
		local a, r = math.atan2(y, x), sqrt(x * x + y * y)
		local point = abs((a / (pi * 2) * 5 + 0.25) % 1 - 0.5) * 2
		local star = r < 0.055 + point * 0.09
		local ring = r > 0.175 and r < 0.2
		local band = v < 0.045 or v > 0.655 or u < 0.03
		local e = 0.5 + weave * 0.14
		if star or ring or band then return e, 240, 232, 208, 0.94, 0.9, 0 end
		return e, 30, 26, 24, clamp((0.5 - fbm(u, v, 3, 357)) * 0.5, 0, 0.3), 0.92, 0
	end },
	leaves = { 5, function(u, v)
		local h, id, side = strewn(u, v, 14, 0.8, 0.34, 361)
		local g, jd, ride = strewn(u, v, 14, 0.8, 0.34, 367)
		if g >= 0 and (h < 0 or jd > id) then h, id, side = g, jd, ride end
		local n = fbm(u, v, 6, 363)
		if h < 0 then return 0.05, 8, 12, 6, 0.86, 0.95, 0 end
		local rib = abs(side) < 0.06 and 0.12 or 0
		local e = 0.3 + h * 0.2 + id * 0.45 - rib * 0.5
		if id > 0.55 then return e, 214, 226, 130, (id - 0.55) * 0.5 + rib + n * 0.08, 0.6, 0 end
		return e, 8, 16, 8, clamp((0.6 - id) * 0.95 - rib + (0.5 - n) * 0.2, 0, 0.75), 0.68, 0
	end },
	bark = { 6, function(u, v)
		local n = fbm(u, v, 8, 371)
		local r = drawn((u + n * 0.05) % 1, v, 32, 4, 373) * 0.6 + drawn((u + n * 0.03) % 1, v, 64, 8, 375) * 0.4
		local crack = smooth(0.5, 0.3, r)
		local moss = smooth(0.62, 0.7, fbm(u, v, 4, 377))
		if moss > 0.5 and crack < 0.4 then return 0.6 + r * 0.3, 96, 108, 62, 0.42, 0.97, 0 end
		if r > 0.62 then return 0.5 + r * 0.4, 190, 172, 148, (r - 0.62) * 1.1, 0.94, 0 end
		return 0.5 + r * 0.4 - crack * 0.4, 22, 16, 12, 0.1 + crack * 0.6, 0.96, 0
	end },
}
local function wear(u, v)
	local bend, bend2 = fbm(u, v, 6, 401) - 0.5, fbm(u, v, 6, 403) - 0.5
	local p, _, q = pebbles((u + bend * 0.16) % 1, (v + bend2 * 0.16) % 1, 6, 405)
	local a, _, b = pebbles((u + bend2 * 0.09) % 1, (v + bend * 0.09) % 1, 10, 407)
	local part = smooth(0.46, 0.6, fbm(u, v, 4, 409))
	local crack = max(smooth(0.036, 0.006, q - p) * part, smooth(0.034, 0.008, b - a) * smooth(0.6, 0.7, fbm(u, v, 4, 411)) * 0.8)
	local run = clamp(stripes(u, v, 64, 413) * 0.55 + stripes(u, v, 24, 415) * 0.45, 0, 1)
	return fbm(u, v, 3, 417), crack, run, clamp((fbm(u, v, 4, 419) - 0.5) * 2.4 + 0.5, 0, 1)
end
local function pack(strength, f)
	local color, normal, extra, h = buffer.create(N * N * 4), buffer.create(N * N * 4), buffer.create(N * N * 4), buffer.create(N * N * 4)
	for y = 0, N - 1 do
		for x = 0, N - 1 do
			local o = (y * N + x) * 4
			local e, cr, cg, cb, ca, rough, metal, emit = f(x / N, y / N)
			put(h, o, e)
			buffer.writeu32(color, o, bit32.bor(floor(clamp(cr, 0, 255)), floor(clamp(cg, 0, 255)) * 256, floor(clamp(cb, 0, 255)) * 65536, floor(clamp(ca, 0, 1) * 255) * 16777216))
			buffer.writeu32(extra, o, bit32.bor(floor(clamp(rough, 0, 1) * 255), floor(clamp(metal, 0, 1) * 255) * 256, floor(clamp(emit or 0, 0, 1) * 255) * 65536, floor(clamp(e, 0, 1) * 255) * 16777216))
		end
	end
	strength *= N / 256
	for y = 0, N - 1 do
		local up, row, down = (y - 1) % N * N, y * N, (y + 1) % N * N
		for x = 0, N - 1 do
			local dx = (get(h, (row + (x - 1) % N) * 4) - get(h, (row + (x + 1) % N) * 4)) * strength
			local dy = (get(h, (up + x) * 4) - get(h, (down + x) * 4)) * strength
			local l = sqrt(dx * dx + dy * dy + 1)
			buffer.writeu32(normal, (row + x) * 4, bit32.bor(floor((dx / l * 0.5 + 0.5) * 255), floor((dy / l * 0.5 + 0.5) * 255) * 256))
		end
	end
	return Host.skinPack(color, normal, extra)
end
local function masks()
	local color, normal = buffer.create(N * N * 4), buffer.create(N * N * 4)
	for y = 0, N - 1 do
		for x = 0, N - 1 do
			local stain, crack, run, patch = wear(x / N, y / N)
			local o, g = (y * N + x) * 4, floor(clamp(stain, 0, 1) * 255)
			buffer.writeu32(color, o, bit32.bor(g, g * 256, g * 65536, floor(crack * 255) * 16777216))
			buffer.writeu32(normal, o, bit32.bor(floor(run * 255), floor(patch * 255) * 256))
		end
	end
	return Host.skinPack(color, normal, normal)
end

local means = {}
function Surfaces.mean(name, c)
	local m = means[name]
	local k = 1 - m[4]
	return Color3.new(sqrt(c.R * c.R * k + m[1]), sqrt(c.G * c.G * k + m[2]), sqrt(c.B * c.B * k + m[3]))
end

function Surfaces.build()
	local list = {}
	for _, g in ground do table.insert(list, g) end
	for _, name in { "a_facade", "a_tower", "asphalt", "mark" } do table.insert(list, { name, recipes[name][1], recipes[name][2] }) end
	table.insert(list, { "wear" })
	for _, name in { "leaves", "bark", "burnt" } do table.insert(list, { name, more[name][1], more[name][2] }) end
	local fixed, names = {}, {}
	for _, r in list do fixed[r[1]] = true end
	for _, t in { recipes, more } do
		for name, r in t do if not fixed[name] then table.insert(names, { name, r[1], r[2] }) end end
	end
	table.sort(names, function(a, b) return a[1] < b[1] end)
	for _, r in names do table.insert(list, r) end
	local path = `cache/skins{VERSION}.bin`
	local store = Host.read(path)
	local size
	if not store or buffer.readu32(store, 0) ~= #list or (buffer.len(store) - 4) % #list ~= 0 then
		store = nil
		for i, r in list do
			local one = r[2] and pack(r[2], r[3]) or masks()
			size = buffer.len(one)
			store = store or buffer.create(4 + size * #list)
			buffer.copy(store, 4 + (i - 1) * size, one)
		end
		buffer.writeu32(store, 0, #list)
		Host.write(path, store)
		fields = {}
	end
	size = (buffer.len(store) - 4) // #list
	for i, r in list do
		local at = 4 + (i - 1) * size
		Surfaces[r[1]] = Host.skin(r[1], store, at)
		local dot = at + size // 3 - 16
		local a, c = buffer.readu8(store, dot) / 255, buffer.readu16(store, dot + 8)
		means[r[1]] = { ((c // 2048) / 31) ^ 2 * a, ((c // 32 % 64) / 63) ^ 2 * a, ((c % 32) / 31) ^ 2 * a, a }
	end
end

return Surfaces
