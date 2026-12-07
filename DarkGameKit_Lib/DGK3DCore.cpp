// Shared 3D foundation: Direct3D-style maths, mesh storage and GPU upload, primitives,
// and the textures 3D drawing uses.
#include "DGK3D.h"

#include <rlgl.h>

#include <cmath>
#include <cstddef>
#include <cstring>
#include <filesystem>

// ---------------------------------------------------------------------------
// maths
// ---------------------------------------------------------------------------
Matrix MatrixFromD3D(const float* f)
{
	Matrix m;
	m.m0 = f[0];   m.m1 = f[1];   m.m2 = f[2];   m.m3 = f[3];
	m.m4 = f[4];   m.m5 = f[5];   m.m6 = f[6];   m.m7 = f[7];
	m.m8 = f[8];   m.m9 = f[9];   m.m10 = f[10]; m.m11 = f[11];
	m.m12 = f[12]; m.m13 = f[13]; m.m14 = f[14]; m.m15 = f[15];
	return m;
}

void MatrixToD3D(const Matrix& m, float* f)
{
	f[0] = m.m0;   f[1] = m.m1;   f[2] = m.m2;   f[3] = m.m3;
	f[4] = m.m4;   f[5] = m.m5;   f[6] = m.m6;   f[7] = m.m7;
	f[8] = m.m8;   f[9] = m.m9;   f[10] = m.m10; f[11] = m.m11;
	f[12] = m.m12; f[13] = m.m13; f[14] = m.m14; f[15] = m.m15;
}

float WrapAngle(float degrees)
{
	float wrapped = std::fmod(degrees, 360.0f);
	if (wrapped < 0.0f)
		wrapped += 360.0f;
	if (wrapped >= 360.0f)
		wrapped -= 360.0f;
	return wrapped;
}

void AnglesFromMatrix(const Matrix& m, Vector3& angles)
{
	// _11 m0, _12 m1, _13 m2, _23 m6, _33 m10
	float heading = std::atan2(m.m1, m.m0);
	float attitude = std::atan2(m.m6, m.m10);
	float m02 = m.m2;
	if (std::fabs(m02) > 1.0f)
	{
		angles = { 0.0f, (PI / 2.0f) * m02 * RAD2DEG, 0.0f };
		return;
	}
	float bank = std::asin(-m02);
	angles = { attitude * RAD2DEG, bank * RAD2DEG, heading * RAD2DEG };
}

void AngleFromPoint(Vector3 from, Vector3 to, Vector3& angles)
{
	Vector3 d = Vector3Subtract(to, from);
	float yangle = std::atan2(d.x, d.z);
	if (yangle < 0.0f)
		yangle += 2.0f * PI;
	if (yangle >= 2.0f * PI)
		yangle -= 2.0f * PI;
	Vector3 v = TransformCoord(d, MatrixRotateY(-yangle));
	float xangle = -std::atan2(v.y, v.z);
	if (xangle < 0.0f)
		xangle += 2.0f * PI;
	if (xangle >= 2.0f * PI)
		xangle -= 2.0f * PI;
	angles = { WrapAngle(xangle * RAD2DEG), WrapAngle(yangle * RAD2DEG), 0.0f };
}

Matrix EulerRotation(Vector3 degrees, int order)
{
	Matrix rx = MatRotX(degrees.x), ry = MatRotY(degrees.y), rz = MatRotZ(degrees.z);
	switch (order)
	{
	case 1:  return MatMul(MatMul(rz, ry), rx);   // ZYX
	case 2:  return MatMul(MatMul(rz, rx), ry);   // ZXY
	default: return MatMul(MatMul(rx, ry), rz);   // XYZ
	}
}

Matrix PerspectiveFovLH(float fovY, float aspect, float zn, float zf)
{
	float yScale = 1.0f / std::tan(fovY / 2.0f);
	float xScale = yScale / aspect;
	float q = zf / (zf - zn);
	float f[16] = { xScale, 0, 0, 0,
	                0, yScale, 0, 0,
	                0, 0, q, 1,
	                0, 0, -zn * q, 0 };
	return MatrixFromD3D(f);
}

Matrix ToGLProjection(const Matrix& d3d, bool flipY)
{
	// Direct3D clip z runs 0..w, OpenGL's -w..w: z' = 2z - w (third column = 2 * third - fourth)
	float f[16];
	MatrixToD3D(d3d, f);
	for (int row = 0; row < 4; row++)
	{
		f[row * 4 + 2] = 2.0f * f[row * 4 + 2] - f[row * 4 + 3];
		if (flipY)
			f[row * 4 + 1] = -f[row * 4 + 1];
	}
	return MatrixFromD3D(f);
}

// ---------------------------------------------------------------------------
// meshes
// ---------------------------------------------------------------------------
namespace
{
	struct GPUVertex
	{
		float px, py, pz;
		float nx, ny, nz;
		float u, v;
		float u2, v2;
		unsigned char r, g, b, a;
		float tx, ty, tz;    // tangent (dP/du), for effects and bump mapping
		float bx, by, bz;    // binormal (dP/dv)
	};

	// per vertex tangent frames from the first UV set, as D3DXComputeTangent builds them
	void ComputeTangents(const DGKMesh& mesh, std::vector<Vector3>& tangent, std::vector<Vector3>& binormal)
	{
		size_t count = mesh.pos.size();
		tangent.assign(count, { 0, 0, 0 });
		binormal.assign(count, { 0, 0, 0 });
		for (size_t i = 0; i + 2 < mesh.indices.size(); i += 3)
		{
			unsigned int a = mesh.indices[i], b = mesh.indices[i + 1], c = mesh.indices[i + 2];
			if (a >= count || b >= count || c >= count || a >= mesh.uv.size() || b >= mesh.uv.size() || c >= mesh.uv.size())
				continue;
			Vector3 e1 = Vector3Subtract(mesh.pos[b], mesh.pos[a]), e2 = Vector3Subtract(mesh.pos[c], mesh.pos[a]);
			float du1 = mesh.uv[b].x - mesh.uv[a].x, dv1 = mesh.uv[b].y - mesh.uv[a].y;
			float du2 = mesh.uv[c].x - mesh.uv[a].x, dv2 = mesh.uv[c].y - mesh.uv[a].y;
			float det = du1 * dv2 - du2 * dv1;
			if (std::fabs(det) < 1e-12f)
				continue;
			float r = 1.0f / det;
			Vector3 t = Vector3Scale(Vector3Subtract(Vector3Scale(e1, dv2), Vector3Scale(e2, dv1)), r);
			Vector3 bn = Vector3Scale(Vector3Subtract(Vector3Scale(e2, du1), Vector3Scale(e1, du2)), r);
			for (unsigned int v : { a, b, c })
			{
				tangent[v] = Vector3Add(tangent[v], t);
				binormal[v] = Vector3Add(binormal[v], bn);
			}
		}
		for (size_t v = 0; v < count; v++)
		{
			Vector3 n = v < mesh.normal.size() ? mesh.normal[v] : Vector3{ 0, 1, 0 };
			if (Vector3LengthSqr(tangent[v]) < 1e-12f)
			{
				// no UV gradient: any frame around the normal
				Vector3 axis = std::fabs(n.y) < 0.99f ? Vector3{ 0, 1, 0 } : Vector3{ 1, 0, 0 };
				tangent[v] = Vector3CrossProduct(axis, n);
			}
			if (Vector3LengthSqr(binormal[v]) < 1e-12f)
				binormal[v] = Vector3CrossProduct(n, tangent[v]);
			tangent[v] = Vector3Normalize(tangent[v]);
			binormal[v] = Vector3Normalize(binormal[v]);
		}
	}
}

DGKMesh::~DGKMesh()
{
	ReleaseGPU();
}

void DGKMesh::ReleaseGPU()
{
	if (vao != 0)
		rlUnloadVertexArray(vao);
	if (vbo != 0)
		rlUnloadVertexBuffer(vbo);
	if (ebo != 0)
		rlUnloadVertexBuffer(ebo);
	vao = vbo = ebo = 0;
	gpuCount = 0;
	gpuDirty = true;
}

void DGKMesh::CalculateBounds()
{
	if (pos.empty())
	{
		boundMin = boundMax = center = { 0, 0, 0 };
		radius = 0.0f;
		return;
	}
	boundMin = boundMax = pos[0];
	for (const Vector3& p : pos)
	{
		boundMin = Vector3Min(boundMin, p);
		boundMax = Vector3Max(boundMax, p);
	}
	center = Vector3Scale(Vector3Add(boundMin, boundMax), 0.5f);
	radius = 0.0f;
	for (const Vector3& p : pos)
		radius = std::max(radius, Vector3Distance(p, center));
}

void DGKMesh::GenerateNormals()
{
	normal.assign(pos.size(), { 0, 0, 0 });
	for (size_t i = 0; i + 2 < indices.size(); i += 3)
	{
		unsigned int a = indices[i], b = indices[i + 1], c = indices[i + 2];
		if (a >= pos.size() || b >= pos.size() || c >= pos.size())
			continue;
		Vector3 n = Vector3CrossProduct(Vector3Subtract(pos[b], pos[a]), Vector3Subtract(pos[c], pos[a]));
		normal[a] = Vector3Add(normal[a], n);
		normal[b] = Vector3Add(normal[b], n);
		normal[c] = Vector3Add(normal[c], n);
	}
	for (Vector3& n : normal)
		n = Vector3Normalize(n);
	gpuDirty = true;
}

void DGKMesh::Upload()
{
	bool tangents = WantsTangents();
	if (!gpuDirty && vao != 0 && gpuTangents == tangents)
		return;
	if (pos.empty())
	{
		ReleaseGPU();
		gpuDirty = false;
		return;
	}

	const size_t count = pos.size();
	std::vector<Vector3> tangent, binormal;
	if (tangents)
		ComputeTangents(*this, tangent, binormal);
	auto vertexAt = [&](size_t i) {
		GPUVertex v = {};
		v.px = pos[i].x; v.py = pos[i].y; v.pz = pos[i].z;
		if (i < normal.size()) { v.nx = normal[i].x; v.ny = normal[i].y; v.nz = normal[i].z; }
		if (i < uv.size()) { v.u = uv[i].x; v.v = uv[i].y; }
		if (hasUV2 && i < uv2.size()) { v.u2 = uv2[i].x; v.v2 = uv2[i].y; }
		else { v.u2 = v.u; v.v2 = v.v; }
		if (hasColor && i < color.size()) { v.r = color[i].r; v.g = color[i].g; v.b = color[i].b; v.a = color[i].a; }
		else { v.r = v.g = v.b = v.a = 255; }
		if (tangents)
		{
			v.tx = tangent[i].x; v.ty = tangent[i].y; v.tz = tangent[i].z;
			v.bx = binormal[i].x; v.by = binormal[i].y; v.bz = binormal[i].z;
		}
		return v;
	};

	std::vector<GPUVertex> vertices;
	std::vector<unsigned short> shortIndices;
	bool indexed = count <= 65535;
	if (indexed)
	{
		vertices.reserve(count);
		for (size_t i = 0; i < count; i++)
			vertices.push_back(vertexAt(i));
		shortIndices.reserve(indices.size());
		for (unsigned int index : indices)
			shortIndices.push_back((unsigned short)(index < count ? index : 0));
	}
	else
	{
		vertices.reserve(indices.size());
		for (unsigned int index : indices)
			vertices.push_back(vertexAt(index < count ? index : 0));
	}

	bool sameLayout = vao != 0 && gpuIndexed == indexed &&
	                  (indexed ? gpuCount == (int)shortIndices.size() : gpuCount == (int)vertices.size());
	if (sameLayout && vertices.size() * sizeof(GPUVertex) > 0)
	{
		// same sizes: update in place (vertex animation, skinning)
		rlUpdateVertexBuffer(vbo, vertices.data(), (int)(vertices.size() * sizeof(GPUVertex)), 0);
		if (indexed && !shortIndices.empty())
			rlUpdateVertexBufferElements(ebo, shortIndices.data(), (int)(shortIndices.size() * sizeof(unsigned short)), 0);
		gpuDirty = false;
		gpuTangents = tangents;
		return;
	}

	ReleaseGPU();
	if (vertices.empty())
	{
		gpuDirty = false;
		return;
	}

	vao = rlLoadVertexArray();
	rlEnableVertexArray(vao);
	vbo = rlLoadVertexBuffer(vertices.data(), (int)(vertices.size() * sizeof(GPUVertex)), true);
	const int stride = (int)sizeof(GPUVertex);
	rlSetVertexAttribute(0, 3, RL_FLOAT, false, stride, (int)offsetof(GPUVertex, px));
	rlEnableVertexAttribute(0);
	rlSetVertexAttribute(1, 2, RL_FLOAT, false, stride, (int)offsetof(GPUVertex, u));
	rlEnableVertexAttribute(1);
	rlSetVertexAttribute(2, 3, RL_FLOAT, false, stride, (int)offsetof(GPUVertex, nx));
	rlEnableVertexAttribute(2);
	rlSetVertexAttribute(3, 4, RL_UNSIGNED_BYTE, true, stride, (int)offsetof(GPUVertex, r));
	rlEnableVertexAttribute(3);
	rlSetVertexAttribute(5, 2, RL_FLOAT, false, stride, (int)offsetof(GPUVertex, u2));
	rlEnableVertexAttribute(5);
	rlSetVertexAttribute(4, 3, RL_FLOAT, false, stride, (int)offsetof(GPUVertex, tx)); // TANGENT0
	rlEnableVertexAttribute(4);
	rlSetVertexAttribute(6, 3, RL_FLOAT, false, stride, (int)offsetof(GPUVertex, bx)); // BINORMAL0
	rlEnableVertexAttribute(6);
	if (indexed)
	{
		ebo = rlLoadVertexBufferElement(shortIndices.data(), (int)(shortIndices.size() * sizeof(unsigned short)), true);
		gpuCount = (int)shortIndices.size();
	}
	else
		gpuCount = (int)vertices.size();
	rlDisableVertexArray();
	gpuIndexed = indexed;
	gpuDirty = false;
	gpuTangents = tangents;
}

DGKMeshPtr CloneMesh(const DGKMesh& mesh)
{
	auto copy = std::make_shared<DGKMesh>();
	copy->pos = mesh.pos;
	copy->normal = mesh.normal;
	copy->uv = mesh.uv;
	copy->uv2 = mesh.uv2;
	copy->color = mesh.color;
	copy->hasColor = mesh.hasColor;
	copy->hasUV2 = mesh.hasUV2;
	copy->indices = mesh.indices;
	copy->bones = mesh.bones;
	copy->basePos = mesh.basePos;
	copy->baseNormal = mesh.baseNormal;
	copy->material = mesh.material;
	copy->usesMaterial = mesh.usesMaterial;
	copy->subsets = mesh.subsets;
	copy->stages = mesh.stages;
	copy->visible = mesh.visible;
	copy->wireframe = mesh.wireframe;
	copy->light = mesh.light;
	copy->cull = mesh.cull;
	copy->fog = mesh.fog;
	copy->ambient = mesh.ambient;
	copy->transparency = mesh.transparency;
	copy->alphaTest = mesh.alphaTest;
	copy->ghost = mesh.ghost;
	copy->ghostMode = mesh.ghostMode;
	copy->zread = mesh.zread;
	copy->zwrite = mesh.zwrite;
	copy->alphaFactor = mesh.alphaFactor;
	copy->effect = mesh.effect;
	copy->shade = mesh.shade;
	copy->boundMin = mesh.boundMin;
	copy->boundMax = mesh.boundMax;
	copy->center = mesh.center;
	copy->radius = mesh.radius;
	return copy;
}

// ---------------------------------------------------------------------------
// primitives
// Direct3D draws clockwise triangles (seen from the front); for a triangle a, b, c that
// means cross(b - a, c - a) points out of the visible side.
// ---------------------------------------------------------------------------
static void OrientOutwards(DGKMesh& mesh, Vector3 center)
{
	for (size_t i = 0; i + 2 < mesh.indices.size(); i += 3)
	{
		Vector3 a = mesh.pos[mesh.indices[i]], b = mesh.pos[mesh.indices[i + 1]], c = mesh.pos[mesh.indices[i + 2]];
		Vector3 n = Vector3CrossProduct(Vector3Subtract(b, a), Vector3Subtract(c, a));
		Vector3 mid = Vector3Scale(Vector3Add(Vector3Add(a, b), c), 1.0f / 3.0f);
		if (Vector3DotProduct(n, Vector3Subtract(mid, center)) < 0.0f)
			std::swap(mesh.indices[i + 1], mesh.indices[i + 2]);
	}
}

static DGKMeshPtr FinishPrimitive(DGKMeshPtr mesh)
{
	mesh->color.assign(mesh->pos.size(), WHITE);
	mesh->CalculateBounds();
	mesh->gpuDirty = true;
	return mesh;
}

DGKMeshPtr MakeMeshBox(float w, float h, float d)
{
	auto mesh = std::make_shared<DGKMesh>();
	Vector3 half = { w / 2.0f, h / 2.0f, d / 2.0f };
	struct Face { Vector3 n, up; };
	const Face faces[6] = {
		{ { 0, 0, -1 }, { 0, 1, 0 } }, { { 0, 0, 1 }, { 0, 1, 0 } },
		{ { 1, 0, 0 }, { 0, 1, 0 } }, { { -1, 0, 0 }, { 0, 1, 0 } },
		{ { 0, 1, 0 }, { 0, 0, 1 } }, { { 0, -1, 0 }, { 0, 0, -1 } },
	};
	for (const Face& face : faces)
	{
		Vector3 right = Vector3CrossProduct(face.up, Vector3Negate(face.n));
		auto corner = [&](float sx, float sy) {
			Vector3 p = Vector3Add(Vector3Add(face.n, Vector3Scale(right, sx)), Vector3Scale(face.up, sy));
			return Vector3{ p.x * half.x, p.y * half.y, p.z * half.z };
		};
		unsigned int base = (unsigned int)mesh->pos.size();
		mesh->pos.push_back(corner(-1, 1));  mesh->uv.push_back({ 0, 0 });
		mesh->pos.push_back(corner(1, 1));   mesh->uv.push_back({ 1, 0 });
		mesh->pos.push_back(corner(1, -1));  mesh->uv.push_back({ 1, 1 });
		mesh->pos.push_back(corner(-1, -1)); mesh->uv.push_back({ 0, 1 });
		for (int i = 0; i < 4; i++)
			mesh->normal.push_back(face.n);
		unsigned int tri[6] = { base, base + 1, base + 2, base, base + 2, base + 3 };
		mesh->indices.insert(mesh->indices.end(), tri, tri + 6);
	}
	OrientOutwards(*mesh, { 0, 0, 0 });
	return FinishPrimitive(mesh);
}

DGKMeshPtr MakeMeshSphere(float radius, int rings, int segments)
{
	rings = std::max(rings, 2);
	segments = std::max(segments, 3);
	auto mesh = std::make_shared<DGKMesh>();
	for (int r = 0; r <= rings; r++)
	{
		float phi = PI * (float)r / (float)rings;
		for (int s = 0; s <= segments; s++)
		{
			float theta = 2.0f * PI * (float)s / (float)segments;
			Vector3 n = { std::sin(phi) * std::sin(theta), std::cos(phi), std::sin(phi) * std::cos(theta) };
			mesh->pos.push_back(Vector3Scale(n, radius));
			mesh->normal.push_back(n);
			mesh->uv.push_back({ (float)s / (float)segments, (float)r / (float)rings });
		}
	}
	for (int r = 0; r < rings; r++)
		for (int s = 0; s < segments; s++)
		{
			unsigned int a = r * (segments + 1) + s, b = a + 1, c = a + segments + 1, d = c + 1;
			if (r > 0)
				mesh->indices.insert(mesh->indices.end(), { a, b, c });
			if (r < rings - 1)
				mesh->indices.insert(mesh->indices.end(), { b, d, c });
		}
	OrientOutwards(*mesh, { 0, 0, 0 });
	return FinishPrimitive(mesh);
}

static DGKMeshPtr MakeLathe(float size, int segments, bool cone)
{
	auto mesh = std::make_shared<DGKMesh>();
	float radius = size / 2.0f, top = size / 2.0f, bottom = -size / 2.0f;
	// side
	for (int s = 0; s <= segments; s++)
	{
		float theta = 2.0f * PI * (float)s / (float)segments;
		Vector3 dir = { std::sin(theta), 0.0f, std::cos(theta) };
		Vector3 n = cone ? Vector3Normalize({ dir.x, 0.5f, dir.z }) : dir;
		mesh->pos.push_back(cone ? Vector3{ 0, top, 0 } : Vector3{ dir.x * radius, top, dir.z * radius });
		mesh->normal.push_back(n);
		mesh->uv.push_back({ (float)s / (float)segments, 0.0f });
		mesh->pos.push_back({ dir.x * radius, bottom, dir.z * radius });
		mesh->normal.push_back(n);
		mesh->uv.push_back({ (float)s / (float)segments, 1.0f });
	}
	for (int s = 0; s < segments; s++)
	{
		unsigned int a = s * 2, b = a + 1, c = a + 2, d = a + 3;
		if (cone)
			mesh->indices.insert(mesh->indices.end(), { a, d, b });
		else
			mesh->indices.insert(mesh->indices.end(), { a, c, b, c, d, b });
	}
	// caps
	auto cap = [&](float y, Vector3 n) {
		unsigned int centerIndex = (unsigned int)mesh->pos.size();
		mesh->pos.push_back({ 0, y, 0 });
		mesh->normal.push_back(n);
		mesh->uv.push_back({ 0.5f, 0.5f });
		for (int s = 0; s <= segments; s++)
		{
			float theta = 2.0f * PI * (float)s / (float)segments;
			mesh->pos.push_back({ std::sin(theta) * radius, y, std::cos(theta) * radius });
			mesh->normal.push_back(n);
			mesh->uv.push_back({ 0.5f + std::sin(theta) * 0.5f, 0.5f - std::cos(theta) * 0.5f });
		}
		for (int s = 0; s < segments; s++)
			mesh->indices.insert(mesh->indices.end(), { centerIndex, centerIndex + 1 + s, centerIndex + 2 + s });
	};
	if (!cone)
		cap(top, { 0, 1, 0 });
	cap(bottom, { 0, -1, 0 });
	OrientOutwards(*mesh, { 0, 0, 0 });
	return FinishPrimitive(mesh);
}

DGKMeshPtr MakeMeshCylinder(float size) { return MakeLathe(size, 30, false); }
DGKMeshPtr MakeMeshCone(float size) { return MakeLathe(size, 11, true); }

DGKMeshPtr MakeMeshPlain(float width, float height, bool alternative)
{
	auto mesh = std::make_shared<DGKMesh>();
	float w = width / 2.0f, h = height / 2.0f;
	// a vertical quad facing -z (towards the default camera); "alternative" lies flat (dbMakeObjectPlane)
	Vector3 corners[4];
	if (alternative)
	{
		corners[0] = { -w, 0, h }; corners[1] = { w, 0, h }; corners[2] = { w, 0, -h }; corners[3] = { -w, 0, -h };
	}
	else
	{
		corners[0] = { -w, h, 0 }; corners[1] = { w, h, 0 }; corners[2] = { w, -h, 0 }; corners[3] = { -w, -h, 0 };
	}
	const Vector2 uvs[4] = { { 0, 0 }, { 1, 0 }, { 1, 1 }, { 0, 1 } };
	const int order[6] = { 0, 1, 2, 0, 2, 3 };
	Vector3 n = alternative ? Vector3{ 0, 1, 0 } : Vector3{ 0, 0, -1 };
	for (int i : order)
	{
		mesh->indices.push_back((unsigned int)mesh->pos.size());
		mesh->pos.push_back(corners[i]);
		mesh->normal.push_back(n);
		mesh->uv.push_back(uvs[i]);
	}
	mesh->cull = false;
	return FinishPrimitive(mesh);
}

DGKMeshPtr MakeMeshTriangle(Vector3 a, Vector3 b, Vector3 c)
{
	auto mesh = std::make_shared<DGKMesh>();
	mesh->pos = { a, b, c };
	mesh->uv = { { 0, 0 }, { 1, 0 }, { 0, 1 } };
	mesh->indices = { 0, 1, 2 };
	mesh->GenerateNormals();
	mesh->cull = false;
	return FinishPrimitive(mesh);
}

// ---------------------------------------------------------------------------
// textures for 3D drawing
// Images get a private mipmapped copy so wrap and filter settings of 3D drawing do not
// change how sprites draw the same image. Images without CPU pixels (camera targets)
// are used directly.
// ---------------------------------------------------------------------------
namespace
{
	struct Texture3D
	{
		unsigned int sourceId = 0;
		Texture2D texture = {};
	};
	std::map<int, Texture3D> imageTextures;
	std::map<std::string, Texture2D> modelTextures;

	Texture2D MakeMipmappedTexture(const Image& source)
	{
		Image copy = ImageCopy(source);
		ImageFormat(&copy, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8);
		Texture2D texture = LoadTextureFromImage(copy);
		UnloadImage(copy);
		if (texture.id != 0)
		{
			GenTextureMipmaps(&texture);
			SetTextureFilter(texture, TEXTURE_FILTER_TRILINEAR);
		}
		return texture;
	}
}

Texture2D ImageTexture3D(int iImage)
{
	DGKImage* image = FindImage(iImage);
	if (image == nullptr)
		return {};
	if (image->image.data == nullptr)
		return image->texture;

	Texture3D& entry = imageTextures[iImage];
	if (entry.sourceId != image->texture.id || entry.texture.id == 0)
	{
		if (entry.texture.id != 0)
			UnloadTexture(entry.texture);
		entry.texture = MakeMipmappedTexture(image->image);
		entry.sourceId = image->texture.id;
	}
	return entry.texture;
}

// New pixels in an image that keeps its texture (a video playing into it): the mipmapped
// copy follows. Not while drawing: uploading rebinds texture units.
void RefreshImageTexture3D(int iImage)
{
	DGKImage* image = FindImage(iImage);
	auto it = imageTextures.find(iImage);
	if (image == nullptr || it == imageTextures.end() || it->second.texture.id == 0 || image->image.data == nullptr)
		return;
	Texture3D& entry = it->second;
	if (entry.sourceId != image->texture.id || image->image.format != PIXELFORMAT_UNCOMPRESSED_R8G8B8A8 ||
	    image->image.width != entry.texture.width || image->image.height != entry.texture.height)
	{
		UnloadTexture(entry.texture);
		entry.texture = MakeMipmappedTexture(image->image);
		entry.sourceId = image->texture.id;
		return;
	}
	UpdateTexture(entry.texture, image->image.data);
	GenTextureMipmaps(&entry.texture);
}

static std::string Lower(std::string text)
{
	for (char& c : text)
		c = (char)std::tolower((unsigned char)c);
	return text;
}

unsigned int LoadModelTexture(const std::string& modelDir, const std::string& name, int* width, int* height)
{
	if (name.empty())
		return 0;
	namespace fs = std::filesystem;
	std::string normalized = name;
	std::replace(normalized.begin(), normalized.end(), '\\', '/');
	std::string key = Lower(modelDir + "|" + normalized);
	auto it = modelTextures.find(key);
	if (it == modelTextures.end())
	{
		// the search order of DBPro's LoadOrFindTextureAsImage: the file name next to the model,
		// as .dds, as _D.dds, the name as written, as .dds, the bare file name, the written
		// name below the model folder, and that as .dds
		std::vector<std::string> candidates;
		std::string fileOnly = fs::path(normalized).filename().string();
		std::string dir = modelDir.empty() ? std::string() : modelDir + "/";
		auto stem = [](const std::string& f) { return f.size() > 4 ? f.substr(0, f.size() - 4) : f; };
		candidates.push_back(dir + fileOnly);
		if (fileOnly.size() > 4)
		{
			candidates.push_back(dir + stem(fileOnly) + ".dds");
			candidates.push_back(dir + stem(fileOnly) + "_D.dds");
		}
		candidates.push_back(normalized);
		if (normalized.size() > 4)
			candidates.push_back(stem(normalized) + ".dds");
		candidates.push_back(fileOnly);
		candidates.push_back(dir + normalized);
		if (normalized.size() > 4)
			candidates.push_back(dir + stem(normalized) + ".dds");

		Texture2D texture = {};
		for (const std::string& candidate : candidates)
		{
			std::error_code ec;
			std::string found;
			if (fs::exists(candidate, ec))
				found = candidate;
			else
			{
				// case-insensitive match in the folder (models made on Windows)
				fs::path folder = fs::path(candidate).parent_path();
				std::string want = Lower(fs::path(candidate).filename().string());
				for (auto& entry : fs::directory_iterator(folder.empty() ? fs::path(".") : folder, ec))
					if (Lower(entry.path().filename().string()) == want)
					{
						found = entry.path().string();
						break;
					}
			}
			if (found.empty())
				continue;
			Image image = LoadImageFile(found.c_str());
			if (image.data != nullptr)
			{
				texture = MakeMipmappedTexture(image);
				UnloadImage(image);
				break;
			}
		}
		it = modelTextures.emplace(key, texture).first;
	}
	if (width)
		*width = it->second.width;
	if (height)
		*height = it->second.height;
	return it->second.id;
}

unsigned int StoreModelTexture(const std::string& key, const Image& image)
{
	auto it = modelTextures.find(key);
	if (it != modelTextures.end())
		return it->second.id;
	Texture2D texture = image.data ? MakeMipmappedTexture(image) : Texture2D{};
	modelTextures[key] = texture;
	return texture.id;
}

void DetachImageFromMeshes(int iImage, const Image& pixels)
{
	// Direct3D objects keep the texture they were given: an image number that is about to be
	// replaced (loaded again, grabbed at another size, or a camera starts drawing into it) stays
	// on the meshes and matrices as its current picture
	static int replacement = 0;
	unsigned int texture = 0;
	auto replacementTexture = [&]() {
		if (texture == 0)
			texture = StoreModelTexture("replaced image " + std::to_string(++replacement), pixels);
		return texture;
	};
	auto detach = [&](DGKTextureStage& stage) {
		if (stage.image != iImage)
			return;
		replacementTexture();
		stage.image = 0;
		stage.modelTexture = texture;
		stage.modelWidth = pixels.width;
		stage.modelHeight = pixels.height;
	};
	for (auto& [id, object] : objectRef)
		for (DGKFrame& frame : object->frames)
			if (frame.mesh)
			{
				for (DGKTextureStage& stage : frame.mesh->stages)
					detach(stage);
				for (DGKSubset& subset : frame.mesh->subsets)
					detach(subset.texture);
			}
	DetachImageFromMatrices(iImage, replacementTexture, pixels.width, pixels.height);
}

void ShutdownModelTextures()
{
	for (auto& [key, texture] : modelTextures)
		if (texture.id != 0)
			UnloadTexture(texture);
	modelTextures.clear();
	for (auto& [id, entry] : imageTextures)
		if (entry.texture.id != 0)
			UnloadTexture(entry.texture);
	imageTextures.clear();
}
