--!native
local Mesh, Surfaces, Range = require("./Mesh"), require("./Surfaces"), require("./Range")
local V, CF, A, rgb = Vector3.new, CFrame.new, CFrame.Angles, Color3.fromRGB
local Player = { pos = Vector3.zero, vel = Vector3.zero, yaw = 0, pitch = 0, grounded = false, kick = 0, wait = 0, stride = 0 }
local WALK, RUN, JUMP, GRAVITY = 16, 26, 50, 196
local body, warp
local gun = Mesh.new()
gun:box(CF(0, 0, -0.5), V(0.16, 0.24, 1.7), rgb(108, 112, 104), 0.02)
gun:box(CF(0, 0.2, -0.3), V(0.1, 0.12, 0.5), rgb(70, 74, 78), 0.02)
gun:box(CF(0, -0.32, 0.05) * A(0.25, 0, 0), V(0.13, 0.5, 0.2), rgb(120, 88, 58), 0.02)
gun:cyl(V(0, 0.03, -1.35), V(0, 0.03, -2), 0.045, rgb(30, 32, 36), 10)
local shape = gun:bake().id
local held

function Player.place(pos, yaw)
	body = body or Host.body(pos, 1, 5)
	Player.pos, Player.vel, warp = pos, Vector3.zero, true
	Player.yaw, Player.pitch = yaw or Player.yaw, 0
end
function Player.look(dt)
	local _, _, dx, dy = Host.mouse()
	Player.yaw -= dx * 0.0021
	Player.pitch = math.clamp(Player.pitch - dy * 0.0021, -1.5, 1.5)
end
local function shoot()
	local cam = Player.cam
	Player.wait, Player.kick = 0.14, 1
	Host.play("rifle" .. math.random(1, 4), nil, 0.5, 1)
	local muzzle = cam * V(0.42, -0.3, -2.6)
	Host.light(muzzle, 26, rgb(255, 190, 110), 9)
	Range.fire(cam.Position, cam.LookVector, muzzle)
end
function Player.update(dt)
	local busy = Player.busy
	Host.lock(not busy)
	if not busy then Player.look(dt) end
	local function down(k) return not busy and (Host.key(k)) end
	local wish = V((down("D") and 1 or 0) - (down("A") and 1 or 0), 0, (down("S") and 1 or 0) - (down("W") and 1 or 0))
	if wish.Magnitude > 0 then wish = A(0, Player.yaw, 0):VectorToWorldSpace(wish.Unit) * (down("Shift") and RUN or WALK) end
	local flat = V(Player.vel.X, 0, Player.vel.Z):Lerp(wish, 1 - math.exp(-(Player.grounded and 11 or 2.4) * dt))
	local up = Player.vel.Y - GRAVITY * dt
	if Player.grounded and down("Space") then up = JUMP Host.play("jump", nil, 0.3) end
	local was = Player.grounded
	Player.pos, Player.vel, Player.grounded = Host.step(body, V(flat.X, up, flat.Z), dt, warp and Player.pos or nil)
	warp = nil
	if Player.pos.Y < -2 then Player.place(V(Player.pos.X, -2, Player.pos.Z), Player.yaw) Player.grounded = true end
	if Player.grounded and not was and up < -40 then Host.play("land", nil, 0.5) end
	local speed, before = V(Player.vel.X, 0, Player.vel.Z).Magnitude, Player.stride
	if Player.grounded then Player.stride += speed * dt * 0.42 end
	if before // math.pi ~= Player.stride // math.pi then Host.play("step_dirt" .. math.random(1, 4), nil, 0.25) end
	Player.kick = math.max(Player.kick - dt * 7, 0)
	Player.wait -= dt
	Player.eye = Player.pos + V(0, 4.5 - math.abs(math.sin(Player.stride)) * 0.1, 0)
	Player.cam = CF(Player.eye) * A(0, Player.yaw, 0) * A(Player.pitch + Player.kick * 0.012, 0, 0)
	Host.camera(Player.cam, 74, 60)
	held = held or Host.spawn(shape, CF(0, 0, 0), nil, nil, Surfaces.metal or 0, 8, 0, 0.3)
	Host.move(held, Player.cam * CF(0.5 + math.sin(Player.stride) * 0.012, -0.46, -1.15 + Player.kick * 0.13) * A(Player.kick * 0.05, 0, 0))
	if down("MouseLeft") and Player.wait <= 0 then shoot() end
end
return Player
