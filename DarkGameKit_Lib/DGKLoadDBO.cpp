// DarkBASIC Object (.dbo) files: loader and writer.
//
// The format is the one DarkBASIC Pro writes (DBOBlock.cpp of the DBPro sources): a header
// (string "MAGICDBO", DWORD version, two reserved DWORDs) followed by blocks of
// (DWORD code, DWORD size, data). Every block list ends with code 0. Lists of textures,
// bones and multi-materials hold one code list per element and end with an extra 0.
// The reader follows DBPro and reads every code DBPro knows by its content: the sizes in
// older files are often wrong (version 1 files write the index data size for the primitive
// codes, the vertex declaration is always written with size 4). Unknown codes are skipped
// by size.

#include "DGK3D.h"

#include <cctype>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>

namespace
{
	enum DBOCode
	{
		ROOT_FRAME = 1, ROOT_ANIMATIONSET = 2, OBJECT_CUSTOMDATA = 3,

		FRAME_NAME = 101, FRAME_MATRIX = 102, FRAME_MESH = 103, FRAME_CHILD = 104, FRAME_SIBLING = 105,
		FRAME_OFFSET = 106, FRAME_ROTATION = 107, FRAME_SCALE = 108,

		MESH_FVF = 111, MESH_FVFSIZE = 112, MESH_VERTEXCOUNT = 113, MESH_INDEXCOUNT = 114,
		MESH_VERTEXDATA = 115, MESH_INDEXDATA = 116, MESH_PRIMTYPE = 117, MESH_DRAWVERTCOUNT = 118,
		MESH_DRAWPRIMCOUNT = 119, MESH_VERTEXDEC = 120, MESH_BONECOUNT = 121, MESH_BONESDATA = 122,
		MESH_USEMULTIMAT = 123, MESH_MULTIMATCOUNT = 124, MESH_USEMATERIAL = 125, MESH_MATERIAL = 126,
		MESH_TEXTURECOUNT = 127, MESH_TEXTURES = 128, MESH_WIREFRAME = 129, MESH_LIGHT = 130,
		MESH_CULL = 131, MESH_FOG = 132, MESH_AMBIENT = 133, MESH_TRANSPARENCY = 134, MESH_GHOST = 135,
		MESH_GHOSTMODE = 136, MESH_LINKED = 137, MESH_SUBFRAMES = 138, MESH_MULTIMAT = 139,
		MESH_VISIBLE = 140, MESH_FXEFFECTNAME = 154, MESH_ARBITARYVALUE = 155, MESH_ZBIASFLAG = 156,
		MESH_ZBIASSLOPE = 157, MESH_ZBIASDEPTH = 158, MESH_ZREAD = 159, MESH_ZWRITE = 160,
		MESH_ALPHATESTVALUE = 166,

		TEXTURE_NAME = 141, TEXTURE_STAGE = 142, TEXTURE_BMODE = 143, TEXTURE_BARG1 = 144,
		TEXTURE_BARG2 = 145, TEXTURE_ADDRU = 146, TEXTURE_ADDRV = 147, TEXTURE_MAG = 148,
		TEXTURE_MIN = 149, TEXTURE_MIP = 150, TEXTURE_TCMODE = 151, TEXTURE_PRIMST = 152,
		TEXTURE_PRIMCN = 153,

		MULTIMAT_NAME = 161, MULTIMAT_MATERIAL = 162, MULTIMAT_START = 163, MULTIMAT_COUNT = 164,
		MULTIMAT_POLY = 165,

		ANIMSET_NAME = 201, ANIMSET_LENGTH = 202, ANIMSET_DATA = 203,

		ANIM_NAME = 211, ANIM_NUMPOSKEYS = 212, ANIM_POSDATA = 213, ANIM_NUMROTKEYS = 214,
		ANIM_ROTDATA = 215, ANIM_NUMSCALEKEYS = 216, ANIM_SCALEDATA = 217, ANIM_NUMMATRIXKEYS = 218,
		ANIM_MATRIXDATA = 219, ANIM_NEXT = 220,

		BONES_NAME = 301, BONES_NUMINFLUENCES = 302, BONES_VERTICES = 303, BONES_WEIGHTS = 304,
		BONES_TRANSLATIONMATRIX = 305,
	};

	constexpr unsigned int DBO_VERSION = 1062;
	constexpr int MATERIAL_BYTES = 68;            // D3DMATERIAL9
	constexpr int VERTEX_DECLARATION_BYTES = 65 * 8; // D3DVERTEXELEMENT9[MAX_FVF_DECL_SIZE]

	// FVF bits (d3d9types.h)
	constexpr unsigned int FVF_POSITION_MASK = 0x400E;
	constexpr unsigned int FVF_XYZ = 0x002, FVF_XYZRHW = 0x004, FVF_XYZW = 0x4002;
	constexpr unsigned int FVF_NORMAL = 0x010, FVF_PSIZE = 0x020, FVF_DIFFUSE = 0x040, FVF_SPECULAR = 0x080;

	// -----------------------------------------------------------------------
	// reading
	// -----------------------------------------------------------------------
	struct Reader
	{
		const unsigned char* data;
		size_t size;
		size_t at = 0;
		bool failed = false;

		bool Has(size_t n)
		{
			if (at + n > size)
			{
				failed = true;
				at = size;
				return false;
			}
			return true;
		}
		unsigned int U32()
		{
			if (!Has(4)) return 0;
			unsigned int v;
			std::memcpy(&v, data + at, 4);
			at += 4;
			return v;
		}
		float F32()
		{
			unsigned int u = U32();
			float f;
			std::memcpy(&f, &u, 4);
			return f;
		}
		bool Bool()
		{
			if (!Has(1)) return false;
			return data[at++] != 0;
		}
		const unsigned char* Bytes(size_t n)
		{
			if (!Has(n)) return nullptr;
			const unsigned char* p = data + at;
			at += n;
			return p;
		}
		void Skip(size_t n) { Bytes(n); }
		std::string String()
		{
			unsigned int length = U32();
			const unsigned char* p = Bytes(length);
			if (!p) return std::string();
			std::string s((const char*)p, length);
			size_t zero = s.find('\0');
			if (zero != std::string::npos)
				s.resize(zero);
			return s;
		}
		Vector3 Vec3() { Vector3 v; v.x = F32(); v.y = F32(); v.z = F32(); return v; }
		Vector4 Vec4() { Vector4 v; v.x = F32(); v.y = F32(); v.z = F32(); v.w = F32(); return v; }
		Matrix Mat()
		{
			float f[16];
			for (float& x : f) x = F32();
			return MatrixFromD3D(f);
		}
		DGKMaterial Material()
		{
			DGKMaterial m;
			m.diffuse = Vec4();
			m.ambient = Vec4();
			m.specular = Vec4();
			m.emissive = Vec4();
			m.power = F32();
			return m;
		}
		bool Code(unsigned int& code, unsigned int& codeSize)
		{
			code = U32();
			codeSize = U32();
			return !failed && code != 0;
		}
	};

	struct RawTexture
	{
		std::string name;
		unsigned int stage = 0, blendMode = STAGE_MODULATE, addressU = 1, mag = 2, mip = 2, texCoordMode = 0;
	};

	struct RawMultiMaterial
	{
		std::string name;
		DGKMaterial material;
		unsigned int indexStart = 0, indexCount = 0;
	};

	struct RawMesh
	{
		unsigned int fvf = 0, fvfSize = 0, vertexCount = 0, indexCount = 0, primType = 4;
		std::vector<unsigned char> declaration;
		const unsigned char* vertexData = nullptr;
		std::vector<unsigned short> indices;
		unsigned int boneCount = 0;
		std::vector<DGKBone> bones;
		bool usesMaterial = false;
		DGKMaterial material;
		unsigned int textureCount = 0;
		std::vector<RawTexture> textures;
		bool useMultiMaterial = false;
		unsigned int multiMaterialCount = 0;
		std::vector<RawMultiMaterial> multiMaterials;
		bool wireframe = false, light = true, cull = true, fog = true, ambient = true;
		bool transparency = false, ghost = false, visible = true, zread = true, zwrite = true;
		int ghostMode = 0;
		unsigned int alphaTest = 0;
	};

	struct VertexLayout   // byte offsets inside one vertex, -1 when missing
	{
		int position = -1, normal = -1, diffuse = -1, uv0 = -1, uv1 = -1;
		int positionFloats = 3;
	};

	VertexLayout LayoutFromFVF(unsigned int fvf)
	{
		VertexLayout l;
		int at = 0;
		unsigned int position = fvf & FVF_POSITION_MASK;
		if (position != 0)
		{
			l.position = 0;
			if (position == FVF_XYZ) at = 12;
			else if (position == FVF_XYZRHW || position == FVF_XYZW) at = 16;
			else if (position >= 0x006 && position <= 0x00E) at = 12 + ((position - 4) / 2) * 4; // XYZB1..XYZB5
			else at = 12;
		}
		if (fvf & FVF_NORMAL) { l.normal = at; at += 12; }
		if (fvf & FVF_PSIZE) at += 4;
		if (fvf & FVF_DIFFUSE) { l.diffuse = at; at += 4; }
		if (fvf & FVF_SPECULAR) at += 4;
		int texCount = (fvf >> 8) & 0xF;
		for (int i = 0; i < texCount; i++)
		{
			int format = (fvf >> (16 + i * 2)) & 3;
			int floats = format == 0 ? 2 : format == 1 ? 3 : format == 2 ? 4 : 1;
			if (i == 0 && floats >= 2) l.uv0 = at;
			if (i == 1 && floats >= 2) l.uv1 = at;
			at += floats * 4;
		}
		return l;
	}

	VertexLayout LayoutFromDeclaration(const std::vector<unsigned char>& decl)
	{
		VertexLayout l;
		for (size_t i = 0; i + 8 <= decl.size(); i += 8)
		{
			unsigned short stream = decl[i] | (decl[i + 1] << 8);
			if (stream == 0xFF)
				break;
			int offset = decl[i + 2] | (decl[i + 3] << 8);
			int type = decl[i + 4];
			int usage = decl[i + 6];
			int usageIndex = decl[i + 7];
			if (stream != 0)
				continue;
			switch (usage)
			{
			case 0: if (usageIndex == 0 && (type == 2 || type == 3)) l.position = offset; break; // POSITION FLOAT3/4
			case 3: if (usageIndex == 0 && type == 2) l.normal = offset; break;                 // NORMAL FLOAT3
			case 5:                                                                             // TEXCOORD
				if (type >= 1 && type <= 3)
				{
					if (usageIndex == 0) l.uv0 = offset;
					else if (usageIndex == 1) l.uv1 = offset;
				}
				break;
			case 10: if (usageIndex == 0 && type == 4) l.diffuse = offset; break;               // COLOR D3DCOLOR
			}
		}
		return l;
	}

	class DBOLoader
	{
	public:
		DBOLoader(Reader& r, DGKObject& o, std::string dir) : in(r), object(o), modelDir(std::move(dir)) {}

		// reads one frame list (the frame, its child list, its sibling list); returns false at a bare 0
		void ReadFrame(int parent)
		{
			unsigned int code, codeSize;
			if (!in.Code(code, codeSize))
				return;
			int index = (int)object.frames.size();
			object.frames.emplace_back();
			object.frames[index].parent = parent;
			if (parent >= 0)
				object.frames[parent].children.push_back(index);
			do
			{
				size_t start = in.at;
				switch (code)
				{
				case FRAME_NAME: object.frames[index].name = in.String(); break;
				case FRAME_MATRIX: object.frames[index].original = in.Mat(); break;
				case FRAME_MESH:
				{
					DGKMeshPtr mesh = ReadMesh();
					object.frames[index].mesh = mesh;
					break;
				}
				case FRAME_CHILD: ReadFrame(index); break;
				case FRAME_SIBLING: ReadFrame(parent); break;
				case FRAME_OFFSET: object.frames[index].offset = in.Vec3(); break;
				case FRAME_ROTATION: object.frames[index].rotation = in.Vec3(); break;
				case FRAME_SCALE: object.frames[index].scale = in.Vec3(); break;
				default: in.at = start; in.Skip(codeSize); break;
				}
			} while (in.Code(code, codeSize));
		}

		void ReadAnimationSet()
		{
			unsigned int code, codeSize;
			while (in.Code(code, codeSize))
			{
				switch (code)
				{
				case ANIMSET_NAME: in.String(); break;
				case ANIMSET_LENGTH: in.U32(); break;
				case ANIMSET_DATA: ReadAnimation(); break;
				default: in.Skip(codeSize); break;
				}
			}
		}

	private:
		Reader& in;
		DGKObject& object;
		std::string modelDir;

		void ReadAnimation()
		{
			unsigned int code, codeSize;
			if (!in.Code(code, codeSize))
				return;
			DGKAnimation anim;
			unsigned int positions = 0, rotations = 0, scales = 0, matrices = 0;
			bool hasNext = false;
			do
			{
				switch (code)
				{
				case ANIM_NAME: anim.frameName = in.String(); break;
				case ANIM_NUMPOSKEYS: positions = in.U32(); break;
				case ANIM_POSDATA:
					for (unsigned int i = 0; i < positions && !in.failed; i++)
					{
						DGKPositionKey k;
						k.time = (float)in.U32();
						k.value = in.Vec3();
						in.Vec3(); // interpolation vector
						anim.positionKeys.push_back(k);
					}
					break;
				case ANIM_NUMROTKEYS: rotations = in.U32(); break;
				case ANIM_ROTDATA:
					for (unsigned int i = 0; i < rotations && !in.failed; i++)
					{
						DGKRotationKey k;
						k.time = (float)in.U32();
						Vector4 q = in.Vec4(); // stored like DBPro keeps them (already conjugated)
						k.value = { q.x, q.y, q.z, q.w };
						anim.rotationKeys.push_back(k);
					}
					break;
				case ANIM_NUMSCALEKEYS: scales = in.U32(); break;
				case ANIM_SCALEDATA:
					for (unsigned int i = 0; i < scales && !in.failed; i++)
					{
						DGKPositionKey k;
						k.time = (float)in.U32();
						k.value = in.Vec3();
						in.Vec3();
						anim.scaleKeys.push_back(k);
					}
					break;
				case ANIM_NUMMATRIXKEYS: matrices = in.U32(); break;
				case ANIM_MATRIXDATA:
					for (unsigned int i = 0; i < matrices && !in.failed; i++)
					{
						DGKMatrixKey k;
						k.time = (float)in.U32();
						k.value = in.Mat();
						in.Mat(); // interpolation matrix
						anim.matrixKeys.push_back(k);
					}
					break;
				case ANIM_NEXT:
					// the rest of the chain follows inside this block; keep the key order of the file
					object.animations.push_back(anim);
					anim = DGKAnimation();
					hasNext = true;
					ReadAnimation();
					break;
				default: in.Skip(codeSize); break; // bone matrix caches (400..405) and newer data
				}
			} while (in.Code(code, codeSize));
			if (!hasNext)
				object.animations.push_back(anim);
			else if (!anim.frameName.empty() || !anim.positionKeys.empty() || !anim.rotationKeys.empty()
				|| !anim.scaleKeys.empty() || !anim.matrixKeys.empty())
				object.animations.push_back(anim);
		}

		void ReadBones(RawMesh& m)
		{
			unsigned int code, codeSize;
			in.Code(code, codeSize);
			for (unsigned int b = 0; b < m.boneCount && !in.failed; b++)
			{
				DGKBone bone;
				unsigned int influences = 0;
				while (code != 0 && !in.failed)
				{
					switch (code)
					{
					case BONES_NAME: bone.name = in.String(); break;
					case BONES_NUMINFLUENCES: influences = in.U32(); break;
					case BONES_VERTICES:
						bone.vertices.resize(influences);
						for (unsigned int& v : bone.vertices) v = in.U32();
						break;
					case BONES_WEIGHTS:
						bone.weights.resize(influences);
						for (float& w : bone.weights) w = in.F32();
						break;
					case BONES_TRANSLATIONMATRIX: bone.offset = in.Mat(); break;
					default: in.Skip(codeSize); break;
					}
					in.Code(code, codeSize);
				}
				m.bones.push_back(bone);
				in.Code(code, codeSize);
			}
		}

		void ReadTextures(RawMesh& m)
		{
			unsigned int code, codeSize;
			in.Code(code, codeSize);
			for (unsigned int t = 0; t < m.textureCount && !in.failed; t++)
			{
				RawTexture tex;
				tex.stage = t;
				while (code != 0 && !in.failed)
				{
					switch (code)
					{
					case TEXTURE_NAME: tex.name = in.String(); break;
					case TEXTURE_STAGE: tex.stage = in.U32(); break;
					case TEXTURE_BMODE: tex.blendMode = in.U32(); break;
					case TEXTURE_BARG1: in.U32(); break;
					case TEXTURE_BARG2: in.U32(); break;
					case TEXTURE_ADDRU: tex.addressU = in.U32(); break;
					case TEXTURE_ADDRV: in.U32(); break;
					case TEXTURE_MAG: tex.mag = in.U32(); break;
					case TEXTURE_MIN: in.U32(); break;
					case TEXTURE_MIP: tex.mip = in.U32(); break;
					case TEXTURE_TCMODE: tex.texCoordMode = in.U32(); break;
					case TEXTURE_PRIMST: in.U32(); break;
					case TEXTURE_PRIMCN: in.U32(); break;
					default: in.Skip(codeSize); break;
					}
					in.Code(code, codeSize);
				}
				m.textures.push_back(tex);
				in.Code(code, codeSize);
			}
		}

		void ReadMultiMaterials(RawMesh& m)
		{
			unsigned int code, codeSize;
			in.Code(code, codeSize);
			for (unsigned int i = 0; i < m.multiMaterialCount && !in.failed; i++)
			{
				RawMultiMaterial mm;
				while (code != 0 && !in.failed)
				{
					switch (code)
					{
					case MULTIMAT_NAME: mm.name = in.String(); break;
					case MULTIMAT_MATERIAL: mm.material = in.Material(); break;
					case MULTIMAT_START: mm.indexStart = in.U32(); break;
					case MULTIMAT_COUNT: mm.indexCount = in.U32(); break;
					case MULTIMAT_POLY: in.U32(); break;
					default: in.Skip(codeSize); break;
					}
					in.Code(code, codeSize);
				}
				m.multiMaterials.push_back(mm);
				in.Code(code, codeSize);
			}
		}

		DGKMeshPtr ReadMesh()
		{
			unsigned int code, codeSize;
			if (!in.Code(code, codeSize))
				return nullptr;
			RawMesh m;
			do
			{
				switch (code)
				{
				case MESH_FVF: m.fvf = in.U32(); break;
				case MESH_FVFSIZE: m.fvfSize = in.U32(); break;
				case MESH_VERTEXCOUNT: m.vertexCount = in.U32(); break;
				case MESH_INDEXCOUNT: m.indexCount = in.U32(); break;
				case MESH_VERTEXDEC:
				{
					const unsigned char* p = in.Bytes(VERTEX_DECLARATION_BYTES);
					if (p) m.declaration.assign(p, p + VERTEX_DECLARATION_BYTES);
					break;
				}
				case MESH_SUBFRAMES:
				{
					// sub-frame lists (used by some DBPro tools) are read and dropped
					unsigned int count = in.U32();
					for (unsigned int i = 0; i < count && !in.failed; i++)
					{
						DGKObject dummy;
						DBOLoader sub(in, dummy, modelDir);
						sub.ReadFrame(-1);
					}
					break;
				}
				case MESH_VERTEXDATA: m.vertexData = in.Bytes((size_t)m.fvfSize * m.vertexCount); break;
				case MESH_INDEXDATA:
					if (m.indexCount == 0)
						in.Skip(codeSize);
					else
					{
						m.indices.resize(m.indexCount);
						const unsigned char* p = in.Bytes((size_t)m.indexCount * 2);
						if (p) std::memcpy(m.indices.data(), p, (size_t)m.indexCount * 2);
					}
					break;
				case MESH_PRIMTYPE: m.primType = in.U32(); break;
				case MESH_DRAWVERTCOUNT: in.U32(); break;
				case MESH_DRAWPRIMCOUNT: in.U32(); break;
				case MESH_BONECOUNT: m.boneCount = in.U32(); break;
				case MESH_BONESDATA: ReadBones(m); break;
				case MESH_USEMATERIAL: m.usesMaterial = in.Bool(); break;
				case MESH_MATERIAL: m.material = in.Material(); break;
				case MESH_TEXTURECOUNT: m.textureCount = in.U32(); break;
				case MESH_TEXTURES: ReadTextures(m); break;
				case MESH_USEMULTIMAT: m.useMultiMaterial = in.Bool(); break;
				case MESH_MULTIMATCOUNT: m.multiMaterialCount = in.U32(); break;
				case MESH_MULTIMAT: ReadMultiMaterials(m); break;
				case MESH_WIREFRAME: m.wireframe = in.Bool(); break;
				case MESH_LIGHT: m.light = in.Bool(); break;
				case MESH_CULL: m.cull = in.Bool(); break;
				case MESH_FOG: m.fog = in.Bool(); break;
				case MESH_AMBIENT: m.ambient = in.Bool(); break;
				case MESH_TRANSPARENCY: m.transparency = in.Bool(); break;
				case MESH_GHOST: m.ghost = in.Bool(); break;
				case MESH_GHOSTMODE: m.ghostMode = (int)in.U32(); break;
				case MESH_VISIBLE: m.visible = in.Bool(); break;
				case MESH_LINKED: in.Bool(); break;
				case MESH_FXEFFECTNAME: in.String(); break;
				case MESH_ARBITARYVALUE: in.U32(); break;
				case MESH_ZBIASFLAG: in.Bool(); break;
				case MESH_ZBIASSLOPE: in.U32(); break;
				case MESH_ZBIASDEPTH: in.U32(); break;
				case MESH_ZREAD: m.zread = in.Bool(); break;
				case MESH_ZWRITE: m.zwrite = in.Bool(); break;
				case MESH_ALPHATESTVALUE: m.alphaTest = in.U32(); break;
				default: in.Skip(codeSize); break;
				}
			} while (in.Code(code, codeSize));
			return BuildMesh(m);
		}

		DGKTextureStage MakeStage(const std::string& name)
		{
			DGKTextureStage stage;
			stage.name = name;
			stage.modelTexture = LoadModelTexture(modelDir, name, &stage.modelWidth, &stage.modelHeight);
			return stage;
		}

		DGKMeshPtr BuildMesh(const RawMesh& m)
		{
			auto mesh = std::make_shared<DGKMesh>();
			VertexLayout layout = m.fvf != 0 ? LayoutFromFVF(m.fvf) : LayoutFromDeclaration(m.declaration);
			unsigned int count = m.vertexData ? m.vertexCount : 0;
			if (m.fvfSize == 0)
				count = 0;
			auto readFloat = [&](unsigned int v, int offset) {
				float f;
				std::memcpy(&f, m.vertexData + (size_t)v * m.fvfSize + offset, 4);
				return f;
			};
			auto fits = [&](int offset, int bytes) { return offset >= 0 && offset + bytes <= (int)m.fvfSize; };

			mesh->pos.resize(count);
			mesh->normal.resize(count, { 0, 1, 0 });
			mesh->uv.resize(count, { 0, 0 });
			mesh->hasColor = fits(layout.diffuse, 4);
			mesh->hasUV2 = fits(layout.uv1, 8);
			if (mesh->hasColor) mesh->color.resize(count, WHITE);
			if (mesh->hasUV2) mesh->uv2.resize(count, { 0, 0 });
			for (unsigned int v = 0; v < count; v++)
			{
				if (fits(layout.position, 12))
					mesh->pos[v] = { readFloat(v, layout.position), readFloat(v, layout.position + 4), readFloat(v, layout.position + 8) };
				if (fits(layout.normal, 12))
					mesh->normal[v] = { readFloat(v, layout.normal), readFloat(v, layout.normal + 4), readFloat(v, layout.normal + 8) };
				if (fits(layout.uv0, 8))
					mesh->uv[v] = { readFloat(v, layout.uv0), readFloat(v, layout.uv0 + 4) };
				if (mesh->hasUV2)
					mesh->uv2[v] = { readFloat(v, layout.uv1), readFloat(v, layout.uv1 + 4) };
				if (mesh->hasColor)
				{
					const unsigned char* c = m.vertexData + (size_t)v * m.fvfSize + layout.diffuse; // D3DCOLOR: B G R A
					mesh->color[v] = { c[2], c[1], c[0], c[3] };
				}
			}

			// primitives -> triangle list
			std::vector<unsigned int> source;
			if (!m.indices.empty())
				source.assign(m.indices.begin(), m.indices.end());
			else
				for (unsigned int v = 0; v < count; v++)
					source.push_back(v);
			auto valid = [&](unsigned int a, unsigned int b, unsigned int c) {
				return a < count && b < count && c < count;
			};
			if (m.primType == 5) // strip
			{
				for (size_t i = 0; i + 2 < source.size(); i++)
				{
					unsigned int a = source[i], b = source[i + 1], c = source[i + 2];
					if (a == b || b == c || a == c || !valid(a, b, c))
						continue;
					if (i & 1) std::swap(a, b);
					mesh->indices.insert(mesh->indices.end(), { a, b, c });
				}
			}
			else if (m.primType == 6) // fan
			{
				for (size_t i = 1; i + 1 < source.size(); i++)
					if (valid(source[0], source[i], source[i + 1]))
						mesh->indices.insert(mesh->indices.end(), { source[0], source[i], source[i + 1] });
			}
			else
			{
				for (size_t i = 0; i + 2 < source.size(); i += 3)
					if (valid(source[i], source[i + 1], source[i + 2]))
						mesh->indices.insert(mesh->indices.end(), { source[i], source[i + 1], source[i + 2] });
			}
			if (!fits(layout.normal, 12))
				mesh->GenerateNormals();

			// material and textures
			mesh->usesMaterial = m.usesMaterial;
			mesh->material = m.material;
			for (size_t t = 0; t < m.textures.size(); t++)
			{
				const RawTexture& raw = m.textures[t];
				int stageIndex = (int)std::min<size_t>(t, DGK_MAX_STAGES - 1);
				DGKTextureStage stage = MakeStage(raw.name);
				if (raw.blendMode >= STAGE_SELECTARG1 && raw.blendMode <= STAGE_BLENDTEXTUREALPHA)
					stage.blend = (int)raw.blendMode;
				stage.addressMode = (int)raw.addressU;
				stage.filter = raw.mag <= 1 ? 0 : 1;
				stage.mipmaps = raw.mip != 0;
				stage.uvSet = UVSetForMode(stageIndex, (int)raw.texCoordMode, mesh->hasUV2);
				mesh->stages[stageIndex] = stage;
			}
			if (m.useMultiMaterial && !m.multiMaterials.empty())
			{
				for (const RawMultiMaterial& mm : m.multiMaterials)
				{
					DGKSubset subset;
					subset.indexStart = (int)mm.indexStart;
					subset.indexCount = (int)mm.indexCount;
					if (subset.indexStart + subset.indexCount > (int)mesh->indices.size())
						continue;
					subset.material = mm.material;
					subset.texture = MakeStage(mm.name);
					mesh->subsets.push_back(subset);
				}
				mesh->usesMaterial = true;
			}

			// bones
			for (const DGKBone& bone : m.bones)
			{
				DGKBone b = bone;
				b.frame = -1;
				size_t n = std::min(b.vertices.size(), b.weights.size());
				b.vertices.resize(n);
				b.weights.resize(n);
				mesh->bones.push_back(std::move(b));
			}

			// render states
			mesh->wireframe = m.wireframe;
			mesh->light = m.light;
			mesh->cull = m.cull;
			mesh->fog = m.fog;
			mesh->ambient = m.ambient;
			mesh->transparency = m.transparency;
			mesh->ghost = m.ghost;
			mesh->ghostMode = m.ghostMode;
			mesh->visible = m.visible;
			mesh->zread = m.zread;
			mesh->zwrite = m.zwrite;
			mesh->alphaTest = (int)std::min(m.alphaTest, 255u);
			mesh->CalculateBounds();
			mesh->gpuDirty = true;
			return mesh;
		}
	};

	// -----------------------------------------------------------------------
	// writing
	// -----------------------------------------------------------------------
	struct Writer
	{
		std::vector<unsigned char> out;

		void U32(unsigned int v)
		{
			unsigned char b[4];
			std::memcpy(b, &v, 4);
			out.insert(out.end(), b, b + 4);
		}
		void F32(float f)
		{
			unsigned int u;
			std::memcpy(&u, &f, 4);
			U32(u);
		}
		void Byte(bool b) { out.push_back(b ? 1 : 0); }
		void String(const std::string& s)
		{
			U32((unsigned int)s.size());
			out.insert(out.end(), s.begin(), s.end());
		}
		void Vec3(Vector3 v) { F32(v.x); F32(v.y); F32(v.z); }
		void Vec4(Vector4 v) { F32(v.x); F32(v.y); F32(v.z); F32(v.w); }
		void Mat(const Matrix& m)
		{
			float f[16];
			MatrixToD3D(m, f);
			for (float x : f) F32(x);
		}
		void Material(const DGKMaterial& m)
		{
			Vec4(m.diffuse); Vec4(m.ambient); Vec4(m.specular); Vec4(m.emissive); F32(m.power);
		}
		void Code(unsigned int code, unsigned int size) { U32(code); U32(size); }
		size_t Begin(unsigned int code) // a block whose size is patched by End
		{
			U32(code);
			size_t at = out.size();
			U32(0);
			return at;
		}
		void End(size_t at)
		{
			unsigned int size = (unsigned int)(out.size() - at - 4);
			std::memcpy(out.data() + at, &size, 4);
		}
		void CodeU32(unsigned int code, unsigned int v) { Code(code, 4); U32(v); }
		void CodeBool(unsigned int code, bool v) { Code(code, 1); Byte(v); }
	};

	class DBOWriter
	{
	public:
		DBOWriter(Writer& w, const DGKObject& o) : out(w), object(o) {}

		void WriteFrameList(const std::vector<int>& list, size_t at)
		{
			if (at < list.size())
			{
				const DGKFrame& frame = object.frames[list[at]];
				size_t block = out.Begin(FRAME_NAME);
				out.String(frame.name);
				out.End(block);
				out.Code(FRAME_MATRIX, 64);
				out.Mat(frame.original);
				block = out.Begin(FRAME_MESH);
				WriteMesh(frame.mesh.get());
				out.End(block);
				block = out.Begin(FRAME_CHILD);
				WriteFrameList(frame.children, 0);
				out.End(block);
				block = out.Begin(FRAME_SIBLING);
				WriteFrameList(list, at + 1);
				out.End(block);
				out.Code(FRAME_OFFSET, 12); out.Vec3(frame.offset);
				out.Code(FRAME_ROTATION, 12); out.Vec3(frame.rotation);
				out.Code(FRAME_SCALE, 12); out.Vec3(frame.scale);
			}
			out.Code(0, 0);
		}

		void WriteAnimationSet()
		{
			if (!object.animations.empty())
			{
				size_t block = out.Begin(ANIMSET_NAME);
				out.String("");
				out.End(block);
				out.CodeU32(ANIMSET_LENGTH, (unsigned int)object.animationLength);
				block = out.Begin(ANIMSET_DATA);
				WriteAnimation(0);
				out.End(block);
			}
			out.Code(0, 0);
		}

	private:
		Writer& out;
		const DGKObject& object;

		void WriteAnimation(size_t index)
		{
			if (index < object.animations.size())
			{
				const DGKAnimation& anim = object.animations[index];
				std::string name = anim.frameName;
				if (anim.frame >= 0 && anim.frame < (int)object.frames.size())
					name = object.frames[anim.frame].name;
				size_t block = out.Begin(ANIM_NAME);
				out.String(name);
				out.End(block);
				out.CodeU32(ANIM_NUMPOSKEYS, (unsigned int)anim.positionKeys.size());
				if (!anim.positionKeys.empty())
				{
					out.Code(ANIM_POSDATA, (unsigned int)anim.positionKeys.size() * 28);
					for (const auto& k : anim.positionKeys)
					{
						out.U32((unsigned int)std::lround(k.time)); out.Vec3(k.value); out.Vec3({ 0, 0, 0 });
					}
				}
				out.CodeU32(ANIM_NUMROTKEYS, (unsigned int)anim.rotationKeys.size());
				if (!anim.rotationKeys.empty())
				{
					out.Code(ANIM_ROTDATA, (unsigned int)anim.rotationKeys.size() * 20);
					for (const auto& k : anim.rotationKeys)
					{
						out.U32((unsigned int)std::lround(k.time));
						out.Vec4({ k.value.x, k.value.y, k.value.z, k.value.w });
					}
				}
				out.CodeU32(ANIM_NUMSCALEKEYS, (unsigned int)anim.scaleKeys.size());
				if (!anim.scaleKeys.empty())
				{
					out.Code(ANIM_SCALEDATA, (unsigned int)anim.scaleKeys.size() * 28);
					for (const auto& k : anim.scaleKeys)
					{
						out.U32((unsigned int)std::lround(k.time)); out.Vec3(k.value); out.Vec3({ 0, 0, 0 });
					}
				}
				out.CodeU32(ANIM_NUMMATRIXKEYS, (unsigned int)anim.matrixKeys.size());
				if (!anim.matrixKeys.empty())
				{
					out.Code(ANIM_MATRIXDATA, (unsigned int)anim.matrixKeys.size() * 132);
					for (const auto& k : anim.matrixKeys)
					{
						out.U32((unsigned int)std::lround(k.time)); out.Mat(k.value); out.Mat(MatrixIdentity());
					}
				}
				if (index + 1 < object.animations.size())
				{
					size_t next = out.Begin(ANIM_NEXT);
					WriteAnimation(index + 1);
					out.End(next);
				}
			}
			out.Code(0, 0);
		}

		void WriteTexture(const DGKTextureStage& stage, unsigned int stageIndex, unsigned int blend)
		{
			size_t block = out.Begin(TEXTURE_NAME);
			out.String(stage.name);
			out.End(block);
			out.CodeU32(TEXTURE_STAGE, stageIndex);
			out.CodeU32(TEXTURE_BMODE, blend);
			out.CodeU32(TEXTURE_BARG1, 2);  // D3DTA_TEXTURE
			out.CodeU32(TEXTURE_BARG2, stageIndex == 0 ? 0u : 1u); // D3DTA_DIFFUSE / D3DTA_CURRENT
			out.CodeU32(TEXTURE_ADDRU, stage.addressMode == 0 ? 1u : (unsigned int)stage.addressMode);
			out.CodeU32(TEXTURE_ADDRV, stage.addressMode == 0 ? 1u : (unsigned int)stage.addressMode);
			out.CodeU32(TEXTURE_MAG, stage.filter == 0 ? 1u : 2u);
			out.CodeU32(TEXTURE_MIN, stage.filter == 0 ? 1u : 2u);
			out.CodeU32(TEXTURE_MIP, stage.mipmaps ? 2u : 0u);
			out.CodeU32(TEXTURE_TCMODE, 0);
			out.CodeU32(TEXTURE_PRIMST, 0);
			out.CodeU32(TEXTURE_PRIMCN, 0);
			out.Code(0, 0);
		}

		void WriteMesh(const DGKMesh* mesh)
		{
			if (mesh)
			{
				const std::vector<Vector3>& pos = mesh->basePos.empty() ? mesh->pos : mesh->basePos;
				const std::vector<Vector3>& nrm = mesh->baseNormal.empty() ? mesh->normal : mesh->baseNormal;
				size_t vertexCount = pos.size();
				bool indexed = vertexCount <= 65535;
				std::vector<unsigned int> order; // vertices written (expanded when the indices do not fit in 16 bits)
				if (indexed)
					for (size_t v = 0; v < vertexCount; v++) order.push_back((unsigned int)v);
				else
					order = mesh->indices;

				unsigned int fvf = FVF_XYZ | FVF_NORMAL | (mesh->hasColor ? FVF_DIFFUSE : 0u) | ((mesh->hasUV2 ? 2u : 1u) << 8);
				unsigned int fvfSize = 12 + 12 + (mesh->hasColor ? 4 : 0) + (mesh->hasUV2 ? 16 : 8);
				out.CodeU32(MESH_FVF, fvf);
				out.CodeU32(MESH_FVFSIZE, fvfSize);
				out.CodeU32(MESH_VERTEXCOUNT, (unsigned int)order.size());
				out.CodeU32(MESH_INDEXCOUNT, indexed ? (unsigned int)mesh->indices.size() : 0u);
				out.CodeU32(MESH_SUBFRAMES, 0);
				out.Code(MESH_VERTEXDATA, fvfSize * (unsigned int)order.size());
				for (unsigned int v : order)
				{
					out.Vec3(v < pos.size() ? pos[v] : Vector3{ 0, 0, 0 });
					out.Vec3(v < nrm.size() ? nrm[v] : Vector3{ 0, 1, 0 });
					if (mesh->hasColor)
					{
						Color c = v < mesh->color.size() ? mesh->color[v] : WHITE;
						out.out.insert(out.out.end(), { c.b, c.g, c.r, c.a });
					}
					Vector2 uv = v < mesh->uv.size() ? mesh->uv[v] : Vector2{ 0, 0 };
					out.F32(uv.x); out.F32(uv.y);
					if (mesh->hasUV2)
					{
						Vector2 uv2 = v < mesh->uv2.size() ? mesh->uv2[v] : Vector2{ 0, 0 };
						out.F32(uv2.x); out.F32(uv2.y);
					}
				}
				if (indexed && !mesh->indices.empty())
				{
					out.Code(MESH_INDEXDATA, (unsigned int)mesh->indices.size() * 2);
					for (unsigned int i : mesh->indices)
					{
						unsigned short s = (unsigned short)i;
						out.out.insert(out.out.end(), { (unsigned char)(s & 0xFF), (unsigned char)(s >> 8) });
					}
				}
				out.CodeU32(MESH_PRIMTYPE, 4);
				out.CodeU32(MESH_DRAWVERTCOUNT, (unsigned int)order.size());
				out.CodeU32(MESH_DRAWPRIMCOUNT, (unsigned int)mesh->indices.size() / 3);

				out.CodeU32(MESH_BONECOUNT, (unsigned int)mesh->bones.size());
				size_t block = out.Begin(MESH_BONESDATA);
				for (const DGKBone& bone : mesh->bones)
				{
					std::string name = bone.name;
					if (bone.frame >= 0 && bone.frame < (int)object.frames.size())
						name = object.frames[bone.frame].name;
					size_t nameBlock = out.Begin(BONES_NAME);
					out.String(name);
					out.End(nameBlock);
					size_t n = std::min(bone.vertices.size(), bone.weights.size());
					out.CodeU32(BONES_NUMINFLUENCES, (unsigned int)n);
					if (n > 0)
					{
						out.Code(BONES_VERTICES, (unsigned int)n * 4);
						for (size_t i = 0; i < n; i++) out.U32(bone.vertices[i]);
						out.Code(BONES_WEIGHTS, (unsigned int)n * 4);
						for (size_t i = 0; i < n; i++) out.F32(bone.weights[i]);
					}
					out.Code(BONES_TRANSLATIONMATRIX, 64);
					out.Mat(bone.offset);
					out.Code(0, 0);
				}
				out.Code(0, 0);
				out.End(block);

				out.CodeBool(MESH_USEMATERIAL, mesh->usesMaterial);
				out.Code(MESH_MATERIAL, MATERIAL_BYTES);
				out.Material(mesh->material);

				std::vector<int> stages;
				for (int s = 0; s < DGK_MAX_STAGES; s++)
					if (!mesh->stages[s].name.empty() || (s == 0 && mesh->stages[s].HasTexture()))
						stages.push_back(s);
				while (!stages.empty() && stages.back() != (int)stages.size() - 1)
					stages.pop_back(); // DBPro stores the stages in order without gaps
				out.CodeU32(MESH_TEXTURECOUNT, (unsigned int)stages.size());
				block = out.Begin(MESH_TEXTURES);
				for (int s : stages)
					WriteTexture(mesh->stages[s], (unsigned int)s, (unsigned int)mesh->stages[s].blend);
				out.Code(0, 0);
				out.End(block);

				out.CodeBool(MESH_USEMULTIMAT, !mesh->subsets.empty());
				out.CodeU32(MESH_MULTIMATCOUNT, (unsigned int)mesh->subsets.size());
				block = out.Begin(MESH_MULTIMAT);
				for (const DGKSubset& subset : mesh->subsets)
				{
					size_t nameBlock = out.Begin(MULTIMAT_NAME);
					out.String(subset.texture.name);
					out.End(nameBlock);
					out.Code(MULTIMAT_MATERIAL, MATERIAL_BYTES);
					out.Material(subset.material);
					out.CodeU32(MULTIMAT_START, (unsigned int)subset.indexStart);
					out.CodeU32(MULTIMAT_COUNT, (unsigned int)subset.indexCount);
					out.CodeU32(MULTIMAT_POLY, (unsigned int)subset.indexCount / 3);
					out.Code(0, 0);
				}
				out.Code(0, 0);
				out.End(block);

				out.CodeBool(MESH_WIREFRAME, mesh->wireframe);
				out.CodeBool(MESH_LIGHT, mesh->light);
				out.CodeBool(MESH_CULL, mesh->cull);
				out.CodeBool(MESH_FOG, mesh->fog);
				out.CodeBool(MESH_AMBIENT, mesh->ambient);
				out.CodeBool(MESH_TRANSPARENCY, mesh->transparency);
				out.CodeBool(MESH_GHOST, mesh->ghost);
				out.CodeU32(MESH_GHOSTMODE, (unsigned int)mesh->ghostMode);
				out.CodeBool(MESH_VISIBLE, mesh->visible);
				out.CodeBool(MESH_LINKED, false);
				out.CodeU32(MESH_ARBITARYVALUE, 0);
				out.CodeBool(MESH_ZBIASFLAG, false);
				out.CodeU32(MESH_ZBIASSLOPE, 0);
				out.CodeU32(MESH_ZBIASDEPTH, 0);
				out.CodeBool(MESH_ZREAD, mesh->zread);
				out.CodeBool(MESH_ZWRITE, mesh->zwrite);
				out.CodeU32(MESH_ALPHATESTVALUE, (unsigned int)mesh->alphaTest);
			}
			out.Code(0, 0);
		}
	};
}

bool LoadDBOFile(const std::string& fileName, DGKObject& object)
{
	std::ifstream file(fileName, std::ios::binary);
	if (!file)
		return false;
	std::vector<unsigned char> data((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
	Reader in{ data.data(), data.size() };
	std::string magic = in.String();
	for (char& c : magic)
		c = (char)toupper((unsigned char)c);
	if (in.failed || magic != "MAGICDBO")
	{
		std::cerr << "DarkGameKit: '" << fileName << "' is not a DBO file\n";
		return false;
	}
	in.U32(); // version
	in.U32();
	in.U32();

	object.frames.clear();
	object.animations.clear();
	DBOLoader loader(in, object, std::filesystem::path(fileName).parent_path().string());
	unsigned int code, codeSize;
	in.Code(code, codeSize);           // ROOT_FRAME
	loader.ReadFrame(-1);
	if (!in.failed && in.at < in.size)
	{
		in.Code(code, codeSize);       // ROOT_ANIMATIONSET
		loader.ReadAnimationSet();
	}
	// custom data (OBJECT_CUSTOMDATA) is not used

	if (in.failed)
		std::cerr << "DarkGameKit: '" << fileName << "' is truncated or damaged\n";
	if (object.frames.empty())
		object.frames.push_back(DGKFrame());
	for (DGKFrame& frame : object.frames)
		frame.UpdateUserMatrix();
	return true;
}

bool SaveDBOFile(const std::string& fileName, const DGKObject& object)
{
	Writer out;
	out.String("MAGICDBO");
	out.U32(DBO_VERSION);
	out.U32(0);
	out.U32(0);

	DBOWriter writer(out, object);
	std::vector<int> roots;
	for (size_t i = 0; i < object.frames.size(); i++)
		if (object.frames[i].parent < 0)
			roots.push_back((int)i);
	size_t block = out.Begin(ROOT_FRAME);
	writer.WriteFrameList(roots, 0);
	out.End(block);
	block = out.Begin(ROOT_ANIMATIONSET);
	writer.WriteAnimationSet();
	out.End(block);
	out.Code(0, 0);

	std::ofstream file(fileName, std::ios::binary | std::ios::trunc);
	if (!file)
		return false;
	file.write((const char*)out.out.data(), (std::streamsize)out.out.size());
	return (bool)file;
}
