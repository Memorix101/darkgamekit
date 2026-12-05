# dgkc - DarkBASIC Professional compiler

dgkc translates DarkBASIC Professional programs (`.dba`, or a `.dbpro` project) into C++
that calls DarkGameKit, then builds them with CMake into a native program for Windows,
Linux or macOS.

```
dgkc game.dba --run          translate, build and run (in the program's folder)
dgkc game.dba --build        translate and build
dgkc game.dba -o game.cpp    only translate
dgkc game.dba --check        only check the program
dgkc game.dbpro --export out build the release and put it into out with its media
```

`--export <dir>` is DBPro's "Build Final". It builds the release and copies it to the folder,
named after the project's `executable=` (else after the main file). It also copies:
- the media in the project's list (`media1=`, `media2=`, ...), relative to `media root path=`
  or the project's folder, at the same paths. Patterns like `gfx\*.png` take the matching files,
  and also folders whose names match the pattern, as in DBPro. Without a list, the export takes
  the program's folder except sources and build folders.
- on Windows, the Visual C++ runtime DLLs the executable imports, which Microsoft allows
  next to the program.

DBPro packed the media into the executable; here they lie next to it.

Settings that dgkc applies from a `.dbpro` (or a program's `name.dba.dbpro`):
- `app title`
- the window or full screen resolution
- `graphics mode`:
  - `window`
  - `desktop`: a window without a border that fills the work area
  - `fulldesktop`: a window without a border that covers the screen
  - `fullscreen`: exclusive
  - `hidden`

  Under `--debugger` the full screen modes become `desktop`, as in DBPro.
  `DGK_WINDOWED=1` keeps a window, as the tests do.
- `icon1`, or a media file named `icon.ico`: the executable's and window's icon on Windows
  (`.ico` only). This uses `dgk_add_program(... ICON <file>)`.

`--debugger` adds the hooks of the IDE's debugger (`ide/vscode`): the program reports each line,
its variables and function calls, and builds as `<name>_dbg`. It runs as usual unless the
environment variable `DGK_DEBUGGER` is set; the protocol is described at the end of
`runtime/DBProRuntime.h`.

`--build` needs CMake and a C++ compiler. All programs share one CMake project per
DarkGameKit checkout (in the local application data folder, or `--build-dir`), so
DarkGameKit and its dependencies are compiled once. `DGKC_CMAKE_ARGS` passes extra
arguments to the first configure (a generator, `-DFETCHCONTENT_SOURCE_DIR_RAYLIB=...`).
dgkc finds DarkGameKit with `--dgk <checkout>`, the `DGK_ROOT` environment variable, or by
looking in the folders above itself.

## Building dgkc

dgkc is written in C# (.NET 10):

```
dotnet build compiler/DarkBasicCompiler                        # runs with the .NET runtime
dotnet publish compiler/DarkBasicCompiler -c Release -r win-x64 # one native executable (NativeAOT)
```

Use `-r linux-x64`, `-r osx-arm64` and so on for the other systems. NativeAOT links with the
platform's C++ tools; on Windows with Visual Studio 2026, put
`%ProgramFiles(x86)%\Microsoft Visual Studio\Installer` (vswhere.exe) on the PATH if publishing
stops with "'vswhere.exe' is not recognized".

In the DarkGameKit CMake build, `-DDGK_BASIC=ON` builds dgkc and adds
`dgk_add_basic_program(<target> SOURCE <file>)` for DarkBASIC programs next to C++ ones.

## How it works

- `Lexer.cs`, `Parser.cs`: DBPro's syntax (statements end at a line break or `:`; commands
  are recognised by their words, longest name first).
- `Commands.cs`: the command table. `tools/commands/commands.json` (DBPro's commands, embedded)
  is joined with the functions DarkGameKit declares in `DarkGameKit_Lib/*.h`, read when dgkc
  runs, so new library functions are picked up without changing the compiler.
- `Binder.cs`: names, scopes and types; picks the DarkGameKit overload of each command.
- `CppWriter.cs`: the C++. `runtime/DBProRuntime.h` holds what DBPro's compiler and core DLL
  did for the language: arrays and lists, DATA, GOSUB, DBPro's arithmetic, and the checks its
  loops made (Escape and closing the window end the program; with SYNC OFF the screen
  refreshes itself).

The language follows DBPro's own compiler (DBPCompiler in the DarkBASIC Professional sources),
including its unusual parts:
- **Operators:** each operator has its own priority, so `a*b/c` is `a*(b/c)` and integer `2*3/4`
  is 0. AND, OR and XOR are bitwise.
- **Comments and statements:** `;` separates statements outside PRINT/INPUT lines, and
  `name:` with no space before the colon is a label.
- **Arrays:** arrays are global and indexed 0..N, and DIM keeps their contents.
- **Variables of a user type:** in a function, `player.x` is the main program's `player` when
  the function has no variable of that name, even if it is not GLOBAL. A plain name like
  `score` stays local.
- **Loops:** FOR evaluates its limit and step on every pass, and a step of 0 ends the loop.
- **SELECT:** a CASE literal of the other kind compares by its bits.
- **GOSUB:** RETURN without GOSUB ends the program.
- **Runtime errors:** integer division by 0, a subscript out of range and the like stop the
  program with DBPro's message box ("Runtime Error 119 - Division by zero at line 12").
  DGK_NO_DIALOGS=1 writes it to stderr instead (the tests use this). Dwords divide as signed
  numbers, as DBPro's IDIV did.

See `test/TODO.md` (Phase 3) for what differs.

## Tests

`python compiler/tests/run_tests.py` builds every `compiler/tests/*.dba`, runs it with
`DGKC_ECHO=1` (PRINT also writes to the console), `DGK_NO_DIALOGS=1` and `DGK_WINDOWED=1`, and compares the output
with `*.expected` and, for a program that ends with a runtime error, its error output with
`*.stderr`. Each test is built twice, the second time with `--debugger`.
