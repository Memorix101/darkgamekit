#include "DGKText.h"

#include <cctype>
#include <cstdlib>
#include <cstring>

int fontSize = 16;
Color inkColor = WHITE;
Color inkBackColor = BLACK;
Font textFont = {};
std::string textFontName = "default";
int textBackgroundType = 0;

static int textStyle = 0;          // 0 normal, 1 italic, 2 bold, 3 bold italic
static bool fauxBold = false;      // bold requested but the font has no bold variant

// fonts are rasterised per file and pixel size
static std::map<std::string, Font> fontCache;

// ---------------------------------------------------------------------------
// font lookup
// ---------------------------------------------------------------------------
static const char* const fontDirs[] = {
	"",
#if defined(_WIN32)
	"C:/Windows/Fonts/",
#elif defined(__APPLE__)
	"/Library/Fonts/", "/System/Library/Fonts/", "/System/Library/Fonts/Supplemental/",
#else
	"/usr/share/fonts/TTF/", "/usr/share/fonts/truetype/", "/usr/share/fonts/truetype/dejavu/", "/usr/local/share/fonts/",
#endif
};

static std::string FindFontFile(const std::string& name)
{
	std::string file = name;
	if (GetFileExtension(file.c_str()) == nullptr)
		file += ".ttf";
	for (const char* dir : fontDirs)
	{
		std::string path = std::string(dir) + file;
		if (FileExists(path.c_str()))
			return path;
		std::string lower = std::string(dir) + TextToLower(file.c_str());
		if (FileExists(lower.c_str()))
			return lower;
	}
	return "";
}

// Windows style variants: arial -> arialbd / ariali / arialbi, verdana -> verdanab / verdanai / verdanaz
static std::string FindStyledFontFile(const std::string& name, int style)
{
	static const char* const bold[] = { "bd", "b", "-Bold", " Bold" };
	static const char* const italic[] = { "i", "-Italic", " Italic", "-Oblique" };
	static const char* const boldItalic[] = { "bi", "z", "-BoldItalic", " Bold Italic", "-BoldOblique" };

	std::string base = name;
	if (const char* ext = GetFileExtension(base.c_str()))
		base = base.substr(0, base.size() - strlen(ext));

	if (style == 2)
		for (const char* suffix : bold)
			if (std::string path = FindFontFile(base + suffix); !path.empty())
				return path;
	if (style == 1)
		for (const char* suffix : italic)
			if (std::string path = FindFontFile(base + suffix); !path.empty())
				return path;
	if (style == 3)
		for (const char* suffix : boldItalic)
			if (std::string path = FindFontFile(base + suffix); !path.empty())
				return path;
	return "";
}

static Font LoadCachedFont(const std::string& path, int size)
{
	std::string key = path + "|" + std::to_string(size);
	auto it = fontCache.find(key);
	if (it != fontCache.end())
		return it->second;

	EndDraw(); // font loading may touch GPU state
	Font font = LoadFontEx(path.c_str(), size, nullptr, 0);
	if (font.texture.id != 0)
		SetTextureFilter(font.texture, TEXTURE_FILTER_BILINEAR);
	fontCache[key] = font;
	return font;
}

// Picks the font for the current name, style and size
static void UpdateFont()
{
	fauxBold = false;
	if (textFontName == "default")
	{
		textFont = {};
		fauxBold = textStyle >= 2;
		return;
	}

	std::string path = textStyle != 0 ? FindStyledFontFile(textFontName, textStyle) : "";
	if (path.empty())
	{
		path = FindFontFile(textFontName);
		fauxBold = textStyle >= 2;
	}
	textFont = path.empty() ? Font{} : LoadCachedFont(path, std::max(fontSize, 1));
}

void ShutdownText()
{
	for (auto& [key, font] : fontCache)
		if (font.texture.id != 0)
			UnloadFont(font);
	fontCache.clear();
	textFont = {};
}

// ---------------------------------------------------------------------------
// helpers
// ---------------------------------------------------------------------------
static Vector2 MeasureDGKTextSize(const std::string& text)
{
	if (textFont.texture.id != 0)
		return MeasureTextEx(textFont, text.c_str(), (float)fontSize, 1.0f);
	return { (float)MeasureText(text.c_str(), fontSize), (float)fontSize };
}

void DrawDGKTextRaw(const std::string& text, float x, float y)
{
	if (textBackgroundType == 1)
	{
		Vector2 size = MeasureDGKTextSize(text);
		DrawRectangle((int)x, (int)y, (int)size.x + (fauxBold ? 1 : 0), (int)size.y, inkBackColor);
	}

	for (int pass = 0; pass < (fauxBold ? 2 : 1); pass++)
	{
		if (textFont.texture.id != 0)
			DrawTextEx(textFont, text.c_str(), { x + pass, y }, (float)fontSize, 1.0f, inkColor);
		else
			DrawText(text.c_str(), (int)x + pass, (int)y, fontSize, inkColor);
	}
}

void DrawDGKText(const std::string& text, float x, float y)
{
	BeginDraw();
	DrawDGKTextRaw(text, x, y);
}

int MeasureDGKText(const std::string& text)
{
	return (int)MeasureDGKTextSize(text).x + (fauxBold ? 1 : 0);
}

// ---------------------------------------------------------------------------
// drawing
// ---------------------------------------------------------------------------
void dbText(int x, int y, const std::string& text)
{
	DrawDGKText(text, (float)x, (float)y);
}

void dbCenterText(int x, int y, const std::string& text)
{
	dbText(x - MeasureDGKText(text) / 2, y, text);
}

// ---------------------------------------------------------------------------
// font settings
// ---------------------------------------------------------------------------
void dbSetTextFont(const std::string& font)
{
	if (FindFontFile(font).empty())
	{
		std::cerr << "DarkGameKit: dbSetTextFont could not find font \"" << font << "\"\n";
		return;
	}
	textFontName = font;
	UpdateFont();
}

void dbSetTextFont(const std::string& font, int charset)
{
	(void)charset; // fonts are loaded with their full character set
	dbSetTextFont(font);
}

void dbSetTextSize(int size)
{
	if (size <= 0)
		return;
	fontSize = size;
	UpdateFont();
}

void dbSetTextOpaque(void) { textBackgroundType = 1; }
void dbSetTextTransparent(void) { textBackgroundType = 0; }
void dbSetTextToNormal(void) { textStyle = 0; UpdateFont(); }
void dbSetTextToItalic(void) { textStyle = 1; UpdateFont(); }
void dbSetTextToBold(void) { textStyle = 2; UpdateFont(); }
void dbSetTextToBoldItalic(void) { textStyle = 3; UpdateFont(); }

void dbSetTextColor(int iAlpha, int iRed, int iGreen, int iBlue)
{
	inkColor = { (unsigned char)iRed, (unsigned char)iGreen, (unsigned char)iBlue, (unsigned char)iAlpha };
}

// Lists the installed fonts (file names without extension) in the checklist
void dbPerformChecklistForFonts(void)
{
	checklist.clear();
	for (const char* dir : fontDirs)
	{
		if (dir[0] == 0 || !DirectoryExists(dir))
			continue;
		FilePathList files = LoadDirectoryFilesEx(dir, ".ttf;.otf", false);
		for (unsigned int i = 0; i < files.count; i++)
		{
			DGKChecklistItem item;
			item.text = GetFileNameWithoutExt(files.paths[i]);
			checklist.push_back(item);
		}
		UnloadDirectoryFiles(files);
	}
}

int dbTextBackgroundType(void) { return textBackgroundType; }
char* dbTextFont(void) { return DGKReturnString(textFontName); }
int dbTextSize(void) { return fontSize; }
int dbTextStyle(void) { return textStyle; }
int dbTextWidth(const std::string& text) { return MeasureDGKText(text); }
int dbTextHeight(const std::string& text) { return (int)MeasureDGKTextSize(text.empty() ? "A" : text).y; }

// ---------------------------------------------------------------------------
// strings
// ---------------------------------------------------------------------------
int dbAsc(const std::string& text)
{
	return text.empty() ? 0 : (unsigned char)text[0];
}

char* dbBin(int value)
{
	std::string bits(32, '0');
	unsigned int v = (unsigned int)value;
	for (int i = 31; i >= 0; i--, v >>= 1)
		bits[i] = (v & 1) ? '1' : '0';
	return DGKReturnString(bits);
}

char* dbChr(int value)
{
	return DGKReturnString(std::string(1, (char)value));
}

char* dbHex(int value)
{
	char buffer[16];
	snprintf(buffer, sizeof(buffer), "%X", (unsigned int)value);
	return DGKReturnString(buffer);
}

char* dbLeft(const std::string& text, int count)
{
	return DGKReturnString(text.substr(0, (size_t)std::max(count, 0)));
}

int dbLen(const std::string& text)
{
	return (int)text.size();
}

char* dbLower(const std::string& text)
{
	std::string result = text;
	for (char& c : result)
		c = (char)tolower((unsigned char)c);
	return DGKReturnString(result);
}

char* dbMid(const std::string& text, int position)
{
	if (position < 1 || position > (int)text.size())
		return DGKReturnString("");
	return DGKReturnString(text.substr((size_t)position - 1, 1));
}

char* dbRight(const std::string& text, int count)
{
	size_t n = (size_t)std::max(count, 0);
	return DGKReturnString(n >= text.size() ? text : text.substr(text.size() - n));
}

char* dbStr(int value)
{
	return DGKReturnString(std::to_string(value));
}

char* dbStr(long long value)
{
	return DGKReturnString(std::to_string(value));
}

char* dbStr(float value)
{
	char buffer[64];
	snprintf(buffer, sizeof(buffer), "%g", value);
	return DGKReturnString(buffer);
}

char* dbStr(double value)
{
	char buffer[64];
	snprintf(buffer, sizeof(buffer), "%.15g", value);
	return DGKReturnString(buffer);
}

char* dbStr(float value, int decimals)
{
	char buffer[64];
	snprintf(buffer, sizeof(buffer), "%.*f", std::clamp(decimals, 0, 20), value);
	return DGKReturnString(buffer);
}

char* dbUpper(const std::string& text)
{
	std::string result = text;
	for (char& c : result)
		c = (char)toupper((unsigned char)c);
	return DGKReturnString(result);
}

float dbVal(const std::string& text)
{
	return (float)atof(text.c_str());
}

long long dbValR(const std::string& text)
{
	return atoll(text.c_str());
}

char* dbSpaces(int count)
{
	return DGKReturnString(std::string((size_t)std::max(count, 0), ' '));
}

void dbAppend(char* szDestination, const char* szSource)
{
	if (szDestination && szSource)
		strcat(szDestination, szSource);
}

void dbReverse(char* szText)
{
	if (szText)
		std::reverse(szText, szText + strlen(szText));
}

void dbReverse(std::string& text)
{
	std::reverse(text.begin(), text.end());
}

int dbFindFirstChar(const std::string& source, const std::string& character)
{
	if (character.empty())
		return 0;
	size_t pos = source.find(character[0]);
	return pos == std::string::npos ? 0 : (int)pos + 1;
}

int dbFindLastChar(const std::string& source, const std::string& character)
{
	if (character.empty())
		return 0;
	size_t pos = source.rfind(character[0]);
	return pos == std::string::npos ? 0 : (int)pos + 1;
}

int dbFindSubString(const std::string& source, const std::string& text)
{
	size_t pos = source.find(text);
	return pos == std::string::npos ? 0 : (int)pos + 1;
}

int dbCompareCase(const std::string& a, const std::string& b)
{
	return a == b ? 1 : 0;
}

// Tokens are read from a copy, so the source string stays untouched
static std::string tokenSource;
static size_t tokenPos = 0;

char* dbNextToken(const std::string& delimiters)
{
	const std::string delim = delimiters.empty() ? " " : delimiters;
	size_t start = tokenSource.find_first_not_of(delim, tokenPos);
	if (start == std::string::npos)
	{
		tokenPos = tokenSource.size();
		return DGKReturnString("");
	}
	size_t end = tokenSource.find_first_of(delim, start);
	if (end == std::string::npos)
		end = tokenSource.size();
	tokenPos = end < tokenSource.size() ? end + 1 : end;
	return DGKReturnString(tokenSource.substr(start, end - start));
}

char* dbFirstToken(const std::string& source, const std::string& delimiters)
{
	tokenSource = source;
	tokenPos = 0;
	return dbNextToken(delimiters);
}
