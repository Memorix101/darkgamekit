#include "DGKSound.h"
#include "DGKSoundRecord.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <vector>

static Vector3 listenerPosition = { 0, 0, 0 };
static Vector3 listenerAngle = { 0, 0, 0 };
static float listenerScale = 1.0f;

DGKSound* FindSound(int iSound)
{
	auto it = soundRef.find(iSound);
	return it != soundRef.end() ? &it->second : nullptr;
}

// The sound that plays: the cropped segment while one is active, otherwise the sound itself
static Sound& Playing(DGKSound& sound)
{
	return sound.segmentActive ? sound.segment : sound.sound;
}

static const Wave* SampleData(const DGKSound& sound)
{
	if (!sound.alias)
		return sound.wave.data ? &sound.wave : nullptr;
	auto it = soundRef.find(sound.source);
	return it != soundRef.end() && it->second.wave.data ? &it->second.wave : nullptr;
}

static void ClearSegment(DGKSound& sound)
{
	if (sound.segment.frameCount > 0)
	{
		StopSound(sound.segment);
		UnloadSound(sound.segment);
	}
	sound.segment = {};
	sound.segmentActive = false;
}

// Applies volume, pan and speed, including the 3D attenuation
static void ApplySettings(DGKSound& sound)
{
	float volume = sound.volume / 100.0f;
	float pan = sound.pan / 10000.0f;

	if (sound.is3D)
	{
		Vector3 d = { sound.position.x - listenerPosition.x, sound.position.y - listenerPosition.y, sound.position.z - listenerPosition.z };
		float distance = sqrtf(d.x * d.x + d.y * d.y + d.z * d.z) * listenerScale;
		volume *= distance > 1.0f ? 1.0f / distance : 1.0f;
		if (distance > 0.0001f)
		{
			// listener's right vector for its Y rotation (left-handed, Z forward)
			float yaw = listenerAngle.y * DEG2RAD;
			float right = (d.x * cosf(yaw) - d.z * sinf(yaw)) * listenerScale / distance;
			pan = std::clamp(right, -1.0f, 1.0f);
		}
	}

	Sound& playing = Playing(sound);
	SetSoundVolume(playing, volume);
	SetSoundPan(playing, pan); // raylib: -1 left, 0 centre, 1 right
	if (sound.speed > 0 && sound.sound.stream.sampleRate > 0)
		SetSoundPitch(playing, (float)sound.speed / (float)sound.sound.stream.sampleRate);
}

// Restarts looping sounds, updates 3D sounds and streams music; called once per frame
void UpdateAudio()
{
	for (auto& [id, sound] : soundRef)
	{
		if (sound.is3D)
			ApplySettings(sound);
		if (sound.looping && !sound.paused && !IsSoundPlaying(Playing(sound)))
			PlaySound(Playing(sound));
	}

	UpdateMidi();
	for (auto& [id, music] : musicRef)
		UpdateMusicStream(music.music);
}

void ShutdownAudio()
{
	for (auto& [id, music] : musicRef) UnloadMusicStream(music.music);
	for (auto& [id, sound] : soundRef) ClearSegment(sound);
	for (auto& [id, sound] : soundRef) if (sound.alias) UnloadSoundAlias(sound.sound);
	for (auto& [id, sound] : soundRef)
	{
		if (sound.alias)
			continue;
		UnloadSound(sound.sound);
		UnloadWave(sound.wave);
	}
	musicRef.clear();
	soundRef.clear();
	ShutdownMidi();
}

// ---------------------------------------------------------------------------
// load / save / delete
// ---------------------------------------------------------------------------
void StoreSoundFromWave(int iSound, Wave wave)
{
	dbDeleteSound(iSound);
	DGKSound entry;
	entry.id = iSound;
	entry.wave = wave;
	entry.sound = LoadSoundFromWave(wave);
	entry.speed = (int)wave.sampleRate;
	soundRef[iSound] = entry;
}

void dbLoadSound(const char* szFilename, int iSound, int iFlag, int iSilentFail, int iGlobal)
{
	(void)iFlag; (void)iGlobal;
	Wave wave = LoadWave(szFilename);
	if (!IsWaveValid(wave))
	{
		if (!iSilentFail)
			std::cerr << "DarkGameKit: dbLoadSound could not load \"" << szFilename << "\"\n";
		return;
	}
	StoreSoundFromWave(iSound, wave);
}

void dbLoadSound(const char* szFilename, int iSound) { dbLoadSound(szFilename, iSound, 0, 0, 0); }
void dbLoadSound(const char* szFilename, int iSound, int iFlag) { dbLoadSound(szFilename, iSound, iFlag, 0, 0); }
void dbLoadSound(const char* szFilename, int iSound, int iFlag, int iSilentFail) { dbLoadSound(szFilename, iSound, iFlag, iSilentFail, 0); }

void dbLoad3DSound(const char* szFilename, int iSound, int iSilentFail, int iGlobal)
{
	dbLoadSound(szFilename, iSound, 0, iSilentFail, iGlobal);
	if (DGKSound* sound = FindSound(iSound))
	{
		sound->is3D = true;
		ApplySettings(*sound);
	}
}

void dbLoad3DSound(const char* szFilename, int iSound) { dbLoad3DSound(szFilename, iSound, 0, 0); }
void dbLoad3DSound(const char* szFilename, int iSound, int iSilentFail) { dbLoad3DSound(szFilename, iSound, iSilentFail, 0); }

void dbSaveSound(const char* szFilename, int iSound)
{
	DGKSound* sound = FindSound(iSound);
	const Wave* wave = sound ? SampleData(*sound) : nullptr;
	if (wave)
		ExportWave(*wave, szFilename);
}

void dbDeleteSound(int iSound)
{
	DGKSound* sound = FindSound(iSound);
	if (sound == nullptr)
		return;

	ClearSegment(*sound);
	if (sound->alias)
	{
		UnloadSoundAlias(sound->sound);
		soundRef.erase(iSound);
		return;
	}

	// clones share this sound's samples, so they go first
	for (auto it = soundRef.begin(); it != soundRef.end();)
	{
		if (it->second.alias && it->second.source == iSound)
		{
			ClearSegment(it->second);
			UnloadSoundAlias(it->second.sound);
			it = soundRef.erase(it);
		}
		else
		{
			++it;
		}
	}

	sound = FindSound(iSound);
	UnloadSound(sound->sound);
	UnloadWave(sound->wave);
	soundRef.erase(iSound);
}

void dbCloneSound(int iDestination, int iSource)
{
	DGKSound* source = FindSound(iSource);
	if (source == nullptr || iDestination == iSource)
		return;

	// a clone of a clone shares the original's samples
	int original = source->alias ? source->source : iSource;
	if (iDestination == original)
		return;

	dbDeleteSound(iDestination);
	source = FindSound(iSource);
	DGKSound entry = *source;
	entry.id = iDestination;
	entry.alias = true;
	entry.source = original;
	entry.wave = {};
	entry.segment = {};
	entry.segmentActive = false;
	entry.looping = false;
	entry.paused = false;
	entry.sound = LoadSoundAlias(source->sound);
	soundRef[iDestination] = entry;
}

// ---------------------------------------------------------------------------
// playback
// ---------------------------------------------------------------------------
static void StopAll(DGKSound& sound)
{
	StopSound(sound.sound);
	ClearSegment(sound);
}

// Plays the frames between the byte offsets start and end (end <= 0: to the end of the sound)
static void PlayRange(DGKSound& sound, int startByte, int endByte, bool loop)
{
	StopAll(sound);
	sound.looping = loop;
	sound.paused = false;

	const Wave* wave = SampleData(sound);
	if (wave && (startByte > 0 || endByte > 0))
	{
		const int frameBytes = (int)(wave->channels * wave->sampleSize / 8);
		int first = std::clamp(startByte / std::max(frameBytes, 1), 0, (int)wave->frameCount);
		int last = endByte > 0 ? std::clamp(endByte / std::max(frameBytes, 1), first, (int)wave->frameCount) : (int)wave->frameCount;
		if (last > first)
		{
			Wave part = WaveCopy(*wave);
			WaveCrop(&part, first, last);
			sound.segment = LoadSoundFromWave(part);
			UnloadWave(part);
			sound.segmentActive = true;
		}
	}

	ApplySettings(sound);
	PlaySound(Playing(sound));
}

void dbPlaySound(int iSound)
{
	if (DGKSound* sound = FindSound(iSound))
		PlayRange(*sound, 0, 0, false);
}

void dbPlaySound(int iSound, int iStartPosition)
{
	if (DGKSound* sound = FindSound(iSound))
		PlayRange(*sound, iStartPosition, 0, false);
}

void dbLoopSound(int iSound)
{
	DGKSound* sound = FindSound(iSound);
	if (sound == nullptr)
		return;
	if (sound->segmentActive || !IsSoundPlaying(sound->sound))
	{
		PlayRange(*sound, 0, 0, true);
		return;
	}
	sound->looping = true; // already playing: keep going and repeat
	sound->paused = false;
}

void dbLoopSound(int iSound, int iStart)
{
	if (DGKSound* sound = FindSound(iSound))
		PlayRange(*sound, iStart, 0, true);
}

void dbLoopSound(int iSound, int iStart, int iEnd)
{
	if (DGKSound* sound = FindSound(iSound))
		PlayRange(*sound, iStart, iEnd, true);
}

void dbLoopSound(int iSound, int iStart, int iEnd, int iInitialPosition)
{
	(void)iInitialPosition; // the loop always starts at iStart
	dbLoopSound(iSound, iStart, iEnd);
}

void dbStopSound(int iSound)
{
	if (DGKSound* sound = FindSound(iSound))
	{
		sound->looping = false;
		sound->paused = false;
		StopAll(*sound);
	}
}

void dbPauseSound(int iSound)
{
	if (DGKSound* sound = FindSound(iSound))
	{
		sound->paused = true;
		PauseSound(Playing(*sound));
	}
}

void dbResumeSound(int iSound)
{
	if (DGKSound* sound = FindSound(iSound))
	{
		sound->paused = false;
		ResumeSound(Playing(*sound));
	}
}

// ---------------------------------------------------------------------------
// settings
// ---------------------------------------------------------------------------
void dbSetSoundPan(int iSound, int iPan)
{
	if (DGKSound* sound = FindSound(iSound))
	{
		sound->pan = std::clamp(iPan, -10000, 10000);
		ApplySettings(*sound);
	}
}

void dbSetSoundSpeed(int iSound, int iFrequency)
{
	DGKSound* sound = FindSound(iSound);
	if (sound == nullptr || iFrequency <= 0)
		return;
	sound->speed = iFrequency;
	ApplySettings(*sound);
}

void dbSetSoundVolume(int iSound, int iVolume)
{
	if (DGKSound* sound = FindSound(iSound))
	{
		sound->volume = std::clamp(iVolume, 0, 100);
		ApplySettings(*sound);
	}
}

void dbSetSoundVolumeEx(int iSound, int iHundredthsOfDecibel)
{
	float gain = powf(10.0f, std::min(iHundredthsOfDecibel, 0) / 2000.0f);
	dbSetSoundVolume(iSound, (int)lroundf(gain * 100.0f));
}

// ---------------------------------------------------------------------------
// recording (DBPro records through MCI waveaudio: the default microphone, 11025 Hz 8 bit
// mono): the sound number is freed at the start, and the sound exists once
// dbStopRecordingSound ends the capture, which stops by itself after the duration
// ---------------------------------------------------------------------------
static int recordingSound = 0;

void dbRecordSound(int iSound) { dbRecordSound(iSound, 5000); } // DBPro records five seconds by default

void dbRecordSound(int iSound, int iDuration)
{
	if (iSound < 1)
	{
		std::cerr << "DarkGameKit: dbRecordSound: illegal sound number\n";
		return;
	}
	if (dgkrecord::Active())
		dbStopRecordingSound();
	dbDeleteSound(iSound);
	if (!dgkrecord::Start(iDuration))
		return; // no microphone: DBPro returns without a sound as well
	recordingSound = iSound;
}

void dbStopRecordingSound(void)
{
	if (!dgkrecord::Active())
		return;
	std::vector<short> samples = dgkrecord::Stop();
	if (samples.empty())
		samples.push_back(0); // an empty recording still makes a (silent) sound
	Wave wave = {};
	wave.frameCount = (unsigned int)samples.size();
	wave.sampleRate = dgkrecord::sampleRate;
	wave.sampleSize = 8;
	wave.channels = 1;
	unsigned char* data = (unsigned char*)MemAlloc((unsigned int)samples.size());
	for (size_t i = 0; i < samples.size(); i++)
		data[i] = (unsigned char)((samples[i] >> 8) + 128); // 8 bit PCM is unsigned
	wave.data = data;
	StoreSoundFromWave(recordingSound, wave);
	recordingSound = 0;
}
void dbSetEAX(int iEffect) { (void)iEffect; }

// ---------------------------------------------------------------------------
// 3D
// ---------------------------------------------------------------------------
void dbPositionSound(int iSound, float fX, float fY, float fZ)
{
	if (DGKSound* sound = FindSound(iSound))
	{
		sound->position = { fX, fY, fZ };
		ApplySettings(*sound);
	}
}

void dbPositionListener(float fX, float fY, float fZ) { listenerPosition = { fX, fY, fZ }; }
void dbRotateListener(float fX, float fY, float fZ) { listenerAngle = { fX, fY, fZ }; }
void dbScaleListener(float fScale) { if (fScale > 0.0f) listenerScale = fScale; }

// ---------------------------------------------------------------------------
// expressions
// ---------------------------------------------------------------------------
int dbSoundExist(int iSound) { return FindSound(iSound) != nullptr ? 1 : 0; }

int dbSoundType(int iSound)
{
	DGKSound* sound = FindSound(iSound);
	return sound && sound->is3D ? 1 : 0;
}

int dbSoundPlaying(int iSound)
{
	DGKSound* sound = FindSound(iSound);
	return sound && IsSoundPlaying(Playing(*sound)) ? 1 : 0;
}

int dbSoundLooping(int iSound)
{
	DGKSound* sound = FindSound(iSound);
	return sound && sound->looping ? 1 : 0;
}

int dbSoundPaused(int iSound)
{
	DGKSound* sound = FindSound(iSound);
	return sound && sound->paused ? 1 : 0;
}

int dbSoundPan(int iSound) { DGKSound* s = FindSound(iSound); return s ? s->pan : 0; }
int dbSoundSpeed(int iSound) { DGKSound* s = FindSound(iSound); return s ? s->speed : 0; }
int dbSoundVolume(int iSound) { DGKSound* s = FindSound(iSound); return s ? s->volume : 0; }
float dbSoundPositionX(int iSound) { DGKSound* s = FindSound(iSound); return s ? s->position.x : 0.0f; }
float dbSoundPositionY(int iSound) { DGKSound* s = FindSound(iSound); return s ? s->position.y : 0.0f; }
float dbSoundPositionZ(int iSound) { DGKSound* s = FindSound(iSound); return s ? s->position.z : 0.0f; }
float dbListenerPositionX(void) { return listenerPosition.x; }
float dbListenerPositionY(void) { return listenerPosition.y; }
float dbListenerPositionZ(void) { return listenerPosition.z; }
float dbListenerAngleX(void) { return listenerAngle.x; }
float dbListenerAngleY(void) { return listenerAngle.y; }
float dbListenerAngleZ(void) { return listenerAngle.z; }
