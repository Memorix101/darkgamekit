# TODO

Coverage is measured against the DarkBASIC Pro command table:
`python tools/commands/coverage.py` (add category names to list what is missing).

## Phase 1: 2D and system (done)

Basic2D, Bitmap, Core, Display (Setup), File, Image, Input, Memblocks, Music, Sound,
Sprites, System and Text are implemented with the DarkGDK names and signatures.

##### DBPro behaviour

Tested with DBPro v1.0.7

print command text behind image ✔
draw textures outside while loop ✔ (bitmap 0 is a persistent layer, cleared by dbCLS or the backdrop)
restructure sprite to be linked to images instead of being standalone ✔
sync currentFrame with sprite x y frame ✔
dbPasteImage transparency flag ✔ (default paste is opaque, as in DBPro)
dbInput ✔, 3D sound ✔ (pan and distance attenuation)
image colour key ✔ (dbLoadImage applies it to .bmp, .jpg and the like; .png, .dds and .tga keep
their own alpha, so black stays opaque in a PNG without alpha, as in DBPro's CImageC.cpp)

##### Open

dbSpriteHit -- currently the same as dbSpriteCollision (DBPro only reports the first frame of a hit)
sprite collision ignores rotation
dbSetGamma applies DBPro's gamma ramp (level times value, wrapping at 16 bits) to the shown
frame, also in a window (Direct3D only applied gamma ramps in full screen mode)
stubs: encrypted files (dbEncryptFile, dbEncryptAllFiles)
CD music not implemented

## Phase 2: 3D (done, except the items below)

Vectors and Matrix4, Camera, Light, Objects (.x and .dbo loaders, DBO saving, skinning
and keyframe animation, collision, limbs, meshes), Matrix, Terrain (DarkGDK terrain
objects and DBPro's MAKE TERRAIN), Particles (emitters, snow, fire) and Dark Shader's
camera effects are implemented with the DarkGDK names and signatures.
Ported examples: 3D Objects, Game Level, Terrain, Shaders - Beginner, Shaders - Advanced.

HLSL effects (.fx, Dark Shader .dbs) run: DGKEffectFX parses the effect framework
(parameters, semantics, annotations, sampler states, techniques, passes, render states),
glslang compiles each pass's HLSL to SPIR-V and SPIRV-Cross turns it into GLSL 330
(DGKEffectHLSL). DBPro's automatic semantics, light 0 annotations, texture stage rules
and Dark Shader's render target passes (RenderColorTarget, ViewportRatio, ViewSize)
are reproduced, as are Direct3D 9's clip space and pixel centres.
dbGetImage on the screen includes the 3D view, as in DBPro.

Animation (video) runs: DGKAnimation follows DBPro's DirectShow module (frames pasted on
the screen after each sync, or copied into an image; loop, pause, speed, volume). Decoders
(DGKVideo): pl_mpeg for MPEG-1, DGKVideoAVI for classic AVI (uncompressed, RLE4/8,
Microsoft Video 1, Cinepak with PCM / MS ADPCM / IMA ADPCM sound; the pictures match
FFmpeg's decoders bit for bit) on every platform, and Media Foundation on Windows for the
rest (WMV, MP4, AVI with other codecs). Ported example: Animation Showcase (DBPro's
animation example).

Shading and mapping modes run: sphere and cube mapping generate their texture coordinates
as Direct3D 9 does (camera space normal through DBPro's sphere map transform; camera space
reflection vector through the inverse view, sampling the six images directly); cartoon,
rainbow and bump shading reproduce DBPro's built-in effects (cartoon.fx, rainbow.fx and
bump.fx technique tec0, assembly shaders included) in the fixed-function shader; reflection
and shadow shading use a stencil buffer as DBPro does (mirror pass with the reflected view
and clip plane; CPU shadow volumes with depth-fail counting). Meshes with effects or bump
mapping get tangents and binormals. Without a backdrop the 3D is drawn into the screen after
the frame is shown, as DBPro renders it into the uncleared back buffer. Normals are used at
the length the world matrix leaves them unless dbSetNormalizationOn (Direct3D's default).
Ported example: Shading Showcase (DBPro's Basic3D showcase).

Also implemented, following DBPro's sources: mesh memblocks (FVF, FVF size, vertex count and
a triangle list), image blocks (DBPro's file layout and path names), dbTransferImage (mode 1
blends the memblock's 4x4 textures by the source's blue channel), the screen quad
(dbTextureScreen, dbSetScreenEffect: drawn once camera 0 renders into an image, with
quad.fx from the current folder), stereoscopic cameras (anaglyph, iZ3D and WOWVX images),
dbSetCameraSwitchBank (locked objects keep the camera's field of view), sound recording
(the default microphone, 11025 Hz 8 bit mono as MCI recorded), and the static universe's
collision boxes (dbMakeStaticCollisionBox, dbGetStaticCollisionHit, dbStaticLineOfSight).

##### Open

HLSL effects: assembly shaders (`asm { vs.1.1 ... }`) and passes with only a vertex or
only a pixel shader are not supported (the effect then reports why and the object is
drawn without it); meshes provide no tangents / binormals (those inputs read 0,0,0,1);
`#include` inside effect files is not resolved. glslang's HLSL front end is deprecated
upstream (still in 16.7.0, which CMakeLists.txt pins); `-DDGK_HLSL=OFF` builds without it
Animation: no DVD playback (DVD commands report no disc, as DBPro without a drive);
outside Windows only MPEG-1 and the classic AVI codecs play (an FFmpeg backend could add
the rest); MJPEG and Indeo AVIs need Media Foundation (MJPEG) or are not supported (Indeo)
shading: shadow shading with the shader flag builds the same CPU volume (DBPro extrudes it
in stencilshadow.fx); the mesh number of dbSetShadowShadingOn (another mesh casting the
shadow) is not used; shadow colour / shades and reflection colour keep DBPro's defaults
(their GameFX commands are not part of DarkGDK)
static universe: DarkGDK has no command that adds geometry to it, so attaching objects,
saving, occlusion and wireframe do nothing (as in DBPro without a universe); the collision
box tests live in a DBPro library without source, so their sliding adjustment is
reconstructed (push out along the axes the old box was clear on)
stubs: Direct3D assembly vertex and pixel shaders, dbSetTextureMD3 (MD3 models are not
loaded), dbSaveObjectAnimation
not in DarkGDK, used by DBPro programs: Q3BSP, CSG, object panels, occlusion queries,
MAKE STATIC OBJECT and the rest of DBPro's static universe
terrain: the DarkGDK plugin's level of detail is not reproduced (full detail, in chunks);
lighting is baked as half-Lambert vertex colours, which may differ in brightness
raylib 6.2's DDS loader decodes wrong data: DDS files go through LoadImageFile
(DGKImage.cpp), which has its own DXT1/3/5 and uncompressed decoder

## Networking (Multiplayer and FTP)

Multiplayer follows DBPro's CMultiplayerC.cpp: player numbers 1..255 for the network's
unique ids (filled by the player checklist, NET PLAYER CREATED and NET MESSAGE PLAYER FROM),
the message types (integer, float, string, memblock, image, bitmap, sound, mesh; media in
memblock form), the checklists (connections; sessions with players / maximum; players with
number, id, local and host flags), DEFAULT NET GAME (join session 1, else create) and the
game flags (1 passes hosting on, 2 client/server). DBPro's DirectPlay wrapper is not in its
sources, so the network is DarkGameKit's own over TCP/IP (DGKSocket: Winsock or BSD
sockets): one connection, "Internet TCP/IP Connection For DirectPlay"; an empty address
finds sessions by UDP broadcast, an address asks that computer; the host listens on
DirectPlay's port 47624 and forwards every message. When a host leaves a game with flag 1,
the oldest remaining computer takes over (NET GAME NOW HOSTING) and the others reconnect.
FTP follows DBPro's ftp.cpp (WinInet): passive mode, the listing of FIND FIRST/NEXT, GET
FTP FAILURE / ERROR$ with the server's reply, the download in 3 KB steps with FTP PROCEED.

##### Open

Multiplayer: not compatible with DirectPlay (DarkGameKit programs meet only each other);
messages are always delivered, guaranteed or not (TCP); NET PLAYER CREATED / DESTROYED
queue every notice (DBPro kept only the last one); no IPX, modem or serial connections;
dbSendNetMessageFloat sends the float's bits (DarkGDK's converted it to a whole number)
FTP: GET FTP DIR$ asks the server (DBPro's returned the last string); FTP PUT FILE stores
the file under its name (DBPro sent the local path); no dial-up (the window and hang-up
flags do nothing); the step size of FTP GET FILE is DBPro's fixed 3 KB (its documentation
describes the flag as the step size, its code uses it as the file size)
not in DarkGDK, used by DBPro programs: HTTP CONNECT / REQUEST DATA$ / DISCONNECT,
MultiplayerPlus (NET commands of DBPro's later multiplayer DLL)

## Physics (Bullet)

The physics commands follow DBPro's Bullet plugin (DarkPhysics replacement with ODE_ and
BPhys_ names): world scale 40 units per metre, 7 substeps of 1/120 s per ODE_Update, objects
take the body's position and rotation through a custom world matrix. Kept from DBPro:
buoyancy below the water line (500 until ODE_SetWaterLine; the character controller keeps its
own line, 480, until ODE_SetWaterLine is called after it); ODE_SetWorldGravity changes the
character controller's gravity only; ODE_SetActive, ODE_SetNoGravity, ODE_SetBodyMass and
ODE_SetBodyFriction (on bodies that are not ragdolls) do nothing; height fields are centred on
their body; the walk speed applies per substep.
ODE-only commands are mapped onto Bullet: world ERP / CFM / step iterations go to the solver,
contact mu to friction and bounce to restitution, collision messages are a stack filled from
the contact manifolds after each step, hinge and ball joints are Bullet constraints, SetGravity
and SetEnabled switch the body's gravity and simulation, response mode 2 stops the body,
RayCast tests one object (0: the world), travel distance is the ragdoll centre's movement per
update. ODE_CreateRagdollFromBoneModel builds the ragdoll from the bone hierarchy: a capsule from
each bone to its child (diameter 0.35 of the length, 0.8 of the length long) and twist joints
limited to 20 / 45 / 45 degrees; limbs without a bone follow their nearest ancestor.

##### Open

ODE_CreateStaticUniverse only warns; ODE_CreateTreeCylinder makes a static cylinder;
ODE_SetRayCast stores the flag but rays test every body; ODE_GetCharacterControllerDucking
returns 1.0 / 0.0 as a float (DBPro returned the bits as DWORD); ODE_SetBodyPosition keeps the
body's rotation (DBPro's was uninitialized); mesh bodies take their bounds from the vertices
(DBPro used the unscaled object bounds); dynamic meshes get no inertia; the collision message
stack keeps at most 4096 messages; the floor material of the character's hit is always 0;
Debug builds stop on Bullet's asserts (BT_DEBUG), zero vectors are guarded where DBPro's code
normalized them

## Phase 3: compiler

`compiler/` holds dgkc, the DarkBASIC Professional compiler (C#, published with NativeAOT as
one native executable; see `compiler/README.md`). It translates `.dba` files and `.dbpro`
projects into C++ that calls DarkGameKit and builds them with CMake (one shared project per
checkout, so the library is compiled once). The command table is `tools/commands/commands.json`
joined with the declarations in `DarkGameKit_Lib/*.h`, read when dgkc runs; DBPro commands
DarkGameKit lacks are warnings and report once at run time.
The language follows DBPro's compiler (DBPCompiler): one priority level per operator,
bitwise AND / OR / XOR, the type of the left operand (double, float and integer64 on either
side win), `;` as a statement separator outside PRINT / INPUT lines, labels without a space
before the colon, #constant as plain text replacement, global arrays indexed 0..N that keep
their contents on DIM, FOR re-evaluating limit and step (a step of 0 ends the loop), CASE
literals of the other kind compared by their bits, RETURN without GOSUB ending the program,
integer division by 0 as runtime error 119 (float division gives 0), dwords divided as signed
numbers, runtime errors in DBPro's message box ("Runtime Error 119 - Division by zero at line
12"; DGK_NO_DIALOGS=1 writes message boxes to stderr instead), PRINT of floats with
6 digits, the window checks (Escape, closing) and the automatic refresh with SYNC OFF in DO /
WHILE / REPEAT loops and GOTO only. 32-bit pointers from commands (GET MEMBLOCK PTR, MAKE
MEMORY) are mapped into address windows, so DBPro's pointer arithmetic and `*ptr` work.
All 33 examples in `docs/DBPro/examples` translate and build; `compiler/tests/run_tests.py`
runs the language tests.

##### Open

pointers that did not come from a command (integers made up by the program) are not mapped;
runtime errors give the line in the file the statement is in (DBPro counted the lines of the
main program and its includes put together); accepted although DBPro refused them: ELSE after
`:` on a single-line IF, initial values that are full expressions, expressions after CASE,
brackets around the arguments of a command statement; DBPro's quirks of THEN without a word
boundary and of command names running into the next word (`printer;`) are not reproduced; not
in DarkGameKit: CALL DLL and the other DLL commands, BSP, ALPHACOMPARISON /
SEPERATETEXTUREMEMORIES AVAILABLE

## IDE (VS Code)

`ide/vscode` is a VS Code extension for `.dba` programs and `.dbpro` projects (plain
JavaScript, no build step). The grammar and the command data are generated from
`tools/commands/commands.json` and the help pages (`scripts/generate.js`).
- Editing: highlighting, completion of multi-word commands, parameter hints, outline,
  folding (including HIDESTART / HIDEEND) and Go to Definition into `#include` files.
- Help: hover, and Shift+F1 for the command's page in a help panel. DBPro used F1, which
  is VS Code's command palette.
- Compiling: dgkc checks while typing (unsaved text goes to dgkc with `--unsaved`), on open and
  on save, and puts its messages in the editor. F5 compiles and runs in the debugger, Ctrl+F5
  without it.
- Project settings: a form for `.dbpro` files (custom editor, `src/projectEditor.js` and
  `media/project-form.js`). It shows the main file, includes, title, executable name, graphics
  mode, resolutions, media list and icon, and edits the file's text. dgkc applies `graphics mode`
  (`dbrt::InitialDisplay`) and `icon1` (`dgk_add_program ICON`).
- Export (DBPro's "Build Final"): `dgkc --export <dir>` puts the release into the folder with:
  - the media list, or else the program's folder;
  - the MSVC runtime DLLs the executable imports, which CMake's InstallRequiredSystemLibraries
    finds.
- Debugger (`src/debugAdapter.js`, run inside the extension): dgkc --debugger writes a hook
  before each line and registers the variables, function calls and TYPE fields; the program
  (DGK_DEBUGGER=1) talks to the extension over stdin / stdout. Breakpoints (also `!` lines),
  pause, step over / into / out, call stack, variables with TYPE fields and array elements,
  values on hover; a runtime error stops at its line.
- Tests: `npm test` (language, dgkc, help, debugger, grammar) and `npm run test:vscode` (in
  VS Code, with `-- --build` also building and debugging programs).

##### Open

debugger: steps go by lines (statements after `:` on the same line are one step), the window is
not redrawn while the program is stopped, variables cannot be changed, hover and watch take names,
fields and elements (`a`, `p.x`, `a(1,2)`) but no expressions, arrays show their first 1000
elements, no conditional breakpoints.

Export:
- The media lie next to the executable, on purpose: DBPro's `build type` media, installer and
  alone (media packed into the executable, compressed and encrypted) are not planned.
- The version information (`VerCompany` ...) is not written into the executable.
- `icon1` must be an `.ico` file; DBPro also converted `.bmp`.

Project form: no cursor settings (DBPro's `cursor1=` ...).

The extension is not published to the marketplace; `npm run package` makes a `.vsix`.
