#include "DGKBitmap.h"

static void WarnMissingBitmap(const char* command, int iBitmap)
{
	std::cerr << "DarkGameKit: " << command << " uses bitmap " << iBitmap << ", which does not exist\n";
}

// Replaces the bitmap's pixels with a transformed copy of themselves
template <typename F>
static void TransformBitmap(int iBitmap, F transform)
{
	if (FindBitmap(iBitmap) == nullptr)
		return;
	Image pixels = ReadBitmap(iBitmap);
	transform(pixels);
	WriteBitmap(iBitmap, pixels);
	UnloadImage(pixels);
}

// ---------------------------------------------------------------------------
// create / load / save
// ---------------------------------------------------------------------------
// The new bitmap becomes the current bitmap, as in DarkGDK
void dbCreateBitmap(int iBitmap, int iWidth, int iHeight)
{
	if (iBitmap < 1)
		return;
	CreateBitmapTarget(iBitmap, iWidth, iHeight, BLACK);
	currentBitmap = iBitmap;
}

void dbCreateBitmap(int iBitmap, int iWidth, int iHeight, int iSystemMemoryMode)
{
	(void)iSystemMemoryMode;
	dbCreateBitmap(iBitmap, iWidth, iHeight);
}

// As DBPro's LoadBitmapCore: loading into the screen or a bitmap that exists draws the
// picture onto it at 0,0 (clipped, the size stays); a new bitmap takes the picture's size.
// Either way the bitmap becomes the current bitmap.
void dbLoadBitmap(const char* szFilename, int iBitmap)
{
	Image image = LoadImageFile(szFilename);
	if (image.data == nullptr)
	{
		std::cerr << "DarkGameKit: dbLoadBitmap could not load \"" << szFilename << "\"\n";
		return;
	}
	ImageFormat(&image, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8);

	if (iBitmap == 0 || FindBitmap(iBitmap) != nullptr)
	{
		Texture2D texture = LoadTextureFromImage(image);
		BeginDrawTo(iBitmap);
		DrawTexture(texture, 0, 0, WHITE);
		EndDraw();
		UnloadTexture(texture);
	}
	else
	{
		dbCreateBitmap(iBitmap, image.width, image.height);
		WriteBitmap(iBitmap, image);
	}
	currentBitmap = iBitmap;
	UnloadImage(image);
}

void dbLoadBitmap(const char* szFilename)
{
	dbLoadBitmap(szFilename, 0);
}

void dbSaveBitmap(const char* szFilename, int iBitmap)
{
	if (FindBitmap(iBitmap) == nullptr)
		return WarnMissingBitmap(__func__, iBitmap);
	Image pixels = ReadBitmap(iBitmap);
	ImageFormat(&pixels, PIXELFORMAT_UNCOMPRESSED_R8G8B8);
	ExportImage(pixels, szFilename);
	UnloadImage(pixels);
}

void dbSaveBitmap(const char* szFilename)
{
	dbSaveBitmap(szFilename, 0);
}

void dbDeleteBitmap(int iBitmap)
{
	if (iBitmap < 1)
		return;
	DeleteBitmapTarget(iBitmap);
	if (currentBitmap == iBitmap)
		currentBitmap = 0;
}

// ---------------------------------------------------------------------------
// copy / effects
// ---------------------------------------------------------------------------
void dbCopyBitmap(int iFrom, int iTo)
{
	DGKBitmap* from = FindBitmap(iFrom);
	DGKBitmap* to = FindBitmap(iTo);
	if (from == nullptr || to == nullptr)
		return;
	dbCopyBitmap(iFrom, 0, 0, from->target.texture.width, from->target.texture.height,
	             iTo, 0, 0, to->target.texture.width, to->target.texture.height);
}

// Copies (and stretches) a rectangle; right and bottom are exclusive
void dbCopyBitmap(int iFrom, int iLeft, int iTop, int iRight, int iBottom, int iTo, int iToLeft, int iToTop, int iToRight, int iToBottom)
{
	if (FindBitmap(iFrom) == nullptr || FindBitmap(iTo) == nullptr)
		return;

	Rectangle source = { (float)iLeft, (float)iTop, (float)(iRight - iLeft), (float)(iBottom - iTop) };
	Rectangle dest = { (float)iToLeft, (float)iToTop, (float)(iToRight - iToLeft), (float)(iToBottom - iToTop) };

	if (iFrom == iTo)
	{
		// a render target cannot be read while drawing into it, so go through a copy
		Image pixels = ReadBitmap(iFrom);
		Image area = ImageFromImage(pixels, source);
		Texture2D texture = LoadTextureFromImage(area);
		BeginDrawTo(iTo);
		DrawTexturePro(texture, { 0, 0, source.width, source.height }, dest, { 0, 0 }, 0.0f, WHITE);
		EndDraw();
		UnloadTexture(texture);
		UnloadImage(area);
		UnloadImage(pixels);
		return;
	}

	BeginDrawTo(iTo);
	DrawBitmapTexture(iFrom, source, dest, WHITE);
}

void dbFlipBitmap(int iBitmap)
{
	TransformBitmap(iBitmap, [](Image& image) { ImageFlipVertical(&image); });
	if (DGKBitmap* bitmap = FindBitmap(iBitmap))
		bitmap->flipped = !bitmap->flipped;
}

void dbMirrorBitmap(int iBitmap)
{
	TransformBitmap(iBitmap, [](Image& image) { ImageFlipHorizontal(&image); });
	if (DGKBitmap* bitmap = FindBitmap(iBitmap))
		bitmap->mirrored = !bitmap->mirrored;
}

// iFade: 0 (black) to 100 (unchanged)
void dbFadeBitmap(int iBitmap, int iFade)
{
	DGKBitmap* bitmap = FindBitmap(iBitmap);
	if (bitmap == nullptr)
		return;
	float keep = std::clamp(iFade, 0, 100) / 100.0f;
	BeginDrawTo(iBitmap);
	DrawRectangle(0, 0, bitmap->target.texture.width, bitmap->target.texture.height, Fade(BLACK, 1.0f - keep));
}

// iBlurLevel: 1 to 9
void dbBlurBitmap(int iBitmap, int iBlurLevel)
{
	int level = std::clamp(iBlurLevel, 1, 9);
	TransformBitmap(iBitmap, [level](Image& image) { ImageBlurGaussian(&image, level); });
}

void dbSetCurrentBitmap(int iBitmap)
{
	if (FindBitmap(iBitmap) == nullptr)
		return WarnMissingBitmap(__func__, iBitmap);
	currentBitmap = iBitmap;
}

void dbSetBitmapFormat(int iFormat)
{
	(void)iFormat; // bitmaps are always 32-bit
}

// ---------------------------------------------------------------------------
// queries
// ---------------------------------------------------------------------------
int dbCurrentBitmap(void) { return currentBitmap; }
int dbBitmapExist(int iBitmap) { return FindBitmap(iBitmap) != nullptr ? 1 : 0; }

int dbBitmapWidth(int iBitmap)
{
	DGKBitmap* bitmap = FindBitmap(iBitmap);
	return bitmap ? bitmap->target.texture.width : 0;
}

int dbBitmapHeight(int iBitmap)
{
	DGKBitmap* bitmap = FindBitmap(iBitmap);
	return bitmap ? bitmap->target.texture.height : 0;
}

int dbBitmapDepth(int iBitmap) { return FindBitmap(iBitmap) ? 32 : 0; }

int dbBitmapMirrored(int iBitmap)
{
	DGKBitmap* bitmap = FindBitmap(iBitmap);
	return bitmap && bitmap->mirrored ? 1 : 0;
}

int dbBitmapFlipped(int iBitmap)
{
	DGKBitmap* bitmap = FindBitmap(iBitmap);
	return bitmap && bitmap->flipped ? 1 : 0;
}

int dbBitmapExist(void) { return dbBitmapExist(currentBitmap); }
int dbBitmapWidth(void) { return dbBitmapWidth(currentBitmap); }
int dbBitmapHeight(void) { return dbBitmapHeight(currentBitmap); }
int dbBitmapDepth(void) { return dbBitmapDepth(currentBitmap); }
int dbBitmapMirrored(void) { return dbBitmapMirrored(currentBitmap); }
int dbBitmapFlipped(void) { return dbBitmapFlipped(currentBitmap); }
