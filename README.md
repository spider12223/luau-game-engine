# Luau game engine, made to code with Claude

A game engine for Windows with a small first-person game that already works. You tell Claude (or another AI) what you want, and it changes the game. It can also play the game itself, look at pictures of it and test it, so it doesn't have to guess.

![The starter game: a shooting range on a meadow](picture.jpg)

- Games are written in Luau, the language of Roblox. No build needed: save and start again.
- The engine is C++ and DirectX 11: shadows, sky photos, reflections, physics, sound, thousands of objects at once.
- Friends can join with a code.
- The same game code can be moved to Roblox later.

This project is not made or approved by Roblox.

## Get it

```
git clone https://github.com/spider12223/luau-game-engine my-game
```

Or press **Code > Download ZIP** on GitHub and unpack it.

## Try it

You need Windows 10 or 11 and a graphics card with DirectX 11. Start `Game.exe`. The first start takes a few seconds longer. Windows may warn you because the program is not signed: More info, then Run anyway.

| Key | |
|---|---|
| W A S D, mouse | walk and look |
| Space, Shift | jump, run |
| Left mouse button | shoot |
| H | let friends join, you get a code to send them |
| J | join a friend with their code |
| F8 | save the last 30 seconds, for your AI |
| Escape | menu |

## Make your own game

1. Install [Python](https://www.python.org/downloads/) and tick "Add python.exe to PATH". Then run `pip install pillow` once.
2. Open the folder in Claude Code, Codex, Cursor or another AI that can edit files and run commands.
3. Tell it what you want. The guide for it is `CLAUDE.md`, and `AGENTS.md` is the same text for other AIs.

A good first message:

> Read CLAUDE.md. Then start the game with tools/play.py, walk around and tell me what you see. After that, change the shooting range into ...

Something looks or feels wrong? Press **F8** right after it happens and tell your AI "look at the last replay".

To change the engine itself (the C++ part) you also need the free [Visual Studio Build Tools](https://visualstudio.microsoft.com/downloads/) with "Desktop development with C++". The game does not need it.

## Take it to Roblox later

`python tools/roblox.py MyGame.rbxlx` makes a file that opens in Roblox Studio, with the same game code. Sounds have to be uploaded there, and playing with friends needs a server script. Your AI finds the details at the end of `CLAUDE.md`.

## Send it to friends

Send them `Game.exe`, the three `.dll` files, `game.txt` and the folders `game`, `assets`, `cache` and `engine`. Everyone needs the same version. Before that, change `title`, `id` and `salt` in `game.txt`.

## What is from others

- Luau, the language, by Roblox: MIT license, `third_party/luau/LICENSE.txt`
- Fonts: `assets/fonts/LICENCES.txt`
- Sky photos by Poly Haven: free for everything (CC0)

Sounds, textures and shapes were made by code for this engine.
