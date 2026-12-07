// 3D Studio .3ds model loader: a port of DarkBASIC Pro's Conv3DS converter (Conv3DS.cpp).
// Like DBPro, the file is turned into DirectX .x text and that text goes through the .x loader,
// so limbs, materials, normals and keyframe animation come out the way DBPro builds them:
// Y and Z swapped, faces reversed, flat normals per face corner, V flipped, one limb per mesh.
// The chunk walk keeps Conv3DS's way of reading too: some chunk lists step over ids they do not
// know two bytes at a time instead of skipping them.
#include "DGK3D.h"

#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

namespace
{
	enum : unsigned int
	{
		INT_PERCENTAGE = 0x0030,
		FLOAT_PERCENTAGE = 0x0031,
		COL_RGB = 0x0010,
		COL_TRU = 0x0011,

		MAIN3DS = 0x4D4D,
		EDIT3DS = 0x3D3D,
		KEYF3DS = 0xB000,

		EDIT_MATERIAL = 0xAFFF,
		EDIT_VIEW1 = 0x7001,
		EDIT_BACKGR = 0x1200,
		EDIT_AMBIENT = 0x2100,
		EDIT_OBJECT = 0x4000,

		MAT_NAME01 = 0xA000,
		MAT_DIFFUSE = 0xA020,
		MAT_SPECULAR = 0xA030,
		MAT_SHININESS = 0xA040,
		MAT_TEXMAP = 0xA200,
		MAT_MAPNAME = 0xA300,

		OBJ_TRIMESH = 0x4100,
		OBJ_LIGHT = 0x4600,
		OBJ_CAMERA = 0x4700,
		OBJ_UNKNWN01 = 0x4010,
		OBJ_UNKNWN02 = 0x4012,
		OBJ_FRAMES = 0xB000,

		TRI_VERTEXL = 0x4110,
		TRI_FACEL1 = 0x4120,
		TRI_MATGROUP = 0x4130,
		TRI_TEXVERTS = 0x4140,
		TRI_SMOOTH = 0x4150,
		TRI_TRANSL = 0x4160,

		FRM_OBJECT_NODE_TAG = 0xB002,
		FRM_KFSEG = 0xB008,
		FRM_KFCURTIME = 0xB009,
		FRM_KFHDR = 0xB00A,

		KEYF_OBJDES = 0xB002,
		KEYF_FRAMES = 0xB008,
		OBJDES_NAH = 0xB010,
		OBJDES_DUMMY = 0xB011,
		OBJDES_PIVOT = 0xB013,
		OBJDES_POSTAG = 0xB020,
		OBJDES_ROTTAG = 0xB021,
		OBJDES_SCLTAG = 0xB022,
		NODE_ID = 0xB030,
	};

	// the editor chunks Conv3DS skips whole (others in the editor list are stepped over)
	const unsigned int editSkipped[] = { 0x1100, 0x1201, 0x1300, 0x1400, 0x1420, 0x1450, 0x1500,
	                                     0x2200, 0x2201, 0x2210, 0x2300, 0x2302, 0x3000 };

	// D3D row-major matrix, rows times columns, as D3DMath uses it
	struct Mat4
	{
		float m[4][4];
	};

	Mat4 Identity()
	{
		Mat4 r = {};
		for (int i = 0; i < 4; i++)
			r.m[i][i] = 1.0f;
		return r;
	}

	// D3DMath_MatrixMultiply: q = a * b
	Mat4 Multiply(const Mat4& a, const Mat4& b)
	{
		Mat4 q = {};
		for (int i = 0; i < 4; i++)
			for (int j = 0; j < 4; j++)
				for (int k = 0; k < 4; k++)
					q.m[i][j] += a.m[i][k] * b.m[k][j];
		return q;
	}

	// D3DMath_MatrixInvert: only for matrices with 0 0 0 1 in the fourth column
	Mat4 Invert(const Mat4& a)
	{
		if (std::fabs(a.m[3][3] - 1.0f) > .001f || std::fabs(a.m[0][3]) > .001f || std::fabs(a.m[1][3]) > .001f || std::fabs(a.m[2][3]) > .001f)
			return Identity();
		float detInv = 1.0f / (a.m[0][0] * (a.m[1][1] * a.m[2][2] - a.m[1][2] * a.m[2][1]) -
		                       a.m[0][1] * (a.m[1][0] * a.m[2][2] - a.m[1][2] * a.m[2][0]) +
		                       a.m[0][2] * (a.m[1][0] * a.m[2][1] - a.m[1][1] * a.m[2][0]));
		Mat4 q = {};
		q.m[0][0] = detInv * (a.m[1][1] * a.m[2][2] - a.m[1][2] * a.m[2][1]);
		q.m[0][1] = -detInv * (a.m[0][1] * a.m[2][2] - a.m[0][2] * a.m[2][1]);
		q.m[0][2] = detInv * (a.m[0][1] * a.m[1][2] - a.m[0][2] * a.m[1][1]);
		q.m[1][0] = -detInv * (a.m[1][0] * a.m[2][2] - a.m[1][2] * a.m[2][0]);
		q.m[1][1] = detInv * (a.m[0][0] * a.m[2][2] - a.m[0][2] * a.m[2][0]);
		q.m[1][2] = -detInv * (a.m[0][0] * a.m[1][2] - a.m[0][2] * a.m[1][0]);
		q.m[2][0] = detInv * (a.m[1][0] * a.m[2][1] - a.m[1][1] * a.m[2][0]);
		q.m[2][1] = -detInv * (a.m[0][0] * a.m[2][1] - a.m[0][1] * a.m[2][0]);
		q.m[2][2] = detInv * (a.m[0][0] * a.m[1][1] - a.m[0][1] * a.m[1][0]);
		q.m[3][0] = -(a.m[3][0] * q.m[0][0] + a.m[3][1] * q.m[1][0] + a.m[3][2] * q.m[2][0]);
		q.m[3][1] = -(a.m[3][0] * q.m[0][1] + a.m[3][1] * q.m[1][1] + a.m[3][2] * q.m[2][1]);
		q.m[3][2] = -(a.m[3][0] * q.m[0][2] + a.m[3][1] * q.m[1][2] + a.m[3][2] * q.m[2][2]);
		q.m[3][3] = 1.0f;
		return q;
	}

	struct Quat
	{
		float x, y, z, w;
	};

	// D3DXQuaternionRotationAxis (the axis is normalized; a zero axis stays zero)
	Quat RotationAxis(float ax, float ay, float az, float angle)
	{
		float len = std::sqrt(ax * ax + ay * ay + az * az);
		if (len > 0.0f)
			ax /= len, ay /= len, az /= len;
		else
			ax = ay = az = 0.0f;
		float s = std::sin(angle / 2.0f);
		return { ax * s, ay * s, az * s, std::cos(angle / 2.0f) };
	}

	// D3DXQuaternionMultiply: the rotation a followed by b
	Quat QuatMultiply(const Quat& a, const Quat& b)
	{
		return { b.w * a.x + b.x * a.w + b.y * a.z - b.z * a.y,
		         b.w * a.y - b.x * a.z + b.y * a.w + b.z * a.x,
		         b.w * a.z + b.x * a.y - b.y * a.x + b.z * a.w,
		         b.w * a.w - b.x * a.x - b.y * a.y - b.z * a.z };
	}

	struct AnimKey
	{
		int frame;
		float s, x, y, z;
	};

	struct AnimData
	{
		std::string name;
		std::vector<AnimKey> pos, rot, scl;
	};

	class Converter
	{
	public:
		explicit Converter(const std::vector<unsigned char>& bytes) : data(bytes) {}

		// returns the .x text, or an empty string when the file is not a 3DS file
		std::string Convert()
		{
			if (data.size() < 6 || (data[0] | (data[1] << 8)) != MAIN3DS)
				return std::string();

			// the first pass gathers the keyframer hierarchy and pivots
			pos = 0;
			hierarchyIndex = 0;
			findHierarchy = true;
			ReadPrimary();

			// the second pass writes the .x text
			out = "xof 0302txt 0032\nHeader {\n1;\n0;\n1;\n}\n";
			animations.clear();
			pos = 0;
			hierarchyIndex = -1;
			frameDepth = 0;
			frameMatrix = Identity();
			frameMatrixStore = Identity();
			findHierarchy = false;
			ReadPrimary();
			WriteAnimations();
			return out;
		}

	private:
		static const int HierarchySize = 5000;

		const std::vector<unsigned char>& data;
		size_t pos = 0;
		std::string out;
		std::string tempName;
		float colorR = 0, colorG = 0, colorB = 0;
		float float1 = 0;

		// hierarchy
		bool findHierarchy = false;
		std::vector<short> hierarchyList = std::vector<short>(HierarchySize, 0);
		std::vector<Vector3> hierarchyPivots = std::vector<Vector3>(HierarchySize, Vector3{ 0, 0, 0 });
		int hierarchyIndex = 0;
		std::vector<int> hierarchyFrameList = std::vector<int>(HierarchySize, 0);
		std::vector<Mat4> hierarchyFrameMatrices = std::vector<Mat4>(HierarchySize, Identity());
		int frameDepth = 0;
		Mat4 frameMatrix = Identity();
		Mat4 frameMatrixStore = Identity();
		Mat4 trans = Identity();

		// the mesh being read
		bool hasVertices = false, hasFaces = false, hasNormals = false, hasUVs = false;
		unsigned int vertexNum = 0, faceNum = 0, normalNum = 0;
		std::vector<float> vertices, normals, uvs;
		std::vector<unsigned int> faces, normalFaces;
		bool hasMaterialPerFace = false;
		std::vector<unsigned short> materialPerFace;
		std::vector<std::string> materialNames;

		std::vector<AnimData> animations;

		// -------------------------------------------------------------------
		// reading
		// -------------------------------------------------------------------
		unsigned char ReadChar()
		{
			unsigned char c = pos < data.size() ? data[pos] : 0;
			pos++;
			return c;
		}

		unsigned int ReadInt()
		{
			unsigned int a = ReadChar();
			unsigned int b = ReadChar();
			return a | (b << 8);
		}

		unsigned int ReadLong()
		{
			unsigned int a = ReadInt();
			unsigned int b = ReadInt();
			return a | (b << 16);
		}

		float ReadFloat()
		{
			unsigned int bits = ReadLong();
			float f;
			std::memcpy(&f, &bits, 4);
			return f;
		}

		static size_t Index(int i) { return i >= 0 && i < HierarchySize ? (size_t)i : 0; }

		struct Chunk
		{
			size_t start;
			unsigned int length;
		};

		// the chunk whose id was just read
		Chunk Begin()
		{
			Chunk c;
			c.start = pos - 2;
			c.length = ReadLong();
			return c;
		}

		unsigned int End(const Chunk& c)
		{
			pos = c.start + c.length;
			return c.length;
		}

		unsigned int Skip()
		{
			return End(Begin());
		}

		// Conv3DS's sub-chunk loop: counts each sub-chunk's length plus two and stops once the
		// count reaches the chunk's length; read(id) returns 0 for an id stepped over
		template <class F>
		void Loop(const Chunk& c, F read)
		{
			unsigned long long counted = 6;
			for (;;)
			{
				unsigned int id = ReadInt();
				counted += read(id);
				counted += 2;
				if (counted >= c.length || pos >= data.size())
					break;
			}
		}

		// object names stop at 11 characters (ReadName); other names are as long as they are
		int ReadName(bool limited)
		{
			tempName = "Default name";
			unsigned char letter = ReadChar();
			if (letter == 0)
				return -1;
			std::string name;
			name += (char)(letter == ' ' ? '_' : letter);
			unsigned int count = 1;
			do
			{
				letter = ReadChar();
				if (letter == ' ')
					letter = '_';
				name += (char)letter;
				count++;
			} while (letter != 0 && (!limited || count < 12));
			name.resize(count - 1);
			tempName = name;
			return 0;
		}

		void ReadPrimary()
		{
			pos = 0;
			if (ReadInt() != MAIN3DS)
				return;
			ReadMain();
		}

		unsigned int ReadMain()
		{
			Chunk c = Begin();
			Loop(c, [&](unsigned int id) -> unsigned int {
				if (id == KEYF3DS)
					return ReadKeyf();
				if (id == EDIT3DS)
					return ReadEdit();
				return 0;
			});
			return End(c);
		}

		unsigned int ReadEdit()
		{
			Chunk c = Begin();
			Loop(c, [&](unsigned int id) -> unsigned int {
				for (unsigned int skipped : editSkipped)
					if (id == skipped)
						return Skip();
				switch (id)
				{
				case EDIT_MATERIAL: return ReadMaterial();
				case EDIT_VIEW1:
				case EDIT_BACKGR:
				case EDIT_AMBIENT: return Skip();
				case EDIT_OBJECT: return ReadObject();
				default: return 0;
				}
			});
			// all objects read: close the frames still open
			if (!findHierarchy)
				while (frameDepth > 0)
				{
					out += "}\n";
					frameDepth--;
				}
			return End(c);
		}

		// -------------------------------------------------------------------
		// materials
		// -------------------------------------------------------------------
		unsigned int ReadColour()
		{
			Chunk c = Begin();
			Loop(c, [&](unsigned int id) -> unsigned int {
				if (id == COL_RGB)
				{
					Chunk rgb = Begin();
					colorR = ReadFloat();
					colorG = ReadFloat();
					colorB = ReadFloat();
					return End(rgb);
				}
				if (id == COL_TRU)
				{
					Chunk tru = Begin();
					colorR = ReadChar() / 255.0f;
					colorG = ReadChar() / 255.0f;
					colorB = ReadChar() / 255.0f;
					return End(tru);
				}
				return 0;
			});
			return End(c);
		}

		unsigned int ReadPercentageValue(unsigned int id)
		{
			Chunk c = Begin();
			if (id == INT_PERCENTAGE)
				float1 = (float)ReadInt();
			else
				float1 = ReadFloat();
			return End(c);
		}

		unsigned int ReadPercentage()
		{
			Chunk c = Begin();
			Loop(c, [&](unsigned int id) -> unsigned int {
				if (id == INT_PERCENTAGE || id == FLOAT_PERCENTAGE)
					return ReadPercentageValue(id);
				return 0;
			});
			return End(c);
		}

		unsigned int ReadTexMap()
		{
			Chunk c = Begin();
			Loop(c, [&](unsigned int id) -> unsigned int {
				if (id == INT_PERCENTAGE || id == FLOAT_PERCENTAGE)
					return ReadPercentageValue(id);
				if (id == MAT_MAPNAME)
				{
					Chunk name = Begin();
					ReadName(false);
					return End(name);
				}
				return Skip();
			});
			return End(c);
		}

		// .x names may not hold '#', '-' or digits
		static std::string MaterialName(std::string name)
		{
			for (char& ch : name)
			{
				if (ch == '#' || ch == '-')
					ch = '_';
				if (ch >= '0' && ch <= '9')
					ch = (char)('a' + (ch - '0'));
			}
			return name;
		}

		unsigned int ReadMaterial()
		{
			Chunk c = Begin();
			std::string name, textureName;
			float diffuse[3] = { 0, 0, 0 }, specular[3] = { 0, 0, 0 };
			float power = 0;
			Loop(c, [&](unsigned int id) -> unsigned int {
				unsigned int length;
				switch (id)
				{
				case MAT_NAME01:
				{
					Chunk n = Begin();
					ReadName(false);
					length = End(n);
					name = tempName;
					return length;
				}
				case MAT_DIFFUSE:
					length = ReadColour();
					diffuse[0] = colorR, diffuse[1] = colorG, diffuse[2] = colorB;
					return length;
				case MAT_SHININESS:
					length = ReadPercentage();
					power = float1;
					return length;
				case MAT_SPECULAR:
					length = ReadColour();
					specular[0] = colorR, specular[1] = colorG, specular[2] = colorB;
					return length;
				case MAT_TEXMAP:
					length = ReadTexMap();
					textureName = tempName;
					return length;
				default:
					return Skip();
				}
			});
			if (textureName.size() > 255)
				textureName.resize(255);
			char line[256];
			out += "Material " + MaterialName(name) + " {\n";
			std::snprintf(line, sizeof(line), "%f,%f,%f,%f;;\n%f;\n%f,%f,%f;;\n%f,%f,%f;;\n",
			              diffuse[0], diffuse[1], diffuse[2], 1.0f, power, specular[0], specular[1], specular[2], 0.0f, 0.0f, 0.0f);
			out += line;
			out += "TextureFilename {\n\"" + textureName + "\";\n}\n}\n";
			return End(c);
		}

		// -------------------------------------------------------------------
		// objects
		// -------------------------------------------------------------------
		unsigned int ReadObject()
		{
			Chunk c = Begin();
			ReadName(true);
			bool started = false;
			auto start = [&]() {
				if (started)
					return;
				started = true;
				out += "Frame " + tempName + " {\n";
				if (!findHierarchy)
				{
					frameMatrix = frameMatrixStore;
					hierarchyFrameList[Index(1 + hierarchyIndex)] = frameDepth;
					hierarchyFrameMatrices[Index(frameDepth)] = frameMatrix;
				}
			};
			Loop(c, [&](unsigned int id) -> unsigned int {
				switch (id)
				{
				case OBJ_UNKNWN01:
				case OBJ_UNKNWN02: start(); return Skip();
				case OBJ_TRIMESH: start(); return ReadTriMesh();
				case OBJ_FRAMES: start(); return ReadFrames();
				default: return Skip(); // lights and cameras make no frame
				}
			});
			if (started)
			{
				if (!findHierarchy)
				{
					frameDepth++;
					hierarchyIndex++;
					int lastPosition = hierarchyIndex >= 0 ? hierarchyList[Index(hierarchyIndex)] : -1;
					int nextPosition = hierarchyList[Index(1 + hierarchyIndex)];
					if (nextPosition <= lastPosition)
					{
						// the next object goes back up the tree
						int returnToLevel = hierarchyFrameList[Index(1 + nextPosition)];
						while (frameDepth > returnToLevel && frameDepth > 0)
						{
							out += "}\n";
							frameDepth--;
						}
						frameMatrixStore = hierarchyFrameMatrices[Index(frameDepth)];
					}
				}
				else
					out += "}\n";
			}
			return End(c);
		}

		unsigned int ReadFrames()
		{
			Chunk c = Begin();
			Loop(c, [&](unsigned int id) -> unsigned int {
				switch (id)
				{
				case FRM_KFHDR:
				case FRM_KFCURTIME:
				case FRM_OBJECT_NODE_TAG: return Skip();
				case FRM_KFSEG: return ReadFrames();
				default: return 0;
				}
			});
			return End(c);
		}

		unsigned int ReadVertices()
		{
			Chunk c = Begin();
			vertexNum = ReadInt();
			vertices.assign((size_t)vertexNum * 3, 0.0f);
			for (unsigned int i = 0; i < vertexNum; i++)
			{
				float x = ReadFloat(), y = ReadFloat(), z = ReadFloat();
				vertices[i * 3] = x;
				vertices[i * 3 + 1] = z; // Y and Z swap from 3DS to .x
				vertices[i * 3 + 2] = y;
			}
			hasVertices = true;
			return End(c);
		}

		unsigned int ReadTextureVertices()
		{
			Chunk c = Begin();
			unsigned int count = ReadInt();
			uvs.assign((size_t)count * 2, 0.0f);
			for (unsigned int i = 0; i < count * 2; i++)
				uvs[i] = ReadFloat();
			hasUVs = true;
			return End(c);
		}

		unsigned int ReadTranslation()
		{
			Chunk c = Begin();
			for (int j = 0; j < 4; j++)
				for (int i = 0; i < 3; i++)
					trans.m[j][i] = ReadFloat();
			// Y and Z swap on both axes
			for (int j = 0; j < 4; j++)
				std::swap(trans.m[j][1], trans.m[j][2]);
			for (int i = 0; i < 3; i++)
				std::swap(trans.m[1][i], trans.m[2][i]);
			trans.m[0][3] = trans.m[1][3] = trans.m[2][3] = 0.0f;
			trans.m[3][3] = 1.0f;
			return End(c);
		}

		unsigned int ReadMatGroup()
		{
			Chunk c = Begin();
			std::string name;
			unsigned char letter = ReadChar();
			while (letter != 0)
			{
				name += (char)(letter == ' ' ? '_' : letter);
				letter = ReadChar();
			}
			tempName = name;
			short faceCount = (short)ReadInt();
			if (faceNum > 0 && faceCount > 0 && !findHierarchy)
			{
				if (!hasMaterialPerFace)
				{
					hasMaterialPerFace = true;
					materialPerFace.assign(faceNum, 0);
					materialNames.clear();
				}
				materialNames.push_back(tempName);
				for (int i = 0; i < faceCount; i++)
				{
					unsigned int face = ReadInt();
					if (face < materialPerFace.size())
						materialPerFace[face] = (unsigned short)(materialNames.size() - 1);
				}
			}
			return End(c);
		}

		// one flat normal for each face corner
		void ComputeVertexNormals()
		{
			if (faceNum == 0)
				return;
			normals.assign((size_t)faceNum * 9, 0.0f);
			normalFaces.assign((size_t)faceNum * 3, 0);
			normalNum = 0;
			auto vertex = [&](unsigned int index, int axis) {
				size_t at = (size_t)index * 3 + axis;
				return at < vertices.size() ? vertices[at] : 0.0f;
			};
			for (unsigned int f = 0; f < faceNum; f++)
				for (int corner = 0; corner < 3; corner++)
				{
					unsigned int i0 = faces[f * 3 + corner];
					unsigned int i1 = faces[f * 3 + (corner + 1) % 3];
					unsigned int i2 = faces[f * 3 + (corner + 2) % 3];
					float x0 = vertex(i0, 0), y0 = vertex(i0, 1), z0 = vertex(i0, 2);
					float x1 = vertex(i1, 0), y1 = vertex(i1, 1), z1 = vertex(i1, 2);
					float x2 = vertex(i2, 0), y2 = vertex(i2, 1), z2 = vertex(i2, 2);
					float xc = (y1 - y0) * (z2 - z0) - (z1 - z0) * (y2 - y0);
					float yc = (z1 - z0) * (x2 - x0) - (x1 - x0) * (z2 - z0);
					float zc = (x1 - x0) * (y2 - y0) - (y1 - y0) * (x2 - x0);
					float norm = std::sqrt(xc * xc + yc * yc + zc * zc);
					if (norm == 0.0f)
						xc = yc = zc = (float)(1.0 / std::sqrt(3.0));
					else
						xc /= norm, yc /= norm, zc /= norm;
					normals[normalNum * 3] = xc;
					normals[normalNum * 3 + 1] = yc;
					normals[normalNum * 3 + 2] = zc;
					normalFaces[f * 3 + corner] = normalNum;
					normalNum++;
				}
			hasNormals = true;
		}

		unsigned int ReadFaces()
		{
			Chunk c = Begin();
			faceNum = ReadInt();
			faces.assign((size_t)faceNum * 3, 0);
			for (unsigned int i = 0; i < faceNum; i++)
			{
				unsigned int a = ReadInt(), b = ReadInt(), d = ReadInt();
				ReadInt(); // edge flags
				faces[i * 3] = a;
				faces[i * 3 + 1] = d; // the winding reverses from 3DS to .x
				faces[i * 3 + 2] = b;
			}
			hasFaces = true;
			Loop(c, [&](unsigned int id) -> unsigned int {
				if (id == TRI_MATGROUP)
					return ReadMatGroup();
				return Skip(); // smoothing groups are not used
			});
			ComputeVertexNormals();
			return End(c);
		}

		unsigned int ReadTriMesh()
		{
			Chunk c = Begin();
			std::string meshName = tempName;
			std::string materialNameUsed;
			bool matrixFound = false;

			hasVertices = hasFaces = hasNormals = hasUVs = false;
			vertexNum = faceNum = normalNum = 0;
			vertices.clear();
			faces.clear();
			normals.clear();
			normalFaces.clear();
			uvs.clear();
			hasMaterialPerFace = false;
			materialPerFace.clear();
			materialNames.clear();
			trans = Identity();

			Loop(c, [&](unsigned int id) -> unsigned int {
				switch (id)
				{
				case TRI_VERTEXL: return ReadVertices();
				case TRI_TEXVERTS: return ReadTextureVertices();
				case TRI_TRANSL:
					matrixFound = true;
					return ReadTranslation();
				case TRI_FACEL1:
				{
					// the last material group's name tells whether the mesh has materials
					std::string stored = tempName;
					tempName.clear();
					unsigned int length = ReadFaces();
					materialNameUsed = tempName;
					tempName = stored;
					return length;
				}
				default: return Skip();
				}
			});

			if (!findHierarchy)
			{
				// vertices into the mesh's local space (less the pivot), the frame matrix relative to the last frame
				Mat4 absolute = trans;
				Mat4 local = Invert(absolute);
				const Vector3& pivot = hierarchyPivots[Index(1 + hierarchyIndex)];
				local.m[3][0] -= pivot.x;
				local.m[3][1] -= pivot.y;
				local.m[3][2] -= pivot.z;
				for (unsigned int i = 0; i < vertexNum; i++)
				{
					float x = vertices[i * 3], y = vertices[i * 3 + 1], z = vertices[i * 3 + 2];
					float tx = x * local.m[0][0] + y * local.m[1][0] + z * local.m[2][0] + local.m[3][0];
					float ty = x * local.m[0][1] + y * local.m[1][1] + z * local.m[2][1] + local.m[3][1];
					float tz = x * local.m[0][2] + y * local.m[1][2] + z * local.m[2][2] + local.m[3][2];
					float tw = x * local.m[0][3] + y * local.m[1][3] + z * local.m[2][3] + local.m[3][3];
					if (std::fabs(tw) < 1.0e-5f)
						continue;
					vertices[i * 3] = tx / tw;
					vertices[i * 3 + 1] = ty / tw;
					vertices[i * 3 + 2] = tz / tw;
				}
				trans = Multiply(absolute, Invert(frameMatrix));
				frameMatrixStore = absolute;
			}

			if (hasVertices)
			{
				if (matrixFound)
					WriteMatrix(trans);
				if (std::atoi(meshName.c_str()) > 0)
					meshName = "x" + meshName;
				out += "Mesh " + meshName + " {\n";
				WriteVectors(vertexNum, vertices);
				if (hasFaces)
					WriteFaces(faceNum, faces);
				if (!materialNameUsed.empty())
					WriteMaterialList();
				if (hasNormals)
				{
					out += "MeshNormals  {\n";
					WriteVectors(normalNum, normals);
					WriteFaces(faceNum, normalFaces);
					out += "}\n";
				}
				if (hasUVs)
				{
					out += "MeshTextureCoords {\n";
					char line[96];
					std::snprintf(line, sizeof(line), "%u;\n", vertexNum);
					out += line;
					for (unsigned int i = 0; i < vertexNum; i++)
					{
						float u = i * 2 < uvs.size() ? uvs[i * 2] : 0.0f;
						float v = i * 2 + 1 < uvs.size() ? uvs[i * 2 + 1] : 0.0f;
						std::snprintf(line, sizeof(line), "%f;%f;%s", u, -v, i == vertexNum - 1 ? ";\n" : ",\n");
						out += line;
					}
					out += "}\n";
				}
				out += "}\n";
			}
			return End(c);
		}

		// -------------------------------------------------------------------
		// .x text
		// -------------------------------------------------------------------
		void WriteMatrix(const Mat4& m)
		{
			out += "FrameTransformMatrix {\n";
			char value[64];
			for (int i = 0; i < 16; i++)
			{
				std::snprintf(value, sizeof(value), "%f", m.m[i / 4][i % 4]);
				out += value;
				if (i < 15)
					out += (i + 1) % 4 == 0 ? ",\n" : ",";
				else
					out += ";;\n}\n";
			}
		}

		void WriteVectors(unsigned int count, const std::vector<float>& v)
		{
			char line[160];
			std::snprintf(line, sizeof(line), "%u;\n", count);
			out += line;
			for (unsigned int i = 0; i < count; i++)
			{
				std::snprintf(line, sizeof(line), "%f;%f;%f%s", v[i * 3], v[i * 3 + 1], v[i * 3 + 2], i == count - 1 ? ";;\n" : ";,\n");
				out += line;
			}
		}

		void WriteFaces(unsigned int count, const std::vector<unsigned int>& f)
		{
			char line[96];
			std::snprintf(line, sizeof(line), "\n%u;\n", count);
			out += line;
			for (unsigned int i = 0; i < count; i++)
			{
				std::snprintf(line, sizeof(line), "3;%u,%u,%u%s", f[i * 3], f[i * 3 + 1], f[i * 3 + 2], i == count - 1 ? ";;\n" : ";,\n");
				out += line;
			}
		}

		void WriteMaterialList()
		{
			char line[64];
			out += "MeshMaterialList {\n1;\n";
			std::snprintf(line, sizeof(line), "%u;\n", faceNum);
			out += line;
			for (unsigned int i = 0; i < faceNum; i++)
			{
				std::snprintf(line, sizeof(line), "%u%s", hasMaterialPerFace ? (unsigned int)materialPerFace[i] : 0u, i == faceNum - 1 ? ";;\n" : ",\n");
				out += line;
			}
			for (const std::string& name : materialNames)
				out += "{" + MaterialName(name) + "}\n";
			out += "}\n";
			hasMaterialPerFace = false;
			materialPerFace.clear();
			materialNames.clear();
		}

		// -------------------------------------------------------------------
		// keyframer
		// -------------------------------------------------------------------
		unsigned int ReadKeyf()
		{
			Chunk c = Begin();
			Loop(c, [&](unsigned int id) -> unsigned int {
				if (id == KEYF_OBJDES)
					return ReadObjDes();
				return Skip();
			});
			return End(c);
		}

		unsigned int ReadObjDes()
		{
			Chunk c = Begin();
			AnimData anim;
			bool keep = !findHierarchy;
			Loop(c, [&](unsigned int id) -> unsigned int {
				switch (id)
				{
				case OBJDES_NAH: return ReadNameAndHierarchy(keep ? &anim : nullptr);
				case OBJDES_DUMMY:
					keep = false; // no dummy objects
					return Skip();
				case OBJDES_PIVOT: return ReadPivot();
				case OBJDES_POSTAG: return ReadTrack(keep ? &anim.pos : nullptr, false);
				case OBJDES_ROTTAG: return ReadTrack(keep ? &anim.rot : nullptr, true);
				case OBJDES_SCLTAG: return ReadTrack(keep ? &anim.scl : nullptr, false);
				default: return Skip();
				}
			});
			if (keep)
				animations.push_back(anim);
			return End(c);
		}

		unsigned int ReadNameAndHierarchy(AnimData* anim)
		{
			Chunk c = Begin();
			if (ReadName(false) != -1 && anim)
				anim->name = tempName;
			if (tempName != "$$$DUMMY")
			{
				ReadInt();
				ReadInt();
				short position = (short)ReadInt(); // the parent's node number
				if (findHierarchy)
				{
					hierarchyList[Index(hierarchyIndex)] = position;
					hierarchyPivots[Index(hierarchyIndex)] = { 0, 0, 0 };
					hierarchyIndex++;
				}
			}
			return End(c);
		}

		unsigned int ReadPivot()
		{
			Chunk c = Begin();
			float x = ReadFloat(), z = ReadFloat(), y = ReadFloat();
			if (findHierarchy)
				hierarchyPivots[Index(hierarchyIndex - 1)] = { x, y, z };
			return End(c);
		}

		// position, rotation or scale keys; rotations become absolute quaternions
		unsigned int ReadTrack(std::vector<AnimKey>* keys, bool rotation)
		{
			Chunk c = Begin();
			if (keys)
			{
				for (int i = 0; i < 5; i++)
					ReadInt();
				short count = (short)ReadInt();
				ReadInt();
				Quat absolute = { 0, 0, 0, 1 };
				for (int k = 0; k < count && pos < data.size(); k++)
				{
					short frame = (short)ReadInt();
					ReadLong();
					AnimKey key = { frame, 0, 0, 0, 0 };
					if (rotation)
					{
						float angle = ReadFloat(), rx = ReadFloat(), ry = ReadFloat(), rz = ReadFloat();
						Quat q = RotationAxis(-rx, -rz, -ry, angle);
						absolute = keys->empty() ? q : QuatMultiply(absolute, q);
						key.s = absolute.w, key.x = absolute.x, key.y = absolute.y, key.z = absolute.z;
					}
					else
					{
						float x = ReadFloat(), y = ReadFloat(), z = ReadFloat();
						key.x = x, key.y = z, key.z = y; // Y and Z swap
					}
					keys->push_back(key);
				}
			}
			return End(c);
		}

		void WriteAnimations()
		{
			if (animations.empty())
				return;
			char line[256];
			out += "AnimationSet x3ds_animset_0 {\n";
			int count = 0;
			for (const AnimData& anim : animations)
			{
				std::string upper = anim.name;
				for (char& ch : upper)
					ch = (char)std::toupper((unsigned char)ch);
				if (upper == "$$$DUMMY")
					continue;
				std::snprintf(line, sizeof(line), "Animation x3ds_anim_%d {\n", count++);
				out += line;
				out += "{" + anim.name + "}\n";
				auto writeKeys = [&](int type, const std::vector<AnimKey>& keys, bool quaternion) {
					std::snprintf(line, sizeof(line), "AnimationKey {\n%d;\n%d;\n", type, (int)keys.size());
					out += line;
					for (size_t i = 0; i < keys.size(); i++)
					{
						const AnimKey& k = keys[i];
						if (quaternion)
							std::snprintf(line, sizeof(line), "%d; %d; %5.6f, %5.6f, %5.6f, %5.6f;;", k.frame, 4, k.s, k.x, k.y, k.z);
						else
							std::snprintf(line, sizeof(line), "%d; %d; %5.6f, %5.6f, %5.6f;;", k.frame, 3, k.x, k.y, k.z);
						out += line;
						out += i + 1 < keys.size() ? ",\n" : ";\n";
					}
					out += "}\n";
				};
				if (!anim.rot.empty())
					writeKeys(0, anim.rot, true);
				// a single key of scale 1 is left out
				if (!anim.scl.empty() && !(anim.scl.size() == 1 && anim.scl[0].x == 1.0f && anim.scl[0].y == 1.0f && anim.scl[0].z == 1.0f))
					writeKeys(1, anim.scl, false);
				if (!anim.pos.empty())
					writeKeys(2, anim.pos, false);
				out += "}\n";
			}
			out += "}\n";
		}
	};
}

bool Load3DSFile(const std::string& fileName, DGKObject& object)
{
	std::ifstream file(fileName, std::ios::binary);
	if (!file)
		return false;
	std::vector<unsigned char> data((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
	std::string text = Converter(data).Convert();
	if (text.empty())
	{
		std::cerr << "DarkGameKit: '" << fileName << "' is not a 3DS file\n";
		return false;
	}
	std::vector<unsigned char> x(text.begin(), text.end());
	return LoadXData(x, std::filesystem::path(fileName).parent_path().string(), fileName, object);
}
