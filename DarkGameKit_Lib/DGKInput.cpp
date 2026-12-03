#include "DGKInput.h"

struct ScanCodeKey
{
	int scanCode; // DirectInput DIK_* code
	int key;      // raylib KEY_*
};

static const ScanCodeKey scanCodeKeys[] = {
	{ 0x01, KEY_ESCAPE },
	{ 0x02, KEY_ONE }, { 0x03, KEY_TWO }, { 0x04, KEY_THREE }, { 0x05, KEY_FOUR }, { 0x06, KEY_FIVE },
	{ 0x07, KEY_SIX }, { 0x08, KEY_SEVEN }, { 0x09, KEY_EIGHT }, { 0x0A, KEY_NINE }, { 0x0B, KEY_ZERO },
	{ 0x0C, KEY_MINUS }, { 0x0D, KEY_EQUAL }, { 0x0E, KEY_BACKSPACE }, { 0x0F, KEY_TAB },
	{ 0x10, KEY_Q }, { 0x11, KEY_W }, { 0x12, KEY_E }, { 0x13, KEY_R }, { 0x14, KEY_T },
	{ 0x15, KEY_Y }, { 0x16, KEY_U }, { 0x17, KEY_I }, { 0x18, KEY_O }, { 0x19, KEY_P },
	{ 0x1A, KEY_LEFT_BRACKET }, { 0x1B, KEY_RIGHT_BRACKET }, { 0x1C, KEY_ENTER }, { 0x1D, KEY_LEFT_CONTROL },
	{ 0x1E, KEY_A }, { 0x1F, KEY_S }, { 0x20, KEY_D }, { 0x21, KEY_F }, { 0x22, KEY_G },
	{ 0x23, KEY_H }, { 0x24, KEY_J }, { 0x25, KEY_K }, { 0x26, KEY_L },
	{ 0x27, KEY_SEMICOLON }, { 0x28, KEY_APOSTROPHE }, { 0x29, KEY_GRAVE }, { 0x2A, KEY_LEFT_SHIFT }, { 0x2B, KEY_BACKSLASH },
	{ 0x2C, KEY_Z }, { 0x2D, KEY_X }, { 0x2E, KEY_C }, { 0x2F, KEY_V }, { 0x30, KEY_B }, { 0x31, KEY_N }, { 0x32, KEY_M },
	{ 0x33, KEY_COMMA }, { 0x34, KEY_PERIOD }, { 0x35, KEY_SLASH }, { 0x36, KEY_RIGHT_SHIFT },
	{ 0x37, KEY_KP_MULTIPLY }, { 0x38, KEY_LEFT_ALT }, { 0x39, KEY_SPACE }, { 0x3A, KEY_CAPS_LOCK },
	{ 0x3B, KEY_F1 }, { 0x3C, KEY_F2 }, { 0x3D, KEY_F3 }, { 0x3E, KEY_F4 }, { 0x3F, KEY_F5 },
	{ 0x40, KEY_F6 }, { 0x41, KEY_F7 }, { 0x42, KEY_F8 }, { 0x43, KEY_F9 }, { 0x44, KEY_F10 },
	{ 0x45, KEY_NUM_LOCK }, { 0x46, KEY_SCROLL_LOCK },
	{ 0x47, KEY_KP_7 }, { 0x48, KEY_KP_8 }, { 0x49, KEY_KP_9 }, { 0x4A, KEY_KP_SUBTRACT },
	{ 0x4B, KEY_KP_4 }, { 0x4C, KEY_KP_5 }, { 0x4D, KEY_KP_6 }, { 0x4E, KEY_KP_ADD },
	{ 0x4F, KEY_KP_1 }, { 0x50, KEY_KP_2 }, { 0x51, KEY_KP_3 }, { 0x52, KEY_KP_0 }, { 0x53, KEY_KP_DECIMAL },
	{ 0x57, KEY_F11 }, { 0x58, KEY_F12 },
	{ 0x9C, KEY_KP_ENTER }, { 0x9D, KEY_RIGHT_CONTROL }, { 0xB5, KEY_KP_DIVIDE }, { 0xB7, KEY_PRINT_SCREEN },
	{ 0xB8, KEY_RIGHT_ALT }, { 0xC5, KEY_PAUSE }, { 0xC7, KEY_HOME }, { 0xC8, KEY_UP }, { 0xC9, KEY_PAGE_UP },
	{ 0xCB, KEY_LEFT }, { 0xCD, KEY_RIGHT }, { 0xCF, KEY_END }, { 0xD0, KEY_DOWN }, { 0xD1, KEY_PAGE_DOWN },
	{ 0xD2, KEY_INSERT }, { 0xD3, KEY_DELETE }, { 0xDB, KEY_LEFT_SUPER }, { 0xDC, KEY_RIGHT_SUPER }, { 0xDD, KEY_KB_MENU },
};

static int mouseZ = 0;

// ---------------------------------------------------------------------------
// keyboard
// ---------------------------------------------------------------------------
bool dbKeyState(int iScanCode)
{
	for (const ScanCodeKey& entry : scanCodeKeys)
		if (entry.scanCode == iScanCode)
			return IsKeyDown(entry.key);
	return false;
}

// DirectInput scan code of a key that is held down, or 0
int dbScanCode(void)
{
	for (const ScanCodeKey& entry : scanCodeKeys)
		if (IsKeyDown(entry.key))
			return entry.scanCode;
	return 0;
}

bool dbUpKey(void) { return IsKeyDown(KEY_UP); }
bool dbDownKey(void) { return IsKeyDown(KEY_DOWN); }
bool dbLeftKey(void) { return IsKeyDown(KEY_LEFT); }
bool dbRightKey(void) { return IsKeyDown(KEY_RIGHT); }
bool dbControlKey(void) { return IsKeyDown(KEY_LEFT_CONTROL) || IsKeyDown(KEY_RIGHT_CONTROL); }
bool dbShiftKey(void) { return IsKeyDown(KEY_LEFT_SHIFT) || IsKeyDown(KEY_RIGHT_SHIFT); }
bool dbSpaceKey(void) { return IsKeyDown(KEY_SPACE); }
bool dbReturnKey(void) { return IsKeyDown(KEY_ENTER) || IsKeyDown(KEY_KP_ENTER); }
bool dbEscapeKey(void) { return IsKeyDown(KEY_ESCAPE); }

// By default Escape closes the program (LoopGDK returns false)
void dbDisableEscapeKey(void) { SetExitKey(KEY_NULL); }
void dbEnableEscapeKey(void) { SetExitKey(KEY_ESCAPE); }

// ---------------------------------------------------------------------------
// mouse
// ---------------------------------------------------------------------------
int dbMouseX(void) { return GetMouseX(); }
int dbMouseY(void) { return GetMouseY(); }

int dbMouseZ(void)
{
	mouseZ += (int)(GetMouseWheelMove() * 120.0f);
	return mouseZ;
}

int dbMouseClick(void)
{
	int buttons = 0;
	if (IsMouseButtonDown(MOUSE_BUTTON_LEFT)) buttons |= 1;
	if (IsMouseButtonDown(MOUSE_BUTTON_RIGHT)) buttons |= 2;
	if (IsMouseButtonDown(MOUSE_BUTTON_MIDDLE)) buttons |= 4;
	return buttons;
}

int dbMouseMoveX(void) { return (int)GetMouseDelta().x; }
int dbMouseMoveY(void) { return (int)GetMouseDelta().y; }
int dbMouseMoveZ(void) { return (int)(GetMouseWheelMove() * 120.0f); }

void dbPositionMouse(int iX, int iY) { SetMousePosition(iX, iY); }
void dbHideMouse(void) { HideCursor(); }
void dbShowMouse(void) { ShowCursor(); }
