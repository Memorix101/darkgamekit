#pragma once
// Internal state shared between the DarkGameKit modules.
// Not part of the public DarkGDK-style API.

#include <raylib.h>

#include <algorithm>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

// DarkGDK colours are 0xAARRGGBB; an alpha of 0 is treated as opaque, as dbRGB-free code often omits it
inline Color DGKColor(unsigned int dwColor)
{
	unsigned char a = (unsigned char)((dwColor >> 24) & 0xFF);
	return { (unsigned char)((dwColor >> 16) & 0xFF), (unsigned char)((dwColor >> 8) & 0xFF),
	         (unsigned char)(dwColor & 0xFF), a == 0 ? (unsigned char)255 : a };
}

inline unsigned int DGKColorToDWORD(Color c)
{
	return ((unsigned int)c.a << 24) | ((unsigned int)c.r << 16) | ((unsigned int)c.g << 8) | c.b;
}

// Returned strings stay valid until 16 further strings have been returned (DarkGDK returns char*)
char* DGKReturnString(const std::string& value);

// ---------------------------------------------------------------------------
// window / display
// ---------------------------------------------------------------------------
extern std::string window_title;
extern int window_width;     // screen (back buffer) resolution, what dbScreenWidth reports
extern int window_height;
extern bool drawSpritesFirst;
extern bool backdropOn;      // clear the screen every sync (dbBackdropOn, automatic once 3D is used)
extern Color backdropColor;

// ---------------------------------------------------------------------------
// bitmaps / drawing targets
// Bitmap 0 is the screen: a persistent layer that 2D commands draw into and that is
// composed with the sprites at every sync. Bitmaps 1+ are off-screen render targets.
// ---------------------------------------------------------------------------
struct DGKBitmap
{
	int id = 0;
	RenderTexture2D target = {};
	bool mirrored = false;
	bool flipped = false;
	Image pixels = {};           // CPU copy for dbPoint / dbLockPixels, valid while pixelsValid
	bool pixelsValid = false;
};
extern std::map<int, DGKBitmap> bitmapRef;
extern int currentBitmap;

DGKBitmap* FindBitmap(int iBitmap);
DGKBitmap& CurrentBitmap();
void CreateBitmapTarget(int iBitmap, int width, int height, Color fill);
void DeleteBitmapTarget(int iBitmap);
void BeginDraw();                 // starts drawing into the current bitmap (cheap when already drawing)
void BeginDrawTo(int iBitmap);
void EndDraw();                   // finishes any drawing into a bitmap
Image ReadBitmap(int iBitmap);    // copy of the bitmap's pixels, top row first (caller unloads)
Image ReadScreenBitmap(int iBitmap); // ReadBitmap, but the screen includes the last frame shown
Image& BitmapPixels(int iBitmap); // cached CPU copy, refreshed after drawing
void WriteBitmap(int iBitmap, const Image& image); // replaces the bitmap's pixels (same size)
void DrawBitmapTexture(int iBitmap, Rectangle source, Rectangle dest, Color tint);
void ResizeScreen(int width, int height);

// ---------------------------------------------------------------------------
// text
// ---------------------------------------------------------------------------
extern int fontSize;
extern Color inkColor;
extern Color inkBackColor;
extern Font textFont;        // custom font from dbSetTextFont; .texture.id == 0 means default font
extern std::string textFontName;
extern int textBackgroundType; // 0 transparent, 1 opaque (draws inkBackColor behind text)

void DrawDGKText(const std::string& text, float x, float y); // to the current bitmap, in the current font, size, ink and style
void DrawDGKTextRaw(const std::string& text, float x, float y); // to whatever target is active
int  MeasureDGKText(const std::string& text); // width at the current text size
void ShutdownText();

// ---------------------------------------------------------------------------
// images
// ---------------------------------------------------------------------------
struct DGKImage
{
	int id = 0;
	Image image = {};        // CPU copy, used by dbSaveImage / memblocks / sprites collision
	Texture2D texture = {};
};
extern std::map<int, DGKImage> imageRef;

DGKImage* FindImage(int iImage);
void StoreImage(int iImage, Image image, bool applyColorKey = true); // takes ownership of image
Image LoadImageFile(const char* fileName); // LoadImage that also decodes DXT1/3/5 (.dds) to RGBA
Color ImageColorKey();

// ---------------------------------------------------------------------------
// sprites
// ---------------------------------------------------------------------------
struct DGKSprite
{
	int id = 0;
	int image_id = 0;
	int priority = 0;            // higher priority is drawn later (on top)
	unsigned int order = 0;      // creation order, breaks ties between equal priorities
	bool visible = true;
	bool transparent = true;     // dbSetSprite transparency flag

	Vector2 pos = { 0, 0 };
	Vector2 offset = { 0, 0 };   // dbOffsetSprite: hotspot relative to the top left corner
	float angle = 0.0f;          // degrees, clockwise
	bool sized = false;          // true once dbSizeSprite / dbScaleSprite / dbStretchSprite was used
	Vector2 size = { 0, 0 };     // display size when sized == true
	bool mirrored = false;
	bool flipped = false;
	Color tint = WHITE;

	// animation (dbCreateAnimatedSprite)
	bool animated = false;
	int frames_x = 1;
	int frames_y = 1;
	int frame = 1;               // 1-based, like DarkGDK
	double lastFrameTime = 0.0;  // dbPlaySprite timing

	// dbSetSpriteTextureCoord. Vertex order: 0 top left, 1 top right, 2 bottom left, 3 bottom right
	bool customUV = false;
	float u[4] = { 0.0f, 1.0f, 0.0f, 1.0f };
	float v[4] = { 0.0f, 0.0f, 1.0f, 1.0f };
};
extern std::map<int, DGKSprite> spriteRef;
extern int spriteFilterMode;     // dbSetSpriteFilterMode: 0 point, 1 linear

DGKSprite* FindSprite(int iSprite);
Vector2 SpriteFrameSize(const DGKSprite& sprite);
Vector2 SpriteDisplaySize(const DGKSprite& sprite);
void DrawSpriteAt(const DGKSprite& sprite, Vector2 pos);
void DrawSprites();

// ---------------------------------------------------------------------------
// audio
// ---------------------------------------------------------------------------
struct DGKSound
{
	int id = 0;
	Sound sound = {};
	Wave wave = {};          // sample data (not kept for aliases), for memblocks / dbSaveSound / partial play
	bool alias = false;      // created by dbCloneSound, shares sample data
	int source = 0;          // for an alias: the sound that owns the sample data
	bool looping = false;
	bool paused = false;
	int volume = 100;        // 0..100
	int pan = 0;             // -10000..10000
	int speed = 0;           // playback frequency in Hz

	// dbLoopSound / dbPlaySound with positions play a cropped copy
	Sound segment = {};
	bool segmentActive = false;

	// 3D sound (dbLoad3DSound)
	bool is3D = false;
	Vector3 position = { 0, 0, 0 };
};
extern std::map<int, DGKSound> soundRef;

struct DGKMusic
{
	int id = 0;
	Music music = {};
	bool paused = false;
	int volume = 100;        // 0..100
	int speed = 100;         // percent
	std::shared_ptr<std::vector<unsigned char>> memory; // file data raylib streams from (MIDI rendered to WAV)
};
extern std::map<int, DGKMusic> musicRef;

// MIDI music (DGKMidi.cpp): the song played with a SoundFont into a WAV in memory
bool IsMidiFile(const std::string& fileName);
bool LoadMidiMusic(const std::string& fileName, Music& music, std::shared_ptr<std::vector<unsigned char>>& memory);
void ShutdownMidi();
void UpdateMidi();           // the web renders MIDI songs here, a piece every frame

void UpdateAudio();          // called once per frame by the renderer
void ShutdownAudio();
void UpdateAnimations();     // video: called after every frame is shown (DGKAnimation.cpp)
void ShutdownAnimation();
DGKSound* FindSound(int iSound);
void StoreSoundFromWave(int iSound, Wave wave); // takes ownership of wave

// ---------------------------------------------------------------------------
// memblocks
// ---------------------------------------------------------------------------
extern std::map<int, std::vector<unsigned char>> memblockRef;
std::vector<unsigned char>* FindMemblock(int iMemblock);

// ---------------------------------------------------------------------------
// checklists (dbPerformChecklistFor...)
// ---------------------------------------------------------------------------
struct DGKChecklistItem
{
	std::string text;
	int a = 0, b = 0, c = 0, d = 0;
	float fa = 0, fb = 0, fc = 0, fd = 0;
};
extern std::vector<DGKChecklistItem> checklist;

// ---------------------------------------------------------------------------
// input
// ---------------------------------------------------------------------------
void UpdateInput();          // called once per frame after the input events were polled
const std::vector<int>& FrameChars(); // characters typed since the previous frame
const std::vector<int>& FrameKeys();  // raylib keys pressed since the previous frame

// ---------------------------------------------------------------------------
// frame
// ---------------------------------------------------------------------------
void RenderFrame();          // composes the screen and presents the frame
extern std::function<void()> frameOverlay; // drawn over everything else (e.g. the line edited by dbInput)
void ShutdownRender();

// 3D (DGKRender3D.cpp): drawn between the backdrop and the 2D screen layer, or into the
// screen layer after the frame is shown when there is no backdrop
void Render3DTargets();
void Render3D(RenderTexture2D& backbuffer);
bool Has3DContent();
extern int gammaRed, gammaGreen, gammaBlue;   // dbSetGamma
extern bool screenQuad;                       // dbTextureScreen / dbSetScreenEffect made the screen quad
extern int screenEffect;                      // dbSetScreenEffect
extern int screenTexture[2];                  // dbTextureScreen
// Draws the screen quad through an effect into the current target; false if the effect cannot run
bool DrawScreenEffect(int effect, const int textures[2], int width, int height);
void Shutdown3D();
