#include "DGKMemblock.h"
#include "DGKBitmap.h"
#include "DGK3D.h"

#include <cstring>

std::vector<unsigned char>* FindMemblock(int iMemblock)
{
	auto it = memblockRef.find(iMemblock);
	return it != memblockRef.end() ? &it->second : nullptr;
}

static void WarnMissingMemblock(const char* command, int iMemblock)
{
	std::cerr << "DarkGameKit: " << command << " uses memblock " << iMemblock << ", which does not exist\n";
}

// Pointer to `bytes` bytes at iPos, or nullptr when out of range
static unsigned char* At(const char* command, int iMemblock, int iPos, size_t bytes)
{
	std::vector<unsigned char>* memblock = FindMemblock(iMemblock);
	if (memblock == nullptr)
	{
		WarnMissingMemblock(command, iMemblock);
		return nullptr;
	}
	if (iPos < 0 || (size_t)iPos + bytes > memblock->size())
	{
		std::cerr << "DarkGameKit: " << command << " position " << iPos << " is outside memblock " << iMemblock << "\n";
		return nullptr;
	}
	return memblock->data() + iPos;
}

template <typename T>
static void Write(const char* command, int iMemblock, int iPos, T value)
{
	if (unsigned char* p = At(command, iMemblock, iPos, sizeof(T)))
		memcpy(p, &value, sizeof(T));
}

template <typename T>
static T Read(const char* command, int iMemblock, int iPos)
{
	T value = {};
	if (unsigned char* p = At(command, iMemblock, iPos, sizeof(T)))
		memcpy(&value, p, sizeof(T));
	return value;
}

static void PutDWORD(std::vector<unsigned char>& data, size_t pos, unsigned int value)
{
	memcpy(data.data() + pos, &value, 4);
}

static unsigned int GetDWORD(const std::vector<unsigned char>& data, size_t pos)
{
	unsigned int value = 0;
	if (pos + 4 <= data.size())
		memcpy(&value, data.data() + pos, 4);
	return value;
}

// ---------------------------------------------------------------------------
// basics
// ---------------------------------------------------------------------------
void dbMakeMemblock(int iMemblock, int iSize)
{
	memblockRef[iMemblock] = std::vector<unsigned char>((size_t)std::max(iSize, 0), 0);
}

void dbDeleteMemblock(int iMemblock) { memblockRef.erase(iMemblock); }
int dbMemblockExist(int iMemblock) { return FindMemblock(iMemblock) ? 1 : 0; }

uintptr_t dbGetMemblockPtr(int iMemblock)
{
	std::vector<unsigned char>* memblock = FindMemblock(iMemblock);
	return memblock ? (uintptr_t)memblock->data() : 0;
}

int dbGetMemblockSize(int iMemblock)
{
	std::vector<unsigned char>* memblock = FindMemblock(iMemblock);
	return memblock ? (int)memblock->size() : 0;
}

void dbCopyMemblock(int iFrom, int iTo, int iFromPos, int iToPos, int iBytes)
{
	if (iBytes <= 0)
		return;
	unsigned char* from = At(__func__, iFrom, iFromPos, (size_t)iBytes);
	unsigned char* to = At(__func__, iTo, iToPos, (size_t)iBytes);
	if (from && to)
		memmove(to, from, (size_t)iBytes);
}

void dbWriteMemblockByte(int iMemblock, int iPos, int iByte) { Write<unsigned char>(__func__, iMemblock, iPos, (unsigned char)iByte); }
void dbWriteMemblockWord(int iMemblock, int iPos, int iWord) { Write<unsigned short>(__func__, iMemblock, iPos, (unsigned short)iWord); }
void dbWriteMemblockDWORD(int iMemblock, int iPos, unsigned int dwValue) { Write<unsigned int>(__func__, iMemblock, iPos, dwValue); }
void dbWriteMemblockFloat(int iMemblock, int iPos, float fValue) { Write<float>(__func__, iMemblock, iPos, fValue); }
int dbMemblockByte(int iMemblock, int iPos) { return Read<unsigned char>(__func__, iMemblock, iPos); }
int dbMemblockWord(int iMemblock, int iPos) { return Read<unsigned short>(__func__, iMemblock, iPos); }
unsigned int dbMemblockDWORD(int iMemblock, int iPos) { return Read<unsigned int>(__func__, iMemblock, iPos); }
float dbMemblockFloat(int iMemblock, int iPos) { return Read<float>(__func__, iMemblock, iPos); }

// ---------------------------------------------------------------------------
// images and bitmaps
// ---------------------------------------------------------------------------
static std::vector<unsigned char> ImageToMemblock(const Image& source)
{
	Image image = ImageCopy(source);
	ImageFormat(&image, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8);
	const size_t pixels = (size_t)image.width * image.height;
	std::vector<unsigned char> data(12 + pixels * 4);
	PutDWORD(data, 0, (unsigned int)image.width);
	PutDWORD(data, 4, (unsigned int)image.height);
	PutDWORD(data, 8, 32);
	const unsigned char* rgba = (const unsigned char*)image.data;
	for (size_t i = 0; i < pixels; i++)
	{
		data[12 + i * 4 + 0] = rgba[i * 4 + 2];
		data[12 + i * 4 + 1] = rgba[i * 4 + 1];
		data[12 + i * 4 + 2] = rgba[i * 4 + 0];
		data[12 + i * 4 + 3] = rgba[i * 4 + 3];
	}
	UnloadImage(image);
	return data;
}

// Returns an RGBA image (caller unloads); data == nullptr when the memblock is not an image
static Image MemblockToImage(const std::vector<unsigned char>& data)
{
	int width = (int)GetDWORD(data, 0), height = (int)GetDWORD(data, 4), depth = (int)GetDWORD(data, 8);
	if (width <= 0 || height <= 0)
		return {};
	const size_t pixels = (size_t)width * height;
	const size_t bytesPerPixel = depth == 16 ? 2 : (depth == 24 ? 3 : 4);
	if (data.size() < 12 + pixels * bytesPerPixel)
		return {};

	Image image = GenImageColor(width, height, BLANK);
	unsigned char* rgba = (unsigned char*)image.data;
	for (size_t i = 0; i < pixels; i++)
	{
		const unsigned char* p = data.data() + 12 + i * bytesPerPixel;
		if (bytesPerPixel == 2) // R5G6B5
		{
			unsigned int v = p[0] | (p[1] << 8);
			rgba[i * 4 + 0] = (unsigned char)(((v >> 11) & 31) * 255 / 31);
			rgba[i * 4 + 1] = (unsigned char)(((v >> 5) & 63) * 255 / 63);
			rgba[i * 4 + 2] = (unsigned char)((v & 31) * 255 / 31);
			rgba[i * 4 + 3] = 255;
		}
		else
		{
			rgba[i * 4 + 0] = p[2];
			rgba[i * 4 + 1] = p[1];
			rgba[i * 4 + 2] = p[0];
			rgba[i * 4 + 3] = bytesPerPixel == 4 ? p[3] : 255;
		}
	}
	return image;
}

void dbMakeMemblockFromImage(int iMemblock, int iImage)
{
	DGKImage* image = FindImage(iImage);
	if (image == nullptr)
		return;
	memblockRef[iMemblock] = ImageToMemblock(image->image);
}

void dbMakeImageFromMemblock(int iImage, int iMemblock)
{
	std::vector<unsigned char>* memblock = FindMemblock(iMemblock);
	if (memblock == nullptr)
		return WarnMissingMemblock(__func__, iMemblock);
	Image image = MemblockToImage(*memblock);
	if (image.data != nullptr)
		StoreImage(iImage, image, false); // the alpha channel comes from the memblock
}

void dbMakeMemblockFromBitmap(int iMemblock, int iBitmap)
{
	if (FindBitmap(iBitmap) == nullptr)
		return;
	Image pixels = ReadBitmap(iBitmap);
	memblockRef[iMemblock] = ImageToMemblock(pixels);
	UnloadImage(pixels);
}

void dbMakeBitmapFromMemblock(int iBitmap, int iMemblock)
{
	std::vector<unsigned char>* memblock = FindMemblock(iMemblock);
	if (memblock == nullptr)
		return WarnMissingMemblock(__func__, iMemblock);
	Image image = MemblockToImage(*memblock);
	if (image.data == nullptr)
		return;
	if (iBitmap != 0)
	{
		int previous = currentBitmap;
		dbCreateBitmap(iBitmap, image.width, image.height);
		currentBitmap = FindBitmap(previous) ? previous : iBitmap;
	}
	WriteBitmap(iBitmap, image);
	UnloadImage(image);
}

// ---------------------------------------------------------------------------
// sounds
// ---------------------------------------------------------------------------
void dbMakeMemblockFromSound(int iMemblock, int iSound)
{
	DGKSound* sound = FindSound(iSound);
	if (sound && sound->alias)
		sound = FindSound(sound->source);
	if (sound == nullptr || sound->wave.data == nullptr)
		return;

	Wave wave = WaveCopy(sound->wave);
	if (wave.sampleSize == 32)
		WaveFormat(&wave, (int)wave.sampleRate, 16, (int)wave.channels); // DirectSound PCM had no float samples
	const unsigned int blockAlign = wave.channels * wave.sampleSize / 8;
	const size_t bytes = (size_t)wave.frameCount * blockAlign;

	std::vector<unsigned char> data(28 + bytes);
	PutDWORD(data, 0, 1); // WAVE_FORMAT_PCM
	PutDWORD(data, 4, wave.channels);
	PutDWORD(data, 8, wave.sampleRate);
	PutDWORD(data, 12, wave.sampleRate * blockAlign);
	PutDWORD(data, 16, blockAlign);
	PutDWORD(data, 20, wave.sampleSize);
	PutDWORD(data, 24, 0);
	memcpy(data.data() + 28, wave.data, bytes);
	UnloadWave(wave);
	memblockRef[iMemblock] = std::move(data);
}

void dbMakeSoundFromMemblock(int iSound, int iMemblock)
{
	std::vector<unsigned char>* memblock = FindMemblock(iMemblock);
	if (memblock == nullptr)
		return WarnMissingMemblock(__func__, iMemblock);

	unsigned int channels = GetDWORD(*memblock, 4), rate = GetDWORD(*memblock, 8), bits = GetDWORD(*memblock, 20);
	if (channels == 0 || rate == 0 || (bits != 8 && bits != 16 && bits != 32) || memblock->size() <= 28)
		return;
	const size_t blockAlign = channels * bits / 8;

	Wave wave = {};
	wave.channels = channels;
	wave.sampleRate = rate;
	wave.sampleSize = bits;
	wave.frameCount = (unsigned int)((memblock->size() - 28) / blockAlign);
	wave.data = MemAlloc((unsigned int)(wave.frameCount * blockAlign));
	memcpy(wave.data, memblock->data() + 28, wave.frameCount * blockAlign);
	StoreSoundFromWave(iSound, wave);
}

// ---------------------------------------------------------------------------
// meshes: DWORD FVF, DWORD FVF size, DWORD vertex count, then the vertices as a triangle
// list (every three vertices make a polygon), laid out as the FVF describes
// ---------------------------------------------------------------------------
namespace
{
	constexpr unsigned int FVF_POSITION_MASK = 0x400E, FVF_XYZ = 0x002, FVF_XYZRHW = 0x004;
	constexpr unsigned int FVF_NORMAL = 0x010, FVF_PSIZE = 0x020, FVF_DIFFUSE = 0x040, FVF_SPECULAR = 0x080;

	struct MeshLayout
	{
		int size = 0, normal = -1, diffuse = -1, uv = -1, uv2 = -1;
	};

	// The vertex layout of a Direct3D FVF code (positions always come first)
	MeshLayout LayoutOf(unsigned int fvf)
	{
		MeshLayout l;
		unsigned int position = fvf & FVF_POSITION_MASK;
		if (position == FVF_XYZ) l.size = 12;
		else if (position == FVF_XYZRHW || position == 0x4002) l.size = 16;
		else if (position >= 0x006 && position <= 0x00E) l.size = 12 + ((position - 0x006) / 2 + 1) * 4; // XYZB1..B5
		if (fvf & FVF_NORMAL) { l.normal = l.size; l.size += 12; }
		if (fvf & FVF_PSIZE) l.size += 4;
		if (fvf & FVF_DIFFUSE) { l.diffuse = l.size; l.size += 4; }
		if (fvf & FVF_SPECULAR) l.size += 4;
		int texCount = (fvf >> 8) & 0xF;
		for (int i = 0; i < texCount; i++)
		{
			static const int floats[4] = { 2, 3, 4, 1 }; // D3DFVF_TEXTUREFORMAT2/3/4/1
			int count = floats[(fvf >> (16 + i * 2)) & 3];
			if (i == 0 && count >= 2) l.uv = l.size;
			if (i == 1 && count >= 2) l.uv2 = l.size;
			l.size += count * 4;
		}
		return l;
	}

	// Fills `mesh` with the triangle list in the memblock; false if the memblock is malformed
	bool ReadMeshMemblock(const std::vector<unsigned char>& data, DGKMesh& mesh)
	{
		if (data.size() < 12)
			return false;
		unsigned int fvf = GetDWORD(data, 0), size = GetDWORD(data, 4), count = GetDWORD(data, 8);
		MeshLayout l = LayoutOf(fvf);
		if (size == 0)
			size = (unsigned int)l.size;
		if (size < 12 || (size_t)size * count + 12 > data.size())
			return false;
		auto vec = [&](size_t at, int floats, float* out) { std::memcpy(out, data.data() + at, floats * 4); };
		auto fits = [&](int offset, int bytes) { return offset >= 0 && offset + bytes <= (int)size; };
		mesh.pos.assign(count, { 0, 0, 0 });
		mesh.normal.assign(count, { 0, 0, 0 });
		mesh.uv.assign(count, { 0, 0 });
		mesh.hasColor = fits(l.diffuse, 4);
		mesh.hasUV2 = fits(l.uv2, 8);
		mesh.color.assign(mesh.hasColor ? count : 0, WHITE);
		mesh.uv2.assign(mesh.hasUV2 ? count : 0, Vector2{ 0, 0 });
		for (unsigned int v = 0; v < count; v++)
		{
			size_t base = 12 + (size_t)v * size;
			vec(base, 3, &mesh.pos[v].x);
			if (fits(l.normal, 12)) vec(base + l.normal, 3, &mesh.normal[v].x);
			if (fits(l.uv, 8)) vec(base + l.uv, 2, &mesh.uv[v].x);
			if (mesh.hasUV2) vec(base + l.uv2, 2, &mesh.uv2[v].x);
			if (mesh.hasColor)
			{
				const unsigned char* c = data.data() + base + l.diffuse; // D3DCOLOR: B G R A
				mesh.color[v] = { c[2], c[1], c[0], c[3] };
			}
		}
		count -= count % 3;
		mesh.indices.resize(count);
		for (unsigned int i = 0; i < count; i++)
			mesh.indices[i] = i;
		if (!fits(l.normal, 12))
			mesh.GenerateNormals(); // Direct3D lights a vertex without a normal with the ambient light only; here it gets one
		mesh.subsets.clear();
		mesh.CalculateBounds();
		mesh.gpuDirty = true;
		return true;
	}
}

void dbMakeMemblockFromMesh(int iMemblock, int iMesh)
{
	auto it = meshRef.find(iMesh);
	if (it == meshRef.end() || !it->second)
	{
		std::cerr << "DarkGameKit: dbMakeMemblockFromMesh uses mesh " << iMesh << ", which does not exist\n";
		return;
	}
	const DGKMesh& mesh = *it->second;
	unsigned int fvf = FVF_XYZ | FVF_NORMAL | (mesh.hasColor ? FVF_DIFFUSE : 0u) | ((mesh.hasUV2 ? 2u : 1u) << 8);
	unsigned int size = 12 + 12 + (mesh.hasColor ? 4 : 0) + (mesh.hasUV2 ? 16 : 8);
	unsigned int count = (unsigned int)mesh.indices.size();
	std::vector<unsigned char> data(12 + (size_t)size * count);
	PutDWORD(data, 0, fvf);
	PutDWORD(data, 4, size);
	PutDWORD(data, 8, count);
	unsigned char* out = data.data() + 12;
	for (unsigned int index : mesh.indices)
	{
		auto put = [&](const void* p, size_t bytes) { std::memcpy(out, p, bytes); out += bytes; };
		Vector3 n = index < mesh.normal.size() ? mesh.normal[index] : Vector3{ 0, 0, 0 };
		Vector2 uv = index < mesh.uv.size() ? mesh.uv[index] : Vector2{ 0, 0 };
		put(&mesh.pos[index], 12);
		put(&n, 12);
		if (mesh.hasColor)
		{
			Color c = mesh.color[index];
			unsigned char bgra[4] = { c.b, c.g, c.r, c.a };
			put(bgra, 4);
		}
		put(&uv, 8);
		if (mesh.hasUV2)
			put(&mesh.uv2[index], 8);
	}
	memblockRef[iMemblock] = std::move(data);
}

void dbMakeMeshFromMemblock(int iMesh, int iMemblock)
{
	std::vector<unsigned char>* memblock = FindMemblock(iMemblock);
	if (memblock == nullptr)
	{
		WarnMissingMemblock(__func__, iMemblock);
		return;
	}
	auto mesh = std::make_shared<DGKMesh>();
	if (!ReadMeshMemblock(*memblock, *mesh))
	{
		std::cerr << "DarkGameKit: dbMakeMeshFromMemblock: memblock " << iMemblock << " does not hold a mesh\n";
		return;
	}
	meshRef[iMesh] = mesh;
}

// DBPro makes a new mesh here as well (both go through SetMeshData)
void dbChangeMeshFromMemblock(int iMesh, int iMemblock)
{
	dbMakeMeshFromMemblock(iMesh, iMemblock);
}

// ---------------------------------------------------------------------------
// plugin access
// ---------------------------------------------------------------------------
unsigned char* dbExtMakeMemblock(int iMemblock, unsigned int dwSize)
{
	dbMakeMemblock(iMemblock, (int)dwSize);
	return FindMemblock(iMemblock)->data();
}

void dbExtFreeMemblock(int iMemblock) { dbDeleteMemblock(iMemblock); }
unsigned int dbExtGetMemblockSize(int iMemblock) { return (unsigned int)dbGetMemblockSize(iMemblock); }

void dbExtSetMemblockSize(int iMemblock, unsigned int dwSize)
{
	memblockRef[iMemblock].resize(dwSize, 0);
}

unsigned char* dbExtGetMemblockPtr(int iMemblock)
{
	std::vector<unsigned char>* memblock = FindMemblock(iMemblock);
	return memblock ? memblock->data() : nullptr;
}
