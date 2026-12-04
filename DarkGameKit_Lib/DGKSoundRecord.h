// Microphone capture for dbRecordSound, through the miniaudio that raylib is built with
// (kept apart from raylib.h, whose names clash with the platform headers miniaudio may use)
#pragma once

#include <vector>

namespace dgkrecord
{
	constexpr int sampleRate = 11025; // MCI waveaudio's default format, as DBPro records (stored as 8 bit mono)
	bool Start(int milliseconds);      // false if no capture device could be opened
	bool Active();
	std::vector<short> Stop();         // the samples captured so far; ends the capture
}
