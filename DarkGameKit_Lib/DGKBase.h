#pragma once

#include <raylib.h>

#include <cstdio>
#include <iostream>
#include <string>

#include "DGKGlobals.h"

// Report a DarkGDK command that DarkGameKit does not implement yet.
// Prints once per command so it does not flood the console from inside a loop.
#define DGK_NOT_IMPLEMENTED()                                                       \
	do {                                                                            \
		static bool dgk_reported = false;                                          \
		if (!dgk_reported) {                                                       \
			dgk_reported = true;                                                   \
			std::cerr << "DarkGameKit: " << __func__ << " is not implemented\n";  \
		}                                                                          \
	} while (0)

void StartGDK();   // opens the window and audio device; call once before anything else
bool LoopGDK();    // call as the condition of the main loop; false once the window is closed

// What differs between the desktop and the web (DGKBase.cpp, DGKPlatformWeb.cpp)
bool DGKShouldClose();               // the window was closed or the exit key (Escape) pressed
void DGKSetExitKey(bool enabled);    // whether Escape ends the program
void DGKSetFrameRate(int rate);      // frames per second the frames are held to; 0 for no limit
void DGKEndFrame();                  // after a frame was presented: the web hands it to the browser here
void DGKSleep(int ms);
std::string DGKShaderSource(const char* glsl); // a GLSL 330 shader as the platform's GLSL
