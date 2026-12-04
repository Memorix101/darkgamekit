// Height map terrains: DarkGDK's terrain objects and DarkBASIC Pro's AdvancedMatrix terrains.
// See DGKTerrain.h for the conventions.
#include "DGKTerrain.h"
#include "DGK3D.h"

#include <cmath>
#include <iostream>
#include <map>
#include <set>

namespace
{
	// heights on a regular grid; point (i, j) sits at (i * sx, height, j * sz) in terrain space
	struct HeightGrid
	{
		int w = 0, h = 0;
		float sx = 1, sz = 1;
		std::vector<float> height;

		bool Valid() const { return w >= 2 && h >= 2 && (int)height.size() == w * h; }
		float At(int i, int j) const
		{
			i = i < 0 ? 0 : (i >= w ? w - 1 : i);
			j = j < 0 ? 0 : (j >= h ? h - 1 : j);
			return height[i + j * w];
		}
		float SizeX() const { return (w - 1) * sx; }
		float SizeZ() const { return (h - 1) * sz; }

		// height on the cell triangle below (x, z), matching the mesh triangulation
		float Ground(float x, float z) const
		{
			if (!Valid())
				return 0.0f;
			float gx = x / sx, gz = z / sz;
			gx = std::fmax(0.0f, std::fmin(gx, (float)(w - 1)));
			gz = std::fmax(0.0f, std::fmin(gz, (float)(h - 1)));
			int i = std::min((int)gx, w - 2);
			int j = std::min((int)gz, h - 2);
			float fx = gx - i, fz = gz - j;
			float a = At(i, j), b = At(i + 1, j), c = At(i, j + 1), d = At(i + 1, j + 1);
			if (fz >= fx)
				return a + (d - c) * fx + (c - a) * fz; // triangle a c d
			return a + (b - a) * fx + (d - b) * fz;     // triangle a d b
		}

		Vector3 Normal(int i, int j) const
		{
			float dx = (At(i + 1, j) - At(i - 1, j)) / (2.0f * sx);
			float dz = (At(i, j + 1) - At(i, j - 1)) / (2.0f * sz);
			return Vector3Normalize({ -dx, 1.0f, -dz });
		}
	};

	bool LoadHeightMap(const std::string& file, float scaleX, float scaleY, float scaleZ, HeightGrid& grid)
	{
		Image image = LoadImageFile(file.c_str());
		if (image.data == nullptr)
		{
			std::cerr << "DarkGameKit: could not load height map " << file << "\n";
			return false;
		}
		ImageFormat(&image, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8);
		grid.w = image.width;
		grid.h = image.height;
		grid.sx = scaleX;
		grid.sz = scaleZ;
		grid.height.assign(grid.w * grid.h, 0.0f);
		const unsigned char* p = (const unsigned char*)image.data;
		for (int row = 0; row < grid.h; row++)
			for (int col = 0; col < grid.w; col++)
			{
				const unsigned char* px = p + (row * grid.w + col) * 4;
				float grey = (px[0] + px[1] + px[2]) / 3.0f;
				grid.height[col + (grid.h - 1 - row) * grid.w] = grey * scaleY;
			}
		UnloadImage(image);
		return grid.Valid();
	}

	struct BuildOptions
	{
		int split = 4;           // chunks per side
		float tiling = 4.0f;     // detail repeats over the terrain
		bool bakeLight = false;
		Vector3 lightDirection = { 0, -1, 0 };
		Vector3 lightColor = { 1, 1, 1 };
		float lightScale = 1.0f;
		int diffuse = 0;         // image stretched over the terrain
		int detail = 0;          // image tiled over the terrain
	};

	// the terrain meshes, one per chunk, in terrain space
	std::vector<DGKMeshPtr> BuildChunks(const HeightGrid& grid, const BuildOptions& options)
	{
		std::vector<DGKMeshPtr> chunks;
		int cellsX = grid.w - 1, cellsZ = grid.h - 1;
		int split = std::max(1, options.split);
		while (true) // each chunk must stay below 65536 vertices
		{
			int cw = (cellsX + split - 1) / split + 1, ch = (cellsZ + split - 1) / split + 1;
			if (cw * ch <= 65535 || split >= std::max(cellsX, cellsZ))
				break;
			split++;
		}
		split = std::min(split, std::max(cellsX, cellsZ));
		Vector3 toLight = Vector3Normalize(Vector3Negate(options.lightDirection));

		for (int cz = 0; cz < split; cz++)
			for (int cx = 0; cx < split; cx++)
			{
				int i0 = cellsX * cx / split, i1 = cellsX * (cx + 1) / split;
				int j0 = cellsZ * cz / split, j1 = cellsZ * (cz + 1) / split;
				if (i1 <= i0 || j1 <= j0)
					continue;
				auto mesh = std::make_shared<DGKMesh>();
				int vw = i1 - i0 + 1;
				for (int j = j0; j <= j1; j++)
					for (int i = i0; i <= i1; i++)
					{
						mesh->pos.push_back({ i * grid.sx, grid.At(i, j), j * grid.sz });
						Vector3 n = grid.Normal(i, j);
						mesh->normal.push_back(n);
						Vector2 uv = { (float)i / cellsX, 1.0f - (float)j / cellsZ };
						mesh->uv.push_back(uv);
						mesh->uv2.push_back({ uv.x * options.tiling, uv.y * options.tiling });
						if (options.bakeLight)
						{
							float ndl = Vector3DotProduct(n, toLight);
							float level = options.lightScale * 2.0f * (0.5f + 0.5f * ndl);
							auto channel = [&](float c) {
								float v = c * level;
								return (unsigned char)(v <= 0.0f ? 0 : (v >= 1.0f ? 255 : v * 255.0f));
							};
							mesh->color.push_back({ channel(options.lightColor.x), channel(options.lightColor.y), channel(options.lightColor.z), 255 });
						}
					}
				for (int j = 0; j < j1 - j0; j++)
					for (int i = 0; i < i1 - i0; i++)
					{
						unsigned int a = i + j * vw, b = a + 1, c = a + vw, d = c + 1;
						mesh->indices.insert(mesh->indices.end(), { a, c, d, a, d, b });
					}
				mesh->hasUV2 = true;
				mesh->hasColor = options.bakeLight;
				mesh->light = !options.bakeLight;
				mesh->usesMaterial = false;
				DGKTextureStage& s0 = mesh->stages[0];
				DGKTextureStage& s1 = mesh->stages[1];
				if (options.diffuse != 0)
				{
					s0.image = options.diffuse;
					s0.uvSet = 0;
					s0.blend = STAGE_MODULATE;
					if (options.detail != 0)
					{
						s1.image = options.detail;
						s1.uvSet = 1;
						s1.blend = STAGE_MODULATE2X;
					}
				}
				else if (options.detail != 0)
				{
					s0.image = options.detail;
					s0.uvSet = 1;
					s0.blend = STAGE_MODULATE;
				}
				mesh->CalculateBounds();
				chunks.push_back(mesh);
			}
		return chunks;
	}

	// rebuilds the height grid from the vertices of a loaded terrain object
	bool GridFromObject(const DGKObject& object, HeightGrid& grid)
	{
		std::map<std::pair<long long, long long>, float> points;
		std::set<long long> xs, zs;
		auto key = [](float v) { return (long long)std::llround(v * 1000.0); };
		for (const DGKFrame& frame : object.frames)
			if (frame.mesh)
				for (const Vector3& p : frame.mesh->pos)
				{
					Vector3 q = TransformCoord(p, frame.combined);
					points[{ key(q.x), key(q.z) }] = q.y;
					xs.insert(key(q.x));
					zs.insert(key(q.z));
				}
		if (xs.size() < 2 || zs.size() < 2 || points.size() != xs.size() * zs.size())
			return false;
		grid.w = (int)xs.size();
		grid.h = (int)zs.size();
		grid.sx = (*xs.rbegin() - *xs.begin()) / 1000.0f / (grid.w - 1);
		grid.sz = (*zs.rbegin() - *zs.begin()) / 1000.0f / (grid.h - 1);
		grid.height.resize(grid.w * grid.h);
		int j = 0;
		for (long long z : zs)
		{
			int i = 0;
			for (long long x : xs)
				grid.height[i++ + j * grid.w] = points[{ x, z }];
			j++;
		}
		return true;
	}

	// -----------------------------------------------------------------------
	// DarkGDK terrain objects
	// -----------------------------------------------------------------------
	struct TerrainObject
	{
		std::string heightMap;
		Vector3 scale = { 1, 1, 1 };
		BuildOptions options;
		HeightGrid grid;
		bool built = false;
	};
	std::map<int, TerrainObject> terrainRef;

	TerrainObject* TerrainOrError(int iID)
	{
		auto it = terrainRef.find(iID);
		if (it == terrainRef.end() || FindObject(iID) == nullptr)
		{
			static std::set<int> reported;
			if (reported.insert(iID).second)
				std::cerr << "DarkGameKit: terrain " << iID << " does not exist\n";
			return nullptr;
		}
		return &it->second;
	}

	void FillTerrainObject(DGKObject& object, const std::vector<DGKMeshPtr>& chunks)
	{
		object.frames.resize(1);
		object.frames[0].children.clear();
		for (size_t c = 0; c < chunks.size(); c++)
		{
			DGKFrame frame;
			frame.name = "terrain" + std::to_string(c);
			frame.parent = 0;
			frame.mesh = chunks[c];
			object.frames[0].children.push_back((int)object.frames.size());
			object.frames.push_back(frame);
		}
		object.poseDirty = true;
	}

	// -----------------------------------------------------------------------
	// AdvancedMatrix terrains
	// -----------------------------------------------------------------------
	struct ClassicTerrain
	{
		HeightGrid grid;
		Vector3 position = { 0, 0, 0 };
		float width = 0.0f;          // the mesh spans z -width..0 around the position, as in DBPro
		std::vector<DGKMeshPtr> chunks;
	};
	std::map<int, ClassicTerrain> classicRef;
	bool classicHook = false;

	ClassicTerrain* ClassicOrError(int iID)
	{
		auto it = classicRef.find(iID);
		if (it == classicRef.end())
		{
			static std::set<int> reported;
			if (reported.insert(iID).second)
				std::cerr << "DarkGameKit: terrain " << iID << " does not exist\n";
			return nullptr;
		}
		return &it->second;
	}

	void CollectClassic(const DGKCamera& camera, std::vector<DGKDrawItem>& items)
	{
		for (auto& [id, terrain] : classicRef)
			for (const DGKMeshPtr& mesh : terrain.chunks)
			{
				DGKDrawItem item;
				item.mesh = mesh.get();
				Vector3 origin = { terrain.position.x, terrain.position.y, terrain.position.z - terrain.width };
				item.world = MatrixTranslate(origin.x, origin.y, origin.z);
				item.distance = Vector3Distance(Vector3Add(mesh->center, origin), camera.position);
				items.push_back(item);
			}
	}
}

// ---------------------------------------------------------------------------
// DarkGDK terrain objects
// ---------------------------------------------------------------------------
void dbSetupTerrain(void)
{
}

void dbMakeObjectTerrain(int iID)
{
	DGKObject* object = CreateObjectSlot(iID, "terrain");
	if (object == nullptr)
		return;
	terrainRef[iID] = TerrainObject();
}

void dbSetTerrainHeightMap(int iID, const char* szFile)
{
	if (TerrainObject* t = TerrainOrError(iID))
		t->heightMap = szFile ? szFile : "";
}

void dbSetTerrainScale(int iID, float fX, float fY, float fZ)
{
	if (TerrainObject* t = TerrainOrError(iID))
		t->scale = { fX, fY, fZ };
}

void dbSetTerrainSplit(int iID, int iSplit)
{
	if (TerrainObject* t = TerrainOrError(iID))
		t->options.split = std::max(1, iSplit);
}

void dbSetTerrainTiling(int iID, int iTile)
{
	if (TerrainObject* t = TerrainOrError(iID))
		t->options.tiling = (float)std::max(1, iTile);
}

void dbSetTerrainLight(int iID, float fXDirection, float fYDirection, float fZDirection, float fRed, float fGreen, float fBlue, float fScale)
{
	if (TerrainObject* t = TerrainOrError(iID))
	{
		t->options.bakeLight = true;
		t->options.lightDirection = { fXDirection, fYDirection, fZDirection };
		t->options.lightColor = { fRed, fGreen, fBlue };
		t->options.lightScale = fScale;
	}
}

void dbSetTerrainTexture(int iID, int iBase, int iDetail)
{
	if (TerrainObject* t = TerrainOrError(iID))
	{
		t->options.diffuse = iBase;
		t->options.detail = iDetail;
	}
}

void dbBuildTerrain(int iID)
{
	TerrainObject* t = TerrainOrError(iID);
	if (!t)
		return;
	if (!LoadHeightMap(t->heightMap, t->scale.x, t->scale.y, t->scale.z, t->grid))
		return;
	DGKObject* object = FindObject(iID);
	FillTerrainObject(*object, BuildChunks(t->grid, t->options));
	t->built = true;
	FinishNewObject(*object, 0.0f);
}

float dbGetTerrainGroundHeight(int iID, float fX, float fZ)
{
	TerrainObject* t = TerrainOrError(iID);
	if (!t || !t->built)
		return 0.0f;
	const DGKObject* object = FindObject(iID);
	return object->position.y + t->grid.Ground(fX - object->position.x, fZ - object->position.z);
}

float dbGetTerrainXSize(int iID)
{
	TerrainObject* t = TerrainOrError(iID);
	return t && t->built ? t->grid.SizeX() : 0.0f;
}

float dbGetTerrainZSize(int iID)
{
	TerrainObject* t = TerrainOrError(iID);
	return t && t->built ? t->grid.SizeZ() : 0.0f;
}

void dbUpdateTerrain(void)
{
	// the original updates its level of detail here; these terrains are always fully detailed
}

void dbSaveTerrain(const char* szFilename, int iID)
{
	TerrainObject* t = TerrainOrError(iID);
	if (!t || !t->built)
		return;
	if (!SaveDBOFile(szFilename ? szFilename : "", *FindObject(iID)))
		std::cerr << "DarkGameKit: could not save terrain " << iID << "\n";
}

void dbLoadTerrain(const char* szFilename, int iID)
{
	DGKObject* object = CreateObjectSlot(iID, "terrain");
	if (object == nullptr)
		return;
	TerrainObject t;
	if (!LoadDBOFile(szFilename ? szFilename : "", *object))
	{
		std::cerr << "DarkGameKit: could not load terrain " << (szFilename ? szFilename : "") << "\n";
		DeleteObjectSlot(iID);
		return;
	}
	FinishNewObject(*object, 0.0f);
	t.built = GridFromObject(*object, t.grid);
	terrainRef[iID] = t;
}

void dbDestroyTerrain(int iID)
{
	terrainRef.erase(iID);
	DeleteObjectSlot(iID);
}

// ---------------------------------------------------------------------------
// AdvancedMatrix terrains
// ---------------------------------------------------------------------------
void dbMakeTerrain(int iID, const char* szHeightmap)
{
	ClassicTerrain terrain;
	// DBPro's EnhancedMatrix: one unit per pixel, white is 100 units high, placed at (0, 0, width)
	if (!LoadHeightMap(szHeightmap ? szHeightmap : "", 1.0f, 100.0f / 255.0f, 1.0f, terrain.grid))
		return;
	if (terrain.grid.w != terrain.grid.h)
	{
		std::cerr << "DarkGameKit: terrain height map " << szHeightmap << " must be square\n";
		return;
	}
	terrain.width = (float)terrain.grid.w;
	terrain.position = { 0.0f, 0.0f, terrain.width };
	BuildOptions options;
	options.tiling = (float)std::max(1, (terrain.grid.w - 1) / 16);
	terrain.chunks = BuildChunks(terrain.grid, options);
	for (DGKMeshPtr& mesh : terrain.chunks)
	{
		mesh->usesMaterial = true; // white material, lit
		mesh->light = true;
	}
	if (!classicHook)
	{
		Register3DRenderHook(CollectClassic);
		Register3DShutdownHook([] { classicRef.clear(); classicHook = false; });
		classicHook = true;
	}
	classicRef[iID] = std::move(terrain);
}

void dbPositionTerrain(int iID, float fX, float fY, float fZ)
{
	if (ClassicTerrain* t = ClassicOrError(iID))
		t->position = { fX, fY, fZ };
}

void dbDeleteTerrain(int iID)
{
	classicRef.erase(iID);
}

int dbTerrainExist(int iID)
{
	return classicRef.count(iID) ? 1 : 0;
}

float dbGetTerrainHeight(int iID, float fX, float fZ)
{
	// relative to the terrain (0..width on both axes): its position does not matter
	ClassicTerrain* t = ClassicOrError(iID);
	return t ? t->grid.Ground(fX, fZ) : 0.0f;
}

float dbGetTotalTerrainHeight(int iID)
{
	ClassicTerrain* t = ClassicOrError(iID);
	return t ? 100.0f : 0.0f;
}

float dbTerrainPositionX(int iID)
{
	ClassicTerrain* t = ClassicOrError(iID);
	return t ? t->position.x : 0.0f;
}

float dbTerrainPositionY(int iID)
{
	ClassicTerrain* t = ClassicOrError(iID);
	return t ? t->position.y : 0.0f;
}

float dbTerrainPositionZ(int iID)
{
	ClassicTerrain* t = ClassicOrError(iID);
	return t ? t->position.z : 0.0f;
}

void dbTextureTerrain(int iID, int iImage)
{
	ClassicTerrain* t = ClassicOrError(iID);
	if (!t)
		return;
	for (DGKMeshPtr& mesh : t->chunks)
	{
		mesh->stages[0].image = iImage;
		mesh->stages[0].uvSet = 1; // tiled
	}
}
