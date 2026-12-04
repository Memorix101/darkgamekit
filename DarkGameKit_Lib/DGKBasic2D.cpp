#include "DGKBasic2D.h"

static int lockedBitmap = -1; // bitmap whose pixels are locked by dbLockPixels, -1 for none

static bool PixelsLocked()
{
	return lockedBitmap >= 0 && lockedBitmap == currentBitmap && FindBitmap(lockedBitmap) != nullptr;
}

// ---------------------------------------------------------------------------
// clearing / colour
// ---------------------------------------------------------------------------
// dbCLS also moves the print cursor home (DGKCore.cpp)
void ResetPrintCursor();

void dbCLS(void)
{
	dbCLS(0xFF000000u);
}

void dbCLS(unsigned int dwColor)
{
	Color color = DGKColor(dwColor);
	color.a = 255;
	BeginDraw();
	ClearBackground(color);
	if (currentBitmap == 0)
		ResetPrintCursor();
}

void dbInk(unsigned int dwForeground, unsigned int dwBackground)
{
	inkColor = DGKColor(dwForeground);
	inkBackColor = DGKColor(dwBackground);
}

unsigned int dbRGB(int iRed, int iGreen, int iBlue)
{
	return 0xFF000000u | ((iRed & 0xFF) << 16) | ((iGreen & 0xFF) << 8) | (iBlue & 0xFF);
}

int dbRGBR(unsigned int dwColor) { return (dwColor >> 16) & 0xFF; }
int dbRGBG(unsigned int dwColor) { return (dwColor >> 8) & 0xFF; }
int dbRGBB(unsigned int dwColor) { return dwColor & 0xFF; }

// ---------------------------------------------------------------------------
// shapes
// ---------------------------------------------------------------------------
void dbDot(int iX, int iY)
{
	dbDot(iX, iY, DGKColorToDWORD(inkColor));
}

void dbDot(int iX, int iY, unsigned int dwColor)
{
	if (PixelsLocked())
	{
		Image& pixels = FindBitmap(lockedBitmap)->pixels;
		ImageDrawPixel(&pixels, iX, iY, DGKColor(dwColor));
		return;
	}
	BeginDraw();
	DrawPixel(iX, iY, DGKColor(dwColor));
}

// right and bottom are exclusive, as in DarkGDK
void dbBox(int iLeft, int iTop, int iRight, int iBottom)
{
	BeginDraw();
	DrawRectangle(iLeft, iTop, iRight - iLeft, iBottom - iTop, inkColor);
}

void dbBox(int iLeft, int iTop, int iRight, int iBottom, unsigned int dwBottomLeft, unsigned int dwTopLeft, unsigned int dwBottomRight, unsigned int dwTopRight)
{
	BeginDraw();
	Rectangle rect = { (float)iLeft, (float)iTop, (float)(iRight - iLeft), (float)(iBottom - iTop) };
	// raylib order: top left, bottom left, bottom right, top right
	DrawRectangleGradientEx(rect, DGKColor(dwTopLeft), DGKColor(dwBottomLeft), DGKColor(dwBottomRight), DGKColor(dwTopRight));
}

void dbLine(int iX1, int iY1, int iX2, int iY2)
{
	BeginDraw();
	DrawLine(iX1, iY1, iX2, iY2, inkColor);
}

void dbCircle(int iX, int iY, int iRadius)
{
	BeginDraw();
	DrawCircleLines(iX, iY, (float)iRadius, inkColor);
}

void dbEllipse(int iX, int iY, int iXRadius, int iYRadius)
{
	BeginDraw();
	DrawEllipseLines(iX, iY, (float)iXRadius, (float)iYRadius, inkColor);
}

void dbElipse(int iX, int iY, int iXRadius, int iYRadius)
{
	dbEllipse(iX, iY, iXRadius, iYRadius);
}

// Copies a rectangle of the current bitmap to another position on it
void dbCopyArea(int iDestX, int iDestY, int iWidth, int iHeight, int iSourceX, int iSourceY)
{
	if (iWidth <= 0 || iHeight <= 0)
		return;

	Image pixels = ReadBitmap(currentBitmap);
	Image area = ImageFromImage(pixels, { (float)iSourceX, (float)iSourceY, (float)iWidth, (float)iHeight });
	Texture2D texture = LoadTextureFromImage(area);
	BeginDraw();
	DrawTexture(texture, iDestX, iDestY, WHITE);
	EndDraw(); // the texture must outlive the draw call
	UnloadTexture(texture);
	UnloadImage(area);
	UnloadImage(pixels);
}

// ---------------------------------------------------------------------------
// pixels
// ---------------------------------------------------------------------------
unsigned int dbPoint(int iX, int iY)
{
	Image& pixels = PixelsLocked() ? FindBitmap(lockedBitmap)->pixels : BitmapPixels(currentBitmap);
	if (pixels.data == nullptr || iX < 0 || iY < 0 || iX >= pixels.width || iY >= pixels.height)
		return 0;
	Color c = GetImageColor(pixels, iX, iY);
	c.a = 255;
	return DGKColorToDWORD(c);
}

void dbLockPixels(void)
{
	if (PixelsLocked())
		return;
	dbUnlockPixels();
	BitmapPixels(currentBitmap);
	lockedBitmap = currentBitmap;
}

void dbUnlockPixels(void)
{
	if (lockedBitmap < 0)
		return;
	if (DGKBitmap* bitmap = FindBitmap(lockedBitmap))
	{
		Image pixels = bitmap->pixels;
		bitmap->pixels = {};
		WriteBitmap(lockedBitmap, pixels);
		bitmap->pixels = pixels;
		bitmap->pixelsValid = true;
	}
	lockedBitmap = -1;
}

uintptr_t dbGetPixelsPointer(void)
{
	return PixelsLocked() ? (uintptr_t)FindBitmap(lockedBitmap)->pixels.data : 0;
}

int dbGetPixelsPitch(void)
{
	return PixelsLocked() ? FindBitmap(lockedBitmap)->pixels.width * 4 : 0;
}
