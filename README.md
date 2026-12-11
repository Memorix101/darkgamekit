# DarkGameKit <img src="https://i.imgur.com/D8CVR9i.png" width="48"><br/>

Dark Game Kit is a cross-platform reimplementation of DarkGDK and DarkBASIC Professional (IDE and compiler) written in C++<br/>
It aims to provide native cross-platform support for Windows, Linux, Mac and other platforms

<img src="https://i.imgur.com/ZcOeHS4.gif" width="1000"><br/>

## AI Disclosure

> [!NOTE]
> This project is developed with substantial AI assistance.

Dark Game Kit is maintained by one person. A cross-platform reimplementation of
DarkGDK and DarkBASIC Professional would normally need a team, and without
Claude Code this project would not exist.

- **Code** is largely AI generated under my direction and reviewed by me.
- **Design and architecture** decisions are mine.
- **Testing** is done by hand against the original DarkGDK and DBPro behaviour.

If you find a bug or something that looks wrong, please open an issue.

## Building

DarkGameKit builds with CMake (3.26 or newer). raylib is downloaded automatically
on the first configure; the version is set by `DGK_RAYLIB_VERSION` in `CMakeLists.txt`.

**Visual Studio 2026:** open the repository folder (*File > Open > Folder*) and pick a
target, or generate a solution:

```
cmake --preset vs2026
cmake --build --preset vs2026-debug
```

The solution is written to `build/vs2026/DarkGameKit.sln`.

**Ninja (Windows, Linux, macOS):**

```
cmake --preset ninja
cmake --build --preset ninja
```

Targets:

| Target | What it is |
| --- | --- |
| `DarkGameKit` | the static library |
| `DarkGameKit_Test` | sandbox for trying commands (`DarkGameKit/main.cpp`) |
| `GettingStarted` | `examples/Getting Started` |
| `DarkInvaders` | `examples/Dark Invaders` |
| `SpriteShowcase` | `examples/Sprite Showcase` |
| `ImageShowcase` | `examples/Image Showcase` |
| `Objects3D` | `examples/3D Objects` |
| `GameLevel` | `examples/Game Level` |
| `Terrain` | `examples/Terrain` |
| `ShadersBeginner` | `examples/Shaders - Beginner` |
| `ShadersAdvanced` | `examples/Shaders - Advanced` |
| `AnimationShowcase` | `examples/Animation Showcase` |
| `ShadingShowcase` | `examples/Shading Showcase` (media from `docs/DBPro/examples/basic3d`) |

Each program's media is copied next to its executable after the build.

### Web

The programs also build for the browser (WebAssembly and WebGL 2) with the
[Emscripten SDK](https://emscripten.org/docs/getting_started/downloads.html). With `EMSDK` set
(`emsdk_env` does that):

```
cmake --preset web
cmake --build --preset web
python -m http.server -d build/web
```

Every program becomes `<target>.html` with its `.js`, `.wasm` and `.data` (the media) in `build/web`,
and `index.html` there lists them; a browser only loads them from a web server, not from the disk.
`-DDGK_BASIC=ON` adds DBPro's demo projects from `examples/Projects`, translated by dgkc.

- `dgk_add_program` packs a program's `MEDIA` instead of copying it. The program finds it under
  the same names; upper and lower case and `\` in file names work as on Windows.
- A browser has no fonts and no SoundFont. `-DDGK_WEB_FONTS=<a.ttf;b.ttf>` packs fonts with every
  program (they are found by file name: `arial`, `verdana`), `-DDGK_WEB_SOUNDFONT=<file.sf2>` a
  SoundFont for MIDI music. Mind their licences before putting the result online.
- `-DDGK_WEB_SHELL=<page.html>` replaces the page the programs are put into (`assets/web/shell.html`).
- Programs keep their own main loop: Asyncify pauses them once a frame so the browser can show it.
  `-DDGK_WEB_JSPI=ON` uses JavaScript Promise Integration instead, in browsers that have it.
- Not on the web: multiplayer and FTP, DLL calls, starting other programs, video through Media
  Foundation (MPEG-1 and AVI play), and a window to resize or close. Escape ends the program.

## Status

The library follows the DarkGDK API: same function names and signatures, so DarkGDK
programs compile against `DarkGameKit.h`. The 2D and system modules (Basic2D, Bitmap,
Core, Display, File, Image, Input, Memblocks, Music, Sound, Sprites, System, Text) and
the 3D modules (Vectors, Camera, Light, Objects with .x and .dbo models, Matrix, Terrain,
Particles) are implemented on an OpenGL 3.3 renderer that reproduces Direct3D 9's
fixed-function look. HLSL effects (.fx) and Dark Shader camera effects run: their HLSL is
translated to GLSL with glslang and SPIRV-Cross, which CMake downloads alongside raylib
(`-DDGK_HLSL=OFF` leaves them out; objects with effects are then drawn without them).
Texture mapping and shading modes (sphere, cube, bump mapping; cartoon, rainbow, reflection
and shadow shading) follow DBPro's built-in effects and stencil passes.
Mesh memblocks, image blocks, gamma, the screen quad (`dbSetScreenEffect`), stereoscopic
cameras and sound recording (through raylib's miniaudio) work as well.
Multiplayer (DBPro's net game commands over TCP/IP, with host migration) and FTP run on
their own sockets (Winsock on Windows, BSD sockets elsewhere).
Physics (DBPro's ODE and Bullet commands: rigid bodies, joints, rays, the character
controller and ragdolls) runs on Bullet 3, which CMake downloads alongside raylib
(`-DDGK_BULLET=OFF` leaves it out; the commands then only warn). The functions keep the
names of DBPro's physics DLL (`ODE_Start`, `BPhys_RagDollBegin`).
Animations (video) play MPEG-1 and classic AVI files (Cinepak, Microsoft Video 1, RLE,
uncompressed) on every platform, and any format Media Foundation reads on Windows.
See `test/TODO.md` for the roadmap.

`compiler/` holds dgkc, the DarkBASIC Professional compiler: it translates `.dba` files and
`.dbpro` projects into C++ that calls DarkGameKit and builds them into native programs
(`dgkc game.dba --run`). It is written in C# and published with NativeAOT as one executable;
see `compiler/README.md`.

`ide/vscode` is the IDE: a VS Code extension for DarkBASIC programs with highlighting of every
DBPro command, DBPro's help on hover and Shift+F1, completion, parameter hints, outline and
Go to Definition, dgkc's errors in the editor, F5 to compile and run in a debugger
(breakpoints, stepping, variables) and Ctrl+F5 to run without it. It also has a form for
project settings, and an export that puts the finished program into a folder with its media
(DBPro's "Build Final"). See `ide/vscode/README.md`.

`tools/commands` holds the DarkBASIC Pro command table:

- `extract.py <DBPro checkout>` rebuilds `commands.json` from the
  [DarkBASIC Pro sources](https://github.com/Dark-Basic-Software-Limited/Dark-Basic-Pro):
  every BASIC command with its DarkGDK function. The compiler uses it to translate
  DarkBASIC programs to C++.
- `coverage.py [category...]` shows how many commands DarkGameKit provides.
