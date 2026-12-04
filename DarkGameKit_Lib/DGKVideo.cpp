// Picks a decoder for a video file and decodes MPEG-1 with pl_mpeg. See DGKVideo.h.
#include "DGKVideo.h"

#ifdef _MSC_VER
#pragma warning(push, 0) // the library's own conversions
#endif
#define PL_MPEG_IMPLEMENTATION
#include <pl_mpeg.h>
#ifdef _MSC_VER
#pragma warning(pop)
#endif

#include <cstdio>
#include <cstring>

namespace
{
	class MPEG1Source : public VideoSource
	{
	public:
		explicit MPEG1Source(plm_t* plm) : plm(plm)
		{
			width = plm_get_width(plm);
			height = plm_get_height(plm);
			duration = plm_get_duration(plm);
			if (plm_get_num_audio_streams(plm) > 0)
			{
				sampleRate = plm_get_samplerate(plm);
				plm_set_audio_lead_time(plm, 0.25);
			}
			else
				plm_set_audio_enabled(plm, 0);
			plm_set_video_decode_callback(plm, OnVideo, this);
			plm_set_audio_decode_callback(plm, OnAudio, this);
		}
		~MPEG1Source() override { plm_destroy(plm); }

		bool Advance(double time, std::vector<uint8_t>& frame, std::vector<float>& audio) override
		{
			frame.resize((size_t)width * height * 4, 255); // pl_mpeg writes colour, alpha stays opaque
			frameOut = &frame;
			audioOut = &audio;
			changed = false;
			double now = plm_get_time(plm);
			if (time > now && !plm_has_ended(plm))
				plm_decode(plm, time - now);
			frameOut = nullptr;
			audioOut = nullptr;
			return changed;
		}

		bool Ended() override { return plm_has_ended(plm) != 0; }
		void Rewind() override { plm_rewind(plm); }

	private:
		static void OnVideo(plm_t*, plm_frame_t* frame, void* user)
		{
			MPEG1Source* self = (MPEG1Source*)user;
			if (self->frameOut == nullptr || (int)frame->width != self->width || (int)frame->height != self->height)
				return;
			plm_frame_to_rgba(frame, self->frameOut->data(), self->width * 4);
			self->changed = true;
		}

		static void OnAudio(plm_t*, plm_samples_t* samples, void* user)
		{
			MPEG1Source* self = (MPEG1Source*)user;
			if (self->audioOut != nullptr)
				self->audioOut->insert(self->audioOut->end(), samples->interleaved, samples->interleaved + samples->count * 2);
		}

		plm_t* plm;
		std::vector<uint8_t>* frameOut = nullptr;
		std::vector<float>* audioOut = nullptr;
		bool changed = false;
	};

	// the first bytes tell the container apart from the file name
	std::string Signature(const std::string& file)
	{
		unsigned char head[12] = {};
		FILE* f = std::fopen(file.c_str(), "rb");
		if (f == nullptr)
			return std::string();
		size_t read = std::fread(head, 1, sizeof(head), f);
		std::fclose(f);
		if (read >= 12 && std::memcmp(head, "RIFF", 4) == 0 && std::memcmp(head + 8, "AVI ", 4) == 0)
			return "avi";
		if (read >= 4 && head[0] == 0 && head[1] == 0 && head[2] == 1 && (head[3] == 0xBA || head[3] == 0xB3))
			return "mpeg";
		return "other";
	}
}

std::unique_ptr<VideoSource> OpenMPEG1Video(const std::string& file, std::string& error)
{
	plm_t* plm = plm_create_with_filename(file.c_str());
	if (plm == nullptr)
	{
		error = "cannot open the file";
		return nullptr;
	}
	if (!plm_has_headers(plm))
		plm_probe(plm, 5000 * 1024);
	if (plm_get_num_video_streams(plm) == 0 || plm_get_width(plm) <= 0)
	{
		plm_destroy(plm);
		error = "not an MPEG-1 video";
		return nullptr;
	}
	return std::make_unique<MPEG1Source>(plm);
}

std::unique_ptr<VideoSource> OpenVideo(const std::string& file, std::string& error)
{
	std::string kind = Signature(file);
	if (kind.empty())
	{
		error = "cannot open the file";
		return nullptr;
	}
	std::string own;
	std::unique_ptr<VideoSource> video;
	if (kind == "mpeg")
		video = OpenMPEG1Video(file, own);
	else if (kind == "avi")
		video = OpenAVIVideo(file, own);
	if (video)
		return video;

	// the system's decoders (MPEG-1 files pl_mpeg cannot read, AVI with other codecs, WMV, MP4)
	std::string system;
	video = OpenSystemVideo(file, system);
	if (video)
		return video;
	if (kind == "avi")
	{
		std::string silent;
		video = OpenAVIVideo(file, silent, true); // the pictures without their sound
		if (video)
		{
			std::fprintf(stderr, "DarkGameKit: %s plays without sound (%s)\n", file.c_str(), own.c_str());
			return video;
		}
	}
	error = !own.empty() ? own + (system.empty() ? "" : "; " + system) : system;
	return nullptr;
}
