#include "DGKMusic.h"

static DGKMusic* FindMusic(int iMusic)
{
	auto it = musicRef.find(iMusic);
	return it != musicRef.end() ? &it->second : nullptr;
}

void dbLoadMusic(const char* szFilename, int iMusic)
{
	std::string file = szFilename ? szFilename : "";
	Music music = {};
	std::shared_ptr<std::vector<unsigned char>> memory;
	bool loaded = IsMidiFile(file) ? LoadMidiMusic(file, music, memory) : IsMusicValid(music = LoadMusicStream(file.c_str()));
	if (!loaded)
	{
		std::cerr << "DarkGameKit: dbLoadMusic could not load \"" << szFilename << "\"\n";
		return;
	}

	dbDeleteMusic(iMusic);
	DGKMusic entry;
	entry.id = iMusic;
	entry.music = music;
	entry.memory = memory;
	entry.music.looping = false;
	musicRef[iMusic] = entry;
}

void dbLoadCDMusic(int iTrack, int iMusic)
{
	DGK_NOT_IMPLEMENTED();
}

void dbDeleteMusic(int iMusic)
{
	if (DGKMusic* music = FindMusic(iMusic))
	{
		UnloadMusicStream(music->music);
		musicRef.erase(iMusic);
	}
}

void dbPlayMusic(int iMusic)
{
	if (DGKMusic* music = FindMusic(iMusic))
	{
		music->music.looping = false;
		music->paused = false;
		StopMusicStream(music->music);
		PlayMusicStream(music->music);
	}
}

void dbLoopMusic(int iMusic)
{
	if (DGKMusic* music = FindMusic(iMusic))
	{
		music->music.looping = true;
		music->paused = false;
		if (!IsMusicStreamPlaying(music->music))
			PlayMusicStream(music->music);
	}
}

void dbStopMusic(int iMusic)
{
	if (DGKMusic* music = FindMusic(iMusic))
	{
		music->paused = false;
		StopMusicStream(music->music);
	}
}

void dbPauseMusic(int iMusic)
{
	if (DGKMusic* music = FindMusic(iMusic))
	{
		music->paused = true;
		PauseMusicStream(music->music);
	}
}

void dbResumeMusic(int iMusic)
{
	if (DGKMusic* music = FindMusic(iMusic))
	{
		music->paused = false;
		ResumeMusicStream(music->music);
	}
}

// iSpeed: percent, 100 is normal speed
void dbSetMusicSpeed(int iMusic, int iSpeed)
{
	if (DGKMusic* music = FindMusic(iMusic))
	{
		if (iSpeed <= 0)
			return;
		music->speed = iSpeed;
		SetMusicPitch(music->music, iSpeed / 100.0f);
	}
}

// iVolume: 0 to 100
void dbSetMusicVolume(int iMusic, int iVolume)
{
	if (DGKMusic* music = FindMusic(iMusic))
	{
		music->volume = std::clamp(iVolume, 0, 100);
		SetMusicVolume(music->music, music->volume / 100.0f);
	}
}

int dbMusicExist(int iMusic)
{
	return FindMusic(iMusic) != nullptr ? 1 : 0;
}

int dbMusicPlaying(int iMusic)
{
	DGKMusic* music = FindMusic(iMusic);
	return music && IsMusicStreamPlaying(music->music) ? 1 : 0;
}

int dbMusicLooping(int iMusic)
{
	DGKMusic* music = FindMusic(iMusic);
	return music && music->music.looping && IsMusicStreamPlaying(music->music) ? 1 : 0;
}

int dbMusicPaused(int iMusic)
{
	DGKMusic* music = FindMusic(iMusic);
	return music && music->paused ? 1 : 0;
}

int dbMusicSpeed(int iMusic)
{
	DGKMusic* music = FindMusic(iMusic);
	return music ? music->speed : 0;
}

int dbMusicVolume(int iMusic)
{
	DGKMusic* music = FindMusic(iMusic);
	return music ? music->volume : 0;
}

int dbGetNumberOfCDTracks(void)
{
	return 0;
}
