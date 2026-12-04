#pragma once
// DarkGameKit - DarkGDK-style API on top of raylib.
// Include this header and link the DarkGameKit library (see CMakeLists.txt).

#include "DGKBase.h"
#include "DGKAnimation.h"
#include "DGKBasic2D.h"
#include "DGKBasic3D.h"
#include "DGKBitmap.h"
#include "DGKBullet.h"
#include "DGKCamera.h"
#include "DGKCore.h"
#include "DGKDisplay.h"
#include "DGKFile.h"
#include "DGKFTP.h"
#include "DGKImage.h"
#include "DGKInput.h"
#include "DGKLight.h"
#include "DGKMatrix.h"
#include "DGKMemblock.h"
#include "DGKMultiplayer.h"
#include "DGKMusic.h"
#include "DGKParticles.h"
#include "DGKShaderData.h"
#include "DGKSound.h"
#include "DGKSprite.h"
#include "DGKSystem.h"
#include "DGKTerrain.h"
#include "DGKText.h"
#include "DGKVector.h"

#include <cstring>

// DarkGDK programs were written against windows.h, which defines DWORD the same way
#if !defined(_WINDEF_) && !defined(DGK_NO_WINDOWS_TYPES)
typedef unsigned long DWORD;
#endif

// DarkGDK samples use the MSVC-only sprintf_s(char buffer[N], format, ...)
#if !defined(_MSC_VER) && !defined(sprintf_s)
#define sprintf_s(buffer, ...) snprintf((buffer), sizeof(buffer), __VA_ARGS__)
#endif
