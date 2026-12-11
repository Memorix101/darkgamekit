// AVI files with the codecs of the Video for Windows era, decoded without the operating
// system: uncompressed DIBs (8, 16, 24, 32 bit), RLE4 / RLE8, Microsoft Video 1 (CRAM) and
// Cinepak, with PCM, Microsoft ADPCM or IMA ADPCM sound. See DGKVideo.h.
// The codecs follow the formats as FFmpeg's decoders read them.
#include "DGKVideo.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace
{
	uint32_t FourCC(const char* s) { return (uint32_t)(uint8_t)s[0] | ((uint32_t)(uint8_t)s[1] << 8) | ((uint32_t)(uint8_t)s[2] << 16) | ((uint32_t)(uint8_t)s[3] << 24); }
	uint16_t LE16(const uint8_t* p) { return (uint16_t)(p[0] | (p[1] << 8)); }
	uint32_t LE32(const uint8_t* p) { return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24); }
	uint16_t BE16(const uint8_t* p) { return (uint16_t)((p[0] << 8) | p[1]); }
	uint32_t BE24(const uint8_t* p) { return ((uint32_t)p[0] << 16) | ((uint32_t)p[1] << 8) | p[2]; }
	uint32_t BE32(const uint8_t* p) { return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3]; }
	uint8_t Clip(int v) { return (uint8_t)(v < 0 ? 0 : v > 255 ? 255 : v); }
	int16_t Clip16(int v) { return (int16_t)(v < -32768 ? -32768 : v > 32767 ? 32767 : v); }

	struct File
	{
		FILE* f = nullptr;
		~File() { if (f) std::fclose(f); }
		bool Seek(uint64_t at)
		{
#ifdef _MSC_VER
			return _fseeki64(f, (long long)at, SEEK_SET) == 0;
#else
			return fseeko(f, (off_t)at, SEEK_SET) == 0;
#endif
		}
		bool Read(uint64_t at, void* out, size_t size) { return Seek(at) && std::fread(out, 1, size, f) == size; }
		uint64_t Size()
		{
#ifdef _MSC_VER
			_fseeki64(f, 0, SEEK_END);
			return (uint64_t)_ftelli64(f);
#else
			fseeko(f, 0, SEEK_END);
			return (uint64_t)ftello(f);
#endif
		}
	};

	struct Chunk
	{
		uint64_t offset = 0;
		uint32_t size = 0;
		bool palette = false; // ##pc: palette change for the frames that follow
	};

	// -----------------------------------------------------------------------
	// video codecs: decode one chunk into an RGBA frame (top row first), keeping
	// whatever the chunk leaves alone from the frame before
	// -----------------------------------------------------------------------
	struct VideoCodec
	{
		int width = 0, height = 0;
		bool topDown = false;     // uncompressed rows stored top first (negative biHeight)
		uint8_t palette[256][3] = {};
		virtual ~VideoCodec() = default;
		virtual void Decode(const uint8_t* data, size_t size, std::vector<uint8_t>& rgba) = 0;
		void Put(std::vector<uint8_t>& rgba, int x, int y, uint8_t r, uint8_t g, uint8_t b) const
		{
			if (x < 0 || y < 0 || x >= width || y >= height)
				return;
			uint8_t* p = &rgba[((size_t)y * width + x) * 4];
			p[0] = r; p[1] = g; p[2] = b; p[3] = 255;
		}
		void PutIndex(std::vector<uint8_t>& rgba, int x, int y, uint8_t index) const
		{
			Put(rgba, x, y, palette[index][0], palette[index][1], palette[index][2]);
		}
	};

	void From555(uint16_t c, uint8_t& r, uint8_t& g, uint8_t& b)
	{
		int R = (c >> 10) & 31, G = (c >> 5) & 31, B = c & 31;
		r = (uint8_t)((R << 3) | (R >> 2)); g = (uint8_t)((G << 3) | (G >> 2)); b = (uint8_t)((B << 3) | (B >> 2));
	}

	struct RawCodec : VideoCodec
	{
		int bits = 24;
		bool rgb565 = false;      // BI_BITFIELDS 16 bit
		void Decode(const uint8_t* data, size_t size, std::vector<uint8_t>& rgba) override
		{
			size_t pitch = (((size_t)width * bits + 31) / 32) * 4;
			for (int row = 0; row < height; row++)
			{
				if ((size_t)(row + 1) * pitch > size)
					break;
				const uint8_t* s = data + (size_t)row * pitch;
				int y = topDown ? row : height - 1 - row;
				for (int x = 0; x < width; x++)
					switch (bits)
					{
					case 8: PutIndex(rgba, x, y, s[x]); break;
					case 16:
					{
						uint16_t c = LE16(s + x * 2);
						uint8_t r, g, b;
						if (rgb565)
						{
							int R = (c >> 11) & 31, G = (c >> 5) & 63, B = c & 31;
							r = (uint8_t)((R << 3) | (R >> 2)); g = (uint8_t)((G << 2) | (G >> 4)); b = (uint8_t)((B << 3) | (B >> 2));
						}
						else
							From555(c, r, g, b);
						Put(rgba, x, y, r, g, b);
						break;
					}
					case 24: Put(rgba, x, y, s[x * 3 + 2], s[x * 3 + 1], s[x * 3]); break;
					case 32: Put(rgba, x, y, s[x * 4 + 2], s[x * 4 + 1], s[x * 4]); break;
					}
			}
		}
	};

	// BI_RLE8 / BI_RLE4: runs and escapes from the bottom row up, over the previous frame
	struct RLECodec : VideoCodec
	{
		bool four = false;
		void Decode(const uint8_t* data, size_t size, std::vector<uint8_t>& rgba) override
		{
			size_t i = 0;
			int x = 0, y = height - 1;
			while (i + 1 < size && y >= 0)
			{
				uint8_t count = data[i++], value = data[i++];
				if (count > 0)
				{
					for (int k = 0; k < count; k++, x++)
						PutIndex(rgba, x, y, four ? (uint8_t)((k & 1) ? value & 15 : value >> 4) : value);
					continue;
				}
				if (value == 0) { x = 0; y--; }                    // end of line
				else if (value == 1) break;                          // end of picture
				else if (value == 2)                                 // delta
				{
					if (i + 1 >= size)
						break;
					x += data[i++];
					y -= data[i++];
				}
				else                                                 // literal pixels
				{
					size_t bytes = four ? (value + 1) / 2 : value;
					if (i + bytes > size)
						break;
					for (int k = 0; k < value; k++, x++)
						PutIndex(rgba, x, y, four ? (uint8_t)((k & 1) ? data[i + k / 2] & 15 : data[i + k / 2] >> 4) : data[i + k]);
					i += (bytes + 1) & ~(size_t)1;                   // padded to 16 bits
				}
			}
		}
	};

	// Microsoft Video 1: 4x4 blocks from the bottom row of blocks up, 8 bit (palette) or 15 bit
	struct CRAMCodec : VideoCodec
	{
		bool eightBit = false;
		void Decode(const uint8_t* data, size_t size, std::vector<uint8_t>& rgba) override
		{
			int blocksWide = width / 4, blocksHigh = height / 4;
			int total = blocksWide * blocksHigh, skip = 0;
			size_t i = 0;
			auto colour = [&](uint16_t c, uint8_t out[3]) {
				if (eightBit)
				{
					out[0] = palette[c & 255][0]; out[1] = palette[c & 255][1]; out[2] = palette[c & 255][2];
				}
				else
					From555(c, out[0], out[1], out[2]);
			};
			for (int by = blocksHigh - 1; by >= 0; by--)
				for (int bx = 0; bx < blocksWide; bx++)
				{
					if (skip > 0)
					{
						skip--;
						total--;
						continue;
					}
					if (i + 2 > size)
						return;
					uint8_t a = data[i++], b = data[i++];
					if (a == 0 && b == 0 && total == 0)
						return;
					int x0 = bx * 4, y0 = by * 4; // top left of the block, rows go down
					uint8_t colours[8][3];
					if ((b & 0xFC) == 0x84)
					{
						skip = ((b - 0x84) << 8) + a - 1; // this block is skipped too
						total--;
						continue;
					}
					bool coded = eightBit ? (b < 0x80 || b >= 0x90) : b < 0x80;
					if (coded)
					{
						uint16_t flags = (uint16_t)((b << 8) | a);
						bool eight;
						if (eightBit)
						{
							eight = b >= 0x90;
							size_t n = eight ? 8 : 2;
							if (i + n > size)
								return;
							for (size_t k = 0; k < n; k++)
								colour(data[i + k], colours[k]);
							i += n;
						}
						else
						{
							if (i + 4 > size)
								return;
							uint16_t c0 = LE16(data + i), c1 = LE16(data + i + 2);
							eight = (c0 & 0x8000) != 0;
							colour(c0, colours[0]);
							colour(c1, colours[1]);
							i += 4;
							if (eight)
							{
								if (i + 12 > size)
									return;
								for (int k = 2; k < 8; k++)
									colour(LE16(data + i + (k - 2) * 2), colours[k]);
								i += 12;
							}
						}
						// the flags run from the bottom row of the block up, left to right
						for (int py = 0; py < 4; py++)
							for (int px = 0; px < 4; px++, flags >>= 1)
							{
								int index = eight ? ((py & 2) << 1) + (px & 2) + ((flags & 1) ^ 1) : (flags & 1) ^ 1;
								Put(rgba, x0 + px, y0 + 3 - py, colours[index][0], colours[index][1], colours[index][2]);
							}
					}
					else
					{
						colour(eightBit ? a : (uint16_t)((b << 8) | a), colours[0]);
						for (int py = 0; py < 4; py++)
							for (int px = 0; px < 4; px++)
								Put(rgba, x0 + px, y0 + py, colours[0][0], colours[0][1], colours[0][2]);
					}
					total--;
				}
		}
	};

	// Cinepak: strips of 4x4 blocks drawn from codebooks of 2x2 pixel vectors
	struct CinepakCodec : VideoCodec
	{
		struct Strip
		{
			uint8_t v1[256][12] = {}, v4[256][12] = {}; // 4 pixels (top left, top right, bottom left, bottom right) RGB
			int x1 = 0, y1 = 0, x2 = 0, y2 = 0;
		};
		Strip strips[32];

		static void Codebook(uint8_t book[256][12], int id, const uint8_t* data, const uint8_t* end)
		{
			int n = (id & 0x04) ? 4 : 6;
			uint32_t flag = 0, mask = 0;
			for (int i = 0; i < 256; i++)
			{
				if ((id & 0x01) && !(mask >>= 1))
				{
					if (data + 4 > end)
						break;
					flag = BE32(data);
					data += 4;
					mask = 0x80000000u;
				}
				if ((id & 0x01) && !(flag & mask))
					continue;
				if (data + n > end)
					break;
				uint8_t* p = book[i];
				for (int k = 0; k < 4; k++)
					p[k * 3] = p[k * 3 + 1] = p[k * 3 + 2] = data[k];
				if (n == 6)
				{
					int u = (int8_t)data[4], v = (int8_t)data[5];
					for (int k = 0; k < 4; k++)
					{
						int y = p[k * 3];
						p[k * 3 + 0] = Clip(y + v * 2);
						p[k * 3 + 1] = Clip(y - (u / 2) - v);
						p[k * 3 + 2] = Clip(y + u * 2);
					}
				}
				data += n;
			}
		}

		void Pixel(std::vector<uint8_t>& rgba, int x, int y, const uint8_t* c) const { Put(rgba, x, y, c[0], c[1], c[2]); }

		bool Vectors(const Strip& s, int id, const uint8_t* data, const uint8_t* end, std::vector<uint8_t>& rgba)
		{
			uint32_t flag = 0, mask = 0;
			for (int y = s.y1; y < s.y2; y += 4)
				for (int x = s.x1; x < s.x2; x += 4)
				{
					if ((id & 0x01) && !(mask >>= 1))
					{
						if (data + 4 > end)
							return false;
						flag = BE32(data);
						data += 4;
						mask = 0x80000000u;
					}
					if ((id & 0x01) && !(flag & mask))
						continue; // unchanged block
					if (!(id & 0x02) && !(mask >>= 1))
					{
						if (data + 4 > end)
							return false;
						flag = BE32(data);
						data += 4;
						mask = 0x80000000u;
					}
					if ((id & 0x02) || (~flag & mask))
					{
						if (data >= end)
							return false;
						const uint8_t* p = s.v1[*data++]; // one vector, each pixel doubled
						for (int k = 0; k < 4; k++)
						{
							int px = x + (k & 1) * 2, py = y + (k >> 1) * 2;
							Pixel(rgba, px, py, p + k * 3); Pixel(rgba, px + 1, py, p + k * 3);
							Pixel(rgba, px, py + 1, p + k * 3); Pixel(rgba, px + 1, py + 1, p + k * 3);
						}
					}
					else
					{
						if (data + 4 > end)
							return false;
						for (int q = 0; q < 4; q++) // four vectors, one per 2x2 quarter
						{
							const uint8_t* p = s.v4[*data++];
							int px = x + (q & 1) * 2, py = y + (q >> 1) * 2;
							Pixel(rgba, px, py, p); Pixel(rgba, px + 1, py, p + 3);
							Pixel(rgba, px, py + 1, p + 6); Pixel(rgba, px + 1, py + 1, p + 9);
						}
					}
				}
			return true;
		}

		void Decode(const uint8_t* data, size_t size, std::vector<uint8_t>& rgba) override
		{
			if (size < 10)
				return;
			const uint8_t* end = data + size;
			int frameFlags = data[0];
			int count = std::min<int>(BE16(data + 8), 32);
			data += 10;
			int y0 = 0;
			int alignedWidth = (width + 3) & ~3, alignedHeight = (height + 3) & ~3;
			for (int i = 0; i < count; i++)
			{
				if (data + 12 > end)
					return;
				Strip& s = strips[i];
				int stripSize = (int)BE24(data + 1) - 12;
				s.y1 = BE16(data + 4);
				if (s.y1 == 0) // relative to the strip before
				{
					s.y1 = y0;
					s.y2 = y0 + BE16(data + 8);
				}
				else
					s.y2 = BE16(data + 8);
				s.x1 = BE16(data + 6);
				s.x2 = BE16(data + 10);
				if (stripSize < 0)
					return;
				data += 12;
				const uint8_t* stripEnd = std::min(data + stripSize, end);
				if (i > 0 && !(frameFlags & 0x01))
				{
					std::memcpy(s.v4, strips[i - 1].v4, sizeof(s.v4));
					std::memcpy(s.v1, strips[i - 1].v1, sizeof(s.v1));
				}
				if (s.x2 > alignedWidth || s.y2 > alignedHeight || s.x1 >= s.x2 || s.y1 >= s.y2)
					return;
				for (const uint8_t* c = data; c + 4 <= stripEnd;)
				{
					int id = c[0];
					int chunkSize = (int)BE24(c + 1) - 4;
					if (chunkSize < 0)
						return;
					c += 4;
					const uint8_t* chunkEnd = std::min(c + chunkSize, stripEnd);
					if (id == 0x20 || id == 0x21 || id == 0x24 || id == 0x25)
						Codebook(s.v4, id, c, chunkEnd);
					else if (id == 0x22 || id == 0x23 || id == 0x26 || id == 0x27)
						Codebook(s.v1, id, c, chunkEnd);
					else if (id == 0x30 || id == 0x31 || id == 0x32)
					{
						Vectors(s, id, c, chunkEnd, rgba);
						break;
					}
					c = chunkEnd;
				}
				data = stripEnd;
				y0 = s.y2;
			}
		}
	};

	// -----------------------------------------------------------------------
	// sound codecs: decode whole blocks to interleaved stereo float
	// -----------------------------------------------------------------------
	struct AudioCodec
	{
		int channels = 1, blockAlign = 1;
		virtual ~AudioCodec() = default;
		// consumes as many whole blocks of `in` as there are, returns the bytes used
		virtual size_t Decode(const uint8_t* in, size_t size, std::vector<float>& out) = 0;
		static void Emit(std::vector<float>& out, float left, float right) { out.push_back(left); out.push_back(right); }
	};

	struct PCMCodec : AudioCodec
	{
		int bits = 16;
		size_t Decode(const uint8_t* in, size_t size, std::vector<float>& out) override
		{
			size_t frame = (size_t)channels * (bits / 8), frames = size / frame;
			for (size_t i = 0; i < frames; i++)
			{
				const uint8_t* p = in + i * frame;
				auto sample = [&](int c) { return bits == 8 ? (p[c] - 128) / 128.0f : (int16_t)LE16(p + c * 2) / 32768.0f; };
				float left = sample(0);
				Emit(out, left, channels > 1 ? sample(1) : left);
			}
			return frames * frame;
		}
	};

	struct MSADPCMCodec : AudioCodec
	{
		int samplesPerBlock = 0;
		std::vector<std::pair<int, int>> coefficients;
		size_t Decode(const uint8_t* in, size_t size, std::vector<float>& out) override
		{
			static const int adaptation[16] = { 230, 230, 230, 230, 307, 409, 512, 614, 768, 614, 512, 409, 307, 230, 230, 230 };
			size_t used = 0;
			int ch = std::min(channels, 2);
			while (used + (size_t)blockAlign <= size && channels <= 2)
			{
				const uint8_t* b = in + used;
				int predictor[2] = {}, delta[2] = {}, s1[2] = {}, s2[2] = {};
				size_t at = 0;
				for (int c = 0; c < ch; c++) predictor[c] = std::min<int>(b[at++], (int)coefficients.size() - 1);
				for (int c = 0; c < ch; c++) { delta[c] = (int16_t)LE16(b + at); at += 2; }
				for (int c = 0; c < ch; c++) { s1[c] = (int16_t)LE16(b + at); at += 2; }
				for (int c = 0; c < ch; c++) { s2[c] = (int16_t)LE16(b + at); at += 2; }
				std::vector<int16_t> pcm;
				pcm.reserve((size_t)samplesPerBlock * ch);
				for (int c = 0; c < ch; c++) pcm.push_back((int16_t)s2[c]);
				for (int c = 0; c < ch; c++) pcm.push_back((int16_t)s1[c]);
				int nibbles = (samplesPerBlock - 2) * ch;
				for (int n = 0; n < nibbles && at < (size_t)blockAlign; n++)
				{
					int c = ch == 2 ? (n & 1) : 0;
					int code = (n & 1) ? b[at] & 15 : b[at] >> 4;
					if (n & 1)
						at++;
					int coef1 = coefficients[predictor[c]].first, coef2 = coefficients[predictor[c]].second;
					int predicted = (s1[c] * coef1 + s2[c] * coef2) / 256;
					predicted += (code >= 8 ? code - 16 : code) * delta[c];
					int16_t sample = Clip16(predicted);
					s2[c] = s1[c];
					s1[c] = sample;
					delta[c] = std::max(16, (adaptation[code] * delta[c]) / 256);
					pcm.push_back(sample);
				}
				for (size_t i = 0; i + ch <= pcm.size(); i += ch)
					Emit(out, pcm[i] / 32768.0f, pcm[i + (ch - 1)] / 32768.0f);
				used += blockAlign;
			}
			return used;
		}
	};

	struct IMAADPCMCodec : AudioCodec
	{
		size_t Decode(const uint8_t* in, size_t size, std::vector<float>& out) override
		{
			static const int steps[89] = {
				7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31, 34, 37, 41, 45, 50, 55, 60, 66, 73, 80, 88, 97,
				107, 118, 130, 143, 157, 173, 190, 209, 230, 253, 279, 307, 337, 371, 408, 449, 494, 544, 598, 658, 724,
				796, 876, 963, 1060, 1166, 1282, 1411, 1552, 1707, 1878, 2066, 2272, 2499, 2749, 3024, 3327, 3660, 4026,
				4428, 4871, 5358, 5894, 6484, 7132, 7845, 8630, 9493, 10442, 11487, 12635, 13899, 15289, 16818, 18500,
				20350, 22385, 24623, 27086, 29794, 32767 };
			static const int indexShift[8] = { -1, -1, -1, -1, 2, 4, 6, 8 };
			size_t used = 0;
			int ch = channels;
			if (ch < 1 || ch > 2 || blockAlign <= 4 * ch)
				return size;
			while (used + (size_t)blockAlign <= size)
			{
				const uint8_t* b = in + used;
				int sample[2] = {}, index[2] = {};
				for (int c = 0; c < ch; c++)
				{
					sample[c] = (int16_t)LE16(b + c * 4);
					index[c] = std::clamp<int>(b[c * 4 + 2], 0, 88);
				}
				int perChannel = 1 + (blockAlign - 4 * ch) * 2 / ch;
				std::vector<int16_t> pcm((size_t)perChannel * ch);
				for (int c = 0; c < ch; c++)
					pcm[c] = (int16_t)sample[c];
				// after the headers: 4 bytes (8 samples) of each channel in turn
				const uint8_t* d = b + 4 * ch;
				int groups = (blockAlign - 4 * ch) / (4 * ch);
				for (int g = 0; g < groups; g++)
					for (int c = 0; c < ch; c++)
						for (int k = 0; k < 8; k++)
						{
							uint8_t byte = d[(g * ch + c) * 4 + k / 2];
							int code = (k & 1) ? byte >> 4 : byte & 15;
							int step = steps[index[c]];
							int diff = step >> 3;
							if (code & 1) diff += step >> 2;
							if (code & 2) diff += step >> 1;
							if (code & 4) diff += step;
							if (code & 8) diff = -diff;
							sample[c] = Clip16(sample[c] + diff);
							index[c] = std::clamp(index[c] + indexShift[code & 7], 0, 88);
							size_t s = 1 + (size_t)g * 8 + k;
							if (s < (size_t)perChannel)
								pcm[s * ch + c] = (int16_t)sample[c];
						}
				for (size_t i = 0; i + ch <= pcm.size(); i += ch)
					Emit(out, pcm[i] / 32768.0f, pcm[i + (ch - 1)] / 32768.0f);
				used += blockAlign;
			}
			return used;
		}
	};

	// -----------------------------------------------------------------------
	// the file
	// -----------------------------------------------------------------------
	class AVISource : public VideoSource
	{
	public:
		File file;
		std::unique_ptr<VideoCodec> video;
		std::unique_ptr<AudioCodec> audio;
		std::vector<Chunk> frames, sound; // in stream order
		double frameTime = 0.0;            // seconds per frame

		bool Advance(double time, std::vector<uint8_t>& frame, std::vector<float>& out) override
		{
			frame.resize((size_t)width * height * 4, 255);
			if (!started)
			{
				std::fill(frame.begin(), frame.end(), 0);
				for (size_t i = 3; i < frame.size(); i += 4)
					frame[i] = 255;
				started = true;
			}
			bool changed = false;
			// every frame up to `time` is decoded: most are drawn over the one before
			while (nextChunk < frames.size())
			{
				const Chunk& c = frames[nextChunk];
				if (!c.palette && shownFrames * frameTime > time)
					break;
				nextChunk++;
				if (c.size == 0)
				{
					shownFrames += c.palette ? 0 : 1; // a dropped frame repeats the last one
					continue;
				}
				buffer.resize(c.size);
				if (!file.Read(c.offset, buffer.data(), c.size))
					continue;
				if (c.palette)
				{
					ChangePalette(); // for the frames that follow
					continue;
				}
				video->Decode(buffer.data(), buffer.size(), frame);
				shownFrames++;
				changed = true;
			}
			// sound up to a quarter second ahead
			while (audio && nextSound < sound.size() && soundSeconds < time + 0.25)
			{
				const Chunk& c = sound[nextSound++];
				size_t old = pendingSound.size();
				pendingSound.resize(old + c.size);
				if (!file.Read(c.offset, pendingSound.data() + old, c.size))
				{
					pendingSound.resize(old);
					continue;
				}
				size_t before = out.size();
				size_t used = audio->Decode(pendingSound.data(), pendingSound.size(), out);
				pendingSound.erase(pendingSound.begin(), pendingSound.begin() + (long)used);
				soundSeconds += (double)(out.size() - before) / 2 / sampleRate;
			}
			return changed;
		}

		bool Ended() override { return nextChunk >= frames.size() && (!audio || nextSound >= sound.size()); }

		void Rewind() override
		{
			nextChunk = shownFrames = nextSound = 0;
			std::memcpy(video->palette, initialPalette, sizeof(initialPalette));
			soundSeconds = 0.0;
			pendingSound.clear();
		}

		uint8_t initialPalette[256][3] = {};

	private:
		size_t nextChunk = 0, shownFrames = 0, nextSound = 0;
		double soundSeconds = 0.0;
		std::vector<uint8_t> buffer, pendingSound;
		bool started = false;

		void ChangePalette()
		{
			if (buffer.size() < 4)
				return;
			int first = buffer[0], count = buffer[1] ? buffer[1] : 256;
			for (int i = 0; i < count && first + i < 256 && 4 + (size_t)i * 4 + 3 <= buffer.size(); i++)
			{
				const uint8_t* e = &buffer[4 + (size_t)i * 4]; // PALETTEENTRY: red, green, blue, flags
				video->palette[first + i][0] = e[0];
				video->palette[first + i][1] = e[1];
				video->palette[first + i][2] = e[2];
			}
		}
	};

	struct StreamInfo
	{
		uint32_t type = 0, handler = 0, scale = 1, rate = 1, length = 0;
		std::vector<uint8_t> format;
	};

	struct Parser
	{
		File& file;
		std::vector<StreamInfo> streams;
		std::vector<std::pair<int, Chunk>> chunks; // stream number, chunk

		explicit Parser(File& f) : file(f) {}

		void List(uint64_t begin, uint64_t end, bool movi, int depth)
		{
			uint64_t at = begin;
			uint8_t head[12];
			while (at + 8 <= end && depth < 8)
			{
				if (!file.Read(at, head, 8))
					return;
				uint32_t id = LE32(head), size = LE32(head + 4);
				uint64_t body = at + 8, next = body + size + (size & 1);
				if (next > end)
					size = (uint32_t)(end - body), next = end;
				if (id == FourCC("LIST") || id == FourCC("RIFF"))
				{
					if (size >= 4 && file.Read(body, head + 8, 4))
					{
						uint32_t kind = LE32(head + 8);
						if (kind == FourCC("strl"))
							streams.emplace_back();
						List(body + 4, body + size, movi || kind == FourCC("movi"), depth + 1);
					}
				}
				else if (!movi && id == FourCC("strh") && !streams.empty() && size >= 28)
				{
					uint8_t h[28];
					if (file.Read(body, h, sizeof(h)))
					{
						StreamInfo& s = streams.back();
						s.type = LE32(h);
						s.handler = LE32(h + 4);
						s.scale = LE32(h + 20);
						s.rate = LE32(h + 24);
					}
					uint8_t l[4];
					if (size >= 36 && file.Read(body + 32, l, 4))
						streams.back().length = LE32(l);
				}
				else if (!movi && id == FourCC("strf") && !streams.empty())
				{
					streams.back().format.resize(size);
					if (size > 0 && !file.Read(body, streams.back().format.data(), size))
						streams.back().format.clear();
				}
				else if (movi && isdigit(head[0]) && isdigit(head[1]))
				{
					Chunk c;
					c.offset = body;
					c.size = size;
					c.palette = head[2] == 'p' && head[3] == 'c';
					chunks.push_back({ (head[0] - '0') * 10 + (head[1] - '0'), c });
				}
				at = next;
			}
		}
	};
}

std::unique_ptr<VideoSource> OpenAVIVideo(const std::string& path, std::string& error, bool withoutSound)
{
	auto avi = std::make_unique<AVISource>();
	avi->file.f = std::fopen(path.c_str(), "rb");
	if (avi->file.f == nullptr)
	{
		error = "cannot open the file";
		return nullptr;
	}
	uint64_t size = avi->file.Size();
	Parser parser(avi->file);
	parser.List(0, size, false, 0); // RIFF AVI, then any RIFF AVIX (OpenDML) parts

	int videoStream = -1, audioStream = -1;
	for (int i = 0; i < (int)parser.streams.size(); i++)
	{
		if (parser.streams[i].type == FourCC("vids") && videoStream < 0)
			videoStream = i;
		else if (parser.streams[i].type == FourCC("auds") && audioStream < 0)
			audioStream = i;
	}
	if (videoStream < 0 || parser.streams[videoStream].format.size() < 40)
	{
		error = "no video stream";
		return nullptr;
	}

	// BITMAPINFOHEADER and its palette
	const StreamInfo& vs = parser.streams[videoStream];
	const uint8_t* bi = vs.format.data();
	uint32_t headerSize = LE32(bi);
	int width = (int)LE32(bi + 4), height = (int)LE32(bi + 8);
	int bits = LE16(bi + 14);
	uint32_t compression = LE32(bi + 16), coloursUsed = LE32(bi + 32);
	bool topDown = height < 0;
	height = std::abs(height);
	std::unique_ptr<VideoCodec> codec;
	auto is = [&](const char* a) { return compression == FourCC(a); };
	if (compression == 0 && (bits == 8 || bits == 16 || bits == 24 || bits == 32))
	{
		auto raw = std::make_unique<RawCodec>();
		raw->bits = bits;
		codec = std::move(raw);
	}
	else if (compression == 3 && (bits == 16 || bits == 32) && vs.format.size() >= headerSize + 12)
	{
		auto raw = std::make_unique<RawCodec>();
		raw->bits = bits;
		raw->rgb565 = bits == 16 && LE32(bi + headerSize + 4) == 0x07E0;
		codec = std::move(raw);
	}
	else if ((compression == 1 && bits == 8) || (compression == 2 && bits == 4))
	{
		auto rle = std::make_unique<RLECodec>();
		rle->four = compression == 2;
		codec = std::move(rle);
	}
	else if (is("CRAM") || is("cram") || is("MSVC") || is("msvc") || is("WHAM") || is("wham"))
	{
		auto cram = std::make_unique<CRAMCodec>();
		cram->eightBit = bits == 8;
		codec = std::move(cram);
	}
	else if (is("cvid") || is("CVID"))
		codec = std::make_unique<CinepakCodec>();
	if (!codec || width <= 0 || height <= 0)
	{
		char name[5] = {};
		std::memcpy(name, &compression, 4);
		error = compression > 3 ? std::string("no decoder for the video codec ") + name : "unsupported video format";
		return nullptr;
	}
	codec->width = width;
	codec->height = height;
	codec->topDown = topDown;
	if (bits <= 8)
	{
		int count = coloursUsed ? (int)std::min<uint32_t>(coloursUsed, 256) : 1 << bits;
		for (int i = 0; i < count && headerSize + (size_t)i * 4 + 3 < vs.format.size(); i++)
		{
			const uint8_t* q = bi + headerSize + (size_t)i * 4; // RGBQUAD: blue, green, red, 0
			codec->palette[i][0] = q[2];
			codec->palette[i][1] = q[1];
			codec->palette[i][2] = q[0];
		}
	}

	std::memcpy(avi->initialPalette, codec->palette, sizeof(avi->initialPalette));
	avi->video = std::move(codec);
	avi->width = width;
	avi->height = height;
	avi->frameTime = vs.rate > 0 && vs.scale > 0 ? (double)vs.scale / vs.rate : 1.0 / 15.0;

	// WAVEFORMATEX
	if (audioStream >= 0 && parser.streams[audioStream].format.size() >= 16)
	{
		const std::vector<uint8_t>& wf = parser.streams[audioStream].format;
		int tag = LE16(&wf[0]), channels = LE16(&wf[2]), blockAlign = LE16(&wf[12]), sampleBits = LE16(&wf[14]);
		int rate = (int)LE32(&wf[4]);
		std::unique_ptr<AudioCodec> sound;
		if (tag == 1 && (sampleBits == 8 || sampleBits == 16))
		{
			auto pcm = std::make_unique<PCMCodec>();
			pcm->bits = sampleBits;
			sound = std::move(pcm);
		}
		else if (tag == 2 && wf.size() >= 22 && channels <= 2)
		{
			auto ms = std::make_unique<MSADPCMCodec>();
			ms->samplesPerBlock = LE16(&wf[18]);
			int count = LE16(&wf[20]);
			for (int i = 0; i < count && 22 + (size_t)i * 4 + 4 <= wf.size(); i++)
				ms->coefficients.push_back({ (int16_t)LE16(&wf[22 + i * 4]), (int16_t)LE16(&wf[24 + i * 4]) });
			if (!ms->coefficients.empty())
				sound = std::move(ms);
		}
		else if (tag == 0x11)
			sound = std::make_unique<IMAADPCMCodec>();
		if (sound && channels > 0 && rate > 0 && blockAlign > 0)
		{
			sound->channels = channels;
			sound->blockAlign = blockAlign;
			avi->audio = std::move(sound);
			avi->sampleRate = rate;
		}
		else if (!withoutSound)
		{
			error = "no decoder for the sound format " + std::to_string(tag);
			return nullptr; // the system's decoders may have one
		}
	}

	for (auto& [stream, chunk] : parser.chunks)
	{
		if (stream == videoStream)
			avi->frames.push_back(chunk);
		else if (stream == audioStream && avi->audio)
			avi->sound.push_back(chunk);
	}
	size_t frameCount = 0;
	for (const Chunk& c : avi->frames)
		frameCount += c.palette ? 0 : 1;
	avi->duration = frameCount * avi->frameTime;
	if (audioStream >= 0 && avi->audio)
	{
		const StreamInfo& as = parser.streams[audioStream];
		if (as.rate > 0)
			avi->duration = std::max(avi->duration, (double)as.length * as.scale / as.rate);
	}
	return avi;
}
