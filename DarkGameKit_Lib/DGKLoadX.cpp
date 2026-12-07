// DirectX .x model loader: text, binary and MSZIP-compressed ("tzip" / "bzip") files.
// Builds the frame hierarchy, meshes (with materials, textures and skin weights) and the
// animation keys the way DarkBASIC Pro's ConvX converter does.
#include "DGK3D.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>

namespace
{
	// -----------------------------------------------------------------------
	// raw deflate with a window shared by all MSZIP blocks
	// -----------------------------------------------------------------------
	class Inflater
	{
	public:
		std::vector<unsigned char>& out;
		explicit Inflater(std::vector<unsigned char>& output) : out(output) {}

		bool Run(const unsigned char* data, size_t size)
		{
			src = data;
			srcSize = size;
			pos = 0;
			bitBuf = 0;
			bitCount = 0;
			bool last = false;
			while (!last)
			{
				if (pos > srcSize)
					return false;
				last = Bits(1) != 0;
				int type = (int)Bits(2);
				bool ok = type == 0 ? Stored() : type == 1 ? Fixed() : type == 2 ? Dynamic() : false;
				if (!ok)
					return false;
			}
			return true;
		}

	private:
		struct Huffman
		{
			unsigned short counts[16] = {};
			unsigned short symbols[320] = {};
		};

		const unsigned char* src = nullptr;
		size_t srcSize = 0, pos = 0;
		unsigned int bitBuf = 0;
		int bitCount = 0;

		unsigned int Bits(int n)
		{
			while (bitCount < n)
			{
				unsigned int byte = pos < srcSize ? src[pos] : 0;
				pos++;
				bitBuf |= byte << bitCount;
				bitCount += 8;
			}
			unsigned int value = bitBuf & ((1u << n) - 1);
			bitBuf >>= n;
			bitCount -= n;
			return value;
		}

		static void Build(Huffman& h, const unsigned char* lengths, int n)
		{
			std::memset(h.counts, 0, sizeof(h.counts));
			for (int i = 0; i < n; i++)
				h.counts[lengths[i]]++;
			h.counts[0] = 0;
			unsigned short offsets[16] = {};
			for (int i = 1; i < 16; i++)
				offsets[i] = offsets[i - 1] + h.counts[i - 1];
			for (int i = 0; i < n; i++)
				if (lengths[i])
					h.symbols[offsets[lengths[i]]++] = (unsigned short)i;
		}

		int Decode(const Huffman& h)
		{
			int code = 0, first = 0, index = 0;
			for (int len = 1; len < 16; len++)
			{
				code |= (int)Bits(1);
				int count = h.counts[len];
				if (code - count < first)
					return h.symbols[index + (code - first)];
				index += count;
				first += count;
				first <<= 1;
				code <<= 1;
			}
			return -1;
		}

		bool Stored()
		{
			bitBuf = 0;
			bitCount = 0;
			if (pos + 4 > srcSize)
				return false;
			unsigned int len = src[pos] | (src[pos + 1] << 8);
			pos += 4;
			if (pos + len > srcSize)
				return false;
			out.insert(out.end(), src + pos, src + pos + len);
			pos += len;
			return true;
		}

		bool Codes(const Huffman& lit, const Huffman& dist)
		{
			static const unsigned short lengthBase[29] = { 3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258 };
			static const unsigned char lengthExtra[29] = { 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0 };
			static const unsigned short distBase[30] = { 1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193, 257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577 };
			static const unsigned char distExtra[30] = { 0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13 };
			for (;;)
			{
				int symbol = Decode(lit);
				if (symbol < 0)
					return false;
				if (symbol < 256)
					out.push_back((unsigned char)symbol);
				else if (symbol == 256)
					return true;
				else
				{
					symbol -= 257;
					if (symbol >= 29)
						return false;
					int len = lengthBase[symbol] + (int)Bits(lengthExtra[symbol]);
					int d = Decode(dist);
					if (d < 0 || d >= 30)
						return false;
					size_t distance = distBase[d] + Bits(distExtra[d]);
					if (distance > out.size())
						return false;
					size_t from = out.size() - distance;
					for (int i = 0; i < len; i++)
						out.push_back(out[from + i]);
				}
				if (pos > srcSize + 4)
					return false;
			}
		}

		bool Fixed()
		{
			static Huffman lit, dist;
			static bool built = false;
			if (!built)
			{
				unsigned char lengths[288];
				for (int i = 0; i < 144; i++) lengths[i] = 8;
				for (int i = 144; i < 256; i++) lengths[i] = 9;
				for (int i = 256; i < 280; i++) lengths[i] = 7;
				for (int i = 280; i < 288; i++) lengths[i] = 8;
				Build(lit, lengths, 288);
				for (int i = 0; i < 30; i++) lengths[i] = 5;
				Build(dist, lengths, 30);
				built = true;
			}
			return Codes(lit, dist);
		}

		bool Dynamic()
		{
			static const unsigned char order[19] = { 16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15 };
			int nlen = (int)Bits(5) + 257, ndist = (int)Bits(5) + 1, ncode = (int)Bits(4) + 4;
			if (nlen > 286 || ndist > 30)
				return false;
			unsigned char lengths[320] = {};
			for (int i = 0; i < ncode; i++)
				lengths[order[i]] = (unsigned char)Bits(3);
			Huffman lencode;
			Build(lencode, lengths, 19);
			int index = 0;
			std::memset(lengths, 0, sizeof(lengths));
			while (index < nlen + ndist)
			{
				int symbol = Decode(lencode);
				if (symbol < 0)
					return false;
				if (symbol < 16)
					lengths[index++] = (unsigned char)symbol;
				else
				{
					int len = 0, repeat;
					if (symbol == 16)
					{
						if (index == 0)
							return false;
						len = lengths[index - 1];
						repeat = 3 + (int)Bits(2);
					}
					else if (symbol == 17)
						repeat = 3 + (int)Bits(3);
					else
						repeat = 11 + (int)Bits(7);
					if (index + repeat > nlen + ndist)
						return false;
					while (repeat--)
						lengths[index++] = (unsigned char)len;
				}
			}
			Huffman lit, dist;
			Build(lit, lengths, nlen);
			Build(dist, lengths + nlen, ndist);
			return Codes(lit, dist);
		}
	};

	// -----------------------------------------------------------------------
	// tokens (shared by the text and binary formats)
	// -----------------------------------------------------------------------
	enum TokenKind { TK_END, TK_IDENT, TK_STRING, TK_NUMBERS, TK_OBRACE, TK_CBRACE };

	struct Token
	{
		TokenKind kind = TK_END;
		std::string text;
		std::vector<double> numbers;
	};

	class Tokenizer
	{
	public:
		Tokenizer(const unsigned char* data, size_t size, bool binary, bool doubles)
			: p(data), end(data + size), binary(binary), doubles(doubles) {}

		Token Next()
		{
			if (hasPeek)
			{
				hasPeek = false;
				return peeked;
			}
			return binary ? NextBinary() : NextText();
		}

		const Token& Peek()
		{
			if (!hasPeek)
			{
				peeked = binary ? NextBinary() : NextText();
				hasPeek = true;
			}
			return peeked;
		}

	private:
		const unsigned char* p;
		const unsigned char* end;
		bool binary, doubles;
		Token peeked;
		bool hasPeek = false;

		static bool IsSeparator(unsigned char c)
		{
			return c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == ';' || c == ',';
		}

		Token NextText()
		{
			Token token;
			for (;;)
			{
				while (p < end && IsSeparator(*p))
					p++;
				if (p >= end)
					return token;
				if (*p == '#' || (*p == '/' && p + 1 < end && p[1] == '/'))
				{
					while (p < end && *p != '\n')
						p++;
					continue;
				}
				break;
			}
			unsigned char c = *p;
			if (c == '{') { p++; token.kind = TK_OBRACE; return token; }
			if (c == '}') { p++; token.kind = TK_CBRACE; return token; }
			if (c == '"')
			{
				p++;
				const unsigned char* start = p;
				while (p < end && *p != '"')
					p++;
				token.kind = TK_STRING;
				token.text.assign((const char*)start, p - start);
				if (p < end)
					p++;
				return token;
			}
			if (c == '<')
			{
				// GUID: skip it and return the next token
				while (p < end && *p != '>')
					p++;
				if (p < end)
					p++;
				return NextText();
			}
			if ((c >= '0' && c <= '9') || c == '-' || c == '+' || c == '.')
			{
				token.kind = TK_NUMBERS;
				// gather a run of numbers into one token
				for (;;)
				{
					char* stop = nullptr;
					double value = std::strtod((const char*)p, &stop);
					if ((const unsigned char*)stop == p)
					{
						p++;
						break;
					}
					p = (const unsigned char*)stop;
					token.numbers.push_back(value);
					while (p < end && IsSeparator(*p))
						p++;
					if (p >= end)
						break;
					unsigned char n = *p;
					if (!((n >= '0' && n <= '9') || n == '-' || n == '+' || n == '.'))
						break;
				}
				return token;
			}
			const unsigned char* start = p;
			while (p < end && !IsSeparator(*p) && *p != '{' && *p != '}' && *p != '"')
				p++;
			token.kind = TK_IDENT;
			token.text.assign((const char*)start, p - start);
			return token;
		}

		unsigned int Word()
		{
			if (end - p < 2) { p = end; return 0; }
			unsigned int v = p[0] | (p[1] << 8);
			p += 2;
			return v;
		}

		unsigned int DWord()
		{
			if (end - p < 4) { p = end; return 0; }
			unsigned int v = p[0] | (p[1] << 8) | (p[2] << 16) | ((unsigned int)p[3] << 24);
			p += 4;
			return v;
		}

		Token NextBinary()
		{
			Token token;
			while (p < end)
			{
				unsigned int type = Word();
				switch (type)
				{
				case 1: // name
				{
					unsigned int len = DWord();
					len = (unsigned int)std::min<size_t>(len, end - p);
					token.kind = TK_IDENT;
					token.text.assign((const char*)p, len);
					p += len;
					return token;
				}
				case 2: // string, followed by a terminator
				{
					unsigned int len = DWord();
					len = (unsigned int)std::min<size_t>(len, end - p);
					token.kind = TK_STRING;
					token.text.assign((const char*)p, len);
					p += len;
					if (end - p >= 2)
					{
						unsigned int t = p[0] | (p[1] << 8);
						if (t == 19 || t == 20)
						{
							p += 2;
							if (end - p >= 2 && p[0] == 0 && p[1] == 0)
								p += 2;
						}
					}
					return token;
				}
				case 3: // integer
					token.kind = TK_NUMBERS;
					token.numbers.push_back((double)DWord());
					return token;
				case 5: // GUID
					p += std::min<ptrdiff_t>(16, end - p);
					break;
				case 6: // integer list
				{
					unsigned int count = DWord();
					token.kind = TK_NUMBERS;
					token.numbers.reserve(count);
					for (unsigned int i = 0; i < count && p < end; i++)
						token.numbers.push_back((double)DWord());
					return token;
				}
				case 7: // float list
				{
					unsigned int count = DWord();
					token.kind = TK_NUMBERS;
					token.numbers.reserve(count);
					for (unsigned int i = 0; i < count && p < end; i++)
					{
						if (doubles)
						{
							double d;
							if (end - p < 8) { p = end; break; }
							std::memcpy(&d, p, 8);
							p += 8;
							token.numbers.push_back(d);
						}
						else
						{
							float f;
							if (end - p < 4) { p = end; break; }
							std::memcpy(&f, p, 4);
							p += 4;
							token.numbers.push_back(f);
						}
					}
					return token;
				}
				case 10: token.kind = TK_OBRACE; return token;
				case 11: token.kind = TK_CBRACE; return token;
				case 31: // template keyword: let the parser see it as an identifier
					token.kind = TK_IDENT;
					token.text = "template";
					return token;
				case 40: case 41: case 42: case 43: case 44: case 45: case 46: case 47: case 48:
				case 49: case 50: case 51: case 52:
					token.kind = TK_IDENT; // type keywords only appear inside templates
					token.text = "#type";
					return token;
				default:
					break;            // punctuation
				}
			}
			return token;
		}
	};

	// -----------------------------------------------------------------------
	// generic data objects
	// -----------------------------------------------------------------------
	struct XNode
	{
		std::string type, name;
		std::vector<double> nums;
		std::vector<std::string> strings;
		std::vector<std::string> refs;
		std::vector<XNode> children;

		const XNode* Child(const char* childType) const
		{
			for (const XNode& c : children)
				if (c.type == childType)
					return &c;
			return nullptr;
		}
	};

	void SkipBlock(Tokenizer& tok)
	{
		int depth = 0;
		for (;;)
		{
			Token t = tok.Next();
			if (t.kind == TK_END)
				return;
			if (t.kind == TK_OBRACE)
				depth++;
			else if (t.kind == TK_CBRACE && --depth <= 0)
				return;
		}
	}

	bool ParseObject(Tokenizer& tok, const std::string& type, XNode& node, int depth)
	{
		node.type = type;
		Token t = tok.Next();
		if (t.kind == TK_IDENT)
		{
			node.name = t.text;
			t = tok.Next();
		}
		if (t.kind != TK_OBRACE)
			return false;
		for (;;)
		{
			t = tok.Next();
			switch (t.kind)
			{
			case TK_END:
				return false;
			case TK_CBRACE:
				return true;
			case TK_NUMBERS:
				node.nums.insert(node.nums.end(), t.numbers.begin(), t.numbers.end());
				break;
			case TK_STRING:
				node.strings.push_back(t.text);
				break;
			case TK_OBRACE:
			{
				// reference { name } (or { name guid })
				Token r = tok.Next();
				std::string name = r.kind == TK_IDENT || r.kind == TK_STRING ? r.text : "";
				while (r.kind != TK_CBRACE && r.kind != TK_END)
					r = tok.Next();
				node.refs.push_back(name);
				break;
			}
			case TK_IDENT:
				if (t.text == "template")
				{
					SkipBlock(tok);
					break;
				}
				if (depth > 64)
					return false;
				node.children.emplace_back();
				if (!ParseObject(tok, t.text, node.children.back(), depth + 1))
					return false;
				break;
			}
		}
	}

	// -----------------------------------------------------------------------
	// conversion into DarkGameKit objects
	// -----------------------------------------------------------------------
	struct Loader
	{
		DGKObject& object;
		std::string modelDir;
		std::map<std::string, const XNode*> namedMaterials;

		explicit Loader(DGKObject& o) : object(o) {}

		static Matrix ReadMatrix(const std::vector<double>& nums, size_t at)
		{
			float f[16];
			for (int i = 0; i < 16; i++)
				f[i] = at + i < nums.size() ? (float)nums[at + i] : (i % 5 == 0 ? 1.0f : 0.0f);
			return MatrixFromD3D(f);
		}

		DGKMaterial ReadMaterial(const XNode& node, DGKTextureStage& texture)
		{
			DGKMaterial m;
			const auto& n = node.nums;
			if (n.size() >= 4)
				m.diffuse = { (float)n[0], (float)n[1], (float)n[2], (float)n[3] };
			m.ambient = m.diffuse;
			if (n.size() >= 5)
				m.power = (float)n[4];
			if (n.size() >= 8)
				m.specular = { (float)n[5], (float)n[6], (float)n[7], 1.0f };
			if (n.size() >= 11)
				m.emissive = { (float)n[8], (float)n[9], (float)n[10], 1.0f };
			texture = DGKTextureStage();
			for (const XNode& c : node.children)
				if ((c.type == "TextureFilename" || c.type == "TextureFileName") && !c.strings.empty())
				{
					texture.name = c.strings[0];
					texture.modelTexture = LoadModelTexture(modelDir, texture.name, &texture.modelWidth, &texture.modelHeight);
				}
			return m;
		}

		DGKMeshPtr ReadMesh(const XNode& node)
		{
			const auto& n = node.nums;
			size_t at = 0;
			auto next = [&]() { return at < n.size() ? n[at++] : 0.0; };
			int vertexCount = (int)next();
			std::vector<Vector3> positions(std::max(vertexCount, 0));
			for (Vector3& v : positions)
			{
				v.x = (float)next(); v.y = (float)next(); v.z = (float)next();
			}
			int faceCount = (int)next();
			std::vector<std::vector<unsigned int>> faces(std::max(faceCount, 0));
			for (auto& face : faces)
			{
				int count = (int)next();
				for (int i = 0; i < count; i++)
					face.push_back((unsigned int)next());
			}

			// optional per-vertex data
			std::vector<Vector3> normals;
			std::vector<std::vector<unsigned int>> normalFaces;
			std::vector<Vector2> uvs, uvs2;
			std::vector<Color> colors;
			std::vector<int> faceMaterials;
			std::vector<DGKMaterial> materials;
			std::vector<DGKTextureStage> textures;
			std::vector<DGKBone> bones;
			for (const XNode& c : node.children)
			{
				const auto& cn = c.nums;
				size_t k = 0;
				auto cnext = [&]() { return k < cn.size() ? cn[k++] : 0.0; };
				if (c.type == "MeshNormals")
				{
					int count = (int)cnext();
					normals.resize(std::max(count, 0));
					for (Vector3& v : normals)
					{
						v.x = (float)cnext(); v.y = (float)cnext(); v.z = (float)cnext();
					}
					int fcount = (int)cnext();
					normalFaces.resize(std::max(fcount, 0));
					for (auto& face : normalFaces)
					{
						int count2 = (int)cnext();
						for (int i = 0; i < count2; i++)
							face.push_back((unsigned int)cnext());
					}
				}
				else if (c.type == "MeshTextureCoords")
				{
					int count = (int)cnext();
					uvs.resize(std::max(count, 0));
					for (Vector2& v : uvs)
					{
						v.x = (float)cnext(); v.y = (float)cnext();
					}
				}
				else if (c.type == "FVFData" || c.type == "DeclData")
				{
					ReadDeclData(c, vertexCount, normals, uvs, uvs2);
				}
				else if (c.type == "MeshVertexColors")
				{
					int count = (int)cnext();
					colors.assign(std::max(vertexCount, 0), WHITE);
					for (int i = 0; i < count; i++)
					{
						int index = (int)cnext();
						float r = (float)cnext(), g = (float)cnext(), b = (float)cnext(), a = (float)cnext();
						if (index >= 0 && index < vertexCount)
							colors[index] = { (unsigned char)std::clamp(r * 255.0f, 0.0f, 255.0f), (unsigned char)std::clamp(g * 255.0f, 0.0f, 255.0f),
							                  (unsigned char)std::clamp(b * 255.0f, 0.0f, 255.0f), (unsigned char)std::clamp(a * 255.0f, 0.0f, 255.0f) };
					}
				}
				else if (c.type == "MeshMaterialList")
				{
					int materialCount = (int)cnext();
					int indexCount = (int)cnext();
					for (int i = 0; i < indexCount; i++)
						faceMaterials.push_back((int)cnext());
					for (const XNode& m : c.children)
						if (m.type == "Material")
						{
							DGKTextureStage texture;
							materials.push_back(ReadMaterial(m, texture));
							textures.push_back(texture);
						}
					for (const std::string& ref : c.refs)
					{
						auto it = namedMaterials.find(ref);
						if (it != namedMaterials.end())
						{
							DGKTextureStage texture;
							materials.push_back(ReadMaterial(*it->second, texture));
							textures.push_back(texture);
						}
					}
					(void)materialCount;
				}
				else if (c.type == "SkinWeights")
				{
					DGKBone bone;
					bone.name = c.strings.empty() ? "" : c.strings[0];
					int count = (int)cnext();
					for (int i = 0; i < count; i++)
						bone.vertices.push_back((unsigned int)cnext());
					for (int i = 0; i < count; i++)
						bone.weights.push_back((float)cnext());
					bone.offset = ReadMatrix(cn, k);
					bones.push_back(bone);
				}
			}

			// split vertices that use different normals at different faces (and triangulate)
			auto mesh = std::make_shared<DGKMesh>();
			std::map<std::pair<unsigned int, unsigned int>, unsigned int> remap;
			std::vector<std::vector<unsigned int>> copiesOf(std::max(vertexCount, 0));
			bool useNormalFaces = !normalFaces.empty() && normalFaces.size() == faces.size();
			bool perVertexNormals = !useNormalFaces && (int)normals.size() == vertexCount;
			struct Tri { unsigned int v[3]; int material; };
			std::vector<Tri> triangles;
			for (size_t f = 0; f < faces.size(); f++)
			{
				const auto& face = faces[f];
				std::vector<unsigned int> corners;
				for (size_t i = 0; i < face.size(); i++)
				{
					unsigned int vi = face[i];
					if ((int)vi >= vertexCount)
						vi = 0;
					unsigned int ni = useNormalFaces && i < normalFaces[f].size() ? normalFaces[f][i] : (perVertexNormals ? vi : 0xFFFFFFFFu);
					auto key = std::make_pair(vi, ni);
					auto it = remap.find(key);
					unsigned int index;
					if (it == remap.end())
					{
						index = (unsigned int)mesh->pos.size();
						remap[key] = index;
						mesh->pos.push_back(positions[vi]);
						mesh->normal.push_back(ni < normals.size() ? normals[ni] : Vector3{ 0, 0, 0 });
						mesh->uv.push_back(vi < uvs.size() ? uvs[vi] : Vector2{ 0, 0 });
						if (!uvs2.empty())
							mesh->uv2.push_back(vi < uvs2.size() ? uvs2[vi] : Vector2{ 0, 0 });
						if (!colors.empty())
							mesh->color.push_back(colors[vi]);
						copiesOf[vi].push_back(index);
					}
					else
						index = it->second;
					corners.push_back(index);
				}
				int material = f < faceMaterials.size() ? faceMaterials[f] : (faceMaterials.empty() ? 0 : faceMaterials.back());
				for (size_t i = 1; i + 1 < corners.size(); i++)
					triangles.push_back({ { corners[0], corners[i], corners[i + 1] }, material });
			}
			mesh->hasColor = !colors.empty();
			mesh->hasUV2 = !uvs2.empty();
			bool missingNormals = normals.empty();

			// materials: one subset per material when there are several
			if (materials.size() > 1)
			{
				std::stable_sort(triangles.begin(), triangles.end(), [](const Tri& a, const Tri& b) { return a.material < b.material; });
				for (size_t i = 0; i < triangles.size();)
				{
					int material = triangles[i].material;
					DGKSubset subset;
					subset.indexStart = (int)mesh->indices.size();
					while (i < triangles.size() && triangles[i].material == material)
					{
						mesh->indices.insert(mesh->indices.end(), triangles[i].v, triangles[i].v + 3);
						i++;
					}
					subset.indexCount = (int)mesh->indices.size() - subset.indexStart;
					int m = std::clamp(material, 0, (int)materials.size() - 1);
					subset.material = materials[m];
					subset.texture = textures[m];
					mesh->subsets.push_back(subset);
				}
				mesh->usesMaterial = true;
				mesh->material = materials[0];
			}
			else
			{
				for (const Tri& t : triangles)
					mesh->indices.insert(mesh->indices.end(), t.v, t.v + 3);
				if (!materials.empty())
				{
					mesh->material = materials[0];
					mesh->usesMaterial = true;
					mesh->stages[0].name = textures[0].name;
					mesh->stages[0].modelTexture = textures[0].modelTexture;
					mesh->stages[0].modelWidth = textures[0].modelWidth;
					mesh->stages[0].modelHeight = textures[0].modelHeight;
				}
			}
			if (missingNormals)
				mesh->GenerateNormals();

			// skin weights refer to the original vertex numbers
			for (DGKBone& bone : bones)
			{
				DGKBone mapped;
				mapped.name = bone.name;
				mapped.offset = bone.offset;
				for (size_t i = 0; i < bone.vertices.size() && i < bone.weights.size(); i++)
				{
					unsigned int v = bone.vertices[i];
					if (v >= copiesOf.size())
						continue;
					for (unsigned int copy : copiesOf[v])
					{
						mapped.vertices.push_back(copy);
						mapped.weights.push_back(bone.weights[i]);
					}
				}
				mesh->bones.push_back(mapped);
			}
			mesh->CalculateBounds();
			return mesh;
		}

		// DeclData / FVFData: vertex elements stored as raw DWORDs
		static void ReadDeclData(const XNode& c, int vertexCount, std::vector<Vector3>& normals, std::vector<Vector2>& uvs, std::vector<Vector2>& uvs2)
		{
			if (c.type != "DeclData")
				return;
			const auto& n = c.nums;
			size_t k = 0;
			auto next = [&]() { return k < n.size() ? n[k++] : 0.0; };
			int elementCount = (int)next();
			struct Element { int type, usage, usageIndex; };
			std::vector<Element> elements;
			int stride = 0;
			static const int sizes[] = { 1, 2, 3, 4, 1, 1, 1, 2, 1, 1, 2, 1, 2, 1, 1, 1, 1 };
			for (int i = 0; i < elementCount; i++)
			{
				Element e;
				e.type = (int)next();
				next(); // method
				e.usage = (int)next();
				e.usageIndex = (int)next();
				elements.push_back(e);
				stride += e.type >= 0 && e.type < 17 ? sizes[e.type] : 1;
			}
			int dwordCount = (int)next();
			if (stride == 0 || vertexCount <= 0 || dwordCount < stride * vertexCount)
				return;
			auto asFloat = [&](size_t index) {
				unsigned int bits = index < n.size() ? (unsigned int)n[index] : 0u;
				float f;
				std::memcpy(&f, &bits, 4);
				return f;
			};
			int offset = 0;
			for (const Element& e : elements)
			{
				int size = e.type >= 0 && e.type < 17 ? sizes[e.type] : 1;
				if (e.usage == 3 && e.type == 2) // normal, FLOAT3
				{
					normals.resize(vertexCount);
					for (int v = 0; v < vertexCount; v++)
					{
						size_t base = k + (size_t)v * stride + offset;
						normals[v] = { asFloat(base), asFloat(base + 1), asFloat(base + 2) };
					}
				}
				if (e.usage == 5 && e.type == 1) // texture coordinates, FLOAT2
				{
					std::vector<Vector2>& target = e.usageIndex == 0 ? uvs : uvs2;
					if (e.usageIndex <= 1)
					{
						target.resize(vertexCount);
						for (int v = 0; v < vertexCount; v++)
						{
							size_t base = k + (size_t)v * stride + offset;
							target[v] = { asFloat(base), asFloat(base + 1) };
						}
					}
				}
				offset += size;
			}
		}

		void ReadFrame(const XNode& node, int frameIndex)
		{
			for (const XNode& c : node.children)
			{
				if (c.type == "FrameTransformMatrix")
					object.frames[frameIndex].original = ReadMatrix(c.nums, 0);
				else if (c.type == "Mesh")
					AddMesh(c, frameIndex);
				else if (c.type == "Frame")
					ReadFrame(c, AddFrame(c.name, frameIndex));
			}
		}

		int AddFrame(const std::string& name, int parent)
		{
			DGKFrame frame;
			frame.name = name;
			frame.parent = parent;
			int index = (int)object.frames.size();
			object.frames.push_back(frame);
			if (parent >= 0)
				object.frames[parent].children.push_back(index);
			return index;
		}

		void AddMesh(const XNode& node, int frameIndex)
		{
			DGKMeshPtr mesh = ReadMesh(node);
			if (!object.frames[frameIndex].mesh)
			{
				object.frames[frameIndex].mesh = mesh;
				// a frame without a name takes its mesh's name, as in DBPro
				if (object.frames[frameIndex].name.empty())
					object.frames[frameIndex].name = node.name;
			}
			else
			{
				// a frame holds one mesh: further meshes become child frames
				int child = AddFrame(node.name.empty() ? object.frames[frameIndex].name + "_mesh" : node.name, frameIndex);
				object.frames[child].mesh = mesh;
			}
		}

		void ReadAnimationSet(const XNode& set)
		{
			for (const XNode& a : set.children)
			{
				if (a.type != "Animation")
					continue;
				DGKAnimation anim;
				if (!a.refs.empty())
					anim.frameName = a.refs[0];
				for (const XNode& c : a.children)
				{
					if (c.type == "Frame" && anim.frameName.empty())
						anim.frameName = c.name;
					if (c.type == "AnimationOptions" && c.nums.size() >= 2)
						anim.linear = c.nums[1] == 0;
					if (c.type != "AnimationKey")
						continue;
					const auto& n = c.nums;
					size_t k = 0;
					auto next = [&]() { return k < n.size() ? n[k++] : 0.0; };
					int keyType = (int)next();
					int keyCount = (int)next();
					for (int i = 0; i < keyCount && k < n.size(); i++)
					{
						float time = (float)next();
						int valueCount = (int)next();
						std::vector<double> v;
						for (int j = 0; j < valueCount; j++)
							v.push_back(next());
						if (keyType == 0 && v.size() >= 4)
							anim.rotationKeys.push_back({ time, { -(float)v[1], -(float)v[2], -(float)v[3], (float)v[0] } });
						else if (keyType == 1 && v.size() >= 3)
							anim.scaleKeys.push_back({ time, { (float)v[0], (float)v[1], (float)v[2] } });
						else if (keyType == 2 && v.size() >= 3)
							anim.positionKeys.push_back({ time, { (float)v[0], (float)v[1], (float)v[2] } });
						else if ((keyType == 3 || keyType == 4) && v.size() >= 16)
							anim.matrixKeys.push_back({ time, ReadMatrix(v, 0) });
					}
				}
				auto byTime = [](const auto& a2, const auto& b2) { return a2.time < b2.time; };
				std::sort(anim.rotationKeys.begin(), anim.rotationKeys.end(), byTime);
				std::sort(anim.scaleKeys.begin(), anim.scaleKeys.end(), byTime);
				std::sort(anim.positionKeys.begin(), anim.positionKeys.end(), byTime);
				std::sort(anim.matrixKeys.begin(), anim.matrixKeys.end(), byTime);
				// several animation sets: keys for the same frame are merged
				bool merged = false;
				for (DGKAnimation& existing : object.animations)
					if (existing.frameName == anim.frameName)
					{
						existing.rotationKeys.insert(existing.rotationKeys.end(), anim.rotationKeys.begin(), anim.rotationKeys.end());
						existing.scaleKeys.insert(existing.scaleKeys.end(), anim.scaleKeys.begin(), anim.scaleKeys.end());
						existing.positionKeys.insert(existing.positionKeys.end(), anim.positionKeys.begin(), anim.positionKeys.end());
						existing.matrixKeys.insert(existing.matrixKeys.end(), anim.matrixKeys.begin(), anim.matrixKeys.end());
						merged = true;
						break;
					}
				if (!merged)
					object.animations.push_back(anim);
			}
		}

		void Build(const XNode& root)
		{
			for (const XNode& c : root.children)
				if (c.type == "Material" && !c.name.empty())
					namedMaterials[c.name] = &c;

			// As DBPro's X converter (ConvX.cpp): the object has a root frame of its own (limb 0),
			// even when the file has a single top-level frame; top-level meshes go into it.
			object.frames.clear();
			AddFrame("", -1);
			for (const XNode& c : root.children)
			{
				if (c.type == "Frame")
					ReadFrame(c, AddFrame(c.name, 0));
				else if (c.type == "Mesh")
					AddMesh(c, 0);
			}
			NumberLikeDBPro();
			for (const XNode& c : root.children)
				if (c.type == "AnimationSet")
					ReadAnimationSet(c);
		}

		/// <summary>
		/// DBPro's XFILE_CreateFrame puts each new frame in front of its parent's children, so
		/// siblings end up in reverse file order; limbs are then numbered depth first.
		/// </summary>
		void NumberLikeDBPro()
		{
			std::vector<int> order;
			std::vector<int> stack = { 0 };
			while (!stack.empty())
			{
				int f = stack.back();
				stack.pop_back();
				order.push_back(f);
				// reverse file order: the first child to visit is the last one read, so it goes on the stack last
				for (int child : object.frames[f].children)
					stack.push_back(child);
			}
			std::vector<int> newIndex(object.frames.size(), -1);
			for (size_t i = 0; i < order.size(); i++)
				newIndex[order[i]] = (int)i;
			std::vector<DGKFrame> numbered;
			numbered.reserve(order.size());
			for (int old : order)
			{
				DGKFrame frame = std::move(object.frames[old]);
				if (frame.parent >= 0)
					frame.parent = newIndex[frame.parent];
				std::reverse(frame.children.begin(), frame.children.end());
				for (int& child : frame.children)
					child = newIndex[child];
				numbered.push_back(std::move(frame));
			}
			object.frames = std::move(numbered);
		}
	};
}

bool LoadXFile(const std::string& fileName, DGKObject& object)
{
	std::ifstream file(fileName, std::ios::binary);
	if (!file)
		return false;
	std::vector<unsigned char> data((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
	return LoadXData(data, std::filesystem::path(fileName).parent_path().string(), fileName, object);
}

bool LoadXData(const std::vector<unsigned char>& data, const std::string& modelDir, const std::string& fileName, DGKObject& object)
{
	if (data.size() < 16 || std::memcmp(data.data(), "xof ", 4) != 0)
	{
		std::cerr << "DarkGameKit: '" << fileName << "' is not a DirectX file\n";
		return false;
	}
	std::string format((const char*)data.data() + 8, 4);
	bool doubles = std::memcmp(data.data() + 12, "0064", 4) == 0;

	std::vector<unsigned char> content;
	bool binary = format == "bin " || format == "bzip";
	if (format == "tzip" || format == "bzip")
	{
		// MSZIP: DWORD total size, then blocks of (WORD uncompressed, WORD compressed, "CK", deflate)
		size_t at = 16 + 4;
		Inflater inflater(content);
		while (at + 4 <= data.size())
		{
			unsigned int compressed = data[at + 2] | (data[at + 3] << 8);
			at += 4;
			if (at + compressed > data.size() || compressed < 2 || data[at] != 'C' || data[at + 1] != 'K')
				break;
			if (!inflater.Run(data.data() + at + 2, compressed - 2))
			{
				std::cerr << "DarkGameKit: '" << fileName << "' could not be decompressed\n";
				return false;
			}
			at += compressed;
		}
	}
	else if (format == "txt " || format == "bin ")
		content.assign(data.begin() + 16, data.end());
	else
	{
		std::cerr << "DarkGameKit: '" << fileName << "' uses the unsupported .x format '" << format << "'\n";
		return false;
	}

	Tokenizer tok(content.data(), content.size(), binary, doubles);
	XNode root;
	for (;;)
	{
		Token t = tok.Next();
		if (t.kind == TK_END)
			break;
		if (t.kind != TK_IDENT)
			continue;
		if (t.text == "template")
		{
			SkipBlock(tok);
			continue;
		}
		root.children.emplace_back();
		if (!ParseObject(tok, t.text, root.children.back(), 0))
			break;
	}

	Loader loader(object);
	loader.modelDir = modelDir;
	loader.Build(root);
	if (object.frames.empty())
		object.frames.push_back(DGKFrame());
	for (DGKFrame& frame : object.frames)
		frame.UpdateUserMatrix();
	return true;
}
