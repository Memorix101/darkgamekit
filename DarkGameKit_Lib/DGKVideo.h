#pragma once
// Video decoding for the Animation commands. Kept free of raylib's headers so the
// Windows decoder can include windows.h.
//
// Decoders, tried in this order:
//   MPEG-1 (.mpg)   pl_mpeg, every platform
//   AVI             DGKVideoAVI.cpp: uncompressed, Cinepak, Microsoft Video 1 and RLE with
//                   PCM or ADPCM sound, every platform (the codecs DBPro's samples use)
//   anything else   Media Foundation on Windows (WMV, MP4, AVI with other codecs)
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

class VideoSource
{
public:
	virtual ~VideoSource() = default;

	int width = 0, height = 0;
	double duration = 0.0;       // seconds, 0 when unknown
	int sampleRate = 0;          // 0 without sound; sound is interleaved stereo float

	// Decodes the stream up to `time` seconds: the newest frame at or before it is written to
	// `frame` (RGBA, top row first, width * height * 4 bytes) and true is returned when that
	// changed it. Sound up to a little past `time` is appended to `audio`.
	virtual bool Advance(double time, std::vector<uint8_t>& frame, std::vector<float>& audio) = 0;
	virtual bool Ended() = 0;    // every frame and sample has been decoded
	virtual void Rewind() = 0;
};

std::unique_ptr<VideoSource> OpenVideo(const std::string& file, std::string& error);

// the decoders
std::unique_ptr<VideoSource> OpenMPEG1Video(const std::string& file, std::string& error);
// withoutSound: plays the pictures alone when the sound's codec is unknown
std::unique_ptr<VideoSource> OpenAVIVideo(const std::string& file, std::string& error, bool withoutSound = false);
std::unique_ptr<VideoSource> OpenSystemVideo(const std::string& file, std::string& error); // null off Windows
