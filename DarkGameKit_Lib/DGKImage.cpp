#include "DGKImage.h"

// Pixels of this colour become transparent when an image is loaded (DarkGDK default: black)
static Color colorKey = { 0, 0, 0, 255 };

DGKImage* FindImage(int iImage)
{
	auto it = imageRef.find(iImage);
	return it != imageRef.end() ? &it->second : nullptr;
}

// Takes ownership of `image`, replacing any image already using the number
static void StoreImage(int iImage, Image image)
{
	dbDeleteImage(iImage);

	ImageFormat(&image, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8);
	ImageColorReplace(&image, colorKey, BLANK);

	DGKImage entry;
	entry.id = iImage;
	entry.image = image;
	entry.texture = LoadTextureFromImage(image);
	imageRef[iImage] = entry;
}

void dbLoadImage(const char* szFilename, int iImage)
{
	Image image = LoadImage(szFilename);
	if (image.data == nullptr)
	{
		std::cerr << "DarkGameKit: dbLoadImage could not load \"" << szFilename << "\"\n";
		return;
	}
	StoreImage(iImage, image);
}

void dbLoadImage(const char* szFilename, int iImage, int iTextureFlag)
{
	(void)iTextureFlag; // mipmap / filtering modes are not supported yet
	dbLoadImage(szFilename, iImage);
}

void dbSaveImage(const char* szFilename, int iImage)
{
	if (DGKImage* image = FindImage(iImage))
		ExportImage(image->image, szFilename);
}

void dbDeleteImage(int iImage)
{
	if (DGKImage* image = FindImage(iImage))
	{
		UnloadTexture(image->texture);
		UnloadImage(image->image);
		imageRef.erase(iImage);
	}
}

// Grabs part of the screen into an image. The screen holds the last presented frame.
void dbGetImage(int iImage, int iLeft, int iTop, int iRight, int iBottom)
{
	if (iRight <= iLeft || iBottom <= iTop)
		return;

	Image screen = LoadImageFromScreen();
	ImageCrop(&screen, { (float)iLeft, (float)iTop, (float)(iRight - iLeft), (float)(iBottom - iTop) });
	StoreImage(iImage, screen);
}

void dbPasteImage(int iImage, int iX, int iY)
{
	if (FindImage(iImage) == nullptr)
		return;

	// look the image up again when drawing, in case it is deleted before the sync
	frameDrawQueue.push_back([iImage, iX, iY]() {
		if (DGKImage* image = FindImage(iImage))
			DrawTexture(image->texture, iX, iY, WHITE);
	});
}

void dbPasteImage(int iImage, int iX, int iY, int iTransparent)
{
	(void)iTransparent; // images always keep their transparency
	dbPasteImage(iImage, iX, iY);
}

void dbSetImageColorKey(int iRed, int iGreen, int iBlue)
{
	colorKey = { (unsigned char)iRed, (unsigned char)iGreen, (unsigned char)iBlue, 255 };
}

int dbImageExist(int iImage)
{
	return FindImage(iImage) != nullptr ? 1 : 0;
}
