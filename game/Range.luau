--!native
local Mesh, Surfaces, Land = require("./Mesh"), require("./Surfaces"), require("./Land")
local V, CF, A, rgb = Vector3.new, CFrame.new, CFrame.Angles, Color3.fromRGB
local Range = { points = { 0 }, targets = {}, crates = {}, guest = false, tell = nil }
local rng
local SOLID = 1 + 2 + 4
local cube, disc, post, hut, smoke, spark, dust
local byId, spawned = {}, {}

local function shapes()
	local b = Mesh.new()
	b:box(CF(0, 0, 0), V(1, 1, 1), rgb(255, 255, 255), 0.03)
	cube = b:bake().id
	b = Mesh.new()
	for i, c in { rgb(214, 60, 46), rgb(240, 236, 226), rgb(214, 60, 46) } do b:cyl(V(0, 1.4, i * 0.03), V(0, 1.4, i * 0.03 + 0.1), 1.9 - i * 0.5, c, 28) end
	disc = b:bake().id
	b = Mesh.new()
	b:cyl(V(0, -5, 0), V(0, 0, 0), 0.14, rgb(120, 88, 58), 8)
	post = b:bake().id
	b = Mesh.new()
	local wood, roof = rgb(176, 142, 98), rgb(112, 76, 54)
	b:box(CF(0, -0.8, 0), V(11, 2, 9), rgb(138, 134, 126), 0.05)
	b:box(CF(0, 4, -3.7), V(10, 8, 0.6), wood, 0.04)
	for x = -1, 1, 2 do
		b:box(CF(x * 4.7, 4, 0), V(0.6, 8, 8), wood, 0.04)
		b:box(CF(x * 3.4, 4, 3.7), V(3.2, 8, 0.6), wood, 0.04)
	end
	b:box(CF(0, 7.2, 3.7), V(3.6, 1.6, 0.6), wood, 0.04)
	b:box(CF(0, 8.3, 0), V(12, 0.6, 10), roof, 0.08)
	hut = b:bake()
	smoke = Host.kind({ sprite = 0, size0 = 0.4, size1 = 1.8, life0 = 0.3, life1 = 0.7, speed0 = 2, speed1 = 5, spread = 0.6, drag = 3, alpha = 0.5, lit = 1, color0 = rgb(190, 186, 176) })
	spark = Host.kind({ sprite = 2, size0 = 0.12, size1 = 0.02, life0 = 0.15, life1 = 0.4, speed0 = 14, speed1 = 34, spread = 0.8, gravity = 60, stretch = 0.03, additive = 1, color0 = rgb(255, 200, 120) })
	dust = Host.kind({ sprite = 1, size0 = 0.3, size1 = 1.2, life0 = 0.2, life1 = 0.5, speed0 = 4, speed1 = 9, spread = 0.5, drag = 4, alpha = 0.6, lit = 1, color0 = rgb(130, 108, 78) })
end
local function put(...) local id = Host.spawn(...) table.insert(spawned, id) return id end
function Range.build()
	if not cube then shapes() end
	for _, id in spawned do Host.remove(id) end
	for _, c in Range.crates do if c.id then Host.remove(c.id) end end
	spawned, byId, Range.targets, Range.crates, rng = {}, {}, {}, {}, Random.new(Land.seed)
	Range.hut = CF(-22, Land.height(-22, 12), 12) * A(0, 0.6, 0)
	for _, id in Mesh.place(hut, Range.hut, nil, Surfaces.planks) do table.insert(spawned, id) end
	for i = 1, 7 do
		local a = (i - 4) * 0.28
		local far = 34 + i % 3 * 14
		local x, z = math.sin(a) * far, 24 - math.cos(a) * far
		local at = CF(x, Land.height(x, z) + 5, z) * A(0, a * -1, 0)
		put(post, at, nil, nil, Surfaces.planks or 0, SOLID)
		local t = { at = at, up = true, timer = 0, turn = 0 }
		t.id = put(disc, at, nil, nil, 0, SOLID)
		byId[t.id] = t
		table.insert(Range.targets, t)
	end
	for _, q in { { -9, 4 }, { 11, 0 }, { 22, -10 } } do
		for x = 0, 2 do for y = 0, 2 - x do
			local px, pz = q[1] + x * 3.1, q[2]
			local c = { size = V(3, 3, 3), color = rgb(rng:NextInteger(150, 190), rng:NextInteger(112, 132), 78), hp = 3 }
			c.cf = CF(px, Land.height(q[1], pz) + 1.5 + y * 3, pz) * A(0, rng:NextNumber(-0.1, 0.1), 0)
			c.id = Host.spawn(cube, c.cf, c.size, c.color, Surfaces.planks or 0, SOLID)
			byId[c.id] = c
			table.insert(Range.crates, c)
		end end
	end
end
local function smash(c, way)
	byId[c.id] = nil
	Host.remove(c.id)
	c.id = nil
	Host.play("crack" .. rng:NextInteger(1, 3), c.cf.Position, 0.9)
	Host.emit(dust, c.cf.Position, V(0, 1, 0), 14, 2)
	for x = -1, 1 do for y = -1, 1 do for z = -1, 1 do
		Host.debris(cube, c.cf * CF(x, y, z), V(0.9, 0.9, 0.9), c.color, Surfaces.planks or 0, way * rng:NextNumber(8, 24) + V(x, y + 1, z) * 9, V(z, x, y) * 5, rng:NextNumber(5, 9))
	end end end
end
local function damage(c, hp, way)
	c.hp = hp
	Host.play("thump", c.cf.Position, 0.6)
	if hp <= 0 and c.id then smash(c, way) end
end
local function knock(t)
	t.up, t.timer = false, 3
	Host.play("ding", t.at.Position, 0.8)
	Host.emit(smoke, t.at * V(0, 1.4, 0.3), t.at.LookVector * -1, 5, 1)
end
local function score(who, n) Range.points[who] = (Range.points[who] or 0) + n end
function Range.shot(from, way, muzzle, who)
	local at, normal, id = Host.ray(from, way * 600, 4)
	Host.beam(muzzle, at or from + way * 600, 0.03, rgb(255, 214, 150), 0.05, 2)
	if not at then return end
	Host.emit(spark, at, normal, 6, 1)
	local hit = byId[id]
	if not hit then Host.emit(dust, at, normal, 5, 1) return end
	if not who then return end
	if hit.hp then
		damage(hit, hit.hp - 1, way)
		if hit.hp <= 0 then score(who, 1) end
	elseif hit.up then knock(hit) score(who, 5) end
end
function Range.fire(from, way, muzzle)
	Range.shot(from, way, muzzle, not Range.guest and 1 or nil)
	if Range.tell then Range.tell(from, way) end
end
function Range.state()
	local up, hp = {}, {}
	for i, t in Range.targets do up[i] = t.up end
	for i, c in Range.crates do hp[i] = c.hp end
	return { up = up, hp = hp }
end
function Range.apply(s)
	for i, t in Range.targets do if t.up and not s.up[i] then knock(t) end t.up = s.up[i] end
	for i, c in Range.crates do if s.hp[i] < c.hp then damage(c, s.hp[i], V(0, 0, -1)) end end
end
local function floor(c)
	local p = c.cf.Position
	local top = Land.height(p.X, p.Z)
	for _, o in Range.crates do
		local q = o.cf.Position
		if o.id and q.Y < p.Y - 1 and math.abs(q.X - p.X) < 2.6 and math.abs(q.Z - p.Z) < 2.6 then top = math.max(top, q.Y + o.size.Y / 2) end
	end
	return top + c.size.Y / 2
end
local function settle(c, dt)
	local y, low = c.cf.Position.Y, floor(c)
	if y - low < 0.01 then return end
	c.fall = (c.fall or 0) + 120 * dt
	local down = math.min(c.fall * dt, y - low)
	c.cf -= V(0, down, 0)
	Host.move(c.id, c.cf)
	if down == y - low then
		c.fall = nil
		Host.play("thump", c.cf.Position, 0.8)
		Host.emit(dust, c.cf * V(0, -c.size.Y / 2, 0), V(0, 1, 0), 8, 2)
	end
end
function Range.update(dt)
	for _, c in Range.crates do if c.id then settle(c, dt) end end
	for _, t in Range.targets do
		if not t.up and not Range.guest then t.timer -= dt if t.timer <= 0 then t.up = true end end
		local to = t.up and 0 or -math.pi / 2
		if t.turn ~= to then
			t.turn += math.clamp(to - t.turn, -dt * 9, dt * 9)
			Host.move(t.id, t.at * A(t.turn, 0, 0))
		end
	end
end
return Range
