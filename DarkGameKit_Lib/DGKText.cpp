#include "DGKText.h"

#include <cctype>
#include <cstdlib>

int fontSize = 16;
Color inkColor = WHITE;
Font textFont = {};
std::string textFontName = "default";

static int textBackgroundType = 0; // 0 transparent, 1 opaque
static int textStyle = 0;          // 0 normal, 1 italic, 2 bold, 3 bold italic

// ---------------------------------------------------------------------------
// helpers
// ---------------------------------------------------------------------------
void DrawDGKText(const std::string& text, float x, float y, int size, Color color)
{
	if (textFont.texture.id != 0)
		DrawTextEx(textFont, text.c_str(), { x, y }, (float)size, 1.0f, color);
	else
		DrawText(text.c_str(), (int)x, (int)y, size, color);
}

int MeasureDGKText(const std::string& text)
{
	if (textFont.texture.id != 0)
		return (int)MeasureTextEx(textFont, text.c_str(), (float)fontSize, 1.0f).x;
	return MeasureText(text.c_str(), fontSize);
}

// Keeps returned strings alive for a while, so callers can use the char* like DarkGDK's
static char* ReturnString(const std::string& value)
{
	static std::string ring[16];
	static int next = 0;
	next = (next + 1) % 16;
	ring[next] = value;
	return ring[next].data();
}

// ---------------------------------------------------------------------------
// drawing
// ---------------------------------------------------------------------------
void dbText(int x, int y, const std::string& text)
{
	int size = fontSize;
	Color color = inkColor;
	frameDrawQueue.push_back([text, x, y, size, color]() {
		DrawDGKText(text, (float)x, (float)y, size, color);
	});
}

void dbCenterText(int x, int y, const std::string& text)
{
	dbText(x - MeasureDGKText(text) / 2, y, text);
}

// ---------------------------------------------------------------------------
// font settings
// ---------------------------------------------------------------------------
// Accepts a font file ("data/font.ttf") or a system font name ("Arial")
void dbSetTextFont(const std::string& font)
{
	std::string file = font;
	if (GetFileExtension(file.c_str()) == nullptr)
		file += ".ttf";

	const char* fontDirs[] = {
		"",
#if defined(_WIN32)
		"C:/Windows/Fonts/",
#elif defined(__APPLE__)
		"/Library/Fonts/", "/System/Library/Fonts/",
#else
		"/usr/share/fonts/TTF/", "/usr/share/fonts/truetype/", "/usr/local/share/fonts/",
#endif
	};

	for (const char* dir : fontDirs)
	{
		std::string path = std::string(dir) + file;
		if (!FileExists(path.c_str()))
			continue;

		Font loaded = LoadFontEx(path.c_str(), 64, nullptr, 0);
		if (loaded.texture.id == 0)
			continue;

		SetTextureFilter(loaded.texture, TEXTURE_FILTER_BILINEAR);
		if (textFont.texture.id != 0)
			UnloadFont(textFont);
		textFont = loaded;
		textFontName = font;
		return;
	}

	std::cerr << "DarkGameKit: dbSetTextFont could not find font \"" << font << "\"\n";
}

void dbSetTextFont(const std::string& font, int charset)
{
	(void)charset;
	dbSetTextFont(font);
}

void dbSetTextSize(int size)
{
	if (size > 0)
		fontSize = size;
}

void dbSetTextOpaque(void) { textBackgroundType = 1; }
void dbSetTextTransparent(void) { textBackgroundType = 0; }
void dbSetTextToNormal(void) { textStyle = 0; }
void dbSetTextToItalic(void) { textStyle = 1; }
void dbSetTextToBold(void) { textStyle = 2; }
void dbSetTextToBoldItalic(void) { textStyle = 3; }
void dbPerformCheckListForFonts(void) {}

int dbTextBackgroundType(void)
{
	return textBackgroundType;
}

char* dbTextFont$(void)
{
	return ReturnString(textFontName);
}

int dbTextSize(void)
{
	return fontSize;
}

int dbTextStyle(void)
{
	return textStyle;
}

int dbTextWidth(const std::string& text)
{
	return MeasureDGKText(text);
}

int dbTextHeight(const std::string& text)
{
	return fontSize;
}

// ---------------------------------------------------------------------------
// strings
// ---------------------------------------------------------------------------
int dbAsc(const std::string& text)
{
	return text.empty() ? 0 : (unsigned char)text[0];
}

char* dbBin$(int value)
{
	std::string bits(32, '0');
	unsigned int v = (unsigned int)value;
	for (int i = 31; i >= 0; i--, v >>= 1)
		bits[i] = (v & 1) ? '1' : '0';
	return ReturnString(bits);
}

char* dbChr$(int value)
{
	return ReturnString(std::string(1, (char)value));
}

char* dbHex$(int value)
{
	char buffer[16];
	snprintf(buffer, sizeof(buffer), "%X", (unsigned int)value);
	return ReturnString(buffer);
}

char* dbLeft$(const std::string& text, int value)
{
	return ReturnString(text.substr(0, (size_t)std::max(value, 0)));
}

int dbLen(const std::string& text)
{
	return (int)text.size();
}

char* dbLower$(const std::string& text)
{
	std::string result = text;
	for (char& c : result)
		c = (char)tolower((unsigned char)c);
	return ReturnString(result);
}

// Returns the single character at the 1-based position
char* dbMid$(const std::string& text, int value)
{
	if (value < 1 || value > (int)text.size())
		return ReturnString("");
	return ReturnString(text.substr((size_t)value - 1, 1));
}

char* dbRight$(const std::string& text, int value)
{
	size_t count = (size_t)std::max(value, 0);
	return ReturnString(count >= text.size() ? text : text.substr(text.size() - count));
}

char* dbStr$(int value)
{
	return ReturnString(std::to_string(value));
}

char* dbStr$(float value)
{
	char buffer[64];
	snprintf(buffer, sizeof(buffer), "%g", value);
	return ReturnString(buffer);
}

char* dbUpper$(const std::string& text)
{
	std::string result = text;
	for (char& c : result)
		c = (char)toupper((unsigned char)c);
	return ReturnString(result);
}

float dbVal(const std::string& text)
{
	return (float)atof(text.c_str());
}

char* dbSpace$(int space)
{
	return ReturnString(std::string((size_t)std::max(space, 0), ' '));
}
