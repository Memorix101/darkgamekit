#include "DGKSprite.h"
#include "DGKImage.h"
#include "DGKCore.h"

#include <rlgl.h>

#include <cmath>
#include <set>
#include <utility>

static unsigned int nextSpriteOrder = 0;
int spriteFilterMode = 0;
static int spriteResizeMode = 0;

// ---------------------------------------------------------------------------
// helpers
// ---------------------------------------------------------------------------
DGKSprite* FindSprite(int iSprite)
{
	auto it = spriteRef.find(iSprite);
	return it != spriteRef.end() ? &it->second : nullptr;
}

static void WarnMissingImage(const char* command, int iImage)
{
	static std::set<int> reported;
	if (reported.insert(iImage).second)
		std::cerr << "DarkGameKit: " << command << " uses image " << iImage << ", which does not exist\n";
}

Vector2 SpriteFrameSize(const DGKSprite& sprite)
{
	const DGKImage* image = FindImage(sprite.image_id);
	if (image == nullptr)
		return { 0, 0 };
	return { (float)image->texture.width / sprite.frames_x, (float)image->texture.height / sprite.frames_y };
}

Vector2 SpriteDisplaySize(const DGKSprite& sprite)
{
	return sprite.sized ? sprite.size : SpriteFrameSize(sprite);
}

static Rectangle SpriteBounds(const DGKSprite& sprite)
{
	Vector2 size = SpriteDisplaySize(sprite);
	return { sprite.pos.x - sprite.offset.x, sprite.pos.y - sprite.offset.y, size.x, size.y };
}

// Switching to another image drops the animation, as in DarkGDK
static void AssignImage(DGKSprite& sprite, int iImage)
{
	sprite.image_id = iImage;
	sprite.animated = false;
	sprite.frames_x = 1;
	sprite.frames_y = 1;
	sprite.frame = 1;
}

static DGKSprite& CreateSprite(int iSprite, int iImage)
{
	DGKSprite sprite;
	sprite.id = iSprite;
	sprite.image_id = iImage;
	sprite.order = nextSpriteOrder++;
	return spriteRef[iSprite] = sprite;
}

// Texture coordinates of the four corners: 0 top left, 1 top right, 2 bottom left, 3 bottom right
static void SpriteUV(const DGKSprite& sprite, float u[4], float v[4])
{
	if (sprite.customUV)
	{
		for (int i = 0; i < 4; i++) { u[i] = sprite.u[i]; v[i] = sprite.v[i]; }
	}
	else
	{
		float u0 = 0, u1 = 1, v0 = 0, v1 = 1;
		if (sprite.animated)
		{
			int total = sprite.frames_x * sprite.frames_y;
			int index = ((sprite.frame - 1) % total + total) % total;
			int fx = index % sprite.frames_x;
			int fy = index / sprite.frames_x;
			u0 = (float)fx / sprite.frames_x;
			u1 = (float)(fx + 1) / sprite.frames_x;
			v0 = (float)fy / sprite.frames_y;
			v1 = (float)(fy + 1) / sprite.frames_y;
		}
		u[0] = u0; v[0] = v0;
		u[1] = u1; v[1] = v0;
		u[2] = u0; v[2] = v1;
		u[3] = u1; v[3] = v1;
	}

	if (sprite.mirrored)
	{
		std::swap(u[0], u[1]); std::swap(v[0], v[1]);
		std::swap(u[2], u[3]); std::swap(v[2], v[3]);
	}
	if (sprite.flipped)
	{
		std::swap(u[0], u[2]); std::swap(v[0], v[2]);
		std::swap(u[1], u[3]); std::swap(v[1], v[3]);
	}
}

void DrawSpriteAt(const DGKSprite& sprite, Vector2 pos)
{
	const DGKImage* image = FindImage(sprite.image_id);
	if (image == nullptr || image->texture.id == 0)
		return;

	Vector2 size = SpriteDisplaySize(sprite);
	float u[4], v[4];
	SpriteUV(sprite, u, v);

	// corners relative to the sprite hotspot, rotated around it
	const Vector2 corners[4] = { { 0, 0 }, { size.x, 0 }, { 0, size.y }, { size.x, size.y } };
	const float c = cosf(sprite.angle * DEG2RAD);
	const float s = sinf(sprite.angle * DEG2RAD);
	Vector2 world[4];
	for (int i = 0; i < 4; i++)
	{
		float x = corners[i].x - sprite.offset.x;
		float y = corners[i].y - sprite.offset.y;
		world[i] = { pos.x + x * c - y * s, pos.y + x * s + y * c };
	}

	// a sprite without transparency covers what is behind it, transparent pixels included
	if (!sprite.transparent)
	{
		rlDrawRenderBatchActive();
		rlDisableColorBlend();
	}

	rlSetTexture(image->texture.id);
	rlBegin(RL_QUADS);
	rlColor4ub(sprite.tint.r, sprite.tint.g, sprite.tint.b, sprite.tint.a);
	rlNormal3f(0.0f, 0.0f, 1.0f);
	const int order[4] = { 0, 2, 3, 1 }; // counter-clockwise: top left, bottom left, bottom right, top right
	for (int i : order)
	{
		rlTexCoord2f(u[i], v[i]);
		rlVertex2f(world[i].x, world[i].y);
	}
	rlEnd();
	rlSetTexture(0);

	if (!sprite.transparent)
	{
		rlDrawRenderBatchActive();
		rlEnableColorBlend();
	}
}

// ---------------------------------------------------------------------------
// commands
// ---------------------------------------------------------------------------
void dbSprite(int iSprite, int iX, int iY, int iImage)
{
	DGKSprite* sprite = FindSprite(iSprite);
	if (sprite == nullptr)
	{
		if (FindImage(iImage) == nullptr)
		{
			WarnMissingImage(__func__, iImage);
			return;
		}
		sprite = &CreateSprite(iSprite, iImage);
	}

	sprite->pos = { (float)iX, (float)iY };

	if (iImage != sprite->image_id)
	{
		if (FindImage(iImage) != nullptr)
			AssignImage(*sprite, iImage);
		else
			WarnMissingImage(__func__, iImage);
	}
}

void dbSetSprite(int iSprite, int iBackSave, int iTransparency)
{
	// sprites are redrawn every frame, so there is no background to save
	(void)iBackSave;
	if (DGKSprite* sprite = FindSprite(iSprite))
		sprite->transparent = iTransparency != 0;
}

void dbDeleteSprite(int iSprite)
{
	spriteRef.erase(iSprite);
}

void dbCloneSprite(int iSprite, int iDestination)
{
	DGKSprite* source = FindSprite(iSprite);
	if (source == nullptr)
		return;
	if (FindSprite(iDestination) != nullptr)
	{
		std::cerr << "DarkGameKit: dbCloneSprite destination " << iDestination << " already exists\n";
		return;
	}

	DGKSprite copy = *source;
	copy.id = iDestination;
	copy.order = nextSpriteOrder++;
	spriteRef[iDestination] = copy;
}

void dbShowSprite(int iSprite)
{
	if (DGKSprite* sprite = FindSprite(iSprite))
		sprite->visible = true;
}

void dbHideSprite(int iSprite)
{
	if (DGKSprite* sprite = FindSprite(iSprite))
		sprite->visible = false;
}

void dbHideAllSprites(void)
{
	for (auto& [id, sprite] : spriteRef)
		sprite.visible = false;
}

void dbShowAllSprites(void)
{
	for (auto& [id, sprite] : spriteRef)
		sprite.visible = true;
}

// Moves the sprite along its angle; 0 degrees is up
void dbMoveSprite(int iSprite, float fVelocity)
{
	if (DGKSprite* sprite = FindSprite(iSprite))
	{
		sprite->pos.x += dbSIN(sprite->angle) * fVelocity;
		sprite->pos.y -= dbCOS(sprite->angle) * fVelocity;
	}
}

void dbOffsetSprite(int iSprite, int iX, int iY)
{
	if (DGKSprite* sprite = FindSprite(iSprite))
		sprite->offset = { (float)iX, (float)iY };
}

void dbScaleSprite(int iSprite, float fScale)
{
	if (DGKSprite* sprite = FindSprite(iSprite))
	{
		Vector2 frame = SpriteFrameSize(*sprite);
		sprite->size = { frame.x * fScale / 100.0f, frame.y * fScale / 100.0f };
		sprite->sized = true;
	}
}

void dbScaleSprite(int iSprite, int iScale)
{
	dbScaleSprite(iSprite, (float)iScale);
}

void dbSizeSprite(int iSprite, int iX, int iY)
{
	if (DGKSprite* sprite = FindSprite(iSprite))
	{
		sprite->size = { (float)iX, (float)iY };
		sprite->sized = true;
	}
}

void dbStretchSprite(int iSprite, int iX, int iY)
{
	if (DGKSprite* sprite = FindSprite(iSprite))
	{
		Vector2 frame = SpriteFrameSize(*sprite);
		sprite->size = { frame.x * iX / 100.0f, frame.y * iY / 100.0f };
		sprite->sized = true;
	}
}

void dbRotateSprite(int iSprite, float fAngle)
{
	if (DGKSprite* sprite = FindSprite(iSprite))
		sprite->angle = dbWrapValue(fAngle);
}

void dbFlipSprite(int iSprite)
{
	if (DGKSprite* sprite = FindSprite(iSprite))
		sprite->flipped = !sprite->flipped;
}

void dbMirrorSprite(int iSprite)
{
	if (DGKSprite* sprite = FindSprite(iSprite))
		sprite->mirrored = !sprite->mirrored;
}

// Draws the sprite once at the given position without moving it
void dbPasteSprite(int iSprite, int iX, int iY)
{
	const DGKSprite* sprite = FindSprite(iSprite);
	if (sprite == nullptr)
		return;
	BeginDraw();
	DrawSpriteAt(*sprite, { (float)iX, (float)iY });
}

// Pastes the part of an image between (0, 0) and (fU, fV) in texture coordinates
void dbPasteImage(int iImage, int iX, int iY, float fU, float fV)
{
	dbPasteImageEx(iImage, iX, iY, fU, fV, 1);
}

void dbPasteImageEx(int iImage, int iX, int iY, float fU, float fV, int iTransparent)
{
	DGKImage* image = FindImage(iImage);
	if (image == nullptr)
		return;
	DGKSprite sprite;
	sprite.image_id = iImage;
	sprite.transparent = iTransparent != 0;
	sprite.customUV = true;
	const float u[4] = { 0, fU, 0, fU }, v[4] = { 0, 0, fV, fV };
	for (int i = 0; i < 4; i++) { sprite.u[i] = u[i]; sprite.v[i] = v[i]; }
	sprite.sized = true;
	sprite.size = { image->texture.width * fU, image->texture.height * fV };
	BeginDraw();
	DrawSpriteAt(sprite, { (float)iX, (float)iY });
}

void dbSaveSpriteBack(void) {}
void dbRestoreSpriteBack(void) {}

void dbCreateAnimatedSprite(int iSprite, const char* szFilename, int iAcross, int iDown, int iImage)
{
	dbLoadImage(szFilename, iImage);
	if (FindImage(iImage) == nullptr)
		return;

	DGKSprite* sprite = FindSprite(iSprite);
	if (sprite == nullptr)
		sprite = &CreateSprite(iSprite, iImage);

	AssignImage(*sprite, iImage);
	sprite->animated = true;
	sprite->frames_x = iAcross > 0 ? iAcross : 1;
	sprite->frames_y = iDown > 0 ? iDown : 1;
	sprite->customUV = false;
	sprite->lastFrameTime = GetTime();
}

// Advances the animation between iStart and iEnd, one frame every iDelay milliseconds
void dbPlaySprite(int iSprite, int iStart, int iEnd, int iDelay)
{
	DGKSprite* sprite = FindSprite(iSprite);
	if (sprite == nullptr || !sprite->animated || iEnd < iStart)
		return;

	double now = GetTime();
	if (sprite->frame < iStart || sprite->frame > iEnd)
	{
		sprite->frame = iStart;
		sprite->lastFrameTime = now;
		return;
	}

	if (now - sprite->lastFrameTime >= iDelay / 1000.0)
	{
		sprite->lastFrameTime = now;
		sprite->frame = sprite->frame >= iEnd ? iStart : sprite->frame + 1;
	}
}

void dbSetSpriteFrame(int iSprite, int iFrame)
{
	if (DGKSprite* sprite = FindSprite(iSprite))
		sprite->frame = iFrame;
}

void dbSetSpritePriority(int iSprite, int iPriority)
{
	if (DGKSprite* sprite = FindSprite(iSprite))
		sprite->priority = iPriority;
}

// Global sprite settings
void dbSetSpriteResize(int iMode)
{
	spriteResizeMode = iMode; // sprites already keep their screen coordinates when the window is resized
}

void dbSetSpriteResize(int iMode, float fGlobalOffsetX, float fGlobalScaleX)
{
	(void)fGlobalOffsetX; (void)fGlobalScaleX;
	dbSetSpriteResize(iMode);
}

// 0 point sampling (sharp pixels), 1 linear filtering (smooth when scaled or rotated)
void dbSetSpriteFilterMode(int iMode)
{
	spriteFilterMode = iMode ? 1 : 0;
	EndDraw();
	for (auto& [id, image] : imageRef)
		SetTextureFilter(image.texture, spriteFilterMode ? TEXTURE_FILTER_BILINEAR : TEXTURE_FILTER_POINT);
}

void dbSetSpriteImage(int iSprite, int iImage)
{
	DGKSprite* sprite = FindSprite(iSprite);
	if (sprite == nullptr)
		return;
	if (FindImage(iImage) == nullptr)
	{
		WarnMissingImage(__func__, iImage);
		return;
	}
	AssignImage(*sprite, iImage);
}

void dbSetSpriteAlpha(int iSprite, int iAlpha)
{
	if (DGKSprite* sprite = FindSprite(iSprite))
		sprite->tint.a = (unsigned char)std::clamp(iAlpha, 0, 255);
}

void dbSetSpriteDiffuse(int iSprite, int iRed, int iGreen, int iBlue)
{
	if (DGKSprite* sprite = FindSprite(iSprite))
	{
		sprite->tint.r = (unsigned char)std::clamp(iRed, 0, 255);
		sprite->tint.g = (unsigned char)std::clamp(iGreen, 0, 255);
		sprite->tint.b = (unsigned char)std::clamp(iBlue, 0, 255);
	}
}

// iVertex: 0 top left, 1 top right, 2 bottom left, 3 bottom right
void dbSetSpriteTextureCoord(int iSprite, int iVertex, float fU, float fV)
{
	DGKSprite* sprite = FindSprite(iSprite);
	if (sprite == nullptr || iVertex < 0 || iVertex > 3)
		return;

	sprite->customUV = true;
	sprite->u[iVertex] = fU;
	sprite->v[iVertex] = fV;
}

// ---------------------------------------------------------------------------
// expressions
// ---------------------------------------------------------------------------
int dbSpriteExist(int iSprite)
{
	return FindSprite(iSprite) != nullptr ? 1 : 0;
}

int dbSpriteX(int iSprite)
{
	const DGKSprite* sprite = FindSprite(iSprite);
	return sprite ? (int)sprite->pos.x : 0;
}

int dbSpriteY(int iSprite)
{
	const DGKSprite* sprite = FindSprite(iSprite);
	return sprite ? (int)sprite->pos.y : 0;
}

int dbSpriteOffsetX(int iSprite)
{
	const DGKSprite* sprite = FindSprite(iSprite);
	return sprite ? (int)sprite->offset.x : 0;
}

int dbSpriteOffsetY(int iSprite)
{
	const DGKSprite* sprite = FindSprite(iSprite);
	return sprite ? (int)sprite->offset.y : 0;
}

int dbSpriteScaleX(int iSprite)
{
	const DGKSprite* sprite = FindSprite(iSprite);
	if (sprite == nullptr)
		return 0;
	Vector2 frame = SpriteFrameSize(*sprite);
	return frame.x > 0 ? (int)lroundf(SpriteDisplaySize(*sprite).x / frame.x * 100.0f) : 100;
}

int dbSpriteScaleY(int iSprite)
{
	const DGKSprite* sprite = FindSprite(iSprite);
	if (sprite == nullptr)
		return 0;
	Vector2 frame = SpriteFrameSize(*sprite);
	return frame.y > 0 ? (int)lroundf(SpriteDisplaySize(*sprite).y / frame.y * 100.0f) : 100;
}

int dbSpriteWidth(int iSprite)
{
	const DGKSprite* sprite = FindSprite(iSprite);
	return sprite ? (int)SpriteDisplaySize(*sprite).x : 0;
}

int dbSpriteHeight(int iSprite)
{
	const DGKSprite* sprite = FindSprite(iSprite);
	return sprite ? (int)SpriteDisplaySize(*sprite).y : 0;
}

int dbSpriteImage(int iSprite)
{
	const DGKSprite* sprite = FindSprite(iSprite);
	return sprite ? sprite->image_id : 0;
}

int dbSpriteMirrored(int iSprite)
{
	const DGKSprite* sprite = FindSprite(iSprite);
	return sprite && sprite->mirrored ? 1 : 0;
}

int dbSpriteFlipped(int iSprite)
{
	const DGKSprite* sprite = FindSprite(iSprite);
	return sprite && sprite->flipped ? 1 : 0;
}

// Bounding boxes only; rotation is ignored.
// With iTarget 0 the number of the first sprite that overlaps is returned.
int dbSpriteCollision(int iSprite, int iTarget)
{
	const DGKSprite* sprite = FindSprite(iSprite);
	if (sprite == nullptr)
		return 0;
	Rectangle bounds = SpriteBounds(*sprite);

	if (iTarget == 0)
	{
		for (const auto& [id, other] : spriteRef)
			if (id != iSprite && other.visible && CheckCollisionRecs(bounds, SpriteBounds(other)))
				return id;
		return 0;
	}

	const DGKSprite* target = FindSprite(iTarget);
	return target && CheckCollisionRecs(bounds, SpriteBounds(*target)) ? 1 : 0;
}

int dbSpriteHit(int iSprite, int iTarget)
{
	return dbSpriteCollision(iSprite, iTarget);
}

float dbSpriteAngle(int iSprite)
{
	const DGKSprite* sprite = FindSprite(iSprite);
	return sprite ? sprite->angle : 0.0f;
}

int dbSpriteFrame(int iSprite)
{
	const DGKSprite* sprite = FindSprite(iSprite);
	return sprite ? sprite->frame : 0;
}

int dbSpriteAlpha(int iSprite)
{
	const DGKSprite* sprite = FindSprite(iSprite);
	return sprite ? sprite->tint.a : 0;
}

int dbSpriteRed(int iSprite)
{
	const DGKSprite* sprite = FindSprite(iSprite);
	return sprite ? sprite->tint.r : 0;
}

int dbSpriteGreen(int iSprite)
{
	const DGKSprite* sprite = FindSprite(iSprite);
	return sprite ? sprite->tint.g : 0;
}

int dbSpriteBlue(int iSprite)
{
	const DGKSprite* sprite = FindSprite(iSprite);
	return sprite ? sprite->tint.b : 0;
}

int dbSpritePriority(int iSprite)
{
	const DGKSprite* sprite = FindSprite(iSprite);
	return sprite ? sprite->priority : 0;
}

int dbSpriteVisible(int iSprite)
{
	const DGKSprite* sprite = FindSprite(iSprite);
	return sprite && sprite->visible ? 1 : 0;
}
