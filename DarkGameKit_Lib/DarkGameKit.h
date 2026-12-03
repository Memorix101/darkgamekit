#pragma once
// DarkGameKit - DarkGDK-style API on top of raylib.
// Include this header and link the DarkGameKit library (see CMakeLists.txt).

#include "DGKBase.h"
#include "DGKCore.h"
#include "DGKDisplay.h"
#include "DGKImage.h"
#include "DGKInput.h"
#include "DGKMusic.h"
#include "DGKSound.h"
#include "DGKSprite.h"
#include "DGKText.h"

#include <cstring>

// DarkGDK samples use the MSVC-only sprintf_s(char buffer[N], format, ...)
#if !defined(_MSC_VER) && !defined(sprintf_s)
#define sprintf_s(buffer, ...) snprintf((buffer), sizeof(buffer), __VA_ARGS__)
#endif
