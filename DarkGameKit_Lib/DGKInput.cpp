#include "DGKInput.h"
#include "DGKPlatform.h"

#include <cmath>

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

// ---------------------------------------------------------------------------
// per-frame input state
// ---------------------------------------------------------------------------
static std::vector<int> frameChars;
static std::vector<int> frameKeys;
static std::string entryBuffer;
static int heldChar = 0;          // character of the key last pressed, reported by dbInKey while held
static int heldCharKey = 0;
static int mouseZ = 0;
static bool registryCurrentUser = true;
static int controlDevice = 0;     // gamepad used by the joystick commands
static float deadzone = 0.1f;

const std::vector<int>& FrameChars() { return frameChars; }
const std::vector<int>& FrameKeys() { return frameKeys; }

void UpdateInput()
{
	frameChars.clear();
	frameKeys.clear();
	for (int key = GetKeyPressed(); key != 0; key = GetKeyPressed())
		frameKeys.push_back(key);
	for (int c = GetCharPressed(); c != 0; c = GetCharPressed())
	{
		frameChars.push_back(c);
		if (c < 256)
			entryBuffer += (char)c;
	}
	if (IsKeyPressed(KEY_BACKSPACE) || IsKeyPressedRepeat(KEY_BACKSPACE))
		entryBuffer += '\b';
	if (IsKeyPressed(KEY_ENTER) || IsKeyPressed(KEY_KP_ENTER))
		entryBuffer += '\r';

	if (!frameChars.empty())
	{
		heldChar = frameChars.back();
		heldCharKey = frameKeys.empty() ? 0 : frameKeys.back();
	}
	mouseZ += (int)(GetMouseWheelMove() * 120.0f);
}

// ---------------------------------------------------------------------------
// keyboard
// ---------------------------------------------------------------------------
int dbKeyState(int iScanCode)
{
	for (const ScanCodeKey& entry : scanCodeKeys)
		if (entry.scanCode == iScanCode)
			return IsKeyDown(entry.key) ? 1 : 0;
	return 0;
}

// DirectInput scan code of a key that is held down, or 0
int dbScanCode(void)
{
	for (const ScanCodeKey& entry : scanCodeKeys)
		if (IsKeyDown(entry.key))
			return entry.scanCode;
	return 0;
}

static int VirtualKeyToRaylib(int vk)
{
	if ((vk >= 'A' && vk <= 'Z') || (vk >= '0' && vk <= '9'))
		return vk; // same codes in raylib
	if (vk >= 0x70 && vk <= 0x7B)
		return KEY_F1 + (vk - 0x70);
	if (vk >= 0x60 && vk <= 0x69)
		return KEY_KP_0 + (vk - 0x60);
	switch (vk)
	{
	case 0x08: return KEY_BACKSPACE;   case 0x09: return KEY_TAB;     case 0x0D: return KEY_ENTER;
	case 0x13: return KEY_PAUSE;       case 0x14: return KEY_CAPS_LOCK; case 0x1B: return KEY_ESCAPE;
	case 0x20: return KEY_SPACE;       case 0x21: return KEY_PAGE_UP; case 0x22: return KEY_PAGE_DOWN;
	case 0x23: return KEY_END;         case 0x24: return KEY_HOME;    case 0x25: return KEY_LEFT;
	case 0x26: return KEY_UP;          case 0x27: return KEY_RIGHT;   case 0x28: return KEY_DOWN;
	case 0x2C: return KEY_PRINT_SCREEN; case 0x2D: return KEY_INSERT; case 0x2E: return KEY_DELETE;
	case 0x6A: return KEY_KP_MULTIPLY; case 0x6B: return KEY_KP_ADD;  case 0x6D: return KEY_KP_SUBTRACT;
	case 0x6E: return KEY_KP_DECIMAL;  case 0x6F: return KEY_KP_DIVIDE; case 0x90: return KEY_NUM_LOCK;
	case 0x91: return KEY_SCROLL_LOCK; case 0xA0: return KEY_LEFT_SHIFT; case 0xA1: return KEY_RIGHT_SHIFT;
	case 0xA2: return KEY_LEFT_CONTROL; case 0xA3: return KEY_RIGHT_CONTROL; case 0xA4: return KEY_LEFT_ALT;
	case 0xA5: return KEY_RIGHT_ALT;   case 0xBA: return KEY_SEMICOLON; case 0xBB: return KEY_EQUAL;
	case 0xBC: return KEY_COMMA;       case 0xBD: return KEY_MINUS;   case 0xBE: return KEY_PERIOD;
	case 0xBF: return KEY_SLASH;       case 0xC0: return KEY_GRAVE;   case 0xDB: return KEY_LEFT_BRACKET;
	case 0xDC: return KEY_BACKSLASH;   case 0xDD: return KEY_RIGHT_BRACKET; case 0xDE: return KEY_APOSTROPHE;
	}
	return 0;
}

int dbGetKeyState(int iVirtualKey)
{
	switch (iVirtualKey)
	{
	case 0x01: return IsMouseButtonDown(MOUSE_BUTTON_LEFT) ? 1 : 0;
	case 0x02: return IsMouseButtonDown(MOUSE_BUTTON_RIGHT) ? 1 : 0;
	case 0x04: return IsMouseButtonDown(MOUSE_BUTTON_MIDDLE) ? 1 : 0;
	case 0x10: return dbShiftKey();
	case 0x11: return dbControlKey();
	case 0x12: return IsKeyDown(KEY_LEFT_ALT) || IsKeyDown(KEY_RIGHT_ALT) ? 1 : 0;
	}
	int key = VirtualKeyToRaylib(iVirtualKey);
	return key != 0 && IsKeyDown(key) ? 1 : 0;
}

void dbSetKeyStateToggle(int iVirtualKey, int iFlag)
{
	(void)iVirtualKey; (void)iFlag; // lock key LEDs cannot be changed through raylib
}

int dbUpKey(void) { return IsKeyDown(KEY_UP) ? 1 : 0; }
int dbDownKey(void) { return IsKeyDown(KEY_DOWN) ? 1 : 0; }
int dbLeftKey(void) { return IsKeyDown(KEY_LEFT) ? 1 : 0; }
int dbRightKey(void) { return IsKeyDown(KEY_RIGHT) ? 1 : 0; }
int dbControlKey(void) { return IsKeyDown(KEY_LEFT_CONTROL) || IsKeyDown(KEY_RIGHT_CONTROL) ? 1 : 0; }
int dbShiftKey(void) { return IsKeyDown(KEY_LEFT_SHIFT) || IsKeyDown(KEY_RIGHT_SHIFT) ? 1 : 0; }
int dbSpaceKey(void) { return IsKeyDown(KEY_SPACE) ? 1 : 0; }
int dbReturnKey(void) { return IsKeyDown(KEY_ENTER) || IsKeyDown(KEY_KP_ENTER) ? 1 : 0; }
int dbEscapeKey(void) { return IsKeyDown(KEY_ESCAPE) ? 1 : 0; }

void dbDisableEscapeKey(void) { SetExitKey(KEY_NULL); }
void dbEnableEscapeKey(void) { SetExitKey(KEY_ESCAPE); }
void dbDisableSystemKeys(void) {}
void dbEnableSystemKeys(void) {}

// ---------------------------------------------------------------------------
// typed text
// ---------------------------------------------------------------------------
char* dbInKey(void)
{
	if (heldChar == 0 || heldCharKey == 0 || !IsKeyDown(heldCharKey))
		return DGKReturnString("");
	return DGKReturnString(heldChar < 256 ? std::string(1, (char)heldChar) : std::string());
}

char* dbEntry(void)
{
	return DGKReturnString(entryBuffer);
}

char* dbEntry(int iAutoBackspace)
{
	if (!iAutoBackspace)
		return dbEntry();
	std::string text;
	for (char c : entryBuffer)
	{
		if (c == '\b')
		{
			if (!text.empty())
				text.pop_back();
		}
		else
		{
			text += c;
		}
	}
	return DGKReturnString(text);
}

void dbClearEntryBuffer(void)
{
	entryBuffer.clear();
}

// ---------------------------------------------------------------------------
// clipboard / registry
// ---------------------------------------------------------------------------
void dbWriteToClipboard(const char* szText)
{
	SetClipboardText(szText ? szText : "");
}

char* dbGetClipboard(void)
{
	const char* text = GetClipboardText();
	return DGKReturnString(text ? text : "");
}

void dbSetRegistryHKey(int iCurrentUserMode) { registryCurrentUser = iCurrentUserMode != 0; }

void dbWriteToRegistry(const char* szFolder, const char* szKey, int iValue)
{
	PlatformRegistryWriteInt(szFolder, szKey, iValue, registryCurrentUser);
}

int dbGetRegistry(const char* szFolder, const char* szKey)
{
	return PlatformRegistryReadInt(szFolder, szKey, registryCurrentUser);
}

void dbWriteStringToRegistry(const char* szFolder, const char* szKey, const char* szValue)
{
	PlatformRegistryWriteString(szFolder, szKey, szValue ? szValue : "", registryCurrentUser);
}

void dbWriteStringToRegistry(const char* szFolder, const char* szKey, const char* szValue, int iCurrentUserMode)
{
	PlatformRegistryWriteString(szFolder, szKey, szValue ? szValue : "", iCurrentUserMode != 0);
}

char* dbGetRegistryString(const char* szFolder, const char* szKey)
{
	return DGKReturnString(PlatformRegistryReadString(szFolder, szKey, registryCurrentUser));
}

char* dbGetRegistryString(const char* szFolder, const char* szKey, int iCurrentUserMode)
{
	return DGKReturnString(PlatformRegistryReadString(szFolder, szKey, iCurrentUserMode != 0));
}

// ---------------------------------------------------------------------------
// mouse
// ---------------------------------------------------------------------------
static float MouseScaleX() { return GetScreenWidth() > 0 ? (float)window_width / GetScreenWidth() : 1.0f; }
static float MouseScaleY() { return GetScreenHeight() > 0 ? (float)window_height / GetScreenHeight() : 1.0f; }

int dbMouseX(void) { return GetMouseX(); }
int dbMouseY(void) { return GetMouseY(); }
int dbMouseZ(void) { return mouseZ; }

int dbMouseClick(void)
{
	int buttons = 0;
	if (IsMouseButtonDown(MOUSE_BUTTON_LEFT)) buttons |= 1;
	if (IsMouseButtonDown(MOUSE_BUTTON_RIGHT)) buttons |= 2;
	if (IsMouseButtonDown(MOUSE_BUTTON_MIDDLE)) buttons |= 4;
	if (IsMouseButtonDown(MOUSE_BUTTON_SIDE)) buttons |= 8;
	if (IsMouseButtonDown(MOUSE_BUTTON_EXTRA)) buttons |= 16;
	return buttons;
}

int dbMouseMoveX(void) { return (int)lroundf(GetMouseDelta().x * MouseScaleX()); }
int dbMouseMoveY(void) { return (int)lroundf(GetMouseDelta().y * MouseScaleY()); }
int dbMouseMoveZ(void) { return (int)(GetMouseWheelMove() * 120.0f); }

void dbPositionMouse(int iX, int iY)
{
	SetMousePosition((int)(iX / MouseScaleX()), (int)(iY / MouseScaleY()));
}

void dbHideMouse(void) { HideCursor(); }
void dbShowMouse(void) { ShowCursor(); }

void dbChangeMouse(int iCursor)
{
	SetMouseCursor(std::clamp(iCursor, 0, (int)MOUSE_CURSOR_NOT_ALLOWED));
}

void dbChangeMouse(int iCursor, int iTouchFriendly)
{
	(void)iTouchFriendly;
	dbChangeMouse(iCursor);
}

// ---------------------------------------------------------------------------
// joystick
// ---------------------------------------------------------------------------
static int Axis(int axis)
{
	if (!IsGamepadAvailable(controlDevice) || axis >= GetGamepadAxisCount(controlDevice))
		return 0;
	float value = GetGamepadAxisMovement(controlDevice, axis);
	if (fabsf(value) < deadzone)
		return 0;
	return (int)lroundf(std::clamp(value, -1.0f, 1.0f) * 1000.0f);
}

static int Button(int button)
{
	return IsGamepadAvailable(controlDevice) && IsGamepadButtonDown(controlDevice, button) ? 1 : 0;
}

// triggers rest at -1 in raylib; report 0 (released) to 1000 (fully pressed)
static int Trigger(int axis)
{
	if (!IsGamepadAvailable(controlDevice) || axis >= GetGamepadAxisCount(controlDevice))
		return 0;
	return (int)lroundf((GetGamepadAxisMovement(controlDevice, axis) + 1.0f) * 500.0f);
}

int dbJoystickX(void) { return Axis(GAMEPAD_AXIS_LEFT_X); }
int dbJoystickY(void) { return Axis(GAMEPAD_AXIS_LEFT_Y); }
int dbJoystickZ(void) { return Trigger(GAMEPAD_AXIS_RIGHT_TRIGGER) - Trigger(GAMEPAD_AXIS_LEFT_TRIGGER); }
int dbJoystickUp(void) { return Button(GAMEPAD_BUTTON_LEFT_FACE_UP) || Axis(GAMEPAD_AXIS_LEFT_Y) < -500 ? 1 : 0; }
int dbJoystickDown(void) { return Button(GAMEPAD_BUTTON_LEFT_FACE_DOWN) || Axis(GAMEPAD_AXIS_LEFT_Y) > 500 ? 1 : 0; }
int dbJoystickLeft(void) { return Button(GAMEPAD_BUTTON_LEFT_FACE_LEFT) || Axis(GAMEPAD_AXIS_LEFT_X) < -500 ? 1 : 0; }
int dbJoystickRight(void) { return Button(GAMEPAD_BUTTON_LEFT_FACE_RIGHT) || Axis(GAMEPAD_AXIS_LEFT_X) > 500 ? 1 : 0; }
int dbJoystickFireA(void) { return Button(GAMEPAD_BUTTON_RIGHT_FACE_DOWN); }
int dbJoystickFireB(void) { return Button(GAMEPAD_BUTTON_RIGHT_FACE_RIGHT); }
int dbJoystickFireC(void) { return Button(GAMEPAD_BUTTON_RIGHT_FACE_LEFT); }
int dbJoystickFireD(void) { return Button(GAMEPAD_BUTTON_RIGHT_FACE_UP); }

// Buttons in DirectInput order for common pads: A B X Y LB RB Back Start LS RS Guide
int dbJoystickFireX(int iButton)
{
	static const int buttons[] = {
		GAMEPAD_BUTTON_RIGHT_FACE_DOWN, GAMEPAD_BUTTON_RIGHT_FACE_RIGHT, GAMEPAD_BUTTON_RIGHT_FACE_LEFT, GAMEPAD_BUTTON_RIGHT_FACE_UP,
		GAMEPAD_BUTTON_LEFT_TRIGGER_1, GAMEPAD_BUTTON_RIGHT_TRIGGER_1, GAMEPAD_BUTTON_MIDDLE_LEFT, GAMEPAD_BUTTON_MIDDLE_RIGHT,
		GAMEPAD_BUTTON_LEFT_THUMB, GAMEPAD_BUTTON_RIGHT_THUMB, GAMEPAD_BUTTON_MIDDLE,
		GAMEPAD_BUTTON_LEFT_TRIGGER_2, GAMEPAD_BUTTON_RIGHT_TRIGGER_2,
	};
	if (iButton < 0 || iButton >= (int)(sizeof(buttons) / sizeof(buttons[0])))
		return 0;
	return Button(buttons[iButton]);
}

int dbJoystickSliderA(void) { return Trigger(GAMEPAD_AXIS_LEFT_TRIGGER); }
int dbJoystickSliderB(void) { return Trigger(GAMEPAD_AXIS_RIGHT_TRIGGER); }
int dbJoystickSliderC(void) { return 0; }
int dbJoystickSliderD(void) { return 0; }
int dbJoystickTwistX(void) { return Axis(GAMEPAD_AXIS_RIGHT_X); }
int dbJoystickTwistY(void) { return Axis(GAMEPAD_AXIS_RIGHT_Y); }
int dbJoystickTwistZ(void) { return 0; }

int dbJoystickHatAngle(int iHat)
{
	if (iHat != 0)
		return -1;
	int x = Button(GAMEPAD_BUTTON_LEFT_FACE_RIGHT) - Button(GAMEPAD_BUTTON_LEFT_FACE_LEFT);
	int y = Button(GAMEPAD_BUTTON_LEFT_FACE_DOWN) - Button(GAMEPAD_BUTTON_LEFT_FACE_UP);
	if (x == 0 && y == 0)
		return -1;
	float angle = atan2f((float)x, (float)-y) * RAD2DEG; // 0 up, clockwise
	if (angle < 0)
		angle += 360.0f;
	return (int)lroundf(angle) * 100;
}

// 0: gamepad connected, 1: number of axes
int dbJoystickInformation(int iInfo)
{
	if (!IsGamepadAvailable(controlDevice))
		return 0;
	return iInfo == 1 ? GetGamepadAxisCount(controlDevice) : 1;
}

void dbSetJoystickDeadzone(int iPercentage)
{
	deadzone = std::clamp(iPercentage, 0, 100) / 100.0f;
}

// ---------------------------------------------------------------------------
// force feedback
// ---------------------------------------------------------------------------
static void Rumble(float left, float right, int durationMs)
{
	if (IsGamepadAvailable(controlDevice))
		SetGamepadVibration(controlDevice, std::clamp(left, 0.0f, 1.0f), std::clamp(right, 0.0f, 1.0f), std::max(durationMs, 1) / 1000.0f);
}

void dbForceUp(int iMagnitude) { Rumble(iMagnitude / 100.0f, iMagnitude / 100.0f, 200); }
void dbForceDown(int iMagnitude) { Rumble(iMagnitude / 100.0f, iMagnitude / 100.0f, 200); }
void dbForceLeft(int iMagnitude) { Rumble(iMagnitude / 100.0f, 0.0f, 200); }
void dbForceRight(int iMagnitude) { Rumble(0.0f, iMagnitude / 100.0f, 200); }

void dbForceAngle(int iMagnitude, int iAngle, int iDuration)
{
	float side = sinf(iAngle * DEG2RAD); // -1 left .. 1 right
	float m = iMagnitude / 100.0f;
	Rumble(m * std::min(1.0f, 1.0f - side), m * std::min(1.0f, 1.0f + side), iDuration);
}

void dbForceNoEffect(void) { Rumble(0.0f, 0.0f, 1); }
void dbForceWaterEffect(int iMagnitude, int iDuration) { Rumble(iMagnitude / 200.0f, iMagnitude / 200.0f, iDuration); }
void dbForceShoot(int iMagnitude, int iDuration) { Rumble(0.0f, iMagnitude / 100.0f, iDuration); }
void dbForceChainsaw(int iMagnitude, int iDuration) { Rumble(iMagnitude / 100.0f, iMagnitude / 200.0f, iDuration); }
void dbForceImpact(int iMagnitude, int iDuration) { Rumble(iMagnitude / 100.0f, iMagnitude / 100.0f, iDuration); }
void dbForceAutoCenterOn(void) {}
void dbForceAutoCenterOff(void) {}

// ---------------------------------------------------------------------------
// control devices
// ---------------------------------------------------------------------------
void dbPerformChecklistControlDevices(void)
{
	checklist.clear();
	for (int i = 0; i < 4; i++)
	{
		if (!IsGamepadAvailable(i))
			continue;
		DGKChecklistItem item;
		item.text = GetGamepadName(i);
		item.a = i;
		checklist.push_back(item);
	}
}

void dbSetControlDevice(const char* szName)
{
	for (int i = 0; i < 4; i++)
		if (IsGamepadAvailable(i) && szName && std::string(GetGamepadName(i)) == szName)
		{
			controlDevice = i;
			return;
		}
}

void dbSetControlDevice(const char* szName, int iIndex)
{
	// iIndex picks between several devices with the same name
	int match = 0;
	for (int i = 0; i < 4; i++)
		if (IsGamepadAvailable(i) && szName && std::string(GetGamepadName(i)) == szName && match++ == iIndex)
		{
			controlDevice = i;
			return;
		}
}

void dbSetControlDeviceIndex(int iIndex) { controlDevice = std::clamp(iIndex, 0, 3); }
int dbControlDeviceIndex(void) { return controlDevice; }

char* dbGetControlDevice(void)
{
	return DGKReturnString(IsGamepadAvailable(controlDevice) ? GetGamepadName(controlDevice) : "");
}

int dbControlDeviceX(void) { return dbJoystickX(); }
int dbControlDeviceY(void) { return dbJoystickY(); }
int dbControlDeviceZ(void) { return dbJoystickZ(); }
