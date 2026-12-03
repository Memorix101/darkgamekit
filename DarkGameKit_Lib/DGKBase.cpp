#include "DGKBase.h"
#include "DGKIcon.h"

#include <algorithm>
#include <cstdlib>

// ---------------------------------------------------------------------------
// shared state (declared in DGKGlobals.h)
// ---------------------------------------------------------------------------
std::string window_title = "Dark Game Kit";
int window_width = 640;
int window_height = 480;
Color clearColor = BLACK;
bool drawSpritesFirst = false;

std::vector<DGKPrint> printRef;
std::vector<std::function<void()>> frameDrawQueue;

std::map<int, DGKImage> imageRef;
std::map<int, DGKSprite> spriteRef;
std::map<int, DGKSound> soundRef;
std::map<int, DGKMusic> musicRef;

static bool frameRendered = false;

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

	for (auto& [id, music] : musicRef) UnloadMusicStream(music.music);
	for (auto& [id, sound] : soundRef) if (sound.alias) UnloadSoundAlias(sound.sound);
	for (auto& [id, sound] : soundRef) if (!sound.alias) UnloadSound(sound.sound);
	for (auto& [id, image] : imageRef)
	{
		UnloadTexture(image.texture);
		UnloadImage(image.image);
	}
	musicRef.clear();
	soundRef.clear();
	spriteRef.clear();
	imageRef.clear();
	if (textFont.texture.id != 0)
		UnloadFont(textFont);

	CloseAudioDevice();
	CloseWindow();
}

void StartGDK()
{
	if (IsWindowReady())
		return;

	printf("DarkGameKit alpha v0.2 (raylib %s)\n", RAYLIB_VERSION);
	SetTraceLogLevel(LOG_WARNING); // keep warnings so missing media files show up in the console
	InitWindow(window_width, window_height, window_title.c_str());
	InitAudioDevice();
	SetIcon();
	SetTargetFPS(60);
	std::atexit(Shutdown);
}

// ---------------------------------------------------------------------------
// rendering
// ---------------------------------------------------------------------------
static void DrawPrintedLines()
{
	for (const DGKPrint& line : printRef)
		DrawDGKText(line.text, line.pos.x, line.pos.y, line.size, line.color);
}

static void DrawSprites()
{
	std::vector<const DGKSprite*> order;
	order.reserve(spriteRef.size());
	for (const auto& [id, sprite] : spriteRef)
		if (sprite.visible)
			order.push_back(&sprite);

	std::sort(order.begin(), order.end(), [](const DGKSprite* a, const DGKSprite* b) {
		if (a->priority != b->priority)
			return a->priority < b->priority;
		return a->order < b->order;
	});

	for (const DGKSprite* sprite : order)
		DrawSpriteAt(*sprite, sprite->pos);
}

static void DrawTrialModeWatermark()
{
	const char* text = "DARK GAME KIT ALPHA ENGINE";
	DrawText(text, (window_width - MeasureText(text, 16)) / 2, window_height - 40, 16, { 255, 255, 255, 128 });
}

void RenderFrame()
{
	if (!IsWindowReady())
		return;

	UpdateAudio();

	BeginDrawing();
	ClearBackground(clearColor);

	if (drawSpritesFirst)
		DrawSprites();

	DrawPrintedLines();
	for (auto& draw : frameDrawQueue)
		draw();

	if (!drawSpritesFirst)
		DrawSprites();

	DrawTrialModeWatermark();
	DrawFPS(10, 10);
	EndDrawing();

	frameDrawQueue.clear();
	frameRendered = true;
}

bool LoopGDK()
{
	if (!IsWindowReady())
		StartGDK();

	// a loop that never calls dbSync still gets a frame every iteration
	if (!frameRendered)
		RenderFrame();
	frameRendered = false;

	return !WindowShouldClose();
}
