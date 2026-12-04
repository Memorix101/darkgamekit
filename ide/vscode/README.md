# DarkBASIC Professional for VS Code

DarkGameKit's IDE: a VS Code extension for DarkBASIC Professional programs (`.dba`) and
projects (`.dbpro`). It compiles and runs them with dgkc, DarkGameKit's DarkBASIC compiler
(`compiler/` in the DarkGameKit checkout).

- **F5** compiles the program and runs it in the debugger; **Ctrl+F5** runs it without the
  debugger (the buttons in the editor title do the same; *DarkBASIC: Compile* only compiles).
  Open files are saved first. A file that belongs to a `.dbpro` project in its folder runs as
  that project. PRINT output and messages appear in the Debug Console.
- **Debugger:** breakpoints (also DBPro's `!` at the start of a line), pause, step over, into
  and out of functions, the call stack, the variables of the main program or function and the
  globals with the fields of TYPEs and the elements of arrays, and their values on hover.
  A runtime error stops at its line with DBPro's message.
- **Errors and warnings** from dgkc appear in the editor and the Problems view while you type
  (setting `darkbasic.checkWhileTyping`) and when a program is opened or saved.
- **Project settings:** a `.dbpro` opens in a form for the main file and includes, the window
  title, the graphics mode and resolutions, the media list and the icon. *Edit as Text* opens the
  file itself. *DarkBASIC: Project Settings* opens the form of a program's project, or makes a
  project file for a program that has none.
- **Export** (*DarkBASIC: Export Program*, DBPro's "Build Final") builds the release into a
  folder you pick. The folder gets the project's media and, on Windows, the C++ runtime DLLs,
  so it runs on another PC.
- **Highlighting** of every DBPro command (`position object`, `inkey$`), the keywords,
  comments (`rem`, `` ` ``, `'`, `//`, `remstart` ... `remend`), strings and numbers.
- **Hover** on a command shows its syntax, parameters and description from DBPro's help.
  **Shift+F1** (or *Help for Command* in the context menu) opens the command's help page,
  which shows the help index when the cursor is not on a command.
  The help is the DarkBASIC Professional help in `docs/DBPro`. Its example programs open in the editor.
- **Completion** of commands (also several words: `position obj` completes to `position object`),
  keywords, and the program's functions, arrays, types, constants and labels; **parameter hints**
  for commands and functions.
- **Outline**, **folding** (functions, types, loops, IF blocks, `remstart`, `hidestart` ...
  `hideend`) and **Go to Definition**, also into `#include` files and project includes.
- Snippets: `program`, `function`, `for`, `if`, `while`, `repeat`, `do`, `select`, `type`.

## Setup

The extension finds the DarkGameKit checkout above the opened folder or above the extension
itself, or through `DGK_ROOT`; otherwise set `darkbasic.darkGameKit`. Build dgkc once:

```
dotnet build compiler/DarkBasicCompiler -c Release
```

The extension uses the newest dgkc built in the checkout. Set `darkbasic.dgkc` to use another
one, or put `dgkc` on the PATH. Compiling needs CMake and a C++ compiler (see the
DarkGameKit README). The first build compiles DarkGameKit and takes a few minutes; later
builds only compile the program.

Settings:

| Setting | |
|---|---|
| `darkbasic.darkGameKit` | the DarkGameKit checkout |
| `darkbasic.dgkc` | the dgkc executable (or `dgkc.dll`, run with `dotnet`) |
| `darkbasic.buildDirectory` | dgkc's CMake project for the programs (`--build-dir`) |
| `darkbasic.debugBuild` | build the debug configuration |
| `darkbasic.checkOnSave` | check programs when they are opened or saved |

## Installing

```
cd ide/vscode
npm run package                       # makes darkbasic-<version>.vsix
code --install-extension darkbasic-0.1.0.vsix
```

To work on the extension, open `ide/vscode` in VS Code and press F5 (*Run Extension*).

## Development

- `scripts/generate.js` makes `syntaxes/darkbasic.tmLanguage.json` and `data/commands.json`
  from `tools/commands/commands.json` and the help pages. Run `npm run generate` after either
  changes.
- `src/language.js` reads the language the way dgkc does (comments, statements, blocks,
  multi-word commands). `src/dgkc.js` finds and calls dgkc. `src/help.js` is the help panel.
  `src/debugAdapter.js` is the debugger (Debug Adapter Protocol, run inside the extension).
  `src/extension.js` connects them to VS Code.
- The debugger builds the program with `dgkc --debugger` (as the CMake target `<name>_dbg`)
  and runs it with `DGK_DEBUGGER=1`; the program then reports to the extension on stdout and
  takes its commands on stdin (see the end of `compiler/runtime/DBProRuntime.h`).
- `npm test` runs the tests of the language, dgkc, help and debugger modules (the debugger with
  a stand-in program, `test/fixtures/fake-program.js`) and of the grammar (after
  `npm install`). `npm run test:vscode` runs the extension in VS Code: set `VSCODE_EXECUTABLE`
  to use an installed VS Code, and add `-- --build` to also build programs with dgkc and debug
  one (`DGKC_BUILD_DIR` sets dgkc's build directory for that).
