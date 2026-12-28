# How to build a game with this engine

This folder is a complete game engine with a small starter game. The engine is a Windows program (`Game.exe`, C++ and DirectX 11). The game is plain Luau, the language of Roblox, in `game/`. You change the game by editing `game/*.luau` and starting again. **No build is needed for game code or shaders.**

You can play the game yourself, look at pictures of it, test it, and watch replays of what the player did. Use that. Do not guess how something looks or feels when you can check it.

## The loop

```
python tools/check.py                         finds mistakes in all code in seconds, run it after every change
python tools/play.py start                    start the game for yourself, hidden, it waits between commands
python tools/play.py "key W 2" "shot a" state walk two seconds, take logs/shots/a.png, ask the game what is going on
python tools/play.py stop
python tools/test.py                          every test in tests.txt in new random worlds, one list of results
python tools/replay.py last                   what happened in the last 30 seconds before the player pressed F8
```

1. Make one small change.
2. `check.py`, then play it with `play.py` and **look at the picture**.
3. Add or extend a test for it in `game/Pilot.luau` and `tests.txt`.
4. `test.py`. Before you call something finished, also `python tools/test.py NAME --worlds=8`.

When the player says "that looked wrong", ask them to press **F8** right after it happens. It saves a zip in `replays/` with pictures, keys and the state of the game. A crash or an error saves one by itself.

If `Game.exe` is missing or you changed `engine/`, run `python build.py`. `cache/`, `logs/`, `obj/` and `replays/` are made by the engine and stay out of Git. `obj/env.txt` holds settings of this PC, never share it.

The player's own game may be running. Never close it. `play.py` and `test.py` only touch games they started. `python tools/test.py --jobs=2` keeps the PC usable.

## Files

| Path | What |
|---|---|
| `game.txt` | title, `id` (folder-safe name), `exe` (name of the program), `salt` (change it once, so only copies of your game can connect), fonts as `font0=file, family name, weight` with the file in `assets/fonts` |
| `game/Main.luau` | runs first, returns the function that the engine calls every frame with `dt` |
| `game/Land.luau` | the ground, sky, light and time of day |
| `game/Player.luau` | walking, looking, jumping, the gun |
| `game/Range.luau` | targets, crates and the hut, everything that can be shot, the points |
| `game/Friends.luau` | playing together with a code |
| `game/Hud.luau` | all text and buttons on the screen |
| `game/Pilot.luau` | what `state` answers, extra commands for `play.py`, and the tests |
| `game/Mesh.luau` | builds shapes in code |
| `game/Surfaces.luau` | makes all textures in code, for example `Surfaces.planks`. **`textures.jpg` shows every one with its name.** They are grey on purpose, your color tints them |
| `game/Skies.luau`, `game/Wire.luau` | numbers for the sky photos, packing messages for the network |
| `assets/sfx/*.wav` | every wav here can be played by its name |
| `assets/fonts` | fonts named in `game.txt` |
| `tests.txt` | one test per line |
| `roblox/`, `tools/roblox.py`, `tools/studio.py` | moving the game to Roblox, see the end |
| `engine/` | the engine. `python build.py` after a change, needs the free Visual Studio Build Tools |

`local Land = require("./Land")` loads `game/Land.luau`. All files are in one flat folder. Start hot files with `--!native`.

`Vector3`, `CFrame`, `Color3`, `Random`, `task`, `math`, `buffer`, `string` and `table` work as in Roblox. There is no `Instance`, `game` or `workspace`. Everything else goes through `Host`. Up is +Y, forward is -Z, and a person is 5 high, the same scale as Roblox.

## Playing it yourself

`python tools/play.py start` options: `--name=a` for several games at once, `--window` to show it, `--live` to keep time running between commands (needed when games are connected), and any option of the game like `--seed=5`. If a command fails, the ones after it do not run and the answer says so. A hidden game stops by itself after 40 errors.

| Command | |
|---|---|
| `state` | everything that `describe` in `game/Pilot.luau` returns |
| `shot NAME` | picture in `logs/shots/NAME.png` |
| `key W 2` | hold a key for 2 seconds. Names: letters, digits, `Space Shift Ctrl Tab Return Escape Backspace Up Down Left Right F1`, `MouseLeft MouseRight MouseMiddle` |
| `turn 300 -50` | move the mouse while looking around, in pixels. The starter turns 0.0021 radians per pixel, so 748 is a quarter turn to the right |
| `what` | what the crosshair points at: the object, how far, and the size of its box, for shots and for walking. **Use it whenever something blocks you or a shot does not land** |
| `mouse X Y`, `click X Y`, `drag X0 Y0 X1 Y1`, `wheel 1`, `type TEXT` | menus |
| `wait 3`, `until 10 mem.done` | let time pass, or wait until something is true |
| `lua CODE` | run code inside the running game. `print(...)` and `return` show up in the answer. `mem` is a table that stays between commands. `wait(1)` works inside too. Example: `lua return require("./Range").points[1]` |
| `replay`, `quit`, `help` | |

The starter adds `aim`, `crate`, `go X Z` and `hour H`. Add your own in `commands` in `game/Pilot.luau`. A command that aims, travels or buys saves you many steps. Keep `describe` up to date: put in what a player would see and care about.

Two games together: start both with `--live --port=23456` and a different `--name`, then `lua require("./Friends").lan(true)` in the first and `lan(false)` in the second. Every later command needs the same `--name=a` in front.

## Tests

A line in `tests.txt` is `name | seconds it may take | options`. `++` starts a second game beside the first one, `@3` waits 3 seconds first, `{port}` is a free port, `$` runs a program instead. `>>` instead of `++` starts the second game after the first one has ended, for example to test saving. Give the second player its own `--seed=777`, so a world that is not shared shows up.

A test is a function in `tests` in `game/Pilot.luau`. It presses keys with `Host.fake`, checks with `Host.expect("what should be true", condition, value)`, takes pictures with `Host.shot(path)` and ends with `Host.quit()`. It passes when nothing failed, nothing logged an error, and it checked or pictured at least one thing. Hidden games run faster than real time, `--real=1` turns that off. `Host.now()` and `task.wait` count game time. The seconds in `tests.txt` are real time. `Pilot.start` also ends every test after 50 seconds of game time, `--limit=200` changes that.

`Host.shot` takes the picture at the end of the frame, so `wait(0.05)` before you change anything.

Every run gets a random `--seed`. A failure prints the seed, so you can repeat exactly that world.

## Host

Optional values are marked with `?`. Colors are `Color3` unless it says otherwise.

**Things in the world**

- `mesh(points, normals, colors, triangles, double?, mats?) -> mesh, low, high`. Use `Mesh.luau` instead: `local b = Mesh.new() b:box(CFrame, size, color, bevel) b:cyl(from, to, radius, color, sides) local m = b:bake()`, then `m.id`. The other shapes are below.
- `spawn(mesh, cframe, scale?, color?, skin = 0, flags = 1, emissive = 0, coat = 0, sway = 0, alpha = 1) -> id`. Color multiplies the colors of the mesh. Skin is a texture from `Surfaces`. Thousands of things with the same mesh are cheap.
- Flags, add them up: `1` shadow, `2` solid, `4` can be hit by rays, `8` in the player's hands, `16` mirror, `32` glass, `64` both sides, `128` not in reflections, `256` moves often. A crate is `1 + 2 + 4`.
- **An object collides as one box around its whole mesh.** A hut made as one mesh is a solid block: nobody gets in, and shots stop in the open door. For anything with an inside use `Mesh.place(shape, cframe, color?, skin?, coat?) -> ids`. It spawns the shape once for the eye and one invisible box for every `b:box` in it. See `hut` in `Range.luau`. It is for things that stand still, `remove` every id to take it away.
- Hidden things (`show(id, false)`) and things with alpha 0 still block. Use `flags(id, 0)` or `remove`.
- `move(id, cframe, scale?)`, `look(id, color?, emissive?, alpha?, skin?)`, `show(id, on)`, `flags(id, n)`, `remove(id)`
- `ray(from, way, flags = 4) -> point, normal, id, distance`, or nothing. The length of `way` is how far it goes. The ground always counts, whatever the flags. Its id is 0.
- `terrain(key, x, z, step, n, heights, ground, kind = 0)` makes a tile of ground, see `tile` in `Land.luau`. `heights` is a buffer of f32 with `(n + 3) ^ 2` values, one row more on every side. `ground` has 8 bytes per point: grass, sand, jungle, snow, taiga, savanna, rock, burnt. The same key replaces the tile. `terrainFree(key)`, `height(x, z) -> y, normal`
- `body(pos, radius = 1, height = 5) -> body` and `step(body, velocity, dt, warp?, height?) -> pos, velocity, grounded, id` walk against the ground and everything solid
- `bake({ mesh, cframe, mesh, cframe }) -> mesh` joins meshes into one, for the eye only: it also collides as one box. `meshFree(mesh)`
- `rise(id, depth, wait, time)` lets a new thing come up out of the ground
- `path(from, to, most = 4000) -> points, arrived` finds a way for people around solid things
- There is no text in the world. Work out where a spot is on the screen and use `text`: `local q = cam:PointToObjectSpace(spot)`, visible when `q.Z < 0`, then `k = height / 2 / math.tan(math.rad(fov) / 2) / -q.Z`, `x = width / 2 + q.X * k`, `y = height / 2 - q.Y * k`.

**Shapes in `Mesh.luau`**. `cf` is where and how it is turned, colors are `Color3`, `b.mat = Surfaces.metal` changes the texture for what follows.

- `box(cf, size, color, bevel = 0.05, top = 1)` top below 1 makes the upper side smaller
- `cyl(from, to, radius, color, sides = 10, radius2?)`, `tube({ { pos, radius }, ... }, sides, color, color2?, ribs?)`
- `plate(cf, { { z, y, round? }, ... }, width, color, bevel?)` cuts an outline, seen from the side, `width` along X. `bar(cf, points, z0, z1, color, bevel?)` is the same with the outline seen from the front
- `strip(cf, { { z, y }, ... }, thickness, width, color, bevel?)` bends a band along a line
- `lathe(cf, { { z, radius, color?, texture? }, ... }, sides, color)` turned shapes like barrels and wheels
- `blob(cf, size, low, high, rough, detail = 1, faceted?)` rocks and bushes, `leaves(cf, size, count, length, low, high)`, `blade(from, way, length, width, droop, low, high, segments)`
- `poly(points, center, color)` one flat side, facing away from `center`. `bake(true)` shows both sides of every face

**Effects**

- `kind({ size0, size1, life0, life1, speed0, speed1, spread, drag, gravity, alpha, spin, stretch, sprite, additive, lit, color0, color1 }) -> kind` once, then `emit(kind, pos, way, count, scale?, velocity?)`. Size and color go from 0 to 1 over the life, life and speed are random between 0 and 1. `soft` fades it near walls, `area` spreads the start. A misspelled name is an error. Sprites: 0 smoke, 1 fire, 2 glow, 3 dirt, 4 star, 5 flame, 6 ring, 7 fountain.
- `beam(a, b, width, color, life, power)`, `debris(mesh, cframe, scale, color, skin, velocity, spin, life)` are pieces with real physics, `blast(pos, radius, power)` throws them around
- `voxel(mesh, cframe, scale, color, skin, velocity, spin, life, wait, floor)` are cheap falling blocks, for whole buildings that come down

**Light and camera**, call these every frame

- `camera(cframe, fov = 70, handFov = 60)` with the angle from top to bottom, `light(pos, range, color, power, way?, angle?)` up to 400, `volume(pos, radius, color, power)` glowing air
- `env({ ... })` sun, sky, fog, exposure, color. `Land.update` shows the useful ones. Vectors for colors here. `sky(slot, path, peak, sh)` loads a sky photo, `mirror(y)` sets the height of the sea, `mirror()` turns it off

**Screen**, call these every frame, in pixels, later calls are on top. Players have small and large screens: the starter's `rect` and `text` in `Hud.luau` count in a screen 720 high and scale it.

- `screen() -> width, height`
- `rect(x, y, w, h, color, alpha = 1, corner = 0, border = 0, turn = 0)`
- `text(text, x, y, size, color, alpha = 1, font = 0, align = 0, outline = 0.5) -> width`. `y` is the top of the line, `size` the height of the letters, a line needs about `size * 1.2`. Align 0 left, 0.5 middle, 1 right. `textWidth(text, size, font)`
- `photo(path) -> picture, width, height` once, then `picture(picture, x, y, w, h, u0?, v0?, u1?, v1?, alpha?, corner?, turn?, color?)`
- `image(w, h) -> picture` that code can paint: `imageSet(picture, buffer, x?, y?, w?, h?)` with 4 bytes red, green, blue, alpha per pixel

**Keys and mouse**

- `key(name) -> down, pressed, released`, `mouse() -> x, y, dx, dy, wheel`, `lock(on)` hides the pointer for looking around, `typed() -> text` typed since the last frame, `clip(text?)` clipboard
- `fake(key, down)` for tests. A key that does not exist is an error

**Sound**

- `play(name, pos?, volume = 1, pitch = 1, loop?, near?, far = 260) -> voice`. Without a position it plays in both ears. `sound(voice, volume?, pitch?, pos?)`, `stop(voice, fade?)`, `length(name)`, `mix(muffle, volume)`

**Friends**, see `Friends.luau`

- `code() -> code`, `host(code, version)` lets others in, `host(nil)` closes it, `meet(code, version)` joins, `online() -> state, why`. States: off, opening, open, asking, knocking, joined, failed
- `post(who, buffer, size?)`, `mail() -> { who, kind, data, who, kind, data }` with kind 0 data, 1 joined, 2 left. For a guest the host is 0. Friends are 1 to 49. Messages always arrive and in the right order. `ping(who) -> seconds, waiting`
- `rough(0.08, 3)` makes the connection bad on purpose: 0.08 seconds late, 3 of 100 packets lost
- `serve(port)` and `join(port)` connect two games on one PC, for tests
- Connections go straight between the players and are encrypted with the code. A public relay (ntfy.sh) and STUN servers are used only to find each other. Raise the version when messages change.
- **Never trust what a guest sends.** In `Friends.luau` a guest only sends where they are and where they shoot. `real` and `fair` check type, size and range of every value (also numbers that are not a number), how far the shot starts from the player and how fast they shoot. The host then decides what was hit and tells everyone. Keep it that way for everything that counts.
- The world must be the same for everyone. The host sends its `seed` and the time of day in `hello`, the guest builds that world.

**Files and the rest**

Other functions in `engine/script.cpp` (`crowd boxes person meshes rubble touch skin skinPack wall`) were made for one game. Read the code there before you use them.

- `read(path) -> buffer or nil`, `write(path, text or buffer) -> ok` inside this folder only, folders are made for you, `arg(name)` value of `--name=`, `now()` seconds, `quit()`, `restart(options...)`
- Saving: write a file like `save.dat` when something changed, read it at the start with `buffer.tostring(...)`. Use another file when `arg("test")` or `arg("remote")` is set, or your tests overwrite the player's progress.
- `stats() -> gpu ms, draws, triangles, drawn, objects`
- `log(level, topic, text)`, `print`, `warn` go to `logs/`. An error in a frame does not close the game, it is in the log with the line number.

## Traps in Luau

- `0` and `""` count as true.
- `` `{name}` `` fills in values only between backticks.
- `a and nil or b` is always `b`.
- `for _, x in list do` also visits named fields, use `ipairs` when a table has both.
- One file can have 200 locals at most. Split a file before it is 500 lines long.
- Do not make tables or closures for every object in every frame. Reuse them.

## Speed

`--interpret=1` runs the game code without the fast native mode, about like Roblox on a PC. Use it to see whether a game would be quick enough there.

The log prints a line every 5 seconds with frames per second and what the time went into, and warns about slow frames. Work that is not needed each frame goes into `task.spawn` with `task.wait()` in between. Many equal things: one mesh, many `spawn`. Things that never move: `bake` them together.

## Habits that worked for the first game made with this

- After adding something, search for every place that should know about it: the screen, the sounds, friends, saving, tests. Most bugs were features that were built but never connected.
- `check.py` finds names that do not exist, also in code that rarely runs.
- One world is not enough. Many faults show up in only one of ten random worlds.
- Look at pictures in full size, at noon and at night.

## Moving the game to Roblox

`python tools/roblox.py MyGame.rbxlx` turns the game into a place that opens in Roblox Studio. The same game code runs there. `roblox/Host.luau` does the work of the engine, and any file in `roblox/` replaces the file with the same name in `game/`. The last lines say which functions Roblox does not have yet. The starter runs there without friends. For friends, a real Roblox game needs the host part in a server script.

- Sounds have to be uploaded to Roblox. Put `name=rbxassetid://123` lines into `roblox/sounds.txt`.
- `python tools/studio.py FILE.luau` runs code inside Studio, so you can check without a person clicking. It needs "Enable Studio as MCP server" in Studio: Assistant, the three dots, Manage MCP Servers. Do not start a playtest unless the user asked for it.

Measured in Studio in December 2026:

- A battle with 323 moving soldiers in a city street ran at about 157 frames per second on a gaming PC in the editor. Phones were not measured, test there early.
- Roblox draws smooth terrain about 2 studs higher than the numbers you give it. `RISE` in `Host.luau` corrects that. Rock, basalt and slate are bumpy, concrete comes in steps.
- Shapes made in code have no sun shadow until they are baked with `CreateDataModelContentAsync`. `Host.mesh` does that.
- A script can have 200,000 letters at most.
