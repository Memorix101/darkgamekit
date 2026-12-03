#include "DGKSound.h"

static DGKSound* FindSound(int iSound)
{
	auto it = soundRef.find(iSound);
	return it != soundRef.end() ? &it->second : nullptr;
}

// Restarts looping sounds and streams music; called once per frame
void UpdateAudio()
{
	for (auto& [id, sound] : soundRef)
		if (sound.looping && !sound.paused && !IsSoundPlaying(sound.sound))
			PlaySound(sound.sound);

	for (auto& [id, music] : musicRef)
		UpdateMusicStream(music.music);
}

void dbLoadSound(const char* szFilename, int iSound)
{
	Sound sound = LoadSound(szFilename);
	if (!IsSoundValid(sound))
	{
		std::cerr << "DarkGameKit: dbLoadSound could not load \"" << szFilename << "\"\n";
		return;
	}

	dbDeleteSound(iSound);
	DGKSound entry;
	entry.id = iSound;
	entry.sound = sound;
	entry.speed = (int)sound.stream.sampleRate;
	soundRef[iSound] = entry;
}

void dbLoad3DSound(const char* szFilename, int iSound)
{
	// 3D positioning is not supported; the sound plays as a normal sound
	dbLoadSound(szFilename, iSound);
}

void dbSaveSound(const char* szFilename, int iSound)
{
	DGK_NOT_IMPLEMENTED();
}

void dbDeleteSound(int iSound)
{
	DGKSound* sound = FindSound(iSound);
	if (sound == nullptr)
		return;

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
	entry.looping = false;
	entry.paused = false;
	entry.sound = LoadSoundAlias(source->sound);
	soundRef[iDestination] = entry;
}

void dbPlaySound(int iSound)
{
	if (DGKSound* sound = FindSound(iSound))
	{
		sound->looping = false;
		sound->paused = false;
		PlaySound(sound->sound);
	}
}

void dbLoopSound(int iSound)
{
	if (DGKSound* sound = FindSound(iSound))
	{
		sound->looping = true;
		sound->paused = false;
		if (!IsSoundPlaying(sound->sound))
			PlaySound(sound->sound);
	}
}

void dbStopSound(int iSound)
{
	if (DGKSound* sound = FindSound(iSound))
	{
		sound->looping = false;
		sound->paused = false;
		StopSound(sound->sound);
	}
}

void dbPauseSound(int iSound)
{
	if (DGKSound* sound = FindSound(iSound))
	{
		sound->paused = true;
		PauseSound(sound->sound);
	}
}

void dbResumeSound(int iSound)
{
	if (DGKSound* sound = FindSound(iSound))
	{
		sound->paused = false;
		ResumeSound(sound->sound);
	}
}

void dbPositionSound(int iSound, float fX, float fY, float fZ)
{
	DGK_NOT_IMPLEMENTED();
}

void dbRecordSound(int iSound)
{
	DGK_NOT_IMPLEMENTED();
}

void dbStopRecordingSound(void)
{
	DGK_NOT_IMPLEMENTED();
}

// iPan: -10000 (left) to 10000 (right)
void dbSetSoundPan(int iSound, int iPan)
{
	if (DGKSound* sound = FindSound(iSound))
	{
		sound->pan = std::clamp(iPan, -10000, 10000);
		SetSoundPan(sound->sound, sound->pan / 10000.0f);
	}
}

// iFrequency: playback rate in Hz; the file's own sample rate plays at normal speed
void dbSetSoundSpeed(int iSound, int iFrequency)
{
	DGKSound* sound = FindSound(iSound);
	if (sound == nullptr || iFrequency <= 0 || sound->sound.stream.sampleRate == 0)
		return;

	sound->speed = iFrequency;
	SetSoundPitch(sound->sound, (float)iFrequency / (float)sound->sound.stream.sampleRate);
}

// iVolume: 0 to 100
void dbSetSoundVolume(int iSound, int iVolume)
{
	if (DGKSound* sound = FindSound(iSound))
	{
		sound->volume = std::clamp(iVolume, 0, 100);
		SetSoundVolume(sound->sound, sound->volume / 100.0f);
	}
}

void dbPositionListener(float fX, float fY, float fZ)
{
	DGK_NOT_IMPLEMENTED();
}

void dbRotateListener(float fX, float fY, float fZ)
{
	DGK_NOT_IMPLEMENTED();
}

void dbScaleListener(float fScale)
{
	DGK_NOT_IMPLEMENTED();
}

int dbSoundExist(int iSound)
{
	return FindSound(iSound) != nullptr ? 1 : 0;
}

int dbSoundType(int iSound)
{
	return 0; // all sounds are normal (not 3D) sounds
}

int dbSoundPlaying(int iSound)
{
	DGKSound* sound = FindSound(iSound);
	return sound && IsSoundPlaying(sound->sound) ? 1 : 0;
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

float dbSoundPositionX(int iSound) { return 0.0f; }
float dbSoundPositionY(int iSound) { return 0.0f; }
float dbSoundPositionZ(int iSound) { return 0.0f; }

int dbSoundPan(int iSound)
{
	DGKSound* sound = FindSound(iSound);
	return sound ? sound->pan : 0;
}

int dbSoundSpeed(int iSound)
{
	DGKSound* sound = FindSound(iSound);
	return sound ? sound->speed : 0;
}

int dbSoundVolume(int iSound)
{
	DGKSound* sound = FindSound(iSound);
	return sound ? sound->volume : 0;
}

float dbListenerPositionX(void) { return 0.0f; }
float dbListenerPositionY(void) { return 0.0f; }
float dbListenerPositionZ(void) { return 0.0f; }
float dbListenerAngleX(void) { return 0.0f; }
float dbListenerAngleY(void) { return 0.0f; }
float dbListenerAngleZ(void) { return 0.0f; }
