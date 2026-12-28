local Player, Range, Friends = require("./Player"), require("./Range"), require("./Friends")
local rgb = Color3.fromRGB
local Hud = { paused = false, typing = nil }
local INK, SOFT, DARK, ACCENT = rgb(240, 240, 236), rgb(168, 172, 176), rgb(20, 22, 26), rgb(255, 176, 72)

local S, W, H = 1, 1280, 720
local function rect(x, y, w, h, color, alpha, corner) Host.rect(x * S, y * S, w * S, h * S, color, alpha, (corner or 0) * S) end
local function text(s, x, y, size, ...) Host.text(s, x * S, y * S, size * S, ...) end
local function pressed(k) local _, now = Host.key(k) return now end
local function button(label, x, y, w)
	local mx, my = Host.mouse()
	mx, my = mx / S, my / S
	local over = mx > x and mx < x + w and my > y and my < y + 52
	rect(x, y, w, 52, over and ACCENT or rgb(48, 52, 58), 1, 8)
	text(label, x + w / 2, y + 13, 24, over and DARK or INK, 1, 1, 0.5, 0)
	return over and pressed("MouseLeft")
end
local function friends()
	local line = Friends.state == "host" and (Friends.code and `Code for friends: {Friends.code}` or "Friends can join") or Friends.state == "joining" and "Looking for your friend" or Friends.state == "guest" and "Playing with friends" or Friends.why or "H  let friends join      J  join a friend"
	text(line, W - 32, 28, 22, INK, 1, 1, 1)
	local y = 62
	for id in Friends.list do text(`Player {id}   {Range.points[id] or 0}`, W - 32, y, 22, INK, 1, 1, 1) y += 28 end
end
local function code()
	Hud.typing = string.sub(Hud.typing .. string.upper(string.gsub(Host.typed(), "[^%w]", "")), 1, 12)
	if pressed("Backspace") then Hud.typing = string.sub(Hud.typing, 1, -2) end
	rect(W / 2 - 260, H / 2 - 90, 520, 180, DARK, 0.92, 14)
	text("Type the code your friend sees", W / 2, H / 2 - 66, 24, SOFT, 1, 1, 0.5)
	text(Hud.typing .. "_", W / 2, H / 2 - 20, 52, INK, 1, 0, 0.5)
	text("Enter to join, Escape to go back", W / 2, H / 2 + 50, 20, SOFT, 1, 1, 0.5)
	if pressed("Return") and #Hud.typing > 3 then Friends.join(Hud.typing) Hud.typing = nil elseif pressed("Escape") then Hud.typing = nil end
end
function Hud.draw()
	local w, h = Host.screen()
	S = h / 720 W = w / S
	text(tostring(Range.points[Friends.me] or 0), 32, 18, 64, INK, 1, 0)
	text("points", 34, 100, 22, INK, 1, 1)
	friends()
	if Hud.typing then code()
	elseif Hud.paused then
		rect(0, 0, W, H, DARK, 0.6)
		if button("Continue", W / 2 - 150, H / 2 - 64, 300) or pressed("Escape") then Hud.paused = false end
		if button("Quit", W / 2 - 150, H / 2 + 4, 300) then Host.quit() end
	else
		for _, q in { { -11, -1, 7, 2 }, { 4, -1, 7, 2 }, { -1, -11, 2, 7 }, { -1, 4, 2, 7 } } do rect(W / 2 + q[1], H / 2 + q[2], q[3], q[4], INK, 0.9) end
		if pressed("Escape") then Hud.paused = true
		elseif pressed("H") and Friends.state == "alone" then Friends.open()
		elseif pressed("J") and Friends.state == "alone" then Hud.typing = "" end
	end
	Player.busy = Hud.paused or Hud.typing ~= nil
end
return Hud
