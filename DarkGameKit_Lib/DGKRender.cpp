// Drawing targets (bitmaps) and frame composition.
#include "DGKBase.h"
#include "DGKStencil.h"

#include <rlgl.h>

std::map<int, DGKBitmap> bitmapRef;
int currentBitmap = 0;

static RenderTexture2D backbuffer = {};
static int drawingBitmap = -1;      // bitmap currently bound as render target, -1 for none
static bool frameRendered = false;
std::function<void()> frameOverlay;

// GL blend constants (rlgl takes raw GL enums)
static const int GL_ONE_ = 1;
static const int GL_SRC_ALPHA_ = 0x0302;
static const int GL_ONE_MINUS_SRC_ALPHA_ = 0x0303;
static const int GL_FUNC_ADD_ = 0x8006;

// dbSetGamma: DBPro's gamma ramp maps level i to the 16 bit value i * gamma (wrapping as a
// WORD, so values above 257 wrap the bright levels), applied as the frame is shown
int gammaRed = 255, gammaGreen = 255, gammaBlue = 255;
static Shader gammaShader = {};
static int gammaLocation = -1;

// dbTextureScreen / dbSetScreenEffect
bool screenQuad = false;
int screenEffect = 0;
int screenTexture[2] = { 0, 0 };

static bool GammaActive() { return gammaRed != 255 || gammaGreen != 255 || gammaBlue != 255; }

static bool EnsureGammaShader()
{
	if (gammaShader.id != 0)
		return true;
	static const char* fragment = R"(#version 330
in vec2 fragTexCoord;
in vec4 fragColor;
uniform sampler2D texture0;
uniform vec4 colDiffuse;
uniform ivec3 uGamma;
out vec4 finalColor;
void main()
{
	vec4 c = texture(texture0, fragTexCoord) * colDiffuse * fragColor;
	ivec3 level = ivec3(clamp(c.rgb, 0.0, 1.0) * 255.0 + 0.5);
	ivec3 ramp = (level * uGamma) & 0xFFFF;
	finalColor = vec4(vec3(ramp) / 65535.0, c.a);
}
)";
	gammaShader = LoadShaderFromMemory(nullptr, DGKShaderSource(fragment).c_str());
	if (!IsShaderValid(gammaShader))
	{
		gammaShader = {};
		return false;
	}
	gammaLocation = GetShaderLocation(gammaShader, "uGamma");
	return true;
}

// The screen quad replaces what the cameras drew: the screen image through the screen effect,
// or just the image when no effect runs (DBPro's quad.fx copies it)
static void DrawScreenQuad(float width, float height)
{
	if (screenEffect != 0 && DrawScreenEffect(screenEffect, screenTexture, (int)width, (int)height))
		return;
	if (screenTexture[0] == 0)
		return;
	DGKImage* image = FindImage(screenTexture[0]);
	if (image == nullptr || image->texture.id == 0)
		return;
	Texture2D texture = image->texture;
	rlDrawRenderBatchActive();
	rlSetBlendFactors(GL_ONE_, 0, GL_FUNC_ADD_);
	BeginBlendMode(BLEND_CUSTOM); // the quad is opaque: it replaces the back buffer
	DrawTexturePro(texture, { 0, 0, (float)texture.width, (float)texture.height }, { 0, 0, width, height }, { 0, 0 }, 0.0f, WHITE);
	EndBlendMode();
}


// ---------------------------------------------------------------------------
// bitmaps
// ---------------------------------------------------------------------------
DGKBitmap* FindBitmap(int iBitmap)
{
	auto it = bitmapRef.find(iBitmap);
	return it != bitmapRef.end() ? &it->second : nullptr;
}

DGKBitmap& CurrentBitmap()
{
	DGKBitmap* bitmap = FindBitmap(currentBitmap);
	if (bitmap == nullptr)
	{
		currentBitmap = 0;
		bitmap = FindBitmap(0);
	}
	return *bitmap;
}

void CreateBitmapTarget(int iBitmap, int width, int height, Color fill)
{
	DeleteBitmapTarget(iBitmap);

	DGKBitmap bitmap;
	bitmap.id = iBitmap;
	bitmap.target = LoadRenderTexture(std::max(width, 1), std::max(height, 1));
	if (iBitmap == 0) // the 3D is drawn into the screen when there is no backdrop
		dgkgl::AddStencil(bitmap.target.id, bitmap.target.depth.id, bitmap.target.texture.width, bitmap.target.texture.height);
	SetTextureFilter(bitmap.target.texture, TEXTURE_FILTER_POINT);
	BeginTextureMode(bitmap.target);
	ClearBackground(fill);
	EndTextureMode();
	bitmapRef[iBitmap] = bitmap;
}

void DeleteBitmapTarget(int iBitmap)
{
	DGKBitmap* bitmap = FindBitmap(iBitmap);
	if (bitmap == nullptr)
		return;

	if (drawingBitmap == iBitmap)
		EndDraw();
	UnloadRenderTexture(bitmap->target);
	if (bitmap->pixels.data != nullptr)
		UnloadImage(bitmap->pixels);
	bitmapRef.erase(iBitmap);
}

// Drawing into a target keeps the alpha channel meaningful, so the screen layer can be
// composed over the backdrop: colour blends normally, alpha accumulates.
void BeginDrawTo(int iBitmap)
{
	DGKBitmap* bitmap = FindBitmap(iBitmap);
	if (bitmap == nullptr)
		return;

	bitmap->pixelsValid = false;
	if (drawingBitmap == iBitmap)
		return;

	EndDraw();
	BeginTextureMode(bitmap->target);
	rlSetBlendFactorsSeparate(GL_SRC_ALPHA_, GL_ONE_MINUS_SRC_ALPHA_, GL_ONE_, GL_ONE_MINUS_SRC_ALPHA_, GL_FUNC_ADD_, GL_FUNC_ADD_);
	BeginBlendMode(BLEND_CUSTOM_SEPARATE);
	drawingBitmap = iBitmap;
}

void BeginDraw()
{
	BeginDrawTo(CurrentBitmap().id);
}

void EndDraw()
{
	if (drawingBitmap < 0)
		return;
	EndBlendMode();
	EndTextureMode();
	drawingBitmap = -1;
}

Image ReadBitmap(int iBitmap)
{
	DGKBitmap* bitmap = FindBitmap(iBitmap);
	if (bitmap == nullptr)
		return {};

	EndDraw();
	Image image = LoadImageFromTexture(bitmap->target.texture);
	ImageFlipVertical(&image); // render targets are stored bottom row first
	ImageFormat(&image, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8);
	return image;
}

// What the program sees on a bitmap. For the screen while the backdrop is on, that is
// the last frame shown (3D scene and sprites included, as DBPro's back buffer holds it
// after SYNC) with whatever was drawn on the screen layer since.
Image ReadScreenBitmap(int iBitmap)
{
	DGKBitmap* bitmap = FindBitmap(iBitmap);
	if (iBitmap != 0 || bitmap == nullptr || !backdropOn || backbuffer.id == 0)
		return ReadBitmap(iBitmap);

	EndDraw();
	const float width = (float)backbuffer.texture.width;
	const float height = (float)backbuffer.texture.height;
	RenderTexture2D composed = LoadRenderTexture((int)width, (int)height);
	BeginTextureMode(composed);
	ClearBackground(BLACK);
	DrawTexturePro(backbuffer.texture, { 0, 0, width, -height }, { 0, 0, width, height }, { 0, 0 }, 0.0f, WHITE);
	DrawBitmapTexture(0, { 0, 0, width, height }, { 0, 0, width, height }, WHITE);
	EndTextureMode();
	Image image = LoadImageFromTexture(composed.texture);
	UnloadRenderTexture(composed);
	ImageFlipVertical(&image);
	ImageFormat(&image, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8);
	// the screen is opaque
	unsigned char* data = (unsigned char*)image.data;
	for (int i = 0; i < image.width * image.height; i++)
		data[i * 4 + 3] = 255;
	return image;
}

Image& BitmapPixels(int iBitmap)
{
	static Image empty = {};
	DGKBitmap* bitmap = FindBitmap(iBitmap);
	if (bitmap == nullptr)
		return empty;

	if (!bitmap->pixelsValid)
	{
		if (bitmap->pixels.data != nullptr)
			UnloadImage(bitmap->pixels);
		bitmap->pixels = ReadBitmap(iBitmap);
		bitmap->pixelsValid = true;
	}
	return bitmap->pixels;
}

void WriteBitmap(int iBitmap, const Image& image)
{
	DGKBitmap* bitmap = FindBitmap(iBitmap);
	if (bitmap == nullptr || image.data == nullptr)
		return;

	EndDraw();
	Image copy = ImageCopy(image);
	ImageFormat(&copy, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8);
	ImageResize(&copy, bitmap->target.texture.width, bitmap->target.texture.height);
	ImageFlipVertical(&copy);
	UpdateTexture(bitmap->target.texture, copy.data);
	UnloadImage(copy);
	bitmap->pixelsValid = false;
}

// source is in bitmap pixels (top left origin)
void DrawBitmapTexture(int iBitmap, Rectangle source, Rectangle dest, Color tint)
{
	DGKBitmap* bitmap = FindBitmap(iBitmap);
	if (bitmap == nullptr)
		return;

	const float height = (float)bitmap->target.texture.height;
	Rectangle flipped = { source.x, height - source.y - source.height, source.width, -source.height };
	DrawTexturePro(bitmap->target.texture, flipped, dest, { 0, 0 }, 0.0f, tint);
}

void ResizeScreen(int width, int height)
{
	EndDraw();
	CreateBitmapTarget(0, width, height, BLANK);
	if (backbuffer.id != 0)
		UnloadRenderTexture(backbuffer);
	backbuffer = LoadRenderTexture(width, height);
	dgkgl::AddStencil(backbuffer.id, backbuffer.depth.id, width, height); // reflection and shadow shading
	SetTextureFilter(backbuffer.texture, TEXTURE_FILTER_BILINEAR);
	currentBitmap = 0;
}

void ShutdownRender()
{
	EndDraw();
	std::vector<int> ids;
	for (auto& [id, bitmap] : bitmapRef)
		ids.push_back(id);
	for (int id : ids)
		DeleteBitmapTarget(id);
	if (backbuffer.id != 0)
		UnloadRenderTexture(backbuffer);
	backbuffer = {};
	if (gammaShader.id != 0)
		UnloadShader(gammaShader);
	gammaShader = {};
}

// ---------------------------------------------------------------------------
// frame
// ---------------------------------------------------------------------------
void DrawSprites()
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

static void DrawTrialModeWatermark(int width, int height)
{
	const char* text = "DARK GAME KIT ALPHA ENGINE";
	DrawText(text, (width - MeasureText(text, 16)) / 2, height - 40, 16, { 255, 255, 255, 128 });
}

void RenderFrame()
{
	if (!IsWindowReady() || backbuffer.id == 0)
		return;

	UpdateAudio();
	EndDraw();

	const float width = (float)backbuffer.texture.width;
	const float height = (float)backbuffer.texture.height;

	// cameras that render into images go first, so the screen can show those images
	Render3DTargets();

	// compose the back buffer: backdrop, 3D, sprites and the 2D screen layer.
	// Without a backdrop the 3D is already in the screen layer (see below).
	BeginTextureMode(backbuffer);
	ClearBackground(backdropOn ? backdropColor : BLACK);
	if (drawSpritesFirst)
		DrawSprites();
	if (backdropOn)
		Render3D(backbuffer);
	if (screenQuad)
		DrawScreenQuad(width, height);
	DrawBitmapTexture(0, { 0, 0, width, height }, { 0, 0, width, height }, WHITE);
	if (!drawSpritesFirst)
		DrawSprites();
	if (frameOverlay)
		frameOverlay();
	EndTextureMode();

	// present it scaled to the window
	const int windowWidth = GetScreenWidth();
	const int windowHeight = GetScreenHeight();
	BeginDrawing();
	ClearBackground(BLACK);
	bool gamma = GammaActive() && EnsureGammaShader();
	if (gamma)
	{
		int ramp[3] = { gammaRed & 0xFFFF, gammaGreen & 0xFFFF, gammaBlue & 0xFFFF };
		BeginShaderMode(gammaShader);
		SetShaderValue(gammaShader, gammaLocation, ramp, SHADER_UNIFORM_IVEC3);
	}
	DrawTexturePro(backbuffer.texture, { 0, 0, width, -height }, { 0, 0, (float)windowWidth, (float)windowHeight }, { 0, 0 }, 0.0f, WHITE);
	if (gamma)
		EndShaderMode();
	DrawTrialModeWatermark(windowWidth, windowHeight);
	DrawFPS(10, 10);
	EndDrawing();
	DGKEndFrame();

	// mouse coordinates are reported in screen (back buffer) pixels
	if (windowWidth > 0 && windowHeight > 0)
		SetMouseScale(width / windowWidth, height / windowHeight);
	UpdateInput();

	if (backdropOn)
	{
		BeginTextureMode(FindBitmap(0)->target);
		ClearBackground(BLANK);
		EndTextureMode();
		FindBitmap(0)->pixelsValid = false;
	}
	else if (Has3DContent())
	{
		// DBPro renders the 3D right after showing the frame, into the back buffer it does not
		// clear without a backdrop: the scene covers what was drawn before, and what the
		// program draws next goes over it
		DGKBitmap* screen = FindBitmap(0);
		BeginTextureMode(screen->target);
		Render3D(screen->target);
		EndTextureMode();
		screen->pixelsValid = false;
	}
	// animations are pasted onto the screen once the frame is shown, as DBPro pastes them
	// into its back buffer: what the program draws next goes over them
	UpdateAnimations();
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

	return !DGKShouldClose();
}
