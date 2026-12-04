// Animation commands. See DGKAnimation.h.
//
// As in DBPro, an animation that plays to the screen is pasted onto it after every sync
// (DBPro pastes into the back buffer once the frame is shown), so it sits on the screen
// layer below whatever the program draws until the next sync. Its last picture keeps being
// pasted after it stops. An animation playing to an image is copied into that image instead.
#include "DGKAnimation.h"
#include "DGK3D.h"
#include "DGKImage.h"
#include "DGKVideo.h"

#include <rlgl.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <map>
#include <memory>

namespace
{
	const int AnimationMax = 33;  // numbers 1 to 32, as DBPro
	const int AudioBufferFrames = 4096;

	struct Rect { int left = 0, top = 0, right = 0, bottom = 0; };

	struct Animation
	{
		std::unique_ptr<VideoSource> source;
		Texture2D texture = {};
		std::vector<uint8_t> frame;
		bool hasFrame = false, textureStale = false, imageStale = false;

		AudioStream stream = {};
		bool hasStream = false;
		std::vector<float> sound;      // decoded, interleaved stereo
		size_t soundRead = 0;

		double time = 0.0;             // position in seconds
		double clock = 0.0;            // GetTime() at the last update
		bool running = false;          // DirectShow's graph runs: the position moves
		bool streaming = false;        // started by a play or loop command (ends or loops at the end)
		bool loop = false;

		bool playing = false, paused = false, looped = false; // what the expressions report
		int volume = 100, speed = 100;
		int x1 = 0, y1 = 0, x2 = 0, y2 = 0;
		Rect want;                     // where it is pasted (all zero: nowhere yet)
		int outputImage = 0;
	};

	std::map<int, Animation> animations;
	bool frozen = false;               // dbPreventTextureLock

	bool Valid(int index, const char* command)
	{
		if (index >= 1 && index < AnimationMax)
			return true;
		std::cerr << "DarkGameKit: " << command << ": animation number " << index << " is illegal (1 to " << AnimationMax - 1 << ")\n";
		return false;
	}

	Animation* Find(int index)
	{
		auto it = animations.find(index);
		return it != animations.end() ? &it->second : nullptr;
	}

	Animation* Existing(int index, const char* command)
	{
		if (!Valid(index, command))
			return nullptr;
		Animation* a = Find(index);
		if (a == nullptr)
			std::cerr << "DarkGameKit: " << command << ": animation " << index << " does not exist\n";
		return a;
	}

	void Free(Animation& a)
	{
		if (a.texture.id != 0)
		{
			rlDrawRenderBatchActive();
			UnloadTexture(a.texture);
		}
		if (a.hasStream)
		{
			StopAudioStream(a.stream);
			UnloadAudioStream(a.stream);
		}
		a.source.reset();
	}

	double Rate(const Animation& a) { return std::clamp(a.speed, 0, 100) / 100.0; }

	// DirectShow volume: 100 is full, every step below takes a decibel off
	float Gain(int volume)
	{
		volume = std::clamp(volume, 0, 100);
		return volume == 0 ? 0.0f : (float)std::pow(10.0, -(100 - volume) / 20.0);
	}

	// DB_PlayAnimationToScreen: new placement when `set`, then run from the start
	void PlayToScreen(Animation& a, bool set, int x, int y, int x2, int y2)
	{
		if (set)
		{
			a.x1 = x; a.y1 = y; a.x2 = x2; a.y2 = y2;
		}
		else
		{
			x = a.x1; y = a.y1; x2 = a.x2; y2 = a.y2;
		}
		if (x2 == 0 && y2 == 0)
			a.want = { x, y, x + a.source->width, y + a.source->height };
		else
			a.want = { x, y, x2, y2 };

		a.source->Rewind();
		a.time = 0.0;
		a.clock = GetTime();
		a.sound.clear();
		a.soundRead = 0;
		a.streaming = true;
		a.running = true;
		if (a.hasStream)
		{
			StopAudioStream(a.stream);
			PlayAudioStream(a.stream);
		}
	}

	void Start(Animation& a, bool loop)
	{
		a.loop = loop;
		a.playing = true;
		a.looped = loop;
		a.paused = false;
	}

	void FeedSound(Animation& a)
	{
		if (!a.hasStream || !IsAudioStreamPlaying(a.stream))
			return;
		static std::vector<float> buffer;
		while (IsAudioStreamProcessed(a.stream))
		{
			buffer.assign((size_t)AudioBufferFrames * 2, 0.0f); // silence where the decoder is behind
			size_t available = std::min(buffer.size(), a.sound.size() - a.soundRead);
			std::copy(a.sound.begin() + (long)a.soundRead, a.sound.begin() + (long)(a.soundRead + available), buffer.begin());
			a.soundRead += available;
			UpdateAudioStream(a.stream, buffer.data(), AudioBufferFrames);
			if (available == 0 && !a.running)
				break;
		}
		if (a.soundRead > (1u << 16))
		{
			a.sound.erase(a.sound.begin(), a.sound.begin() + (long)a.soundRead);
			a.soundRead = 0;
		}
	}

	// copies the picture into the image's area, stretched with nearest pixels as DBPro does
	void CopyToImage(Animation& a)
	{
		DGKImage* image = FindImage(a.outputImage);
		if (image == nullptr || image->image.data == nullptr)
			return;
		int w = a.source->width, h = a.source->height;
		Rect r = a.want;
		int regionW = r.right - r.left, regionH = r.bottom - r.top;
		if (regionW <= 0 || regionH <= 0)
			return;
		unsigned char* pixels = (unsigned char*)image->image.data;
		int iw = image->image.width, ih = image->image.height;
		for (int y = std::max(r.top, 0); y < std::min(r.bottom, ih); y++)
		{
			int sy = std::min((int)((double)(y - r.top) * h / regionH), h - 1);
			for (int x = std::max(r.left, 0); x < std::min(r.right, iw); x++)
			{
				int sx = std::min((int)((double)(x - r.left) * w / regionW), w - 1);
				std::memcpy(pixels + ((size_t)y * iw + x) * 4, &a.frame[((size_t)sy * w + sx) * 4], 4);
			}
		}
		rlDrawRenderBatchActive(); // earlier draws keep the old picture
		UpdateTexture(image->texture, image->image.data);
		RefreshImageTexture3D(a.outputImage); // 3D drawing's mipmapped copy follows
	}

	void Update(Animation& a, double now)
	{
		double elapsed = now - a.clock;
		a.clock = now;
		if (a.running)
		{
			a.time += elapsed * Rate(a);
			if (a.source->Advance(a.time, a.frame, a.sound))
			{
				a.hasFrame = true;
				a.textureStale = a.imageStale = true;
			}
			bool complete = a.source->Ended() && (a.source->duration <= 0.0 || a.time >= a.source->duration);
			if (complete && a.streaming && a.loop)
			{
				a.source->Rewind();
				a.time = 0.0;
			}
			else if (complete)
			{
				a.running = false;
				if (a.streaming)
					a.playing = false;
			}
		}
		FeedSound(a);
		if (a.hasStream && !a.running && !a.paused && a.soundRead >= a.sound.size() && IsAudioStreamPlaying(a.stream))
			StopAudioStream(a.stream); // the sound has played out

		if (!a.hasFrame || frozen)
			return;
		if (a.textureStale)
		{
			rlDrawRenderBatchActive();
			UpdateTexture(a.texture, a.frame.data());
			a.textureStale = false;
		}
		if (a.outputImage != 0)
		{
			if (a.imageStale)
				CopyToImage(a);
			a.imageStale = false;
			return;
		}
		Rect r = a.want;
		if (r.right == 0 && r.bottom == 0 && r.left == 0 && r.top == 0)
			return;
		BeginDrawTo(0);
		DrawTexturePro(a.texture, { 0, 0, (float)a.texture.width, (float)a.texture.height },
		               { (float)r.left, (float)r.top, (float)(r.right - r.left), (float)(r.bottom - r.top) },
		               { 0, 0 }, 0.0f, WHITE);
		EndDraw();
	}

	void Area(const Animation& a, int& x, int& y, int& width, int& height)
	{
		if (a.want.right > 0)
		{
			x = a.want.left;
			y = a.want.top;
			width = a.want.right - a.want.left;
			height = a.want.bottom - a.want.top;
		}
		else
		{
			x = y = 0;
			width = a.source->width;
			height = a.source->height;
		}
	}
}

// ---------------------------------------------------------------------------
// engine
// ---------------------------------------------------------------------------
void UpdateAnimations()
{
	double now = GetTime();
	for (auto& [index, a] : animations)
		Update(a, now);
}

void ShutdownAnimation()
{
	for (auto& [index, a] : animations)
		Free(a);
	animations.clear();
}

// ---------------------------------------------------------------------------
// commands
// ---------------------------------------------------------------------------
void dbLoadAnimation(const char* szFilename, int iIndex)
{
	if (!Valid(iIndex, __func__))
		return;
	if (Animation* old = Find(iIndex))
	{
		Free(*old);
		animations.erase(iIndex);
	}
	std::string file = szFilename ? szFilename : "";
	std::string error;
	std::unique_ptr<VideoSource> source = OpenVideo(file, error);
	if (!source)
	{
		std::cerr << "DarkGameKit: dbLoadAnimation could not load \"" << file << "\": " << error << "\n";
		return;
	}

	Animation& a = animations[iIndex];
	a.source = std::move(source);
	Image blank = GenImageColor(a.source->width, a.source->height, BLACK);
	a.texture = LoadTextureFromImage(blank);
	UnloadImage(blank);
	SetTextureFilter(a.texture, TEXTURE_FILTER_BILINEAR);
	if (a.source->sampleRate > 0 && IsAudioDeviceReady())
	{
		SetAudioStreamBufferSizeDefault(AudioBufferFrames);
		a.stream = LoadAudioStream((unsigned int)a.source->sampleRate, 32, 2);
		SetAudioStreamBufferSizeDefault(0);
		a.hasStream = IsAudioStreamValid(a.stream);
		if (a.hasStream)
			SetAudioStreamVolume(a.stream, Gain(a.volume));
	}
	a.clock = GetTime();
}

void dbDeleteAnimation(int animindex)
{
	if (Animation* a = Existing(animindex, __func__))
	{
		Free(*a);
		animations.erase(animindex);
	}
}

void dbPlayAnimation(int animindex)
{
	if (Animation* a = Existing(animindex, __func__))
	{
		PlayToScreen(*a, false, 0, 0, 0, 0);
		Start(*a, false);
	}
}

void dbPlayAnimation(int animindex, int x1, int y1)
{
	if (Animation* a = Existing(animindex, __func__))
	{
		PlayToScreen(*a, true, x1, y1, 0, 0);
		Start(*a, false);
	}
}

void dbPlayAnimation(int animindex, int x1, int y1, int x2, int y2)
{
	if (Animation* a = Existing(animindex, __func__))
	{
		PlayToScreen(*a, true, x1, y1, x2, y2);
		Start(*a, false);
	}
}

// DBPro plays "to a bitmap" on the screen: the bitmap number has no effect
void dbPlayAnimationToBitmap(int animindex, int bitmapindex, int x1, int y1, int x2, int y2)
{
	(void)bitmapindex;
	dbPlayAnimation(animindex, x1, y1, x2, y2);
}

void dbLoopAnimationToBitmap(int animindex, int bitmapindex, int x1, int y1, int x2, int y2)
{
	(void)bitmapindex;
	if (Animation* a = Existing(animindex, __func__))
	{
		PlayToScreen(*a, true, x1, y1, x2, y2);
		Start(*a, true);
	}
}

// The image is made x2 by y2 pixels if it does not exist or is smaller; the animation is
// stretched over (x1, y1)-(x2, y2) of it, and later plays go to the image as well
void dbPlayAnimationToImage(int animindex, int imageindex, int x1, int y1, int x2, int y2)
{
	Animation* a = Existing(animindex, __func__);
	if (a == nullptr || imageindex <= 0)
		return;
	PlayToScreen(*a, true, x1, y1, x2, y2);
	a->outputImage = imageindex;
	DGKImage* image = FindImage(imageindex);
	if (image != nullptr && (x2 > image->image.width || y2 > image->image.height))
	{
		dbDeleteImage(imageindex);
		image = nullptr;
	}
	if (image == nullptr && x2 > 0 && y2 > 0)
		StoreImage(imageindex, GenImageColor(x2, y2, BLACK), false);
	a->imageStale = a->hasFrame;
	Start(*a, false);
}

void dbStopAnimation(int animindex)
{
	if (Animation* a = Existing(animindex, __func__))
	{
		a->streaming = false;
		a->running = false;
		if (a->hasStream)
			StopAudioStream(a->stream);
		a->sound.clear();
		a->soundRead = 0;
		a->playing = false;
		a->looped = false;
	}
}

void dbPauseAnimation(int animindex)
{
	if (Animation* a = Existing(animindex, __func__))
	{
		a->running = false;
		if (a->hasStream)
			PauseAudioStream(a->stream);
		a->paused = true;
	}
}

void dbResumeAnimation(int animindex)
{
	if (Animation* a = Existing(animindex, __func__))
	{
		if (!a->running)
		{
			a->running = true;
			a->clock = GetTime();
			if (a->hasStream)
			{
				if (a->paused)
					ResumeAudioStream(a->stream);
				else
					PlayAudioStream(a->stream);
			}
		}
		a->paused = false;
	}
}

void dbLoopAnimation(int animindex)
{
	if (Animation* a = Existing(animindex, __func__))
	{
		PlayToScreen(*a, false, 0, 0, 0, 0);
		Start(*a, true);
	}
}

void dbPlaceAnimation(int animindex, int x1, int y1, int x2, int y2)
{
	if (!Valid(animindex, __func__))
		return;
	if (Animation* a = Find(animindex))
	{
		a->x1 = x1; a->y1 = y1; a->x2 = x2; a->y2 = y2;
		a->want = { x1, y1, x2, y2 };
	}
}

void dbSetAnimationVolume(int animindex, int ivolume)
{
	if (!Valid(animindex, __func__))
		return;
	if (Animation* a = Find(animindex))
	{
		a->volume = ivolume;
		if (a->hasStream)
			SetAudioStreamVolume(a->stream, Gain(ivolume));
	}
}

// 0 to 100 percent of the normal speed (DirectShow cannot play faster); the sound follows
void dbSetAnimationSpeed(int animindex, int ispeed)
{
	if (!Valid(animindex, __func__))
		return;
	if (Animation* a = Find(animindex))
	{
		a->speed = ispeed;
		if (a->hasStream)
			SetAudioStreamPitch(a->stream, (float)std::max(Rate(*a), 0.01));
	}
}

int dbAnimationExist(int animindex)
{
	return animindex >= 1 && animindex < AnimationMax && Find(animindex) ? 1 : 0;
}

int dbAnimationPlaying(int animindex)
{
	Animation* a = animindex >= 1 && animindex < AnimationMax ? Find(animindex) : nullptr;
	return a && a->playing ? 1 : 0;
}

int dbAnimationPaused(int animindex)
{
	Animation* a = animindex >= 1 && animindex < AnimationMax ? Find(animindex) : nullptr;
	return a && a->paused ? 1 : 0;
}

int dbAnimationLooping(int animindex)
{
	Animation* a = animindex >= 1 && animindex < AnimationMax ? Find(animindex) : nullptr;
	return a && a->looped ? 1 : 0;
}

int dbAnimationPositionX(int animindex)
{
	Animation* a = animindex >= 1 && animindex < AnimationMax ? Find(animindex) : nullptr;
	int x = 0, y = 0, w = 0, h = 0;
	if (a)
		Area(*a, x, y, w, h);
	return x;
}

int dbAnimationPositionY(int animindex)
{
	Animation* a = animindex >= 1 && animindex < AnimationMax ? Find(animindex) : nullptr;
	int x = 0, y = 0, w = 0, h = 0;
	if (a)
		Area(*a, x, y, w, h);
	return y;
}

int dbAnimationWidth(int animindex)
{
	Animation* a = animindex >= 1 && animindex < AnimationMax ? Find(animindex) : nullptr;
	int x = 0, y = 0, w = 0, h = 0;
	if (a)
		Area(*a, x, y, w, h);
	return w;
}

int dbAnimationHeight(int animindex)
{
	Animation* a = animindex >= 1 && animindex < AnimationMax ? Find(animindex) : nullptr;
	int x = 0, y = 0, w = 0, h = 0;
	if (a)
		Area(*a, x, y, w, h);
	return h;
}

int dbAnimationVolume(int animindex)
{
	Animation* a = animindex >= 1 && animindex < AnimationMax ? Find(animindex) : nullptr;
	return a ? a->volume : 0;
}

int dbAnimationSpeed(int animindex)
{
	Animation* a = animindex >= 1 && animindex < AnimationMax ? Find(animindex) : nullptr;
	return a ? a->speed : 0;
}

// No DVD drive: DBPro fails silently and the number stays free
void dbLoadDVDAnimation(int animindex)
{
	if (animindex >= 1 && animindex < AnimationMax)
		if (Animation* old = Find(animindex))
		{
			Free(*old);
			animations.erase(animindex);
		}
}

void dbSetDVDChapter(int animindex, int iTitle, int iChapterNumber)
{
	(void)animindex;
	(void)iTitle;
	(void)iChapterNumber;
}

int dbTotalDVDChapters(int animindex, int iTitle)
{
	(void)iTitle;
	if (animindex >= 1 && animindex < AnimationMax && Find(animindex))
		return -1; // an animation from a file: no disc
	return 0;
}

long long dbGetAnimationPosition(int AnimIndex)
{
	Animation* a = Find(AnimIndex);
	return a ? (long long)(a->time * 1e7) : 0;
}

long long dbGetAnimationStopPosition(int AnimIndex)
{
	Animation* a = Find(AnimIndex);
	return a ? (long long)(a->source->duration * 1e7) : 0;
}

REFTIME dbGetAnimationStopTime(int AnimIndex)
{
	Animation* a = Find(AnimIndex);
	return a ? a->source->duration : 0.0;
}

IMediaSeeking* dbGetAnimationMediaSeeking(int AnimIndex)
{
	(void)AnimIndex;
	return nullptr;
}

void dbPreventTextureLock(bool bDoNotLock)
{
	frozen = bDoNotLock;
}

void dbUpdateAllAnimation(void)
{
	UpdateAnimations();
}
