# DarkGameKit <img src="https://i.imgur.com/D8CVR9i.png" width="48"><br/>

Dark Game Kit is a cross-platform reimplementation of DarkGDK and DarkBASIC Professional (IDE and compiler) written in C++<br/>
It aims to provide native cross-platform support for Windows, Linux, Mac and other platforms

<img src="https://i.imgur.com/ZcOeHS4.gif" width="1000"><br/>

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

Each program's media is copied next to its executable after the build.
