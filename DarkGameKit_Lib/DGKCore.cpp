#include "DGKCore.h"

#include <cmath>
#include <cstdlib>
#include <ctime>

static Vector2 printCursor = { 0, 0 };
static const size_t maxPrintLines = 2000;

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

void dbSyncRate(int rate)
{
	SetTargetFPS(rate); // 0 means unlimited, as in DarkGDK
}

void dbFastSync(void)
{
	RenderFrame();
}

void dbFastsync(void)
{
	dbFastSync();
}

void dbCLS(void)
{
	printRef.clear();
	frameDrawQueue.clear();
	printCursor = { 0, 0 };
}

void dbCLS(unsigned int dwColor)
{
	clearColor = DGKColor(dwColor);
	dbCLS();
}

// Everything is drawn to the back buffer and presented by dbSync.
void dbDrawToBack(void) {}
void dbDrawToFront(void) {}

void dbDrawSpritesFirst(void)
{
	drawSpritesFirst = true;
}

void dbDrawSpritesLast(void)
{
	drawSpritesFirst = false;
}

// ---------------------------------------------------------------------------
// print / colour
// ---------------------------------------------------------------------------
void dbSetCursor(int x, int y)
{
	printCursor = { (float)x, (float)y };
}

void dbPrint(const std::string& text)
{
	const float lineHeight = (float)fontSize;

	// scroll everything up when the next line would leave the screen
	float overflow = printCursor.y + lineHeight - (float)window_height;
	if (overflow > 0)
	{
		for (DGKPrint& line : printRef)
			line.pos.y -= overflow;
		printCursor.y -= overflow;

		printRef.erase(std::remove_if(printRef.begin(), printRef.end(),
			[lineHeight](const DGKPrint& line) { return line.pos.y + lineHeight < 0; }),
			printRef.end());
	}

	printRef.push_back({ text, printCursor, fontSize, inkColor });
	if (printRef.size() > maxPrintLines)
		printRef.erase(printRef.begin());

	printCursor.y += lineHeight;
}

void dbPrint(int value)
{
	dbPrint(std::to_string(value));
}

void dbPrint(float value)
{
	dbPrint(std::to_string(value));
}

void dbPrint(void)
{
	dbPrint(std::string());
}

void dbInput(const std::string& text, int variable)
{
	DGK_NOT_IMPLEMENTED();
}

unsigned int dbRGB(int iRed, int iGreen, int iBlue)
{
	return 0xFF000000u | ((iRed & 0xFF) << 16) | ((iGreen & 0xFF) << 8) | (iBlue & 0xFF);
}

int dbRGBR(unsigned int dwColor) { return (dwColor >> 16) & 0xFF; }
int dbRGBG(unsigned int dwColor) { return (dwColor >> 8) & 0xFF; }
int dbRGBB(unsigned int dwColor) { return dwColor & 0xFF; }

void dbInk(unsigned int dwForeground, unsigned int dwBackground)
{
	inkColor = DGKColor(dwForeground);
	(void)dwBackground; // text is always drawn transparent
}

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

void dbWaitKey(void)
{
	while (IsWindowReady() && !WindowShouldClose())
	{
		PollInputEvents();
		if (GetKeyPressed() != 0)
			return;
		WaitTime(0.01);
	}
}

void dbWaitMouse(void)
{
	while (IsWindowReady() && !WindowShouldClose())
	{
		PollInputEvents();
		if (IsMouseButtonPressed(MOUSE_BUTTON_LEFT) || IsMouseButtonPressed(MOUSE_BUTTON_RIGHT) || IsMouseButtonPressed(MOUSE_BUTTON_MIDDLE))
			return;
		WaitTime(0.01);
	}
}

void dbSuspendForKey(void)
{
	dbWaitKey();
}

void dbSuspendForMouse(void)
{
	dbWaitMouse();
}

int dbTimer(void)
{
	return (int)(GetTime() * 1000.0);
}

// ---------------------------------------------------------------------------
// maths
// ---------------------------------------------------------------------------
void dbRandomize(int seed)
{
	srand((unsigned int)seed);
}

int dbRND(int range)
{
	if (range <= 0)
		return 0;
	return rand() % (range + 1);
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

// ---------------------------------------------------------------------------
// system strings
// ---------------------------------------------------------------------------
char* dbInKey$(void)
{
	static char key[2] = { 0, 0 };
	int c = GetCharPressed();
	key[0] = (c > 0 && c < 128) ? (char)c : 0;
	return key;
}

char* dbCL$(void)
{
	static char empty[1] = { 0 };
	return empty;
}

char* dbGetDate$(void)
{
	static char date[16];
	time_t now = time(nullptr);
	strftime(date, sizeof(date), "%m/%d/%y", localtime(&now));
	return date;
}

char* dbGetTime$(void)
{
	static char clock[16];
	time_t now = time(nullptr);
	strftime(clock, sizeof(clock), "%H:%M:%S", localtime(&now));
	return clock;
}
