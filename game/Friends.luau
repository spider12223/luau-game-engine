--!native
local Wire, Mesh, Player, Range, Land = require("./Wire"), require("./Mesh"), require("./Player"), require("./Range"), require("./Land")
local V, CF, A, rgb = Vector3.new, CFrame.new, CFrame.Angles, Color3.fromRGB
local Friends = { list = {}, me = 1, state = "alone" }
local VERSION, RATE = 1, 1 / 15
local PORT = tonumber(Host.arg("port") or "")
local colors = { rgb(66, 122, 214), rgb(214, 92, 60), rgb(82, 170, 92), rgb(226, 178, 62), rgb(150, 96, 200), rgb(70, 180, 190) }
local since = 0
local people = {}

local function look(id)
	local k = (id - 1) % #colors + 1
	if people[k] then return people[k] end
	local b = Mesh.new()
	local skin, cloth, dark = rgb(236, 196, 150), colors[k], rgb(70, 74, 84)
	b:box(CF(0, 3, 0), V(2, 2, 1), cloth, 0.05)
	for x = -1, 1, 2 do
		b:box(CF(x * 0.5, 1, 0), V(0.96, 2, 1), dark, 0.05)
		b:box(CF(x * 1.5, 3, 0), V(0.96, 2, 1), skin, 0.05)
	end
	b:box(CF(0, 4.6, 0), V(1.2, 1.2, 1.2), skin, 0.18)
	people[k] = b:bake().id
	return people[k]
end
local function drop(id)
	local f = Friends.list[id]
	if f then Host.remove(f.model) Friends.list[id] = nil end
end
local function finite(n, most) return type(n) == "number" and n >= -most and n <= most end
local function point(v, most) return typeof(v) == "Vector3" and finite(v.X, most) and finite(v.Y, most) and finite(v.Z, most) end
local function real(m) return point(m.pos, 1e4) and finite(m.yaw, 7) and finite(m.pitch, 2) end
local function fair(f, m)
	if not (point(m.from, 1e4) and point(m.way, 1.1)) or math.abs(m.way.Magnitude - 1) > 0.01 or (m.from - f.to).Magnitude > 12 then return false end
	local t = Host.now()
	if (f.ready or 0) > t + 0.4 then return false end
	f.ready = math.max(f.ready or 0, t) + 0.13
	return true
end
local function hear(id, m)
	local f = Friends.list[id]
	if not f then
		f = { pos = m.pos, yaw = m.yaw, shots = 0, model = Host.spawn(look(id), CF(m.pos), nil, nil, 0, 1 + 4) }
		Friends.list[id] = f
	end
	f.to, f.turn, f.pitch = m.pos, m.yaw, m.pitch
end
local function heard(f, m, who)
	f.shots += 1
	Host.play("rifle_npc" .. math.random(1, 4), m.from, 1, 1, false, 14, 500)
	Range.shot(m.from, m.way, m.from + m.way * 2, who)
end
local function mine() return { t = "me", id = Friends.me, pos = Player.pos, yaw = Player.yaw % (2 * math.pi), pitch = Player.pitch, points = Range.points[Friends.me] or 0 } end
local function post(id, m) local data, n = Wire.pack(m) Host.post(id, data, n) end
local function others(m, but) for id in Friends.list do if id ~= but then post(id - 1, m) end end end
local function ready(state)
	Friends.state, Range.guest = state, state == "guest"
	Range.tell = function(from, way)
		local m = { t = "shot", id = Friends.me, from = from, way = way }
		if Friends.host then others(m) else post(0, m) end
	end
end
Friends.post = post

function Friends.open()
	Friends.code = Host.code()
	Host.host(Friends.code, VERSION)
	Friends.host = true
	ready("host")
end
function Friends.join(code)
	Friends.code, Friends.state = code, "joining"
	Host.meet(code, VERSION)
end
function Friends.leave()
	Host.host(nil)
	for id in table.clone(Friends.list) do drop(id) end
	Range.points, Range.guest, Range.tell = { Range.points[Friends.me] or 0 }, false, nil
	Friends.host, Friends.code, Friends.me, Friends.state = nil, nil, 1, "alone"
end
function Friends.lan(host)
	if host then Friends.host = Host.serve(PORT) ready("host") elseif Host.join(PORT) then ready("guest") end
end
local function mail()
	local list = Host.mail()
	for k = 1, #list, 3 do
		local from, kind = list[k], list[k + 1]
		if Friends.host then
			local id = from + 1
			if kind == 1 then post(from, { t = "hello", you = id, seed = Land.seed, day = Land.day })
			elseif kind == 2 then drop(id) Range.points[id] = nil
			else
				local ok, m = pcall(Wire.unpack, list[k + 2])
				local f = Friends.list[id]
				if not ok or type(m) ~= "table" then continue end
				if m.t == "me" and real(m) then hear(id, m)
				elseif m.t == "shot" and f and fair(f, m) then heard(f, m, id) others({ t = "shot", id = id, from = m.from, way = m.way }, id) end
			end
		elseif kind == 2 then Friends.leave() Friends.why = "Your friend closed the game"
		elseif kind == 0 then
			local m = Wire.unpack(list[k + 2])
			if m.t == "hello" then
				Friends.me, Land.day = m.you, m.day
				Land.start(m.seed) Range.build()
				Player.place(V(0, Land.height(0, 24) + 1, 24), 0)
			elseif m.t == "shot" then if Friends.list[m.id] then heard(Friends.list[m.id], m) end
			elseif m.t == "all" then
				local here = {}
				for _, q in m.list do here[q.id], Range.points[q.id] = true, q.points if q.id ~= Friends.me then hear(q.id, q) end end
				for id in table.clone(Friends.list) do if not here[id] then drop(id) end end
				Range.apply(m.range)
			end
		end
	end
end
function Friends.update(dt)
	if Friends.state == "alone" then return end
	if Friends.state == "joining" then
		local state, why = Host.online()
		if state == "joined" then ready("guest") elseif state == "failed" then Friends.leave() Friends.why = why end
	end
	mail()
	since += dt
	if since >= RATE then
		since = 0
		if Friends.host then
			local all = { mine() }
			for id, f in Friends.list do table.insert(all, { id = id, pos = f.to, yaw = f.turn, pitch = f.pitch, points = Range.points[id] or 0 }) end
			others({ t = "all", list = all, range = Range.state() })
		elseif Friends.state == "guest" then post(0, mine()) end
	end
	local k = 1 - math.exp(-14 * dt)
	for _, f in Friends.list do
		f.pos = f.pos:Lerp(f.to, k)
		f.yaw += ((f.turn - f.yaw + math.pi) % (2 * math.pi) - math.pi) * k
		Host.move(f.model, CF(f.pos) * A(0, f.yaw, 0))
	end
end
return Friends
