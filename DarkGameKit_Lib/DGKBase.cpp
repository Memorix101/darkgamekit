#include "DGKBase.h"
#include "DGKIcon.h"
#include "DGKPlatform.h"

#include <algorithm>
#include <cstdlib>

// ---------------------------------------------------------------------------
// shared state (declared in DGKGlobals.h)
// ---------------------------------------------------------------------------
std::string window_title = "Dark Game Kit";
int window_width = 640;
int window_height = 480;
bool drawSpritesFirst = false;
bool backdropOn = false;
Color backdropColor = { 0, 0, 128, 255 }; // DarkGDK's camera 0 backdrop (dark blue)

std::map<int, DGKImage> imageRef;
std::map<int, DGKSprite> spriteRef;
std::map<int, DGKSound> soundRef;
std::map<int, DGKMusic> musicRef;
std::map<int, std::vector<unsigned char>> memblockRef;
std::vector<DGKChecklistItem> checklist;

char* DGKReturnString(const std::string& value)
{
	static std::string ring[16];
	static int next = 0;
	next = (next + 1) % 16;
	ring[next] = value;
	return ring[next].data();
}

// ---------------------------------------------------------------------------
// startup / shutdown
// ---------------------------------------------------------------------------
static void SetIcon()
{
	Image icon = {};
	icon.data = DGK_ICON_DATA;
	icon.width = 48;
	icon.height = 48;
	icon.mipmaps = 1;
	icon.format = PIXELFORMAT_UNCOMPRESSED_R8G8B8A8;
	SetWindowIcon(icon);
}

static void Shutdown()
{
	if (!IsWindowReady())
		return;

	ShutdownAnimation();
	ShutdownAudio();
	Shutdown3D();
	ShutdownRender();
	for (auto& [id, image] : imageRef)
	{
		UnloadTexture(image.texture);
		UnloadImage(image.image);
	}
	spriteRef.clear();
	imageRef.clear();
	memblockRef.clear();
	ShutdownText();

	CloseAudioDevice();
	CloseWindow();
}

#if !defined(__EMSCRIPTEN__)
bool DGKShouldClose() { return WindowShouldClose(); }
void DGKSetExitKey(bool enabled) { SetExitKey(enabled ? KEY_ESCAPE : KEY_NULL); }
void DGKSetFrameRate(int rate) { SetTargetFPS(rate); } // raylib waits in EndDrawing
void DGKEndFrame() {}
void DGKSleep(int ms)
{
	if (ms > 0)
		WaitTime(ms / 1000.0);
}
std::string DGKShaderSource(const char* glsl) { return glsl ? glsl : ""; }
#endif

void StartGDK()
{
	if (IsWindowReady())
		return;

	printf("DarkGameKit alpha v0.3 (raylib %s)\n", RAYLIB_VERSION);
	SetTraceLogLevel(LOG_WARNING); // keep warnings so missing media files show up in the console
	InitWindow(window_width, window_height, window_title.c_str());
	InitAudioDevice();
	if (!PlatformHasOwnIcon())
		SetIcon();
	DGKSetFrameRate(60);
	DGKSetExitKey(true);
	ResizeScreen(window_width, window_height);
	std::atexit(Shutdown);
}
