// See DGKSoundRecord.h
#include "DGKSoundRecord.h"

#include <atomic>
#include <cstring>
#include <memory>

#if defined(__has_include)
#if __has_include("external/miniaudio.h")
#define DGK_HAVE_MINIAUDIO 1
#endif
#endif

#ifdef DGK_HAVE_MINIAUDIO
// the same configuration raylib compiles miniaudio with (raudio.c)
#define MA_NO_JACK
#define MA_NO_WAV
#define MA_NO_FLAC
#define MA_NO_MP3
#define MA_NO_RESOURCE_MANAGER
#define MA_NO_NODE_GRAPH
#define MA_NO_ENGINE
#define MA_NO_GENERATION
#include "external/miniaudio.h"

namespace
{
	struct Capture
	{
		ma_device device;
		std::vector<short> samples;
		std::atomic<size_t> count{ 0 };
	};
	std::unique_ptr<Capture> capture;

	void OnData(ma_device* device, void* output, const void* input, ma_uint32 frames)
	{
		(void)output;
		Capture* c = (Capture*)device->pUserData;
		size_t at = c->count.load();
		size_t n = std::min<size_t>(frames, c->samples.size() - at);
		if (n > 0 && input != nullptr)
		{
			std::memcpy(c->samples.data() + at, input, n * sizeof(short));
			c->count.store(at + n);
		}
	}
}

namespace dgkrecord
{
	bool Start(int milliseconds)
	{
		Stop();
		auto c = std::make_unique<Capture>();
		c->samples.assign((size_t)sampleRate * (size_t)(milliseconds > 0 ? milliseconds : 1) / 1000 + 1, 0);
		ma_device_config config = ma_device_config_init(ma_device_type_capture);
		config.capture.format = ma_format_s16;
		config.capture.channels = 1;
		config.sampleRate = sampleRate;
		config.dataCallback = OnData;
		config.pUserData = c.get();
		if (ma_device_init(nullptr, &config, &c->device) != MA_SUCCESS)
			return false;
		if (ma_device_start(&c->device) != MA_SUCCESS)
		{
			ma_device_uninit(&c->device);
			return false;
		}
		capture = std::move(c);
		return true;
	}

	bool Active() { return capture != nullptr; }

	std::vector<short> Stop()
	{
		if (!capture)
			return {};
		ma_device_uninit(&capture->device);
		std::vector<short> samples = std::move(capture->samples);
		samples.resize(capture->count.load());
		capture.reset();
		return samples;
	}
}
#else
namespace dgkrecord
{
	bool Start(int) { return false; }
	bool Active() { return false; }
	std::vector<short> Stop() { return {}; }
}
#endif
