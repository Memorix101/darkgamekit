#include "DGKDisplay.h"

static void CenterWindow()
{
	int monitor = GetCurrentMonitor();
	SetWindowPosition(GetMonitorWidth(monitor) / 2 - window_width / 2, GetMonitorHeight(monitor) / 2 - window_height / 2);
}

void dbPerformCheckListForGraphicsCards ( void )
{
	DGK_NOT_IMPLEMENTED();
}

void dbPerformCheckListForDisplayModes ( void )
{
	DGK_NOT_IMPLEMENTED();
}

void dbSetDisplayMode ( int iWidth, int iHeight, int iDepth )
{
	window_width = iWidth;
	window_height = iHeight;
	if (IsWindowReady())
	{
		SetWindowSize(window_width, window_height);
		CenterWindow();
	}
}

void dbSetGraphicsCard ( const char* szName )
{
	DGK_NOT_IMPLEMENTED();
}

void dbSetGamma ( int iRed, int iGreen, int iBlue )
{
	DGK_NOT_IMPLEMENTED();
}

void dbShowWindow ( void )
{
	ClearWindowState(FLAG_WINDOW_HIDDEN);
}

void dbHideWindow ( void )
{
	SetWindowState(FLAG_WINDOW_HIDDEN);
}

void dbMaximizeWindow ( void )
{
	ToggleFullscreen();
}

void dbMinimizeWindow ( void )
{
	MinimizeWindow();
}

void dbRestoreWindow ( void )
{
	RestoreWindow();
}

void dbSetWindowOn ( void )
{
	if (IsWindowFullscreen())
		ToggleFullscreen();
}

void dbSetWindowOff ( void )
{
	if (!IsWindowFullscreen())
		ToggleFullscreen();
}

// Changes the window size; unlike dbSetDisplayMode the drawing resolution stays the same in DarkGDK.
// raylib has no separate back buffer size, so both change here.
void dbSetWindowSize ( int iWidth, int iHeight )
{
	dbSetDisplayMode(iWidth, iHeight, 32);
}

void dbSetWindowTitle ( const char* szString )
{
	window_title = szString ? szString : "";
	if (IsWindowReady())
		SetWindowTitle(window_title.c_str());
}

void dbSetWindowLayout ( int iStyle, const char* szCaption, int iIcon )
{
	if (szCaption)
		dbSetWindowTitle(szCaption);
	if (iStyle == 0)
		SetWindowState(FLAG_WINDOW_UNDECORATED);
	else
		ClearWindowState(FLAG_WINDOW_UNDECORATED);
}

void dbSetWindowPosition ( int iX, int iY )
{
	SetWindowPosition(iX, iY);
}

void dbLockBackBuffer ( void )
{
	DGK_NOT_IMPLEMENTED();
}

void dbUnlockBackBuffer ( void )
{
	DGK_NOT_IMPLEMENTED();
}

int dbScreenType ( void )
{
	return 1; // hardware accelerated
}

int dbScreenWidth ( void )
{
	return window_width;
}

int dbScreenHeight ( void )
{
	return window_height;
}

int dbScreenDepth ( void )
{
	return 32;
}

int dbScreenInvalid ( void )
{
	return 0;
}

int dbScreenFPS ( void )
{
	return GetFPS();
}

char* dbCurrentGraphicsCard$ ( void )
{
	static char name[] = "raylib OpenGL";
	return name;
}

int dbCheckDisplayMode ( int iWidth, int iHeight, int iDepth )
{
	return 1;
}

int dbGetBackBufferPtr ( void )
{
	DGK_NOT_IMPLEMENTED();
	return 0;
}

int dbGetBackBufferWidth ( void )
{
	return window_width;
}

int dbGetBackBufferHeight ( void )
{
	return window_height;
}

int dbGetBackBufferDepth ( void )
{
	return 32;
}

int dbGetBackBufferPitch ( void )
{
	return window_width * 4;
}
