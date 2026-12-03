#pragma once
// Internal state shared between the DarkGameKit modules.
// Not part of the public DarkGDK-style API.

#include <raylib.h>

#include <algorithm>
#include <functional>
#include <map>
#include <string>
#include <vector>

// DarkGDK colours are 0xAARRGGBB; an alpha of 0 is treated as opaque, as dbRGB-free code often omits it
inline Color DGKColor(unsigned int dwColor)
{
	unsigned char a = (unsigned char)((dwColor >> 24) & 0xFF);
	return { (unsigned char)((dwColor >> 16) & 0xFF), (unsigned char)((dwColor >> 8) & 0xFF),
	         (unsigned char)(dwColor & 0xFF), a == 0 ? (unsigned char)255 : a };
}

// ---------------------------------------------------------------------------
// window / display
// ---------------------------------------------------------------------------
extern std::string window_title;
extern int window_width;
extern int window_height;
extern Color clearColor;     // background colour used every frame (dbCLS / dbColorBackdrop)
extern bool drawSpritesFirst;

// ---------------------------------------------------------------------------
// text
// ---------------------------------------------------------------------------
extern int fontSize;
extern Color inkColor;
extern Font textFont;        // custom font from dbSetTextFont; .texture.id == 0 means default font
extern std::string textFontName;

void DrawDGKText(const std::string& text, float x, float y, int size, Color color);
int  MeasureDGKText(const std::string& text); // width at the current text size

struct DGKPrint
{
	std::string text;
	Vector2 pos;
	int size;
	Color color;
};
extern std::vector<DGKPrint> printRef; // lines written by dbPrint, kept until dbCLS

// Commands that draw for one frame only (dbText, dbPasteImage, dbPasteSprite, ...).
// They run in call order at the next sync and are then discarded.
extern std::vector<std::function<void()>> frameDrawQueue;

// ---------------------------------------------------------------------------
// images
// ---------------------------------------------------------------------------
struct DGKImage
{
	int id = 0;
	Image image = {};        // CPU copy, used by dbSaveImage / dbGetImage
	Texture2D texture = {};
};
extern std::map<int, DGKImage> imageRef;

DGKImage* FindImage(int iImage);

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

DGKSprite* FindSprite(int iSprite);
Vector2 SpriteFrameSize(const DGKSprite& sprite);
Vector2 SpriteDisplaySize(const DGKSprite& sprite);
void DrawSpriteAt(const DGKSprite& sprite, Vector2 pos);

// ---------------------------------------------------------------------------
// audio
// ---------------------------------------------------------------------------
struct DGKSound
{
	int id = 0;
	Sound sound = {};
	bool alias = false;      // created by dbCloneSound, shares sample data
	int source = 0;          // for an alias: the sound that owns the sample data
	bool looping = false;
	bool paused = false;
	int volume = 100;        // 0..100
	int pan = 0;             // -10000..10000
	int speed = 0;           // playback frequency in Hz
};
extern std::map<int, DGKSound> soundRef;

struct DGKMusic
{
	int id = 0;
	Music music = {};
	bool paused = false;
	int volume = 100;        // 0..100
	int speed = 100;         // percent
};
extern std::map<int, DGKMusic> musicRef;

void UpdateAudio();          // called once per frame by the renderer

// ---------------------------------------------------------------------------
// frame
// ---------------------------------------------------------------------------
void RenderFrame();          // draws everything and presents the frame
