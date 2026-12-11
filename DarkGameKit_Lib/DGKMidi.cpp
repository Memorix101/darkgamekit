// MIDI music (.mid) for dbLoadMusic. raylib cannot play MIDI, and DBPro played it through
// DirectMusic's General MIDI synth; here TinySoundFont plays the song with a SoundFont into
// 16-bit stereo PCM (a WAV in memory) that raylib then streams like any other music. The first
// seconds are ready when dbLoadMusic returns, the rest follows on a thread; it runs many times
// faster than playback, so the stream only ever reads samples that are written already.
//
// The SoundFont (.sf2; .sf3 is not supported) is looked for in this order:
//   the DGK_SOUNDFONT environment variable (a file path),
//   soundfont.sf2 next to the executable, soundfont.sf2 in the working folder,
//   the first .sf2 file next to the executable.
#include "DGKGlobals.h"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <iostream>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#define TSF_IMPLEMENTATION
#include "tsf.h"
#define TML_IMPLEMENTATION
#include "tml.h"

namespace
{
	const int SampleRate = 44100;
	// tsf plays at full level with no headroom: General MIDI songs then peak far above it
	const float Gain = -20.0f; // dB

	tsf* soundFont = nullptr;    // loaded once; each song plays on a copy of it
	bool soundFontSearched = false;

	std::string FindSoundFont()
	{
		namespace fs = std::filesystem;
		std::error_code ec;
		if (const char* env = std::getenv("DGK_SOUNDFONT"))
			if (*env && fs::is_regular_file(env, ec))
				return env;
		fs::path exeDir = GetApplicationDirectory();
		if (fs::is_regular_file(exeDir / "soundfont.sf2", ec))
			return (exeDir / "soundfont.sf2").string();
		if (fs::is_regular_file("soundfont.sf2", ec))
			return "soundfont.sf2";
		for (const auto& entry : fs::directory_iterator(exeDir, ec))
		{
			std::string ext = entry.path().extension().string();
			for (char& c : ext)
				c = (char)std::tolower((unsigned char)c);
			if (ext == ".sf2" && entry.is_regular_file(ec))
				return entry.path().string();
		}
		return std::string();
	}

	tsf* SoundFont()
	{
		if (soundFont || soundFontSearched)
			return soundFont;
		soundFontSearched = true;
		std::string file = FindSoundFont();
		if (file.empty())
		{
			std::cerr << "DarkGameKit: MIDI music needs a SoundFont: put soundfont.sf2 next to the program or set DGK_SOUNDFONT\n";
			return nullptr;
		}
		soundFont = tsf_load_filename(file.c_str());
		if (!soundFont)
			std::cerr << "DarkGameKit: could not load the SoundFont '" << file << "'\n";
		return soundFont;
	}

	void Put16(std::vector<unsigned char>& out, size_t at, unsigned int v)
	{
		out[at] = (unsigned char)v;
		out[at + 1] = (unsigned char)(v >> 8);
	}

	void Put32(std::vector<unsigned char>& out, size_t at, unsigned int v)
	{
		Put16(out, at, v & 0xFFFF);
		Put16(out, at + 2, v >> 16);
	}
}

bool IsMidiFile(const std::string& fileName)
{
	std::string ext = std::filesystem::path(fileName).extension().string();
	for (char& c : ext)
		c = (char)std::tolower((unsigned char)c);
	return ext == ".mid" || ext == ".midi" || ext == ".rmi";
}

namespace
{
	// A song is played into its WAV buffer: the first seconds at once, the rest on a thread that
	// runs far ahead of playback, so loading takes no time. The song's length is known up front.
	struct Render
	{
		tsf* synth = nullptr;
		tml_message* song = nullptr;
		tml_message* msg = nullptr;
		std::shared_ptr<std::vector<unsigned char>> wav;
		size_t frames = 0, done = 0;
		double msec = 0.0;
		std::atomic<bool> cancel{ false };
		std::atomic<bool> finished{ false };
		std::thread thread;
	};

	std::mutex fontMutex; // tsf_copy and tsf_close count the shared samples without locking
	std::vector<std::unique_ptr<Render>> renders;

	void RenderFrames(Render& r, size_t until)
	{
		short* pcm = (short*)(r.wav->data() + 44);
		while (r.done < until && !r.cancel)
		{
			int block = (int)std::min<size_t>(TSF_RENDER_EFFECTSAMPLEBLOCK, until - r.done);
			for (r.msec += block * (1000.0 / SampleRate); r.msg && r.msec >= r.msg->time; r.msg = r.msg->next)
			{
				switch (r.msg->type)
				{
				case TML_PROGRAM_CHANGE: tsf_channel_set_presetnumber(r.synth, r.msg->channel, r.msg->program, r.msg->channel == 9); break;
				case TML_NOTE_ON: tsf_channel_note_on(r.synth, r.msg->channel, r.msg->key, r.msg->velocity / 127.0f); break;
				case TML_NOTE_OFF: tsf_channel_note_off(r.synth, r.msg->channel, r.msg->key); break;
				case TML_PITCH_BEND: tsf_channel_set_pitchwheel(r.synth, r.msg->channel, r.msg->pitch_bend); break;
				case TML_CONTROL_CHANGE: tsf_channel_midi_control(r.synth, r.msg->channel, r.msg->control, r.msg->control_value); break;
				default: break;
				}
			}
			tsf_render_short(r.synth, pcm + r.done * 2, block, 0);
			r.done += block;
		}
	}

	void FinishRender(Render& r)
	{
		{
			std::lock_guard<std::mutex> lock(fontMutex);
			tsf_close(r.synth);
		}
		tml_free(r.song);
		r.synth = nullptr;
		r.song = nullptr;
		r.finished = true;
	}

#if defined(__EMSCRIPTEN__)
	// No threads on the web (they would need a cross-origin isolated page): every frame plays
	// each song further into its buffer, well ahead of playback
	const bool Threads = false;
#else
	const bool Threads = true;
#endif

	// forget the renders whose threads are done
	void ReapRenders()
	{
		for (size_t i = 0; i < renders.size();)
		{
			if (renders[i]->finished)
			{
				if (renders[i]->thread.joinable())
					renders[i]->thread.join();
				renders.erase(renders.begin() + i);
			}
			else
				i++;
		}
	}
}

bool LoadMidiMusic(const std::string& fileName, Music& music, std::shared_ptr<std::vector<unsigned char>>& memory)
{
	ReapRenders();
	tml_message* song = tml_load_filename(fileName.c_str());
	if (!song)
		return false;
	tsf* base = SoundFont();
	if (!base)
	{
		tml_free(song);
		return false;
	}
	unsigned int lengthMs = 0;
	tml_get_info(song, nullptr, nullptr, nullptr, nullptr, &lengthMs);

	auto render = std::make_unique<Render>();
	Render& r = *render;
	{
		std::lock_guard<std::mutex> lock(fontMutex);
		r.synth = tsf_copy(base);
	}
	tsf_set_output(r.synth, TSF_STEREO_INTERLEAVED, SampleRate, Gain);
	tsf_channel_set_bank_preset(r.synth, 9, 128, 0); // channel 10 is the drum kit
	r.song = song;
	r.msg = song;

	// the song ends with its last event, so looping music joins without a gap
	r.frames = (size_t)((double)lengthMs * SampleRate / 1000.0) + 1;
	r.wav = std::make_shared<std::vector<unsigned char>>(44 + r.frames * 4);

	// a WAV file in memory; raylib reads it in place, so the memory lives as long as the music
	std::vector<unsigned char>& out = *r.wav;
	unsigned int dataSize = (unsigned int)(r.frames * 4);
	std::memcpy(&out[0], "RIFF", 4);
	Put32(out, 4, 36 + dataSize);
	std::memcpy(&out[8], "WAVEfmt ", 8);
	Put32(out, 16, 16);
	Put16(out, 20, 1);              // PCM
	Put16(out, 22, 2);              // stereo
	Put32(out, 24, SampleRate);
	Put32(out, 28, SampleRate * 4); // bytes per second
	Put16(out, 32, 4);              // bytes per frame
	Put16(out, 34, 16);
	std::memcpy(&out[36], "data", 4);
	Put32(out, 40, dataSize);

	RenderFrames(r, std::min(r.frames, (size_t)SampleRate * 2));
	music = LoadMusicStreamFromMemory(".wav", out.data(), (int)out.size());
	if (!IsMusicValid(music))
	{
		FinishRender(r);
		return false;
	}
	memory = r.wav;
	if (r.done < r.frames)
	{
		if (Threads)
			r.thread = std::thread([&r]() {
				RenderFrames(r, r.frames);
				FinishRender(r);
			});
		renders.push_back(std::move(render));
	}
	else
		FinishRender(r);
	return true;
}

void UpdateMidi()
{
	if (Threads || renders.empty())
		return;
	// four times as fast as it plays, and more while the frame has time left
	const size_t step = (size_t)(std::max(GetFrameTime(), 1.0f / 60.0f) * SampleRate * 4);
	const double start = GetTime();
	for (auto& r : renders)
		RenderFrames(*r, std::min(r->frames, r->done + step));
	for (auto& r : renders)
		while (r->done < r->frames && GetTime() - start < 0.003)
			RenderFrames(*r, std::min(r->frames, r->done + (size_t)SampleRate / 10));
	for (auto& r : renders)
		if (r->done >= r->frames && !r->finished)
			FinishRender(*r);
	ReapRenders();
}

void ShutdownMidi()
{
	for (auto& r : renders)
	{
		r->cancel = true;
		if (r->thread.joinable())
			r->thread.join();
		if (!r->finished)
			FinishRender(*r);
	}
	renders.clear();
	if (soundFont)
		tsf_close(soundFont);
	soundFont = nullptr;
	soundFontSearched = false;
}
