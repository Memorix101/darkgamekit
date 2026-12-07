#include "DGKImage.h"
#include "DGK3D.h"

#include <rlgl.h>

#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <set>
#include <string>
#include <utility>
#include <vector>

// Pixels of this colour become transparent when an image is loaded (DarkGDK default: black)
static Color colorKey = { 0, 0, 0, 255 };
static std::set<int> lockedImages;
static std::map<uintptr_t, Image> iconRef;
static uintptr_t nextIcon = 1;

DGKImage* FindImage(int iImage)
{
	auto it = imageRef.find(iImage);
	return it != imageRef.end() ? &it->second : nullptr;
}

Color ImageColorKey()
{
	return colorKey;
}

static void UploadImage(DGKImage& entry)
{
	if (entry.texture.id != 0)
	{
		EndDraw(); // pending draw calls may still use the old texture
		UnloadTexture(entry.texture);
	}
	entry.texture = LoadTextureFromImage(entry.image);
	if (spriteFilterMode == 1)
		SetTextureFilter(entry.texture, TEXTURE_FILTER_BILINEAR);
}

// Takes ownership of `image`, replacing any image already using the number
void StoreImage(int iImage, Image image, bool applyColorKey)
{
	dbDeleteImage(iImage);

	ImageFormat(&image, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8);
	if (applyColorKey)
		ImageColorReplace(&image, colorKey, BLANK);

	DGKImage entry;
	entry.id = iImage;
	entry.image = image;
	UploadImage(entry);
	imageRef[iImage] = entry;
}

// ---------------------------------------------------------------------------
// DXT (S3TC) decoding: raylib loads .dds files compressed, but DarkGDK images keep their
// pixels on the CPU, so the first mip level is decoded to RGBA8
// ---------------------------------------------------------------------------
static void DecodeColorBlock(const unsigned char* b, bool dxt1, Color out[16])
{
	unsigned short c0 = (unsigned short)(b[0] | (b[1] << 8));
	unsigned short c1 = (unsigned short)(b[2] | (b[3] << 8));
	auto expand = [](unsigned short c) {
		int r = (c >> 11) & 31, g = (c >> 5) & 63, bl = c & 31;
		return Color{ (unsigned char)((r << 3) | (r >> 2)), (unsigned char)((g << 2) | (g >> 4)),
		              (unsigned char)((bl << 3) | (bl >> 2)), 255 };
	};
	Color p[4];
	p[0] = expand(c0);
	p[1] = expand(c1);
	if (!dxt1 || c0 > c1)
	{
		p[2] = { (unsigned char)((2 * p[0].r + p[1].r) / 3), (unsigned char)((2 * p[0].g + p[1].g) / 3), (unsigned char)((2 * p[0].b + p[1].b) / 3), 255 };
		p[3] = { (unsigned char)((p[0].r + 2 * p[1].r) / 3), (unsigned char)((p[0].g + 2 * p[1].g) / 3), (unsigned char)((p[0].b + 2 * p[1].b) / 3), 255 };
	}
	else
	{
		p[2] = { (unsigned char)((p[0].r + p[1].r) / 2), (unsigned char)((p[0].g + p[1].g) / 2), (unsigned char)((p[0].b + p[1].b) / 2), 255 };
		p[3] = { 0, 0, 0, 0 };
	}
	unsigned int bits = b[4] | (b[5] << 8) | (b[6] << 16) | ((unsigned int)b[7] << 24);
	for (int i = 0; i < 16; i++)
		out[i] = p[(bits >> (i * 2)) & 3];
}

// kind: 1 DXT1, 3 DXT3, 5 DXT5
static unsigned char* DecodeDXT(const unsigned char* src, size_t size, int w, int h, int kind)
{
	int blockBytes = kind == 1 ? 8 : 16;
	int blocksX = (w + 3) / 4, blocksY = (h + 3) / 4;
	if ((size_t)blocksX * blocksY * blockBytes > size)
		return nullptr;
	unsigned char* dst = (unsigned char*)MemAlloc((unsigned int)(w * h * 4));
	for (int by = 0; by < blocksY; by++)
		for (int bx = 0; bx < blocksX; bx++)
		{
			const unsigned char* block = src + (size_t)(by * blocksX + bx) * blockBytes;
			Color px[16];
			unsigned char alpha[16];
			for (unsigned char& a : alpha) a = 255;
			if (kind == 1)
				DecodeColorBlock(block, true, px);
			else
			{
				DecodeColorBlock(block + 8, false, px);
				if (kind == 3)
				{
					for (int i = 0; i < 16; i++)
					{
						int nibble = (block[i / 2] >> ((i & 1) * 4)) & 15;
						alpha[i] = (unsigned char)(nibble * 17);
					}
				}
				else
				{
					int a0 = block[0], a1 = block[1];
					int a[8] = { a0, a1 };
					if (a0 > a1)
						for (int i = 1; i < 7; i++) a[i + 1] = ((7 - i) * a0 + i * a1) / 7;
					else
					{
						for (int i = 1; i < 5; i++) a[i + 1] = ((5 - i) * a0 + i * a1) / 5;
						a[6] = 0;
						a[7] = 255;
					}
					unsigned long long bits = 0;
					for (int i = 0; i < 6; i++) bits |= (unsigned long long)block[2 + i] << (8 * i);
					for (int i = 0; i < 16; i++)
						alpha[i] = (unsigned char)a[(bits >> (3 * i)) & 7];
				}
			}
			for (int i = 0; i < 16; i++)
			{
				int x = bx * 4 + (i & 3), y = by * 4 + (i >> 2);
				if (x >= w || y >= h)
					continue;
				unsigned char* d = dst + ((size_t)y * w + x) * 4;
				d[0] = px[i].r; d[1] = px[i].g; d[2] = px[i].b;
				d[3] = kind == 1 ? px[i].a : alpha[i];
			}
		}
	return dst;
}

static int MaskShift(unsigned int mask, int& bits)
{
	int shift = 0;
	bits = 0;
	if (mask == 0)
		return 0;
	while (!(mask & 1)) { mask >>= 1; shift++; }
	while (mask & 1) { mask >>= 1; bits++; }
	return shift;
}

// DirectDraw surfaces: DXT1/3/5 and uncompressed RGB(A) surfaces, first mip level
static Image LoadDDS(const std::vector<unsigned char>& data)
{
	if (data.size() < 128 || std::memcmp(data.data(), "DDS ", 4) != 0)
		return {};
	auto u32 = [&](size_t at) { unsigned int v; std::memcpy(&v, data.data() + at, 4); return v; };
	int h = (int)u32(12), w = (int)u32(16);
	unsigned int pfFlags = u32(80), fourCC = u32(84), bitCount = u32(88);
	unsigned int masks[4] = { u32(92), u32(96), u32(100), u32(104) };
	if (w <= 0 || h <= 0 || w > 16384 || h > 16384)
		return {};
	size_t offset = 128;
	const unsigned char* src = data.data() + offset;
	size_t size = data.size() - offset;
	unsigned char* pixels = nullptr;
	if (pfFlags & 0x4) // DDPF_FOURCC
	{
		int kind = fourCC == 0x31545844 ? 1 : fourCC == 0x33545844 ? 3 : fourCC == 0x35545844 ? 5 :
		           fourCC == 0x32545844 ? 3 : fourCC == 0x34545844 ? 5 : 0; // DXT2/4 decode like DXT3/5
		if (kind == 0)
			return {};
		pixels = DecodeDXT(src, size, w, h, kind);
	}
	else if ((pfFlags & 0x40) && (bitCount == 32 || bitCount == 24 || bitCount == 16)) // DDPF_RGB
	{
		size_t bpp = bitCount / 8;
		size_t pitch = (size_t)w * bpp;
		if (pitch * h > size)
			return {};
		bool hasAlpha = (pfFlags & 0x1) && masks[3] != 0;
		int shift[4], bits[4];
		for (int c = 0; c < 4; c++)
			shift[c] = MaskShift(masks[c], bits[c]);
		pixels = (unsigned char*)MemAlloc((unsigned int)(w * h * 4));
		for (int y = 0; y < h; y++)
			for (int x = 0; x < w; x++)
			{
				const unsigned char* p = src + y * pitch + x * bpp;
				unsigned int v = 0;
				std::memcpy(&v, p, bpp);
				unsigned char* d = pixels + ((size_t)y * w + x) * 4;
				for (int c = 0; c < 4; c++)
				{
					if (c == 3 && !hasAlpha) { d[3] = 255; continue; }
					unsigned int value = (v & masks[c]) >> shift[c];
					unsigned int maxValue = bits[c] > 0 ? (1u << bits[c]) - 1 : 1;
					d[c] = (unsigned char)(bits[c] > 0 ? value * 255 / maxValue : 0);
				}
			}
	}
	if (pixels == nullptr)
		return {};
	Image image = {};
	image.data = pixels;
	image.width = w;
	image.height = h;
	image.mipmaps = 1;
	image.format = PIXELFORMAT_UNCOMPRESSED_R8G8B8A8;
	return image;
}

// ---------------------------------------------------------------------------
// image blocks (DBPro's CImageC.cpp): in write mode (0) every image file loaded is added to
// the block, which dbCloseImageBlock saves; in read mode (1) image files are taken from the
// block when it holds them. Files are named by their path relative to the folder that was
// current when the block was opened, as DBPro builds it. The file holds: int count; per file
// DWORD name length (with the terminating zero), name, DWORD offset, DWORD size; then DWORD
// data size and the data.
// ---------------------------------------------------------------------------
namespace
{
	struct ImageBlockEntry
	{
		std::string name;
		unsigned int offset = 0, size = 0;
	};

	struct ImageBlock
	{
		int mode = -1;                    // -1 closed, 0 write, 1 read
		std::string file;
		std::string root;                 // the current folder when the block was opened, ending in '\'
		std::string exclude;
		std::vector<ImageBlockEntry> entries;
		std::vector<unsigned char> data;
	} imageBlock;

	bool SameName(const std::string& a, const std::string& b)
	{
		if (a.size() != b.size())
			return false;
		for (size_t i = 0; i < a.size(); i++)
			if (tolower((unsigned char)a[i]) != tolower((unsigned char)b[i]))
				return false;
		return true;
	}

	std::string CurrentFolder()
	{
		std::error_code error;
		return std::filesystem::current_path(error).string();
	}

	// DBPro's GetFileInMemory: the current folder and the file name, split at the last slash;
	// the folder part loses as many characters as the root has, gains a '\' if it does not end
	// in one, and the file name follows
	std::string BlockName(const std::string& fileName)
	{
		std::string path = CurrentFolder() + "\\" + fileName;
		size_t split = path.find_last_of("\\/");
		std::string file = path.substr(split + 1);
		std::string folder = path.substr(0, split + 1);
		std::string name = folder.size() <= imageBlock.root.size() ? std::string() : folder.substr(imageBlock.root.size());
		if (!name.empty() && name.back() != '\\')
			name += '\\';
		return name + file;
	}

	const ImageBlockEntry* FindInImageBlock(const std::string& fileName)
	{
		if (imageBlock.mode != 1)
			return nullptr;
		std::string name = BlockName(fileName);
		for (const ImageBlockEntry& entry : imageBlock.entries)
			if (SameName(entry.name, name))
				return entry.offset + (size_t)entry.size <= imageBlock.data.size() ? &entry : nullptr;
		return nullptr;
	}

	void AddToImageBlock(const std::string& fileName, const std::vector<unsigned char>& bytes)
	{
		if (imageBlock.mode != 0)
			return;
		std::string name = BlockName(fileName);
		if (!imageBlock.exclude.empty() && name.size() >= imageBlock.exclude.size() &&
			SameName(name.substr(0, imageBlock.exclude.size()), imageBlock.exclude))
			return;
		for (const ImageBlockEntry& entry : imageBlock.entries)
			if (SameName(entry.name, name))
				return;
		ImageBlockEntry entry;
		entry.name = name;
		entry.offset = (unsigned int)imageBlock.data.size();
		entry.size = (unsigned int)bytes.size();
		imageBlock.data.insert(imageBlock.data.end(), bytes.begin(), bytes.end());
		imageBlock.entries.push_back(entry);
	}

	bool ReadFileBytes(const char* fileName, std::vector<unsigned char>& data)
	{
		std::ifstream file(fileName, std::ios::binary);
		if (!file)
			return false;
		data.assign(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
		return true;
	}
}

Image LoadImageFile(const char* fileName)
{
	std::string name = fileName ? fileName : "";
	std::vector<unsigned char> bytes;
	if (const ImageBlockEntry* stored = FindInImageBlock(name))
		bytes.assign(imageBlock.data.begin() + stored->offset, imageBlock.data.begin() + stored->offset + stored->size);
	else if (ReadFileBytes(name.c_str(), bytes))
		AddToImageBlock(name, bytes);
	else
		return {};
	std::string ext = name.rfind('.') != std::string::npos ? name.substr(name.rfind('.')) : std::string();
	for (char& c : ext) c = (char)tolower((unsigned char)c);
	if (ext == ".dds")
	{
		Image image = LoadDDS(bytes);
		if (image.data != nullptr)
			return image;
	}
	Image image = LoadImageFromMemory(ext.c_str(), bytes.data(), (int)bytes.size());
	if (image.data != nullptr && image.format >= PIXELFORMAT_COMPRESSED_DXT1_RGB)
	{
		std::cerr << "DarkGameKit: \"" << name << "\" uses an unsupported compressed format\n";
		UnloadImage(image);
		return {};
	}
	return image;
}

static void WarnMissingImage(const char* command, int iImage)
{
	static std::set<int> reported;
	if (reported.insert(iImage).second)
		std::cerr << "DarkGameKit: " << command << " uses image " << iImage << ", which does not exist\n";
}

// DBPro's image loader (CImageC.cpp GetTextureCore) takes .png, .dds and .tga files with their
// own alpha channel and applies the colour key only to the other formats (.bmp, .jpg ...),
// so black stays opaque in a PNG without alpha
static bool UsesColorKey(const char* fileName)
{
	std::string name = fileName ? fileName : "";
	std::string ext = name.rfind('.') != std::string::npos ? name.substr(name.rfind('.')) : std::string();
	for (char& c : ext) c = (char)tolower((unsigned char)c);
	return ext != ".png" && ext != ".dds" && ext != ".tga";
}

// ---------------------------------------------------------------------------
// load / save / delete
// ---------------------------------------------------------------------------
void dbLoadImage(const char* szFilename, int iImage, int iTextureFlag, int iDivideTextureSize, int iSilentError)
{
	(void)iTextureFlag; // mipmap modes do not apply to 2D drawing
	Image image = LoadImageFile(szFilename);
	if (image.data == nullptr)
	{
		if (!iSilentError)
			std::cerr << "DarkGameKit: dbLoadImage could not load \"" << szFilename << "\"\n";
		return;
	}
	if (iDivideTextureSize > 1)
		ImageResize(&image, std::max(1, image.width / iDivideTextureSize), std::max(1, image.height / iDivideTextureSize));
	// DBPro makes a new texture: objects textured with the old picture keep it
	if (DGKImage* previous = FindImage(iImage))
		if (previous->image.data != nullptr)
			DetachImageFromMeshes(iImage, previous->image);
	StoreImage(iImage, image, UsesColorKey(szFilename));
}

void dbLoadImage(const char* szFilename, int iImage) { dbLoadImage(szFilename, iImage, 0, 0, 0); }
void dbLoadImage(const char* szFilename, int iImage, int iTextureFlag) { dbLoadImage(szFilename, iImage, iTextureFlag, 0, 0); }
void dbLoadImage(const char* szFilename, int iImage, int iTextureFlag, int iDivideTextureSize) { dbLoadImage(szFilename, iImage, iTextureFlag, iDivideTextureSize, 0); }

bool dbLoadImageEx(const char* szFilename, int iImage)
{
	dbLoadImage(szFilename, iImage, 0, 0, 1);
	return FindImage(iImage) != nullptr;
}

void dbSaveImage(const char* szFilename, int iImage)
{
	if (DGKImage* image = FindImage(iImage))
		ExportImage(image->image, szFilename);
	else
		WarnMissingImage(__func__, iImage);
}

void dbSaveImage(const char* szFilename, int iImage, int iCompressionMode)
{
	(void)iCompressionMode; // DDS compression modes; the format follows the file extension
	dbSaveImage(szFilename, iImage);
}

void dbDeleteImage(int iImage)
{
	if (DGKImage* image = FindImage(iImage))
	{
		EndDraw(); // the texture may still be referenced by pending draw calls
		UnloadTexture(image->texture);
		UnloadImage(image->image);
		imageRef.erase(iImage);
		lockedImages.erase(iImage);
	}
}

// ---------------------------------------------------------------------------
// grab / paste
// ---------------------------------------------------------------------------
// Grabs part of the current bitmap; right and bottom are exclusive
void dbGetImage(int iImage, int iLeft, int iTop, int iRight, int iBottom)
{
	if (iRight <= iLeft || iBottom <= iTop)
		return;

	Image pixels = ReadScreenBitmap(currentBitmap);
	Image area = ImageFromImage(pixels, { (float)iLeft, (float)iTop, (float)(iRight - iLeft), (float)(iBottom - iTop) });
	UnloadImage(pixels);
	// DBPro grabs into the existing texture when the size is the same, so textured objects show
	// the new picture; at another size it makes a new texture and the objects keep the old one
	if (DGKImage* previous = FindImage(iImage))
		if (previous->image.data != nullptr && (previous->image.width != area.width || previous->image.height != area.height))
			DetachImageFromMeshes(iImage, previous->image);
	StoreImage(iImage, area);
}

void dbGetImage(int iImage, int iLeft, int iTop, int iRight, int iBottom, int iTextureFlag)
{
	(void)iTextureFlag;
	dbGetImage(iImage, iLeft, iTop, iRight, iBottom);
}

// Without the transparency flag the image is drawn opaque, transparent pixels included
void dbPasteImage(int iImage, int iX, int iY, int iTransparent)
{
	DGKImage* image = FindImage(iImage);
	if (image == nullptr)
		return WarnMissingImage(__func__, iImage);

	BeginDraw();
	if (iTransparent)
	{
		DrawTexture(image->texture, iX, iY, WHITE);
		return;
	}
	rlDrawRenderBatchActive();
	rlDisableColorBlend();
	DrawTexture(image->texture, iX, iY, WHITE);
	rlDrawRenderBatchActive();
	rlEnableColorBlend();
}

void dbPasteImage(int iImage, int iX, int iY)
{
	dbPasteImage(iImage, iX, iY, 0);
}

// ---------------------------------------------------------------------------
// modify
// ---------------------------------------------------------------------------
void dbRotateImage(int iImage, int iAngle)
{
	DGKImage* image = FindImage(iImage);
	if (image == nullptr)
		return WarnMissingImage(__func__, iImage);
	ImageRotate(&image->image, iAngle % 360);
	UploadImage(*image);
}

void dbStretchImage(int iImage, int iWidth, int iHeight)
{
	DGKImage* image = FindImage(iImage);
	if (image == nullptr || iWidth <= 0 || iHeight <= 0)
		return;
	ImageResize(&image->image, iWidth, iHeight);
	UploadImage(*image);
}

void dbSetImageColorKey(int iRed, int iGreen, int iBlue)
{
	colorKey = { (unsigned char)iRed, (unsigned char)iGreen, (unsigned char)iBlue, 255 };
}

// Scales the alpha of every pixel: 100 keeps the image, 0 makes it invisible
void dbSetImageTranslucency(int iImage, int iPercent)
{
	DGKImage* image = FindImage(iImage);
	if (image == nullptr)
		return;
	float scale = std::clamp(iPercent, 0, 100) / 100.0f;
	Color* pixels = (Color*)image->image.data;
	for (int i = 0; i < image->image.width * image->image.height; i++)
		pixels[i].a = (unsigned char)(pixels[i].a * scale);
	UploadImage(*image);
}

void dbSetImageAutoMipmap(int iGenerateMipmaps) { (void)iGenerateMipmaps; }
void dbClearInternalLightmaps(void) {}

// The pixels of an image: its CPU copy, or read back from the texture a camera renders into
static Image ImagePixels(const DGKImage& image)
{
	EndDraw(); // the texture may be a render target with pending drawing
	Image copy = image.image.data != nullptr ? ImageCopy(image.image) : LoadImageFromTexture(image.texture);
	if (copy.data != nullptr)
		ImageFormat(&copy, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8);
	return copy;
}

// DBPro's TransferImage (both images exist and have the same size). Mode 1: the blue channel
// of each source pixel selects between five 4x4 textures in the memblock (DWORD 0x00RRGGBB
// pixels, texture n at DWORD n*16 for n = 1..5, in the order 2, 3, 4, 5, 1 for blue 0, 0.25,
// 0.5, 0.75, 1), blending the two nearest; the result goes into the destination's colour,
// keeping its alpha. Other modes leave the destination as it is.
void dbTransferImage(int iDestination, int iSource, int iTransferMode, int iMemblockAssistor)
{
	DGKImage* destination = FindImage(iDestination);
	DGKImage* source = FindImage(iSource);
	if (destination == nullptr || source == nullptr)
		return;
	if (destination->texture.width != source->texture.width || destination->texture.height != source->texture.height)
		return;
	if (iTransferMode != 1)
		return;
	std::vector<unsigned char>* memblock = FindMemblock(iMemblockAssistor);
	if (memblock == nullptr || memblock->size() < 6 * 16 * 4)
		return;
	Image src = ImagePixels(*source);
	Image dst = ImagePixels(*destination);
	if (src.data == nullptr || dst.data == nullptr)
	{
		UnloadImage(src);
		UnloadImage(dst);
		return;
	}
	const unsigned int* pots = (const unsigned int*)memblock->data();
	const Color* in = (const Color*)src.data;
	Color* out = (Color*)dst.data;
	static const int potOf[5] = { 2, 3, 4, 5, 1 };
	for (int y = 0; y < src.height; y++)
		for (int x = 0; x < src.width; x++)
		{
			float v = in[y * src.width + x].b / 255.0f;
			int tx = x % 4, tz = y % 4;
			int r = 0, g = 0, b = 0;
			for (int i = 0; i < 5; i++)
			{
				float weight = (0.25f - std::fabs(v - i * 0.25f)) * 4.0f;
				if (weight < 0)
					weight = 0;
				unsigned int texel = pots[potOf[i] * 16 + tz * 4 + tx];
				r += (int)(((texel >> 16) & 0xFF) * weight);
				g += (int)(((texel >> 8) & 0xFF) * weight);
				b += (int)((texel & 0xFF) * weight);
			}
			Color& d = out[y * dst.width + x];
			d.r = (unsigned char)std::min(r, 255);
			d.g = (unsigned char)std::min(g, 255);
			d.b = (unsigned char)std::min(b, 255);
		}
	UnloadImage(src);
	UpdateTexture(destination->texture, dst.data);
	if (destination->image.data != nullptr)
	{
		UnloadImage(destination->image);
		destination->image = dst;
	}
	else
		UnloadImage(dst);
}

// ---------------------------------------------------------------------------
// queries
// ---------------------------------------------------------------------------
int dbImageExist(int iImage)
{
	return FindImage(iImage) != nullptr ? 1 : 0;
}

int dbImageWidth(int iImage)
{
	DGKImage* image = FindImage(iImage);
	return image ? image->image.width : 0;
}

int dbImageHeight(int iImage)
{
	DGKImage* image = FindImage(iImage);
	return image ? image->image.height : 0;
}

// ---------------------------------------------------------------------------
// pixel access
// ---------------------------------------------------------------------------
void dbLockImage(int iImage)
{
	if (FindImage(iImage))
		lockedImages.insert(iImage);
}

void dbUnlockImage(int iImage)
{
	DGKImage* image = FindImage(iImage);
	if (image && lockedImages.erase(iImage))
		UpdateTexture(image->texture, image->image.data);
}

void dbWriteImage(int iImage, int iX, int iY, int iA, int iR, int iG, int iB)
{
	DGKImage* image = FindImage(iImage);
	if (image == nullptr)
		return;
	ImageDrawPixel(&image->image, iX, iY, { (unsigned char)iR, (unsigned char)iG, (unsigned char)iB, (unsigned char)iA });
	if (!lockedImages.count(iImage))
		UpdateTexture(image->texture, image->image.data);
}

void dbGetImage(int iImage, int iX, int iY, int* piR, int* piG, int* piB)
{
	DGKImage* image = FindImage(iImage);
	Color c = { 0, 0, 0, 0 };
	if (image && iX >= 0 && iY >= 0 && iX < image->image.width && iY < image->image.height)
		c = GetImageColor(image->image, iX, iY);
	if (piR) *piR = c.r;
	if (piG) *piG = c.g;
	if (piB) *piB = c.b;
}

// ---------------------------------------------------------------------------
// icons
// ---------------------------------------------------------------------------
// Writes a single-image .ico file with PNG data (supported since Windows Vista)
void dbSaveIconFromImage(const char* szFilename, int iImage)
{
	DGKImage* image = FindImage(iImage);
	if (image == nullptr)
		return WarnMissingImage(__func__, iImage);

	Image icon = ImageCopy(image->image);
	if (icon.width > 256 || icon.height > 256)
		ImageResize(&icon, std::min(icon.width, 256), std::min(icon.height, 256));
	int pngSize = 0;
	unsigned char* png = ExportImageToMemory(icon, ".png", &pngSize);

	unsigned char header[22] = { 0, 0, 1, 0, 1, 0 };
	header[6] = (unsigned char)(icon.width & 0xFF);   // 0 means 256
	header[7] = (unsigned char)(icon.height & 0xFF);
	header[10] = 1;  // colour planes
	header[12] = 32; // bits per pixel
	for (int i = 0; i < 4; i++)
	{
		header[14 + i] = (unsigned char)((pngSize >> (8 * i)) & 0xFF);
		header[18 + i] = (unsigned char)((22 >> (8 * i)) & 0xFF);
	}

	std::ofstream file(szFilename, std::ios::binary);
	file.write((const char*)header, sizeof(header));
	file.write((const char*)png, pngSize);
	MemFree(png);
	UnloadImage(icon);
}

uintptr_t dbLoadIcon(const char* szFilename)
{
	Image icon = LoadImage(szFilename);
	if (icon.data == nullptr)
		return 0;
	iconRef[nextIcon] = icon;
	return nextIcon++;
}

void dbDeleteIcon(uintptr_t hIcon)
{
	auto it = iconRef.find(hIcon);
	if (it != iconRef.end())
	{
		UnloadImage(it->second);
		iconRef.erase(it);
	}
}

// ---------------------------------------------------------------------------
// image blocks
// ---------------------------------------------------------------------------
void dbOpenImageBlock(const char* szFilename, int iMode)
{
	if (imageBlock.mode != -1)
		return; // already open
	imageBlock = {};
	imageBlock.file = szFilename ? szFilename : "";
	imageBlock.root = CurrentFolder();
	if (imageBlock.root.empty() || imageBlock.root.back() != '\\')
		imageBlock.root += '\\';
	imageBlock.mode = iMode;
	// a block that exists is read, also in write mode, which then adds to it
	std::vector<unsigned char> file;
	if (!ReadFileBytes(imageBlock.file.c_str(), file))
		return;
	size_t at = 0;
	auto u32 = [&](unsigned int& v) {
		if (at + 4 > file.size())
			return false;
		std::memcpy(&v, file.data() + at, 4);
		at += 4;
		return true;
	};
	unsigned int count = 0;
	u32(count);
	for (unsigned int i = 0; i < count; i++)
	{
		unsigned int length = 0;
		if (!u32(length) || at + length > file.size())
			return;
		ImageBlockEntry entry;
		entry.name.assign((const char*)file.data() + at, strnlen((const char*)file.data() + at, length));
		at += length;
		if (!u32(entry.offset) || !u32(entry.size))
			return;
		imageBlock.entries.push_back(entry);
	}
	unsigned int size = 0;
	if (u32(size))
		imageBlock.data.assign(file.begin() + at, file.begin() + std::min(file.size(), at + size));
}

void dbCloseImageBlock(void)
{
	if (imageBlock.mode == -1)
		return;
	if (imageBlock.mode == 0)
	{
		// the file name is relative to the folder the block was opened in
		std::string path = imageBlock.file;
		std::filesystem::path name(path);
		if (name.is_relative())
		{
			std::string root = imageBlock.root.substr(0, imageBlock.root.size() - 1);
			path = (std::filesystem::path(root) / name).string();
		}
		std::ofstream out(path, std::ios::binary);
		auto u32 = [&](unsigned int v) { out.write((const char*)&v, 4); };
		u32((unsigned int)imageBlock.entries.size());
		for (const ImageBlockEntry& entry : imageBlock.entries)
		{
			u32((unsigned int)entry.name.size() + 1);
			out.write(entry.name.c_str(), entry.name.size() + 1);
			u32(entry.offset);
			u32(entry.size);
		}
		u32((unsigned int)imageBlock.data.size());
		out.write((const char*)imageBlock.data.data(), imageBlock.data.size());
		if (!out)
			std::cerr << "DarkGameKit: dbCloseImageBlock cannot write \"" << path << "\"\n";
	}
	imageBlock = {};
}

void dbPerformChecklistForImageBlockFiles(void)
{
	checklist.clear();
	for (const ImageBlockEntry& entry : imageBlock.entries)
	{
		DGKChecklistItem item;
		item.text = entry.name;
		checklist.push_back(item);
	}
}

// Files whose name in the block starts with this path are not added (one path at a time)
void dbExcludeFromImageBlock(const char* szPath)
{
	imageBlock.exclude = szPath ? szPath : "";
}

int dbImageFileExist(const char* szFilename)
{
	if (szFilename == nullptr)
		return 0;
	return FindInImageBlock(szFilename) || FileExists(szFilename) ? 1 : 0;
}
