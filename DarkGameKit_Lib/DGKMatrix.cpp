// Matrices, following DarkBASIC Pro's matrix module (Shared/Matrix/CMatrixC.cpp).
// A matrix keeps (xseg+1) x (zseg+1) grid points with a height and a normal, and a tile
// number per cell. dbUpdateMatrix turns them into a mesh of four vertices per cell
// (DBPro's vertex layout), drawn by the 3D renderer through a render hook.
#include "DGKMatrix.h"
#include "DGK3D.h"
#include "DGKImage.h"

#include <cstdlib>
#include <iostream>
#include <map>
#include <memory>
#include <set>

namespace
{
	struct DGKMatrixData
	{
		int id = 0;
		float width = 0, depth = 0;
		int xs = 1, zs = 1;
		std::vector<float> height;   // grid points, x + z * (xs + 1)
		std::vector<Vector3> normal;
		std::vector<int> tile;
		int image = 0;
		unsigned int keptTexture = 0; // the image's picture after its number was reused (not owned)
		int keptWidth = 0, keptHeight = 0;
		int across = 1, down = 1;
		float trimX = 0, trimY = 0;
		Vector3 position = { 0, 0, 0 };
		bool afterObjects = false;   // dbSetMatrixPriority / ghosted matrices
		DGKMeshPtr mesh;

		int Index(int x, int z) const { return x + z * (xs + 1); }
	};

	std::map<int, std::unique_ptr<DGKMatrixData>> matrixRef;
	bool hookRegistered = false;

	DGKMatrixData* FindMatrix(int iID)
	{
		auto it = matrixRef.find(iID);
		return it != matrixRef.end() ? it->second.get() : nullptr;
	}

	DGKMatrixData* MatrixOrError(int iID)
	{
		DGKMatrixData* matrix = FindMatrix(iID);
		if (matrix == nullptr)
		{
			static std::set<int> reported;
			if (reported.insert(iID).second)
				std::cerr << "DarkGameKit: matrix " << iID << " does not exist\n";
		}
		return matrix;
	}

	// DBPro's SetTileReal: the texture coordinates of the cell's four vertices
	void TileUV(const DGKMatrixData& m, int tile, Vector2 uv[4])
	{
		tile--;
		float tuSeg = 1.0f / m.across;
		float tvSeg = 1.0f / m.down;
		int xTile = tile % m.across;
		int yTile = (tile - xTile) / m.across;
		float tu = tuSeg * xTile;
		float tv = tvSeg * yTile;
		uv[0] = { tu + m.trimX, tv + tvSeg - m.trimY };
		uv[1] = { tu + m.trimX, tv + m.trimY };
		uv[2] = { tu + tuSeg - m.trimX, tv + m.trimY };
		uv[3] = { tu + tuSeg - m.trimX, tv + tvSeg - m.trimY };
	}

	// DBPro's Apply: heights, normals and tiles into the vertex data
	void ApplyMatrix(DGKMatrixData& m)
	{
		DGKMesh& mesh = *m.mesh;
		float fx = m.width / m.xs;
		float fz = m.depth / m.zs;
		int cells = m.xs * m.zs;
		mesh.pos.resize(cells * 4);
		mesh.normal.resize(cells * 4);
		mesh.uv.resize(cells * 4);
		mesh.indices.resize(cells * 6);
		// corners of a cell: 0 (x,z) 1 (x,z+1) 2 (x+1,z+1) 3 (x+1,z)
		const int cx[4] = { 0, 0, 1, 1 };
		const int cz[4] = { 0, 1, 1, 0 };
		int n = 0;
		for (int z = 0; z < m.zs; z++)
			for (int x = 0; x < m.xs; x++)
			{
				Vector2 uv[4];
				TileUV(m, m.tile[m.Index(x, z)], uv);
				for (int c = 0; c < 4; c++)
				{
					int gx = x + cx[c], gz = z + cz[c];
					int g = m.Index(gx, gz);
					mesh.pos[n + c] = { gx * fx, m.height[g], gz * fz };
					mesh.normal[n + c] = m.normal[g];
					mesh.uv[n + c] = uv[c];
				}
				int i = n / 4 * 6;
				mesh.indices[i + 0] = n; mesh.indices[i + 1] = n + 1; mesh.indices[i + 2] = n + 2;
				mesh.indices[i + 3] = n; mesh.indices[i + 4] = n + 2; mesh.indices[i + 5] = n + 3;
				n += 4;
			}
		mesh.CalculateBounds();
		mesh.gpuDirty = true;
	}

	void UpdateTextureStage(DGKMatrixData& m)
	{
		// DBPro draws wireframe matrices without their texture
		DGKTextureStage& stage = m.mesh->stages[0];
		stage.image = m.mesh->wireframe ? 0 : m.image;
		stage.modelTexture = m.mesh->wireframe ? 0 : m.keptTexture;
		stage.modelWidth = m.keptWidth;
		stage.modelHeight = m.keptHeight;
	}

	// DBPro's DB_GetGridGroundLevel: height on the cell's triangle below (x, z)
	float GridGroundLevel(float atX, float atZ, float fX, float fZ, float sizeX, float sizeZ, float hA, float hB, float hC, float hD)
	{
		Vector3 v0, v1, v2;
		float nowAtX = atX - fX;
		float nowAtZ = atZ - fZ;
		if (nowAtZ < nowAtX)
		{
			v0 = { fX, hA, fZ };
			v1 = { fX + sizeX, hB, fZ };
			v2 = { fX + sizeX, hD, fZ + sizeZ };
		}
		else
		{
			v0 = { fX + sizeX, hD, fZ + sizeZ };
			v1 = { fX, hC, fZ + sizeZ };
			v2 = { fX, hA, fZ };
		}
		auto cut = [&](const Vector3& a, const Vector3& b, float& cx, float& cy) {
			float p;
			if (b.z > a.z)
			{
				p = (b.z - a.z) == 0.0f ? 0.0f : nowAtZ / (b.z - a.z);
				cy = a.y + (b.y - a.y) * p;
				cx = a.x + (b.x - a.x) * p;
			}
			else
			{
				p = (a.z - b.z) == 0.0f ? 0.0f : nowAtZ / (a.z - b.z);
				cy = b.y + (a.y - b.y) * p;
				cx = b.x + (a.x - b.x) * p;
			}
		};
		float c02x, c02y, c12x, c12y;
		cut(v0, v2, c02x, c02y);
		cut(v1, v2, c12x, c12y);
		float distance = c12x - c02x;
		float p = distance == 0.0f ? 0.0f : (atX - c02x) / distance;
		return c02y + (c12y - c02y) * p;
	}

	void CollectMatrices(const DGKCamera& camera, std::vector<DGKDrawItem>& items)
	{
		for (auto& [id, ptr] : matrixRef)
		{
			DGKMatrixData& m = *ptr;
			if (m.position.y <= -50000.0f) // DBPro hides matrices placed this low
				continue;
			DGKDrawItem item;
			item.mesh = m.mesh.get();
			item.world = MatrixTranslate(m.position.x, m.position.y, m.position.z);
			item.transparent = m.afterObjects || m.mesh->ghost || m.mesh->transparency;
			Vector3 center = Vector3Add(m.mesh->center, m.position);
			item.distance = Vector3Distance(center, camera.position);
			items.push_back(item);
		}
	}

	bool InGrid(const DGKMatrixData& m, int x, int z)
	{
		return x >= 0 && x <= m.xs && z >= 0 && z <= m.zs;
	}
}

// ---------------------------------------------------------------------------
// creation
// ---------------------------------------------------------------------------
void dbMakeMatrix(int iID, float fWidth, float fDepth, int iXSegmented, int iZSegmented)
{
	if (iXSegmented < 1 || iZSegmented < 1)
	{
		std::cerr << "DarkGameKit: matrix " << iID << " needs at least one segment in each direction\n";
		return;
	}
	if (!hookRegistered)
	{
		Register3DRenderHook(CollectMatrices);
		Register3DShutdownHook([] { matrixRef.clear(); hookRegistered = false; });
		hookRegistered = true;
	}
	auto m = std::make_unique<DGKMatrixData>();
	m->id = iID;
	m->width = fWidth;
	m->depth = fDepth;
	m->xs = iXSegmented;
	m->zs = iZSegmented;
	int points = (iXSegmented + 1) * (iZSegmented + 1);
	m->height.assign(points, 0.0f);
	m->normal.assign(points, { 0, 1, 0 });
	m->tile.assign(points, 0);
	m->mesh = std::make_shared<DGKMesh>();
	DGKMesh& mesh = *m->mesh;
	mesh.wireframe = true;        // DBPro's default until a texture is prepared
	mesh.light = true;
	mesh.cull = true;
	mesh.fog = true;
	mesh.ambient = true;
	mesh.usesMaterial = true;     // white material
	mesh.stages[0].filter = 1;
	mesh.stages[0].addressMode = 1;
	ApplyMatrix(*m);
	// a new matrix shows the whole texture on every cell (tile 1 of 1x1)
	for (size_t i = 0; i < mesh.uv.size(); i += 4)
	{
		mesh.uv[i + 0] = { 0, 1 };
		mesh.uv[i + 1] = { 0, 0 };
		mesh.uv[i + 2] = { 1, 0 };
		mesh.uv[i + 3] = { 1, 1 };
	}
	matrixRef[iID] = std::move(m);
}

void dbDeleteMatrix(int iID)
{
	matrixRef.erase(iID);
}

void dbUpdateMatrix(int iID)
{
	if (DGKMatrixData* m = MatrixOrError(iID))
		ApplyMatrix(*m);
}

void dbFillMatrix(int iID, float fHeight, int iTile)
{
	DGKMatrixData* m = MatrixOrError(iID);
	if (!m)
		return;
	if (iTile < 1 || iTile > m->across * m->down)
	{
		std::cerr << "DarkGameKit: matrix tile " << iTile << " is out of range\n";
		return;
	}
	for (float& h : m->height)
		h = fHeight;
	for (int z = 0; z < m->zs; z++)
		for (int x = 0; x < m->xs; x++)
			m->tile[m->Index(x, z)] = iTile;
}

void dbRandomizeMatrix(int iID, int iHeight)
{
	DGKMatrixData* m = MatrixOrError(iID);
	if (!m)
		return;
	for (float& h : m->height)
		h = iHeight <= 0 ? 0.0f : (float)(std::rand() % iHeight);
}

// ---------------------------------------------------------------------------
// states
// ---------------------------------------------------------------------------
void dbSetMatrixWireframeOn(int iID)
{
	if (DGKMatrixData* m = MatrixOrError(iID))
	{
		m->mesh->wireframe = true;
		UpdateTextureStage(*m);
	}
}

void dbSetMatrixWireframeOff(int iID)
{
	if (DGKMatrixData* m = MatrixOrError(iID))
	{
		m->mesh->wireframe = false;
		UpdateTextureStage(*m);
	}
}

void dbGhostMatrixOn(int iID)
{
	dbGhostMatrixOn(iID, 0);
}

void dbGhostMatrixOn(int iID, int iMode)
{
	if (DGKMatrixData* m = MatrixOrError(iID))
	{
		m->mesh->ghost = true;
		// DBPro's matrix ghost modes in terms of the renderer's (object) ghost modes:
		// 0 one/inv-src-colour, 1 dest-colour/src-colour, 2 src-colour/one, 3 src-alpha/src-alpha, 4 src-colour/dest-colour
		static const int toMesh[5] = { 0, 5, 2, 3, 4 };
		m->mesh->ghostMode = iMode >= 0 && iMode <= 4 ? toMesh[iMode] : 0;
		m->afterObjects = true;
	}
}

void dbGhostMatrixOff(int iID)
{
	if (DGKMatrixData* m = MatrixOrError(iID))
	{
		m->mesh->ghost = false;
		m->afterObjects = false;
	}
}

void dbSetMatrix(int iID, int bWireframe, int bTransparency, int bCull, int iFilter, int bLight, int bFog, int bAmbient)
{
	DGKMatrixData* m = MatrixOrError(iID);
	if (!m)
		return;
	DGKMesh& mesh = *m->mesh;
	mesh.wireframe = bWireframe == 1;
	mesh.transparency = bTransparency == 1;
	mesh.cull = bCull == 1;
	mesh.stages[0].filter = iFilter == 1 ? 0 : 1; // D3DTEXF: 1 point, 0 and 2+ linear
	mesh.light = bLight == 1;
	mesh.fog = bFog == 1;
	mesh.ambient = bAmbient == 1;
	UpdateTextureStage(*m);
}

void dbSetMatrixTexture(int iID, int iTextureMode, int iMipGen)
{
	DGKMatrixData* m = MatrixOrError(iID);
	if (!m || iTextureMode < 0 || iTextureMode > 2)
		return;
	m->mesh->stages[0].addressMode = 1 + iTextureMode; // wrap, mirror, clamp
	m->mesh->stages[0].mipmaps = iMipGen != 0;
}

void dbSetMatrixTrim(int iID, float fTrimX, float fTrimY)
{
	if (DGKMatrixData* m = MatrixOrError(iID))
	{
		m->trimX = fTrimX;
		m->trimY = fTrimY;
	}
}

void dbSetMatrixPriority(int iID, int iPriority)
{
	if (DGKMatrixData* m = MatrixOrError(iID))
		m->afterObjects = iPriority == 1;
}

// ---------------------------------------------------------------------------
// position
// ---------------------------------------------------------------------------
void dbPositionMatrix(int iID, float fX, float fY, float fZ)
{
	if (DGKMatrixData* m = MatrixOrError(iID))
		m->position = { fX, fY, fZ };
}

void dbPositionMatrix(int iID, int iVector)
{
	if (Vector3Exists(iVector))
	{
		Vector3 v = GetVector3(iVector);
		dbPositionMatrix(iID, v.x, v.y, v.z);
	}
}

void dbSetVector3ToMatrixPosition(int iVector, int iID)
{
	if (DGKMatrixData* m = MatrixOrError(iID))
		SetVector3(iVector, m->position);
}

// ---------------------------------------------------------------------------
// grid data
// ---------------------------------------------------------------------------
void dbPrepareMatrixTexture(int iID, int iImage, int iAcross, int iDown)
{
	DGKMatrixData* m = MatrixOrError(iID);
	if (!m)
		return;
	if (!dbImageExist(iImage))
	{
		std::cerr << "DarkGameKit: image " << iImage << " does not exist\n";
		return;
	}
	if (iAcross < 1 || iDown < 1)
		return;
	m->image = iImage;
	m->keptTexture = 0;
	m->across = iAcross;
	m->down = iDown;
	m->mesh->wireframe = false;
	for (int z = 0; z < m->zs; z++)
		for (int x = 0; x < m->xs; x++)
			m->tile[m->Index(x, z)] = 1;
	UpdateTextureStage(*m);
	ApplyMatrix(*m);
}

void dbSetMatrixHeight(int iID, int iX, int iZ, float fHeight)
{
	DGKMatrixData* m = MatrixOrError(iID);
	if (m && InGrid(*m, iX, iZ))
		m->height[m->Index(iX, iZ)] = fHeight;
}

void dbSetMatrixNormal(int iID, int iX, int iZ, float fX, float fY, float fZ)
{
	DGKMatrixData* m = MatrixOrError(iID);
	if (m && InGrid(*m, iX, iZ))
		m->normal[m->Index(iX, iZ)] = { fX, fY, fZ };
}

void dbSetMatrixTile(int iID, int iX, int iZ, int iTile)
{
	DGKMatrixData* m = MatrixOrError(iID);
	if (!m || iX < 0 || iX >= m->xs || iZ < 0 || iZ >= m->zs)
		return;
	if (iTile < 1 || iTile > m->across * m->down)
	{
		std::cerr << "DarkGameKit: matrix tile " << iTile << " is out of range\n";
		return;
	}
	m->tile[m->Index(iX, iZ)] = iTile;
}

// Shifting moves heights and normals cyclically over all grid rows/columns (as DBPro)
// and tiles over the cell rows/columns.
static void ShiftMatrix(int iID, int dx, int dz)
{
	DGKMatrixData* m = MatrixOrError(iID);
	if (!m)
		return;
	std::vector<float> height = m->height;
	std::vector<Vector3> normal = m->normal;
	std::vector<int> tile = m->tile;
	int px = m->xs + 1, pz = m->zs + 1;
	for (int z = 0; z < pz; z++)
		for (int x = 0; x < px; x++)
		{
			int sx = ((x - dx) % px + px) % px;
			int sz = ((z - dz) % pz + pz) % pz;
			m->height[m->Index(x, z)] = height[m->Index(sx, sz)];
			m->normal[m->Index(x, z)] = normal[m->Index(sx, sz)];
		}
	for (int z = 0; z < m->zs; z++)
		for (int x = 0; x < m->xs; x++)
		{
			int sx = ((x - dx) % m->xs + m->xs) % m->xs;
			int sz = ((z - dz) % m->zs + m->zs) % m->zs;
			m->tile[m->Index(x, z)] = tile[m->Index(sx, sz)];
		}
}

void dbShiftMatrixUp(int iID) { ShiftMatrix(iID, 0, 1); }
void dbShiftMatrixDown(int iID) { ShiftMatrix(iID, 0, -1); }
void dbShiftMatrixLeft(int iID) { ShiftMatrix(iID, -1, 0); }
void dbShiftMatrixRight(int iID) { ShiftMatrix(iID, 1, 0); }

// ---------------------------------------------------------------------------
// queries
// ---------------------------------------------------------------------------
float dbGetGroundHeight(int iID, float fX, float fZ)
{
	DGKMatrixData* m = MatrixOrError(iID);
	if (!m)
		return 0.0f;
	// matrix space: DBPro ignores the matrix position here
	float bitX = m->width / m->xs;
	float bitZ = m->depth / m->zs;
	int x = (int)(fX / bitX);
	int z = (int)(fZ / bitZ);
	int x2 = x + 1, z2 = z + 1;
	auto clampTo = [](int v, int hi) { return v < 0 ? 0 : (v > hi ? hi : v); };
	x = clampTo(x, m->xs); z = clampTo(z, m->zs);
	x2 = clampTo(x2, m->xs); z2 = clampTo(z2, m->zs);
	float hA = m->height[m->Index(x, z)];
	float hB = m->height[m->Index(x2, z)];
	float hC = m->height[m->Index(x, z2)];
	float hD = m->height[m->Index(x2, z2)];
	return GridGroundLevel(fX, fZ, x * bitX, z * bitZ, bitX, bitZ, hA, hB, hC, hD);
}

float dbGetMatrixHeight(int iID, int iX, int iZ)
{
	DGKMatrixData* m = MatrixOrError(iID);
	if (!m || !InGrid(*m, iX, iZ))
		return 0.0f;
	return m->height[m->Index(iX, iZ)];
}

int dbMatrixExist(int iID)
{
	return FindMatrix(iID) != nullptr ? 1 : 0;
}

float dbMatrixPositionX(int iID)
{
	DGKMatrixData* m = MatrixOrError(iID);
	return m ? m->position.x : 0.0f;
}

float dbMatrixPositionY(int iID)
{
	DGKMatrixData* m = MatrixOrError(iID);
	return m ? m->position.y : 0.0f;
}

float dbMatrixPositionZ(int iID)
{
	DGKMatrixData* m = MatrixOrError(iID);
	return m ? m->position.z : 0.0f;
}

int dbMatrixTileCount(int iID)
{
	DGKMatrixData* m = MatrixOrError(iID);
	return m ? m->across * m->down : 0;
}

int dbMatrixTilesExist(int iID)
{
	DGKMatrixData* m = MatrixOrError(iID);
	return m && (m->image != 0 || m->keptTexture != 0) ? 1 : 0;
}

void DetachImageFromMatrices(int iImage, const std::function<unsigned int()>& texture, int width, int height)
{
	for (auto& [id, m] : matrixRef)
		if (m->image == iImage)
		{
			m->image = 0;
			m->keptTexture = texture();
			m->keptWidth = width;
			m->keptHeight = height;
			UpdateTextureStage(*m);
		}
}

int dbMatrixWireframeState(int iID)
{
	DGKMatrixData* m = MatrixOrError(iID);
	return m && m->mesh->wireframe ? 1 : 0;
}
