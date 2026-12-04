// Video files through the operating system's decoders: Media Foundation on Windows
// (DBPro used DirectShow, its predecessor). Elsewhere there are none. See DGKVideo.h.
#include "DGKVideo.h"

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <mfapi.h>
#include <mferror.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <propvarutil.h>

#include <algorithm>
#include <cstring>

namespace
{
	template <class T> void Release(T*& p)
	{
		if (p != nullptr)
		{
			p->Release();
			p = nullptr;
		}
	}

	bool StartMediaFoundation()
	{
		static int state = 0; // 0 not tried, 1 running, -1 unavailable
		if (state == 0)
		{
			HRESULT com = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
			(void)com; // RPC_E_CHANGED_MODE: COM already runs on this thread, which is fine
			state = SUCCEEDED(MFStartup(MF_VERSION, MFSTARTUP_LITE)) ? 1 : -1;
		}
		return state == 1;
	}

	std::wstring Wide(const std::string& text)
	{
		int n = MultiByteToWideChar(CP_UTF8, 0, text.c_str(), -1, nullptr, 0);
		std::wstring wide(n > 0 ? n - 1 : 0, L'\0');
		if (n > 1)
			MultiByteToWideChar(CP_UTF8, 0, text.c_str(), -1, &wide[0], n);
		return wide;
	}

	class SystemSource : public VideoSource
	{
	public:
		IMFSourceReader* reader = nullptr;
		bool hasVideo = false, hasAudio = false;
		LONG stride = 0;
		int channels = 0;

		~SystemSource() override { Release(reader); }

		bool ConfigureVideo()
		{
			IMFMediaType* type = nullptr;
			if (FAILED(MFCreateMediaType(&type)))
				return false;
			type->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
			type->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_RGB32);
			HRESULT hr = reader->SetCurrentMediaType((DWORD)MF_SOURCE_READER_FIRST_VIDEO_STREAM, nullptr, type);
			Release(type);
			return SUCCEEDED(hr) && ReadVideoFormat();
		}

		bool ReadVideoFormat()
		{
			IMFMediaType* type = nullptr;
			if (FAILED(reader->GetCurrentMediaType((DWORD)MF_SOURCE_READER_FIRST_VIDEO_STREAM, &type)))
				return false;
			UINT32 w = 0, h = 0;
			MFGetAttributeSize(type, MF_MT_FRAME_SIZE, &w, &h);
			UINT32 s = 0;
			if (SUCCEEDED(type->GetUINT32(MF_MT_DEFAULT_STRIDE, &s)))
				stride = (LONG)s;
			else if (FAILED(MFGetStrideForBitmapInfoHeader(MFVideoFormat_RGB32.Data1, w, &stride)))
				stride = (LONG)w * 4;
			Release(type);
			width = (int)w;
			height = (int)h;
			return width > 0 && height > 0;
		}

		bool ConfigureAudio()
		{
			IMFMediaType* type = nullptr;
			if (FAILED(MFCreateMediaType(&type)))
				return false;
			type->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio);
			type->SetGUID(MF_MT_SUBTYPE, MFAudioFormat_Float);
			HRESULT hr = reader->SetCurrentMediaType((DWORD)MF_SOURCE_READER_FIRST_AUDIO_STREAM, nullptr, type);
			Release(type);
			if (FAILED(hr) || FAILED(reader->GetCurrentMediaType((DWORD)MF_SOURCE_READER_FIRST_AUDIO_STREAM, &type)))
				return false;
			channels = (int)MFGetAttributeUINT32(type, MF_MT_AUDIO_NUM_CHANNELS, 0);
			sampleRate = (int)MFGetAttributeUINT32(type, MF_MT_AUDIO_SAMPLES_PER_SECOND, 0);
			Release(type);
			return channels > 0 && sampleRate > 0;
		}

		bool Advance(double time, std::vector<uint8_t>& frame, std::vector<float>& audio) override
		{
			bool changed = false;
			frame.resize((size_t)width * height * 4, 255);
			while (hasVideo && !videoEnded)
			{
				if (!pendingReady && !ReadVideo())
					break;
				if (pendingTime > time)
					break;
				frame.swap(pending);
				pending.resize(frame.size(), 255);
				pendingReady = false;
				changed = true;
			}
			while (hasAudio && !audioEnded && audioTime < time + 0.25)
				if (!ReadAudio(audio))
					break;
			return changed;
		}

		bool Ended() override
		{
			return (!hasVideo || (videoEnded && !pendingReady)) && (!hasAudio || audioEnded);
		}

		void Rewind() override
		{
			PROPVARIANT position;
			InitPropVariantFromInt64(0, &position);
			reader->SetCurrentPosition(GUID_NULL, position);
			PropVariantClear(&position);
			videoEnded = audioEnded = false;
			pendingReady = false;
			audioTime = 0.0;
		}

	private:
		std::vector<uint8_t> pending;
		double pendingTime = 0.0, audioTime = 0.0;
		bool pendingReady = false, videoEnded = false, audioEnded = false;

		// reads the next frame of the video stream into `pending`
		bool ReadVideo()
		{
			for (;;)
			{
				DWORD flags = 0;
				LONGLONG timestamp = 0;
				IMFSample* sample = nullptr;
				if (FAILED(reader->ReadSample((DWORD)MF_SOURCE_READER_FIRST_VIDEO_STREAM, 0, nullptr, &flags, &timestamp, &sample)))
				{
					videoEnded = true;
					return false;
				}
				if (flags & MF_SOURCE_READERF_CURRENTMEDIATYPECHANGED)
					ReadVideoFormat();
				if (sample == nullptr)
				{
					if (flags & (MF_SOURCE_READERF_ENDOFSTREAM | MF_SOURCE_READERF_ERROR))
					{
						videoEnded = true;
						return false;
					}
					continue; // a gap
				}
				bool copied = CopyFrame(sample);
				Release(sample);
				if (flags & MF_SOURCE_READERF_ENDOFSTREAM)
					videoEnded = true;
				if (copied)
				{
					pendingTime = timestamp / 1e7;
					pendingReady = true;
					return true;
				}
				if (videoEnded)
					return false;
			}
		}

		bool CopyFrame(IMFSample* sample)
		{
			IMFMediaBuffer* buffer = nullptr;
			if (FAILED(sample->ConvertToContiguousBuffer(&buffer)))
				return false;
			pending.resize((size_t)width * height * 4, 255);
			BYTE* first = nullptr;
			LONG pitch = 0;
			IMF2DBuffer* buffer2D = nullptr;
			bool locked2D = SUCCEEDED(buffer->QueryInterface(IID_PPV_ARGS(&buffer2D))) && SUCCEEDED(buffer2D->Lock2D(&first, &pitch));
			BYTE* data = nullptr;
			DWORD length = 0;
			if (!locked2D)
			{
				if (FAILED(buffer->Lock(&data, nullptr, &length)))
				{
					Release(buffer2D);
					Release(buffer);
					return false;
				}
				// a negative stride means the rows are stored bottom up
				pitch = stride;
				first = stride < 0 ? data + (size_t)(height - 1) * (size_t)(-stride) : data;
				if ((size_t)length < (size_t)std::abs(stride) * height)
					first = nullptr;
			}
			if (first != nullptr)
				for (int y = 0; y < height; y++)
				{
					const BYTE* row = first + (ptrdiff_t)y * pitch;
					uint8_t* out = &pending[(size_t)y * width * 4];
					for (int x = 0; x < width; x++)
					{
						out[x * 4 + 0] = row[x * 4 + 2]; // RGB32 is B, G, R, unused
						out[x * 4 + 1] = row[x * 4 + 1];
						out[x * 4 + 2] = row[x * 4 + 0];
						out[x * 4 + 3] = 255;
					}
				}
			if (locked2D)
				buffer2D->Unlock2D();
			else
				buffer->Unlock();
			Release(buffer2D);
			Release(buffer);
			return first != nullptr;
		}

		bool ReadAudio(std::vector<float>& audio)
		{
			DWORD flags = 0;
			LONGLONG timestamp = 0;
			IMFSample* sample = nullptr;
			if (FAILED(reader->ReadSample((DWORD)MF_SOURCE_READER_FIRST_AUDIO_STREAM, 0, nullptr, &flags, &timestamp, &sample)))
			{
				audioEnded = true;
				return false;
			}
			if (flags & (MF_SOURCE_READERF_ENDOFSTREAM | MF_SOURCE_READERF_ERROR))
				audioEnded = true;
			if (sample == nullptr)
				return !audioEnded;
			IMFMediaBuffer* buffer = nullptr;
			if (SUCCEEDED(sample->ConvertToContiguousBuffer(&buffer)))
			{
				BYTE* data = nullptr;
				DWORD length = 0;
				if (SUCCEEDED(buffer->Lock(&data, nullptr, &length)))
				{
					const float* in = (const float*)data;
					size_t frames = length / sizeof(float) / channels;
					for (size_t i = 0; i < frames; i++)
					{
						float left = in[i * channels];
						float right = channels > 1 ? in[i * channels + 1] : left;
						audio.push_back(left);
						audio.push_back(right);
					}
					buffer->Unlock();
					audioTime = timestamp / 1e7 + (double)frames / sampleRate;
				}
				Release(buffer);
			}
			Release(sample);
			return !audioEnded;
		}
	};
}

std::unique_ptr<VideoSource> OpenSystemVideo(const std::string& file, std::string& error)
{
	if (!StartMediaFoundation())
	{
		error = "Media Foundation is not available";
		return nullptr;
	}
	std::wstring wide = Wide(file);
	wchar_t full[MAX_PATH * 4];
	if (GetFullPathNameW(wide.c_str(), (DWORD)(sizeof(full) / sizeof(full[0])), full, nullptr) == 0)
	{
		error = "cannot open the file";
		return nullptr;
	}

	IMFAttributes* attributes = nullptr;
	MFCreateAttributes(&attributes, 1);
	if (attributes != nullptr)
		attributes->SetUINT32(MF_SOURCE_READER_ENABLE_VIDEO_PROCESSING, TRUE); // lets it convert to RGB32
	auto video = std::make_unique<SystemSource>();
	HRESULT hr = MFCreateSourceReaderFromURL(full, attributes, &video->reader);
	Release(attributes);
	if (FAILED(hr))
	{
		error = "Media Foundation cannot read it";
		return nullptr;
	}
	video->reader->SetStreamSelection((DWORD)MF_SOURCE_READER_ALL_STREAMS, FALSE);
	video->reader->SetStreamSelection((DWORD)MF_SOURCE_READER_FIRST_VIDEO_STREAM, TRUE);
	video->hasVideo = video->ConfigureVideo();
	if (!video->hasVideo)
	{
		error = "Media Foundation has no decoder for its video";
		return nullptr;
	}
	if (SUCCEEDED(video->reader->SetStreamSelection((DWORD)MF_SOURCE_READER_FIRST_AUDIO_STREAM, TRUE)))
	{
		video->hasAudio = video->ConfigureAudio();
		if (!video->hasAudio)
		{
			video->sampleRate = 0;
			video->reader->SetStreamSelection((DWORD)MF_SOURCE_READER_FIRST_AUDIO_STREAM, FALSE);
		}
	}

	PROPVARIANT duration;
	PropVariantInit(&duration);
	if (SUCCEEDED(video->reader->GetPresentationAttribute((DWORD)MF_SOURCE_READER_MEDIASOURCE, MF_PD_DURATION, &duration)))
		video->duration = duration.uhVal.QuadPart / 1e7;
	PropVariantClear(&duration);
	return video;
}
#else
std::unique_ptr<VideoSource> OpenSystemVideo(const std::string& file, std::string& error)
{
	(void)file;
	error = "no system video decoder on this platform";
	return nullptr;
}
#endif
