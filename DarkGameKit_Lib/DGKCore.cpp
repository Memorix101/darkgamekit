#include "DGKCore.h"
#include "DGK3D.h"
#include "DGKBitmap.h"
#include "DGKText.h"

#include <chrono>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <random>

static Vector2 printCursor = { 0, 0 };
static std::mt19937 randomEngine(12345);

void ResetPrintCursor()
{
	printCursor = { 0, 0 };
}

// ---------------------------------------------------------------------------
// screen refresh
// ---------------------------------------------------------------------------
// DarkGameKit always double buffers: dbSync presents the frame, and LoopGDK
// presents one itself when the program never calls dbSync.
void dbSyncOn(void) {}
void dbSyncOff(void) {}

void dbSync(void)
{
	RenderFrame();
}

void dbSync(int iProcessMessages)
{
	(void)iProcessMessages;
	RenderFrame();
}

void dbSyncRate(int rate)
{
	SetTargetFPS(rate); // 0 means unlimited, as in DarkGDK
}

void dbSyncSleep(int iProcessorFriendly) { (void)iProcessorFriendly; } // raylib already waits between frames
void dbSyncMask(unsigned int dwCameraMask) { syncCameraMask = dwCameraMask; }

void dbFastSync(void) { RenderFrame(); }
void dbFastSync(int iNoDisplayUpdate) { (void)iNoDisplayUpdate; RenderFrame(); }
void dbFastsync(void) { RenderFrame(); }

// Everything is drawn to the back buffer and presented by dbSync.
void dbDrawToBack(void) {}
void dbDrawToFront(void) {}
void dbDrawToCamera(void) {}
void dbDrawToScreen(void) {}

void dbDrawSpritesFirst(void) { drawSpritesFirst = true; }
void dbDrawSpritesLast(void) { drawSpritesFirst = false; }

void dbAlwaysActiveOn(void) { SetWindowState(FLAG_WINDOW_ALWAYS_RUN); }
void dbAlwaysActiveOff(void) { ClearWindowState(FLAG_WINDOW_ALWAYS_RUN); }

// ---------------------------------------------------------------------------
// print
// ---------------------------------------------------------------------------
void dbSetCursor(int x, int y)
{
	printCursor = { (float)x, (float)y };
}

// Moves the content of the current bitmap up by `pixels` rows
static void ScrollCurrentBitmap(int pixels)
{
	Image content = ReadBitmap(currentBitmap);
	Image scrolled = GenImageColor(content.width, content.height, currentBitmap == 0 ? BLANK : BLACK);
	// copy pixels directly: ImageDrawImage would blend the transparent parts of the screen layer
	const size_t rowBytes = (size_t)content.width * 4;
	for (int y = pixels; y < content.height; y++)
		memcpy((unsigned char*)scrolled.data + (size_t)(y - pixels) * rowBytes, (unsigned char*)content.data + (size_t)y * rowBytes, rowBytes);
	WriteBitmap(currentBitmap, scrolled);
	UnloadImage(scrolled);
	UnloadImage(content);
}

static void PrintText(const std::string& text, bool newLine)
{
	const float lineHeight = (float)dbTextHeight(text);
	const float bottom = (float)dbBitmapHeight(currentBitmap);

	float overflow = printCursor.y + lineHeight - bottom;
	if (overflow > 0)
	{
		ScrollCurrentBitmap((int)ceilf(overflow));
		printCursor.y -= ceilf(overflow);
	}

	DrawDGKText(text, printCursor.x, printCursor.y);

	if (newLine)
		printCursor = { 0, printCursor.y + lineHeight };
	else
		printCursor.x += (float)MeasureDGKText(text);
}

void dbPrint(const std::string& text) { PrintText(text, true); }
void dbPrint(const char* text) { PrintText(text ? text : "", true); }
void dbPrint(int value) { PrintText(std::to_string(value), true); }
void dbPrint(long long value) { PrintText(std::to_string(value), true); }
void dbPrint(float value) { PrintText(dbStr(value), true); }
void dbPrint(double value) { PrintText(dbStr(value), true); }
void dbPrint(void) { PrintText("", true); }

void dbPrintC(const std::string& text) { PrintText(text, false); }
void dbPrintC(const char* text) { PrintText(text ? text : "", false); }
void dbPrintC(int value) { PrintText(std::to_string(value), false); }
void dbPrintC(long long value) { PrintText(std::to_string(value), false); }
void dbPrintC(float value) { PrintText(dbStr(value), false); }
void dbPrintC(double value) { PrintText(dbStr(value), false); }

// ---------------------------------------------------------------------------
// input
// ---------------------------------------------------------------------------
char* dbInput(const char* szPrompt)
{
	std::string prompt = szPrompt ? szPrompt : "";
	std::string typed;
	const Vector2 at = printCursor;

	// the line being edited is drawn over the screen until Return is pressed
	frameOverlay = [&]() {
		std::string line = prompt + typed + ((int)(GetTime() * 2) % 2 ? "_" : "");
		DrawDGKTextRaw(line, at.x, at.y);
	};

	while (IsWindowReady() && !WindowShouldClose())
	{
		RenderFrame();
		for (int c : FrameChars())
			if (c >= 32 && c < 256)
				typed += (char)c;
		if ((IsKeyPressed(KEY_BACKSPACE) || IsKeyPressedRepeat(KEY_BACKSPACE)) && !typed.empty())
			typed.pop_back();
		if (IsKeyPressed(KEY_ENTER) || IsKeyPressed(KEY_KP_ENTER))
			break;
	}

	frameOverlay = nullptr;
	dbPrint(prompt + typed);
	return DGKReturnString(typed);
}

void dbInput(const char* szPrompt, std::string& value) { value = dbInput(szPrompt); }
void dbInput(const char* szPrompt, int& value) { value = atoi(dbInput(szPrompt)); }
void dbInput(const char* szPrompt, float& value) { value = (float)atof(dbInput(szPrompt)); }
void dbInput(const char* szPrompt, double& value) { value = atof(dbInput(szPrompt)); }

// ---------------------------------------------------------------------------
// timing
// ---------------------------------------------------------------------------
void dbWait(int ms)
{
	if (ms > 0)
		WaitTime(ms / 1000.0);
}

void dbSleep(int ms)
{
	dbWait(ms);
}

// Keeps presenting frames so the window stays responsive while waiting
template <typename Done>
static void WaitFor(Done done)
{
	RenderFrame();
	while (IsWindowReady() && !WindowShouldClose())
	{
		RenderFrame();
		if (done())
			return;
	}
}

void dbWaitKey(void)
{
	WaitFor([] { return !FrameKeys().empty(); });
}

void dbWaitMouse(void)
{
	WaitFor([] {
		return IsMouseButtonPressed(MOUSE_BUTTON_LEFT) || IsMouseButtonPressed(MOUSE_BUTTON_RIGHT) || IsMouseButtonPressed(MOUSE_BUTTON_MIDDLE);
	});
}

void dbSuspendForKey(void) { dbWaitKey(); }
void dbSuspendForMouse(void) { dbWaitMouse(); }

int dbTimer(void)
{
	return (int)(GetTime() * 1000.0);
}

long long dbPerfTimer(void)
{
	return std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

long long dbPerfFreq(void)
{
	return 1000000000LL;
}

// ---------------------------------------------------------------------------
// maths
// ---------------------------------------------------------------------------
void dbRandomize(int seed)
{
	randomEngine.seed((unsigned int)seed);
}

int dbRND(int range)
{
	if (range <= 0)
		return 0;
	return std::uniform_int_distribution<int>(0, range)(randomEngine);
}

float dbCOS(float value) { return cosf(value * DEG2RAD); }
float dbSIN(float value) { return sinf(value * DEG2RAD); }
float dbTAN(float value) { return tanf(value * DEG2RAD); }
float dbACOS(float value) { return acosf(value) * RAD2DEG; }
float dbASIN(float value) { return asinf(value) * RAD2DEG; }
float dbATAN(float value) { return atanf(value) * RAD2DEG; }
float dbATANFULL(float x, float y) { return atan2f(x, y) * RAD2DEG; }
float dbHCOS(float value) { return coshf(value); }
float dbHSIN(float value) { return sinhf(value); }
float dbHTAN(float value) { return tanhf(value); }
float dbSQRT(float value) { return sqrtf(value); }
float dbABS(float value) { return fabsf(value); }
int dbINT(float value) { return (int)value; }
float dbEXP(float value) { return expf(value); }
float dbCeil(float value) { return ceilf(value); }
float dbFloor(float value) { return floorf(value); }

float dbWrapValue(float angle)
{
	angle = fmodf(angle, 360.0f);
	if (angle < 0.0f)
		angle += 360.0f;
	return angle;
}

float dbCurveValue(float destination, float current, float speed)
{
	if (speed < 1.0f)
		speed = 1.0f;
	return current + (destination - current) / speed;
}

float dbCurveAngle(float destination, float current, float speed)
{
	if (speed < 1.0f)
		speed = 1.0f;
	destination = dbWrapValue(destination);
	current = dbWrapValue(current);
	float diff = destination - current;
	if (diff < -180.0f) diff += 360.0f;
	if (diff > 180.0f) diff -= 360.0f;
	return dbWrapValue(current + diff / speed);
}

float dbNewXValue(float x, float angle, float step) { return x + dbSIN(angle) * step; }
float dbNewYValue(float y, float angle, float step) { return y - dbSIN(angle) * step; }
float dbNewZValue(float z, float angle, float step) { return z + dbCOS(angle) * step; }

float dbLerp(float a, float b, float t) { return a + (b - a) * t; }
float dbSign(float value) { return value > 0.0f ? 1.0f : (value < 0.0f ? -1.0f : 0.0f); }
float dbCopySign(float value, float sign) { return copysignf(value, sign); }
int dbFloatToIntFast(float value) { return (int)value; }
unsigned int dbFloatToDWORDFast(float value) { return (unsigned int)value; }
float dbSqrtFast(float value) { return sqrtf(value); }
float dbInvSqrtFast(float value) { return value > 0.0f ? 1.0f / sqrtf(value) : 0.0f; }

int dbNextPowerOfTwo(int value)
{
	int power = 1;
	while (power < value && power < (1 << 30))
		power <<= 1;
	return power;
}

float dbClamp(float value, float low, float high) { return std::min(std::max(value, low), high); }
float dbClampSNorm(float value) { return dbClamp(value, -1.0f, 1.0f); }
float dbClampUNorm(float value) { return dbClamp(value, 0.0f, 1.0f); }
float dbMin(float a, float b) { return std::min(a, b); }
float dbMax(float a, float b) { return std::max(a, b); }

// ---------------------------------------------------------------------------
// raw memory
// ---------------------------------------------------------------------------
uintptr_t dbMakeMemory(int iSize)
{
	return iSize > 0 ? (uintptr_t)calloc((size_t)iSize, 1) : 0;
}

void dbDeleteMemory(uintptr_t pMemory)
{
	free((void*)pMemory);
}

void dbFillMemory(uintptr_t pMemory, int iByte, int iSize)
{
	if (pMemory && iSize > 0)
		memset((void*)pMemory, iByte, (size_t)iSize);
}

void dbCopyMemory(uintptr_t pDestination, uintptr_t pSource, int iSize)
{
	if (pDestination && pSource && iSize > 0)
		memmove((void*)pDestination, (const void*)pSource, (size_t)iSize);
}

uintptr_t dbManageMemory(uintptr_t pMemory, unsigned int dwSize)
{
	(void)dwSize;
	return pMemory;
}

int dbTestMemory(int iSize) { return iSize >= 0 ? 1 : 0; }
void dbMemorySnapshot(int iMode) { (void)iMode; }

// ---------------------------------------------------------------------------
// system strings
// ---------------------------------------------------------------------------
std::string PlatformCommandLine();

char* dbCL(void)
{
	return DGKReturnString(PlatformCommandLine());
}

char* dbGetDate(void)
{
	char date[16];
	time_t now = time(nullptr);
	strftime(date, sizeof(date), "%m/%d/%y", localtime(&now));
	return DGKReturnString(date);
}

char* dbGetTime(void)
{
	char clock[16];
	time_t now = time(nullptr);
	strftime(clock, sizeof(clock), "%H:%M:%S", localtime(&now));
	return DGKReturnString(clock);
}

char* dbGetDXVersion(void)
{
	return DGKReturnString(std::string("raylib ") + RAYLIB_VERSION);
}

// ---------------------------------------------------------------------------
// debugging
// ---------------------------------------------------------------------------
void dbBreak(void)
{
	std::cerr << "DarkGameKit: break\n";
}

void dbBreak(const std::string& text)
{
	std::cerr << "DarkGameKit: break: " << text << "\n";
}

void dbFreeString(void) {}

void dbEncryptFile(const char* szFilename)
{
	DGK_NOT_IMPLEMENTED();
}

void dbEncryptAllFiles(const char* szFilename)
{
	DGK_NOT_IMPLEMENTED();
}
