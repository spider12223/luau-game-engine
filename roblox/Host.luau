--!native
--!optimize 2
local Host = { roblox = true }
local Info = require("./Info")
local Run, Input, Lighting, Assets, Texts, Players, Sounds = game:GetService("RunService"), game:GetService("UserInputService"), game:GetService("Lighting"), game:GetService("AssetService"), game:GetService("TextService"), game:GetService("Players"), game:GetService("SoundService")
local V, CF, A, rgb = Vector3.new, CFrame.new, CFrame.Angles, Color3.new
local min, max, floor, clamp, band = math.min, math.max, math.floor, math.clamp, bit32.band
local ONE, TINY, AWAY = V(1, 1, 1), V(0.05, 0.05, 0.05), CF(0, 9000, 0)
local rng = Random.new()
local start = os.clock()
local world = Instance.new("Folder")
world.Name = "World"
world.Parent = workspace
local base = Instance.new("Part")
base.Anchored, base.CanCollide, base.CanQuery, base.CanTouch, base.Transparency, base.Size, base.CFrame = true, false, false, false, 1, ONE, CF(0, 0, 0)
base.Name, base.Parent = "Effects", workspace
local said = {}
local function once(text) if not said[text] then said[text] = true warn(text) end end

function Host.now() return os.clock() - start end
Host.work = os.clock
function Host.arg(name) return Info.args[name] end
function Host.log(level, topic, ...) (level == "ERROR" and warn or print)(topic, ...) end
function Host.expect(what, ok, more) (ok and print or warn)((ok and "ok   " or "FAILED ") .. what, more or "") return ok end
function Host.describe() end
function Host.shot() end
function Host.quit() if Players.LocalPlayer then Players.LocalPlayer:Kick("Thanks for playing") end end

local meshes, things, free, byPart = {}, {}, {}, {}
local parts, places = {}, {}
function Host.mesh(points, normals, colors, triangles, double)
	local lo, hi = points[1], points[1]
	for _, p in points do lo, hi = lo:Min(p), hi:Max(p) end
	local mid = (lo + hi) / 2
	local e = Assets:CreateEditableMesh()
	if not e then error("Roblox has no memory left for shapes", 2) end
	local v, n, c, w = table.create(#points), table.create(#points), table.create(#points), table.create(#points)
	for i, p in points do
		local k = normals[i]
		local x, y, z = math.abs(k.X), math.abs(k.Y), math.abs(k.Z)
		local uv = if y >= x and y >= z then Vector2.new(p.X, p.Z) elseif x > z then Vector2.new(p.Z * -math.sign(k.X), -p.Y) else Vector2.new(p.X * math.sign(k.Z), -p.Y)
		v[i], n[i], c[i], w[i] = e:AddVertex(p - mid), e:AddNormal(k), e:AddColor(colors[i], 1), e:AddUV(uv / 8)
	end
	for _, t in triangles do
		local a, b, d = t[1], t[2], t[3]
		if points[a] == points[b] or points[b] == points[d] or points[a] == points[d] then continue end
		local f = e:AddTriangle(v[a], v[b], v[d])
		e:SetFaceNormals(f, { n[a], n[b], n[d] })
		e:SetFaceColors(f, { c[a], c[b], c[d] })
		e:SetFaceUVs(f, { w[a], w[b], w[d] })
	end
	local shape = Content.fromObject(e)
	local ok, result, baked = pcall(function() return Assets:CreateDataModelContentAsync(shape) end)
	ok = ok and result == Enum.CreateContentResult.Success
	if not ok then once(`shapes are not baked, so they have no shadows: {result}`) end
	local part = Assets:CreateMeshPartAsync(ok and baked or shape, { CollisionFidelity = Enum.CollisionFidelity.Box })
	if ok then e:Destroy() end
	part.Anchored, part.CanTouch, part.Material, part.Color = true, false, Enum.Material.SmoothPlastic, rgb(1, 1, 1)
	if double then pcall(function() part.DoubleSided = true end) end
	table.insert(meshes, { part = part, mid = mid, size = part.Size, spare = {} })
	return #meshes, lo, hi
end
local function dress(p, color, skin, flags, glow, coat, alpha)
	local m = (glow or 0) > 1 and Enum.Material.Neon or typeof(skin) == "EnumItem" and skin or Enum.Material.SmoothPlastic
	color = color or rgb(1, 1, 1)
	p.Color = m == Enum.Material.Neon and color:Lerp(rgb(0, 0, 0), (glow or 0) > 2 and 0.15 or 0.4) or color
	p.Material = m
	p.Transparency = 1 - (alpha or 1)
	p.Reflectance = m == Enum.Material.Neon and 0 or (coat or 0) * 0.05
	p.CastShadow = band(flags, 1) > 0 and p.Size.Magnitude > 4
	p.CanCollide = band(flags, 2) > 0
	p.CanQuery = band(flags, 6) > 0
end
local function make(m, cf, scale)
	local p = m.part:Clone()
	p.Size = (m.size * scale):Max(TINY)
	p.CFrame = cf * CF(m.mid * scale)
	return p
end
local function veil(q) q.part.Transparency, q.part.CastShadow = q.hidden and 1 or 1 - q.alpha, q.shade and not q.hidden end
local function thing(id) return things[id] or error(`object {id} does not exist`, 3) end
function Host.spawn(mesh, cf, scale, color, skin, flags, glow, coat, _, alpha, hidden)
	local m = meshes[mesh] or error(`mesh {mesh} does not exist`, 2)
	scale = scale or ONE
	local p = make(m, cf, scale)
	dress(p, color, skin, flags or 1, glow, coat, alpha)
	local id = table.remove(free) or #things + 1
	things[id] = { part = p, mesh = mesh, scale = scale, color = p.Color, off = CF(m.mid * scale), alpha = alpha or 1, shade = p.CastShadow, hidden = hidden }
	byPart[p] = id
	if hidden then veil(things[id]) end
	p.Parent = world
	return id
end
function Host.remove(id)
	local q = thing(id)
	byPart[q.part] = nil
	q.part:Destroy()
	things[id] = false
	table.insert(free, id)
end
local function go(part, cf) table.insert(parts, part) table.insert(places, cf) end
function Host.move(id, cf, scale)
	local q = thing(id)
	if scale and scale ~= q.scale then
		local m = meshes[q.mesh]
		q.scale, q.off, q.part.Size = scale, CF(m.mid * scale), (m.size * scale):Max(TINY)
	end
	go(q.part, cf * q.off)
end
function Host.look(id, color, glow, alpha, skin)
	local q = thing(id)
	local p = q.part
	if color then p.Color = color end
	if alpha then q.alpha = alpha veil(q) end
	if skin then p.Material = typeof(skin) == "EnumItem" and skin or Enum.Material.SmoothPlastic end
	if glow and glow > 0.2 then p.Material = Enum.Material.Neon end
end
function Host.show(id, on) local q = thing(id) if (not q.hidden) ~= (not not on) then q.hidden = not on veil(q) end end
function Host.flags(id, n) local q = thing(id) local p = q.part q.shade, p.CanCollide, p.CanQuery = band(n, 1) > 0 and p.Size.Magnitude > 4, band(n, 2) > 0, band(n, 6) > 0 veil(q) end
function Host.crowd(data, count)
	for i = 0, count - 1 do
		local o = i * 28
		local q, mesh = thing(buffer.readi32(data, o)), buffer.readi32(data, o + 4)
		if mesh ~= q.mesh and mesh > 0 then
			local m, old = meshes[mesh], q.part
			local p = table.remove(m.spare)
			if not p then p = make(m, AWAY, q.scale) p.CanCollide, p.CanQuery = false, false p.Parent = world end
			if p.Color ~= q.color then p.Color = q.color end
			if p.Transparency ~= (q.hidden and 1 or 0) then p.Transparency = q.hidden and 1 or 0 end
			go(old, AWAY)
			table.insert(meshes[q.mesh].spare, old)
			byPart[p], byPart[old] = byPart[old], nil
			q.part, q.mesh, q.off = p, mesh, CF(m.mid * q.scale)
		end
		go(q.part, CF(buffer.readf32(data, o + 8), buffer.readf32(data, o + 12), buffer.readf32(data, o + 16)) * A(0, buffer.readf32(data, o + 20), 0) * A(buffer.readf32(data, o + 24), 0, 0) * q.off)
	end
end

local seen, hard = RaycastParams.new(), RaycastParams.new()
for _, q in { seen, hard } do q.FilterType, q.FilterDescendantsInstances = Enum.RaycastFilterType.Include, { world, workspace.Terrain } end
hard.RespectCanCollide = true
function Host.ray(from, way, flags)
	local hit = workspace:Raycast(from, way, band(flags or 4, 4) > 0 and seen or hard)
	if hit then return hit.Position, hit.Normal, byPart[hit.Instance] or 0, hit.Distance end
	return nil
end

local M = Enum.Material
local grounds = { M.Grass, M.Sand, M.LeafyGrass, M.Snow, M.Ground, M.Mud, M.Pavement, M.Asphalt }
local tiles, last = {}, nil
local RISE = 2.15
local function heightIn(t, x, z)
	local fx, fz = (x - t.x) / t.step + 1, (z - t.z) / t.step + 1
	local i, j = floor(fx), floor(fz)
	local a, b, g = fx - i, fz - j, t.n + 3
	local o = (i * g + j) * 4
	local h1, h2, h3, h4 = buffer.readf32(t.h, o), buffer.readf32(t.h, o + g * 4), buffer.readf32(t.h, o + 4), buffer.readf32(t.h, o + g * 4 + 4)
	return (h1 + (h2 - h1) * a) * (1 - b) + (h3 + (h4 - h3) * a) * b
end
local function inside(t, x, z) return x >= t.x and z >= t.z and x < t.x + t.n * t.step and z < t.z + t.n * t.step end
function Host.height(x, z)
	if not (last and inside(last, x, z)) then
		last = nil
		for _, t in tiles do if inside(t, x, z) and (not last or t.step < last.step) then last = t end end
		if not last then return nil end
	end
	local y = heightIn(last, x, z)
	return y, V(heightIn(last, max(x - 0.5, last.x), z) - y, 0.5, heightIn(last, x, max(z - 0.5, last.z)) - y).Unit
end
function Host.terrain(key, x0, z0, step, n, h, ground)
	local t = { x = x0, z = z0, step = step, n = n, h = buffer.create(buffer.len(h)) }
	buffer.copy(t.h, 0, h)
	tiles[key], last = t, nil
	local lo, hi = 0, 0
	for i = 0, (n + 3) ^ 2 - 1 do local y = buffer.readf32(h, i * 4) lo, hi = min(lo, y), max(hi, y) end
	local side, y0 = floor(n * step / 4), floor((lo - RISE) / 4) * 4 - 4
	local tall = floor((hi - y0) / 4) + 2
	local what, full = table.create(side), table.create(side)
	for i = 1, side do
		what[i], full[i] = table.create(tall), table.create(tall)
		for k = 1, tall do what[i][k], full[i][k] = table.create(side, M.Air), table.create(side, 0) end
		for j = 1, side do
			local y = heightIn(t, x0 + i * 4 - 2, z0 + j * 4 - 2) - RISE
			local o = (floor((i * 4 - 2) / step) * (n + 1) + floor((j * 4 - 2) / step)) * 8
			local best, much = 1, 0
			for q = 0, 7 do local w = buffer.readu8(ground, o + q) if w > much then best, much = q + 1, w end end
			for k = 1, tall do
				local bottom = y0 + (k - 1) * 4
				local fill = clamp((y - bottom) / 4, 0, 1)
				if fill > 0 then what[i][k][j], full[i][k][j] = grounds[best], fill
				elseif bottom < 0 then what[i][k][j], full[i][k][j] = M.Water, 1 end
			end
		end
	end
	workspace.Terrain:WriteVoxels(Region3.new(V(x0, y0, z0), V(x0 + side * 4, y0 + tall * 4, z0 + side * 4)), 4, what, full)
end
function Host.terrainFree(key)
	local t = tiles[key]
	if not t then return end
	tiles[key], last = nil, nil
	workspace.Terrain:FillBlock(CF(t.x + t.n * t.step / 2, 0, t.z + t.n * t.step / 2), V(t.n * t.step, 2000, t.n * t.step), M.Air)
end

local bodies = {}
local STEP = 1.2
function Host.body(pos, radius, height) table.insert(bodies, { pos = pos, r = radius or 1, h = height or 5, on = false }) return #bodies end
function Host.step(id, vel, dt, warp, height)
	local b = bodies[id]
	b.h = height or b.h
	if warp then b.pos, b.on = warp, false end
	local pos, move = b.pos, V(vel.X, 0, vel.Z) * dt
	for _ = 1, 3 do
		if move.Magnitude < 1e-3 then break end
		local hit = workspace:Blockcast(CF(pos + V(0, (b.h + STEP) / 2, 0)), V(b.r * 1.6, b.h - STEP, b.r * 1.6), move, hard)
		if not hit then pos += move break end
		local far = max(hit.Distance - 0.05, 0)
		local way = move.Unit
		pos += way * far
		local n = V(hit.Normal.X, 0, hit.Normal.Z)
		if n.Magnitude < 0.1 then break end
		n = n.Unit
		local left = way * (move.Magnitude - far)
		move = left - n * min(left:Dot(n), 0)
		vel -= n * min(vel:Dot(n), 0)
	end
	local up, y = vel.Y, pos.Y + vel.Y * dt
	local low, on = Host.height(pos.X, pos.Z) or -1e9, 0
	local hit = workspace:Blockcast(CF(pos + V(0, STEP + 0.2, 0)), V(b.r * 1.2, 0.2, b.r * 1.2), V(0, -STEP - 0.7 - max(-up * dt, 0), 0), hard)
	if hit and hit.Position.Y > low then low, on = hit.Position.Y, byPart[hit.Instance] or 0 end
	local stand = up <= 0 and y <= low + (b.on and 0.7 or 0)
	if stand then y, up = low, 0
	elseif up > 0 and workspace:Raycast(pos + V(0, b.h - 0.5, 0), V(0, 0.7 + up * dt, 0), hard) then y, up = pos.Y, 0 end
	b.pos, b.on = V(pos.X, y, pos.Z), stand
	return b.pos, V(vel.X, up, vel.Z), stand, on
end

local PIC = "rbxasset://textures/particles/"
local sprites = { [0] = "smoke_main.dds", "explosion01_core_main.dds", "sparkles_main.dds", "smoke_main.dds", "explosion01_core_main.dds", "fire_main.dds", "explosion01_shockwave_main.dds", "smoke_main.dds" }
local kinds = {}
function Host.kind(q) table.insert(kinds, { q = q, sizes = {} }) return #kinds end
local function emitter(q, k)
	local spot = Instance.new("Attachment")
	local e = Instance.new("ParticleEmitter")
	local s0, s1 = q.size0 or 1, q.size1 or q.size0 or 1
	e.Enabled, e.Texture = false, PIC .. sprites[q.sprite or 0]
	e.Size = NumberSequence.new(min(s0 * k * 2, 10), min(s1 * k * 2, 10))
	e.Lifetime = NumberRange.new(q.life0 or 1, max(q.life1 or q.life0 or 1, q.life0 or 1))
	e.Speed = NumberRange.new((q.speed0 or 0) * k, max(q.speed1 or q.speed0 or 0, q.speed0 or 0) * k)
	local wide = math.deg(math.atan(q.spread or 0)) * 1.4
	e.SpreadAngle, e.Drag, e.Acceleration = Vector2.new(wide, wide), q.drag or 0, V(0, -(q.gravity or 0), 0)
	e.Rotation, e.RotSpeed = NumberRange.new(0, 360), NumberRange.new(-(q.spin or 0) * 57, (q.spin or 0) * 57)
	e.LightEmission, e.LightInfluence = q.additive or 0, q.lit or 0
	e.Color = ColorSequence.new(q.color0 or rgb(1, 1, 1), q.color1 or q.color0 or rgb(1, 1, 1))
	e.Transparency = NumberSequence.new(1 - (q.alpha or 1), 1)
	e.Parent, spot.Parent = spot, base
	return { spot = spot, e = e }
end
function Host.emit(kind, pos, way, count, scale)
	local k = kinds[kind] or error(`particle kind {kind} does not exist`, 2)
	local n = floor(count or 1)
	if rng:NextNumber() < (count or 1) - n then n += 1 end
	if n < 1 then return end
	local size = max(floor((scale or 1) * 2 + 0.5) / 2, 0.25)
	local pool = k.sizes[size]
	if not pool then pool = { at = 0 } k.sizes[size] = pool end
	pool.at = pool.at % 10 + 1
	local q = pool[pool.at]
	if not q then q = emitter(k.q, size) pool[pool.at] = q end
	way = way and way.Magnitude > 0.01 and way.Unit or V(0, 1, 0)
	q.spot.CFrame = CFrame.lookAlong(pos, math.abs(way.Y) > 0.99 and V(1, 0, 0) or way:Cross(V(0, 1, 0)), way)
	q.e:Emit(n)
end
local beams, nextBeam = {}, 0
function Host.beam(a, b, width, color, life, power)
	nextBeam = nextBeam % 90 + 1
	local q = beams[nextBeam]
	if not q then
		q = { a = Instance.new("Attachment"), b = Instance.new("Attachment"), beam = Instance.new("Beam") }
		q.a.Parent, q.b.Parent = base, base
		q.beam.Attachment0, q.beam.Attachment1, q.beam.FaceCamera, q.beam.LightEmission, q.beam.LightInfluence, q.beam.Segments, q.beam.Transparency = q.a, q.b, true, 1, 0, 1, NumberSequence.new(0)
		q.beam.Parent = base
		beams[nextBeam] = q
	end
	q.a.Position, q.b.Position, q.left = a, b, life or 0.05
	q.beam.Width0, q.beam.Width1, q.beam.Color, q.beam.Brightness, q.beam.Enabled = width * 2, width * 2, ColorSequence.new(color), min((power or 1) * 0.5, 2), true
end
local bits, waiting = {}, {}
local BITS = 260
function Host.debris(mesh, cf, scale, color, skin, vel, spin, life)
	local p = make(meshes[mesh], cf, scale)
	dress(p, color, skin, 3)
	p.CanQuery, p.Anchored, p.CollisionGroup = false, false, "Bits"
	p.Parent = base
	p.AssemblyLinearVelocity, p.AssemblyAngularVelocity = vel, spin
	table.insert(bits, { part = p, till = os.clock() + life })
	if #bits > BITS then bits[1].part:Destroy() table.remove(bits, 1) end
end
function Host.voxel(mesh, cf, scale, color, skin, vel, spin, life, wait) table.insert(waiting, { at = os.clock() + (wait or 0), mesh, cf, scale, color, skin, vel, spin, life }) end
function Host.blast(pos, radius, power)
	for _, q in bits do
		local d = q.part.Position - pos
		local l = d.Magnitude
		if l < radius then q.part.AssemblyLinearVelocity += (d.Unit * power + V(0, power * 0.55, 0)) * (1 - l / radius) end
	end
end

local lamps, lit = {}, 0
function Host.light(pos, range, color, power)
	if lit >= 24 then return end
	lit += 1
	local q = lamps[lit]
	if not q then
		q = { spot = Instance.new("Attachment"), lamp = Instance.new("PointLight") }
		q.lamp.Parent, q.spot.Parent = q.spot, base
		lamps[lit] = q
	end
	q.spot.Position = pos
	q.lamp.Range, q.lamp.Color, q.lamp.Brightness, q.lamp.Enabled = min(range, 60), color, min(power * 0.2, 4), true
end
function Host.camera(cf, fov)
	local c = workspace.CurrentCamera
	c.CameraType, c.CFrame, c.Focus, c.FieldOfView = Enum.CameraType.Scriptable, cf, cf, fov or 70
end
local air, grade = Instance.new("Atmosphere"), Instance.new("ColorCorrectionEffect")
air.Parent, grade.Parent = Lighting, Lighting
local dressed = 0
local clockAt, tilt, sunAt = 12, 0, V(0, 0, 0)
local function aim(to)
	if (to - sunAt).Magnitude < 0.01 then return end
	sunAt = to
	local best = -2
	local function try(c, l)
		c %= 24
		Lighting.ClockTime, Lighting.GeographicLatitude = c, l
		local fit = Lighting:GetSunDirection():Dot(to)
		if fit > best then best, clockAt, tilt = fit, c, l end
	end
	try(clockAt, tilt)
	if best < 0.97 then for c = 0, 23 do for l = -80, 80, 20 do try(c, l) end end end
	local dc, dl = 1, 12
	for _ = 1, 9 do
		local c, l = clockAt, tilt
		try(c + dc, l) try(c - dc, l) try(c, l + dl) try(c, l - dl)
		if clockAt == c and tilt == l then dc /= 2 dl /= 2 end
	end
	Lighting.ClockTime, Lighting.GeographicLatitude = clockAt, tilt
end
local function paint(v) return rgb(math.sqrt(clamp(v.X, 0, 1)), math.sqrt(clamp(v.Y, 0, 1)), math.sqrt(clamp(v.Z, 0, 1))) end
function Host.env(q)
	if os.clock() < dressed then return end
	dressed = os.clock() + 0.1
	if q.sun then aim(q.sun) end
	Lighting.EnvironmentDiffuseScale, Lighting.EnvironmentSpecularScale = 0.5, 0.8
	Lighting.Brightness = (q.sunPower or 5) * 0.55
	if q.sunColor then Lighting.ColorShift_Top = paint(q.sunColor * 0.12) end
	if q.top and q.horizon then
		local sky = (q.top + q.horizon) * 0.5
		sky = sky:Lerp(ONE * ((sky.X + sky.Y + sky.Z) / 3), 0.6)
		Lighting.OutdoorAmbient = paint(sky * 0.5 * (q.ambient or 1))
		Lighting.Ambient = paint(sky * 0.1 * (q.ambient or 1))
		air.Color = paint(q.fogColor or q.horizon)
		air.Decay = paint(q.horizon)
	end
	air.Density, air.Haze = clamp((q.fog or 0.0005) * 260, 0, 0.75), 1
	Lighting.ExposureCompensation = math.log(q.exposure or 1, 2) * 0.6
	grade.Saturation, grade.Contrast = (q.saturation or 1) - 1, (q.contrast or 0) * 0.25
end

local gui = Instance.new("ScreenGui")
gui.IgnoreGuiInset, gui.ResetOnSpawn, gui.ZIndexBehavior, gui.Name = true, false, Enum.ZIndexBehavior.Global, "Screen"
local me = Players.LocalPlayer
gui.Parent = if me then me:WaitForChild("PlayerGui") else game:GetService("StarterGui")
local boxes, labels, nBox, nLabel, order = {}, {}, 0, 0, 0
local function set(q, name, value) if q[name] ~= value then q[name] = value q.o[name] = value end end
function Host.screen() local s = workspace.CurrentCamera.ViewportSize return s.X, s.Y end
function Host.rect(x, y, w, h, color, alpha, corner, border, turn)
	nBox += 1 order += 1
	local q = boxes[nBox]
	if not q then
		q = { o = Instance.new("Frame"), round = Instance.new("UICorner"), edge = Instance.new("UIStroke") }
		q.o.BorderSizePixel, q.round.Parent, q.edge.Parent, q.edge.Enabled = 0, q.o, q.o, false
		q.o.Parent = gui
		boxes[nBox] = q
	end
	set(q, "Visible", true) set(q, "ZIndex", order)
	set(q, "Position", UDim2.fromOffset(x, y)) set(q, "Size", UDim2.fromOffset(w, h)) set(q, "Rotation", math.deg(turn or 0))
	set(q, "BackgroundColor3", color) set(q, "BackgroundTransparency", (border or 0) > 0 and 1 or 1 - (alpha or 1))
	if q.corner ~= corner then q.corner = corner q.round.CornerRadius = UDim.new(0, corner or 0) end
	if (border or 0) > 0 then q.edge.Enabled, q.edge.Thickness, q.edge.Color, q.edge.Transparency = true, border, color, 1 - (alpha or 1) elseif q.edge.Enabled then q.edge.Enabled = false end
end
local widths, stored = {}, 0
function Host.textWidth(text, size, font)
	local key = `{font or 0} {size} {text}`
	local w = widths[key]
	if not w then
		if stored > 2000 then widths, stored = {}, 0 end
		w = Texts:GetTextSize(text, size, Info.fonts[(font or 0) + 1] or Info.fonts[1], Vector2.new(1e5, 1e5)).X
		widths[key] = w stored += 1
	end
	return w
end
function Host.text(text, x, y, size, color, alpha, font, align, outline)
	text = tostring(text)
	nLabel += 1 order += 1
	local w = Host.textWidth(text, size, font)
	local q = labels[nLabel]
	if not q then
		q = { o = Instance.new("TextLabel") }
		q.o.BackgroundTransparency, q.o.TextXAlignment, q.o.TextYAlignment, q.o.BorderSizePixel = 1, Enum.TextXAlignment.Left, Enum.TextYAlignment.Top, 0
		q.o.Parent = gui
		labels[nLabel] = q
	end
	set(q, "Visible", true) set(q, "ZIndex", order) set(q, "Text", text) set(q, "TextSize", size) set(q, "Font", Info.fonts[(font or 0) + 1] or Info.fonts[1])
	set(q, "Position", UDim2.fromOffset(x - w * (align or 0), y)) set(q, "Size", UDim2.fromOffset(w + 4, size * 1.3))
	set(q, "TextColor3", color) set(q, "TextTransparency", 1 - (alpha or 1)) set(q, "TextStrokeTransparency", 1 - (outline or 0.5) * 0.6 * (alpha or 1))
	return w
end

local down, pressed, released, names = {}, {}, {}, {}
local K = Enum.KeyCode
for _, k in { "Space", "Escape", "Tab", "Return", "Backspace", "Up", "Down", "Left", "Right" } do names[K[k]] = k end
names[K.LeftShift], names[K.LeftControl], names[K.LeftAlt] = "Shift", "Ctrl", "Alt"
for i = 0, 25 do local k = string.char(65 + i) names[K[k]] = k end
for i, k in { "One", "Two", "Three", "Four", "Five", "Six", "Seven", "Eight", "Nine" } do names[K[k]] = tostring(i) end
names[K.Zero] = "0"
for i = 1, 12 do names[K["F" .. i]] = "F" .. i end
local T = Enum.UserInputType
names[T.MouseButton1], names[T.MouseButton2], names[T.MouseButton3] = "MouseLeft", "MouseRight", "MouseMiddle"
local wheel, letters = 0, ""
local function name(i) return names[i.KeyCode] or names[i.UserInputType] end
Input.InputBegan:Connect(function(i)
	local k = name(i)
	if not k then return end
	down[k], pressed[k] = true, true
	if #k == 1 then letters ..= down.Shift and k or string.lower(k) elseif k == "Space" then letters ..= " " end
end)
Input.InputEnded:Connect(function(i) local k = name(i) if k then down[k], released[k] = nil, true end end)
Input.InputChanged:Connect(function(i) if i.UserInputType == T.MouseWheel then wheel += i.Position.Z end end)
Input.WindowFocusReleased:Connect(function() table.clear(down) end)
function Host.key(k) return down[k] or false, pressed[k] or false, released[k] or false end
function Host.fake(k, on) if on then down[k], pressed[k] = true, true else down[k], released[k] = nil, true end end
function Host.typed() return letters end
function Host.mouse() local p, d = Input:GetMouseLocation(), Input:GetMouseDelta() return p.X, p.Y, d.X, d.Y, wheel end
function Host.lock(on)
	local to = on and Enum.MouseBehavior.LockCenter or Enum.MouseBehavior.Default
	if Input.MouseBehavior ~= to then Input.MouseBehavior, Input.MouseIconEnabled = to, not on end
end

local voices = {}
function Host.play(name, pos, volume, pitch, loop, near, far)
	local id = Info.sounds[name]
	if not id then return 0 end
	local s = Instance.new("Sound")
	s.SoundId, s.Volume, s.PlaybackSpeed, s.Looped = id, volume or 1, pitch or 1, loop or false
	local spot
	if pos then
		spot = Instance.new("Attachment")
		spot.Position, spot.Parent = pos, base
		s.RollOffMinDistance, s.RollOffMaxDistance = near or 10, far or 260
	end
	s.Parent = spot or Sounds
	s.Ended:Once(function() (spot or s):Destroy() end)
	s:Play()
	table.insert(voices, { s = s, spot = spot })
	return #voices
end
function Host.sound(id, volume, pitch, pos) local q = voices[id] if q then q.s.Volume, q.s.PlaybackSpeed = volume or q.s.Volume, pitch or q.s.PlaybackSpeed if pos and q.spot then q.spot.Position = pos end end end
function Host.stop(id) local q = voices[id] if q then (q.spot or q.s):Destroy() voices[id] = nil end end
function Host.length() return 0 end

function Host.online() return "off", "" end
function Host.mail() return {} end
function Host.serve() return false end
function Host.join() return false end
function Host.read() return nil end
for _, k in { "write", "mirror", "sky", "volume", "mix", "post", "host", "meet", "photo", "picture", "clip", "replay", "restart", "meshFree", "skin" } do Host[k] = function() return nil end end
setmetatable(Host, { __index = function(_, k)
	once(`Host.{k} does not exist in Roblox yet`)
	return function() return nil end
end })

local function finish(dt)
	if #parts > 0 then workspace:BulkMoveTo(parts, places, Enum.BulkMoveMode.FireCFrameChanged) table.clear(parts) table.clear(places) end
	for i = nBox + 1, #boxes do set(boxes[i], "Visible", false) end
	for i = nLabel + 1, #labels do set(labels[i], "Visible", false) end
	for i = lit + 1, #lamps do lamps[i].lamp.Enabled = false end
	for _, q in beams do if q.left then q.left -= dt if q.left <= 0 then q.beam.Enabled, q.left = false, nil end end end
	local t = os.clock()
	for i = #bits, 1, -1 do if t > bits[i].till then bits[i].part:Destroy() table.remove(bits, i) end end
	for i = #waiting, 1, -1 do local q = waiting[i] if t > q.at then table.remove(waiting, i) Host.debris(table.unpack(q, 1, 8)) end end
	nBox, nLabel, lit, order, wheel, letters = 0, 0, 0, 0, 0, ""
	table.clear(pressed) table.clear(released)
end
function Host.run(frame)
	while true do
		local dt = Run.PreRender:Wait()
		local ok, why = xpcall(frame, debug.traceback, dt)
		if not ok then once(why) end
		finish(dt)
	end
end
return Host
