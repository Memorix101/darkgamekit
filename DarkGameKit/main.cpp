// DarkGameKit test sandbox: exercises the most common commands in one place.
// Media comes from examples/Getting Started and is copied next to the executable by CMake.

#include "DarkGameKit.h"

int main(void)
{
	StartGDK();

	dbSetWindowTitle("DarkGameKit Test");
	dbSyncOn();
	dbSyncRate(60);

	dbLoadImage("hellosprite.png", 1);
	dbCreateAnimatedSprite(2, "animatedsprite.png", 4, 4, 2);

	// sprite 1 can be moved and rotated, sprite 2 plays its animation
	dbSprite(1, 320, 240, 1);
	dbScaleSprite(1, 35);
	dbOffsetSprite(1, dbSpriteWidth(1) / 2, dbSpriteHeight(1) / 2);
	dbSprite(2, 470, 120, 2);
	dbScaleSprite(2, 50);
	dbSetSpritePriority(1, 1);

	// draw a badge into an off-screen bitmap, grab it as image 3 and show it as sprite 3
	dbCreateBitmap(1, 64, 64);
	dbBox(0, 0, 64, 64, dbRGB(255, 0, 0), dbRGB(255, 255, 0), dbRGB(0, 0, 255), dbRGB(0, 255, 0));
	dbInk(dbRGB(255, 255, 255), 0);
	dbCircle(32, 32, 24);
	dbGetImage(3, 0, 0, 64, 64);
	dbSetCurrentBitmap(0);
	dbSprite(3, 560, 380, 3);

	// a memblock round trip: invert image 3 into image 4
	dbMakeMemblockFromImage(1, 3);
	for (int pos = 12; pos < dbGetMemblockSize(1); pos += 4)
		for (int c = 0; c < 3; c++)
			dbWriteMemblockByte(1, pos + c, 255 - dbMemblockByte(1, pos + c));
	dbMakeImageFromMemblock(4, 1);
	dbSprite(4, 490, 380, 4);

	float angle = 0.0f;
	bool spaceWasDown = false;

	while (LoopGDK())
	{
		if (dbLeftKey())  angle = dbWrapValue(angle - 3.0f);
		if (dbRightKey()) angle = dbWrapValue(angle + 3.0f);
		dbRotateSprite(1, angle);
		if (dbUpKey())   dbMoveSprite(1, 3.0f);
		if (dbDownKey()) dbMoveSprite(1, -3.0f);

		bool spaceDown = dbSpaceKey();
		if (spaceDown && !spaceWasDown)
			dbMirrorSprite(1);
		spaceWasDown = spaceDown;

		dbPlaySprite(2, 1, 16, 100);

		// the screen keeps what is drawn on it, so clear it every frame
		dbCLS(dbRGB(16, 24, 48));
		dbInk(dbRGB(255, 255, 255), 0);
		dbPrint("arrows: rotate / move   space: mirror");
		dbPrint("2D drawing, bitmaps, memblocks and sprites");

		dbInk(dbRGB(80, 160, 255), 0);
		for (int i = 0; i < 8; i++)
			dbLine(20 + i * 12, 200, 60 + i * 12, 320);
		dbEllipse(220, 330, 60, 25);
		dbInk(dbRGB(255, 120, 0), 0);
		dbBox(150, 380, 230, 420);
		for (int i = 0; i < 60; i++)
			dbDot(250 + i * 3, 400 + (i % 5) * 3);

		dbPasteSprite(2, 20, 380);

		dbInk(dbRGB(255, 220, 0), dbRGB(60, 0, 0));
		dbSetTextOpaque();
		dbText(20, 450, std::string("angle ") + dbStr(angle) + "  frame " + dbStr(dbSpriteFrame(2)) +
			"  timer " + dbStr(dbTimer() / 1000) + "s");
		dbSetTextTransparent();
		dbInk(dbRGB(255, 255, 255), 0);
		dbCenterText(dbScreenWidth() / 2, 60, "DarkGameKit on raylib");

		if (dbSpriteCollision(1, 2))
			dbCenterText(dbScreenWidth() / 2, 90, "sprites collide");

		dbSync();
	}

	return 0;
}
