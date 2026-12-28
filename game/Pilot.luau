local Player, Range, Friends, Hud, Land = require("./Player"), require("./Range"), require("./Friends"), require("./Hud"), require("./Land")
local Pilot = {}
local V = Vector3.new

local function crates() local n = 0 for _, c in Range.crates do if c.id then n += 1 end end return n end
local function mine() return Range.points[Friends.me] or 0 end
local function describe()
	local up, near = 0, 1e9
	for _, t in Range.targets do if t.up then up += 1 near = math.min(near, (t.at.Position - Player.pos).Magnitude) end end
	local friends = {}
	for id, f in Friends.list do friends[`player {id}`] = f.pos end
	return { at = Player.pos, facing = Player.cam and Player.cam.LookVector, on_ground = Player.grounded, points = Range.points[Friends.me] or 0, targets_up = up, nearest_target = near, crates = crates(), friends = friends, connection = Friends.state, code = Friends.code, screen = Hud.typing and "typing a code" or Hud.paused and "paused" or "playing", hour = Land.day * 24 }
end
local function eye() return Player.pos + V(0, 4.5, 0) end
local function face(at)
	local d = (at - eye()).Unit
	Player.yaw, Player.pitch = math.atan2(-d.X, -d.Z), math.asin(d.Y)
end
local function target()
	local best, bd
	for _, t in Range.targets do 
		local to = t.at * V(0, 1.4, 0) - eye()
		local _, _, id = Host.ray(eye(), to * 1.1, 4)
		if t.up and id == t.id and (not bd or to.Magnitude < bd) then best, bd = t, to.Magnitude end
	end
	return best
end
local commands = {
	aim = function() local t = target() if not t then return "no target in sight" end face(t.at * V(0, 1.4, 0)) return "aiming at a target" end,
	crate = function() for _, c in Range.crates do if c.id then face(c.cf.Position) return "aiming at a crate" end end return "no crates left" end,
	go = function(rest) local x, z = string.match(rest, "(%S+)%s+(%S+)") x, z = tonumber(x), tonumber(z) if not z then return "go X Z" end Player.place(V(x, Land.height(x, z) + 0.05, z)) end,
	hour = function(rest) Land.day = (tonumber(rest) or 12) / 24 end,
}
local tests = {}
local expect, wait = Host.expect, task.wait
local function hold(key, time) Host.fake(key, true) wait(time or 0.05) Host.fake(key, false) wait(0.05) end

function tests.range()
	wait(1)
	expect("I stand on the ground", Player.grounded)
	Host.shot("logs/shots/range.png")
	commands.aim() wait(0.1) hold("MouseLeft") wait(0.2)
	expect("a hit target gives 5 points", mine() == 5, mine())
	expect("the target falls over", describe().targets_up == 6)
	local count, top = crates(), Range.crates[2].cf.Position.Y
	commands.crate() wait(0.1) hold("MouseLeft", 0.8)
	expect("a crate breaks after three hits", crates() < count)
	wait(1) expect("the crate above falls down", Range.crates[2].cf.Position.Y < top - 2)
	Host.shot("logs/shots/crate.png") wait(4)
	expect("the target stands up again", describe().targets_up == 7)
	hold("Escape") expect("Escape opens the menu", Hud.paused) hold("Escape") expect("Escape closes it", not Hud.paused)
	Host.quit()
end
function tests.walk()
	wait(1)
	local from = Player.pos
	hold("W", 2) expect("W walks forward", from.Z - Player.pos.Z > 20, from.Z - Player.pos.Z)
	Host.fake("Space", true) wait(0.1) Host.fake("Space", false) expect("Space jumps", not Player.grounded)
	wait(1) expect("I land again", Player.grounded)
	local out, back = Range.hut * V(0, 4, 9), Range.hut * V(0, 4, 1)
	expect("a shot goes in through the door", (Host.ray(out, back - out)) == nil)
	expect("a wall stops a shot", (Host.ray(out, Range.hut * V(3, 4, 1) - out)) ~= nil)
	commands.go(`{out.X} {out.Z}`) face(back) Player.pitch = 0 hold("W", 0.55) wait(0.2)
	expect("I walk into the hut", math.abs((Range.hut:Inverse() * Player.pos).Z) < 3.5, Range.hut:Inverse() * Player.pos)
	commands.go("-6 26") face(Range.hut * V(0, 4, 0)) wait(0.1) Host.shot("logs/shots/hut.png") wait(0.1)
	commands.go("250 0") wait(1) expect("the sea holds me up", Player.pos.Y > -3, Player.pos.Y)
	for i, hour in { 7, 13, 18.5, 23 } do commands.go("60 60") Player.yaw = 0.8 commands.hour(hour) wait(0.4) Host.shot(`logs/shots/hour{i}.png`) wait(0.1) end
	Host.quit()
end
local function friend(host)
	Friends.lan(host)
	expect("the connection opens", Friends.state == (host and "host" or "guest"))
	local other = host and 2 or 1
	for _ = 1, 200 do if Friends.list[other] then break end wait(0.1) end
	wait(0.3)
	expect("I see my friend", Friends.list[other] ~= nil)
	if not Friends.list[other] then Host.quit() return end
	if not host then
		expect("I am in my friend's world", tostring(Land.seed) ~= Host.arg("seed"), Land.seed)
		commands.go("4 14") commands.aim() wait(0.3) hold("MouseLeft") wait(1)
		expect("my hit counts", mine() == 5, mine()) expect("the target falls for me too", describe().targets_up == 6)
		local sky, crate = V(0, 300, 0), Range.crates[1].cf.Position
		for _ = 1, 9 do Friends.post(0, { t = "shot", from = crate + sky, way = V(0, -1, 0) }) end
		Friends.post(0, { t = "shot", from = eye(), way = V(0, 0, -900) })
		Friends.post(0, { t = "me", pos = V(0 / 0, 0, 0), yaw = 0, pitch = 0 })
		Friends.post(0, { t = "me", pos = Player.pos, yaw = 1e300, pitch = 0 })
		Friends.post(0, { t = "nonsense" })
		wait(1) expect("made up shots do not count", mine() == 5 and crates() == #Range.crates, mine())
	end
	wait(1)
	local f = Friends.list[other]
	if host then
		expect("my friend moved", (f.pos - V(4, f.pos.Y, 14)).Magnitude < 3, f.pos)
		expect("I heard my friend shoot", f.shots > 0) expect("I see their points", Range.points[other] == 5, Range.points[other])
		expect("they stand on my ground", math.abs(f.pos.Y - Land.height(f.pos.X, f.pos.Z)) < 0.5, f.pos)
		face(f.pos + V(0, 3, 0)) wait(0.1) Host.shot("logs/shots/friend.png") wait(2)
	end
	Host.quit()
end
function tests.host() friend(true) end
function tests.guest() friend(false) end

function Pilot.start()
	Host.describe(describe, commands)
	local name = Host.arg("test")
	if not name then return end
	task.spawn(tests[name] or function() expect(`there is a test called {name}`, false) Host.quit() end)
	task.delay(tonumber(Host.arg("limit") or "") or 50, function() expect("the test ends in time", false) Host.quit() end)
end
return Pilot
