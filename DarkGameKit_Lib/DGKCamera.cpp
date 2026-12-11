// Cameras, following DarkBASIC Pro's camera module (CCameraC.cpp): euler or free-flight
// rotation, Direct3D view and projection matrices, autocam and backdrops.
#include "DGKCamera.h"
#include "DGKStencil.h"
#include "DGK3D.h"
#include "DGKBase.h"
#include "DGKDisplay.h"
#include "DGKImage.h"

#include <rlgl.h>

#include <cmath>
#include <iostream>
#include <set>

std::map<int, DGKCamera> cameraRef;
int currentCamera = 0;
bool autoCamOn = true;
bool autoBackdropPending = true;
unsigned int syncCameraMask = 0xFFFFFFFFu;

// ---------------------------------------------------------------------------
// internals
// ---------------------------------------------------------------------------
void EnsureCamera0()
{
	if (cameraRef.count(0) == 0)
	{
		DGKCamera camera;
		camera.id = 0;
		camera.Update();
		cameraRef[0] = camera;
	}
}

DGKCamera& Camera0()
{
	EnsureCamera0();
	return cameraRef[0];
}

DGKCamera* FindCamera(int iID)
{
	if (iID == 0)
		return &Camera0();
	auto it = cameraRef.find(iID);
	return it != cameraRef.end() ? &it->second : nullptr;
}

DGKCamera& CurrentCamera()
{
	DGKCamera* camera = FindCamera(currentCamera);
	if (camera == nullptr)
	{
		currentCamera = 0;
		camera = &Camera0();
	}
	return *camera;
}

static DGKCamera* CameraOrError(int iID)
{
	DGKCamera* camera = FindCamera(iID);
	if (camera == nullptr)
	{
		static std::set<int> reported;
		if (reported.insert(iID).second)
			std::cerr << "DarkGameKit: camera " << iID << " does not exist\n";
	}
	return camera;
}

void DGKCamera::Update()
{
	if (!freeFlight)
	{
		Matrix rot = EulerRotation(angle, rotateXYZ ? 0 : 1);
		right = TransformCoord({ 1, 0, 0 }, rot);
		up = TransformCoord({ 0, 1, 0 }, rot);
		look = TransformCoord({ 0, 0, 1 }, rot);
		float f[16] = { right.x, up.x, look.x, 0,
		                right.y, up.y, look.y, 0,
		                right.z, up.z, look.z, 0,
		                -Vector3DotProduct(position, right), -Vector3DotProduct(position, up), -Vector3DotProduct(position, look), 1 };
		view = MatrixFromD3D(f);
	}
	else
	{
		Matrix rot = MatrixInvert(freeFlightRotation);
		right = TransformCoord({ 1, 0, 0 }, rot);
		up = TransformCoord({ 0, 1, 0 }, rot);
		look = TransformCoord({ 0, 0, 1 }, rot);
		AnglesFromMatrix(rot, angle);
		view = MatMul(MatrixTranslate(-position.x, -position.y, -position.z), freeFlightRotation);
	}
}

void DGKCamera::UpdateProjection()
{
	float a = aspectOverride > 0.0f ? aspectOverride
	        : targetFbo != 0 && targetHeight > 0 ? (float)targetWidth / (float)targetHeight
	        : window_height > 0 ? (float)window_width / (float)window_height : 4.0f / 3.0f;
	aspect = a;
	projection = PerspectiveFovLH(fov * DEG2RAD, aspect, nearRange, farRange);
}

Matrix CameraView(const DGKCamera& camera)
{
	return camera.overrideMatrices ? camera.overrideView : camera.view;
}

Matrix CameraProjectionMatrix(const DGKCamera& camera)
{
	if (camera.overrideMatrices)
		return camera.overrideProjection;
	const_cast<DGKCamera&>(camera).UpdateProjection(); // follows screen size changes
	return camera.projection;
}

void CameraViewport(const DGKCamera& camera, int& x, int& y, int& w, int& h)
{
	int fullW = camera.targetFbo != 0 ? camera.targetWidth : window_width;
	int fullH = camera.targetFbo != 0 ? camera.targetHeight : window_height;
	if (!camera.viewSet)
	{
		x = 0; y = 0; w = fullW; h = fullH;
		return;
	}
	x = camera.viewLeft;
	y = camera.viewTop;
	w = std::max(camera.viewRight - camera.viewLeft, 1);
	h = std::max(camera.viewBottom - camera.viewTop, 1);
}

bool ProjectToScreen(const DGKCamera& camera, Vector3 world, float& sx, float& sy)
{
	Matrix vp = MatMul(CameraView(camera), CameraProjectionMatrix(camera));
	float x = world.x * vp.m0 + world.y * vp.m4 + world.z * vp.m8 + vp.m12;
	float y = world.x * vp.m1 + world.y * vp.m5 + world.z * vp.m9 + vp.m13;
	float w = world.x * vp.m3 + world.y * vp.m7 + world.z * vp.m11 + vp.m15;
	int vx, vy, vw, vh;
	CameraViewport(camera, vx, vy, vw, vh);
	if (w <= 0.0001f)
	{
		sx = sy = -1.0f;
		return false;
	}
	sx = vx + (x / w + 1.0f) * 0.5f * vw;
	sy = vy + (1.0f - y / w) * 0.5f * vh;
	return true;
}

Ray ScreenRay(const DGKCamera& camera, float sx, float sy)
{
	int vx, vy, vw, vh;
	CameraViewport(camera, vx, vy, vw, vh);
	float nx = ((sx - vx) / vw) * 2.0f - 1.0f;
	float ny = 1.0f - ((sy - vy) / vh) * 2.0f;
	Matrix inverse = MatrixInvert(MatMul(CameraView(camera), CameraProjectionMatrix(camera)));
	Vector3 nearPoint = TransformCoord({ nx, ny, 0.0f }, inverse);
	Vector3 farPoint = TransformCoord({ nx, ny, 1.0f }, inverse);
	return { nearPoint, Vector3Normalize(Vector3Subtract(farPoint, nearPoint)) };
}

// switches to free-flight rotation, keeping the current orientation (CheckRotationConversion)
static void ToFreeFlight(DGKCamera& camera)
{
	if (!camera.freeFlight)
	{
		camera.freeFlightRotation = camera.view;
		camera.freeFlightRotation.m12 = 0.0f;
		camera.freeFlightRotation.m13 = 0.0f;
		camera.freeFlightRotation.m14 = 0.0f;
	}
	camera.freeFlight = true;
}

static void FreeFlightRotate(int iID, const Matrix& rotation)
{
	if (DGKCamera* camera = CameraOrError(iID))
	{
		ToFreeFlight(*camera);
		camera->freeFlightRotation = MatMul(camera->freeFlightRotation, rotation);
		camera->Update();
	}
}

void NewObjectAutoCam(Vector3 center, float radius)
{
	if (autoBackdropPending)
	{
		autoBackdropPending = false;
		dbBackdropOn();
	}
	if (!autoCamOn)
		return;

	DGKCamera& camera = CurrentCamera();
	camera.position = { center.x, center.y + radius / 2.0f, center.z - radius * 3.0f };
	if (camera.position.z > -2.0f)
		camera.position.z = -2.0f;
	AngleFromPoint(camera.position, center, camera.angle);
	camera.freeFlight = false;
	camera.Update();
}

void ReleaseCameraTarget(DGKCamera& camera)
{
	if (camera.targetFbo != 0)
		rlUnloadFramebuffer(camera.targetFbo); // also frees the depth buffer; the image keeps its texture
	camera.targetFbo = 0;
	camera.targetTexture = 0;
	camera.targetWidth = camera.targetHeight = 0;
	camera.image = 0;
}

// ---------------------------------------------------------------------------
// create / delete
// ---------------------------------------------------------------------------
void dbMakeCamera(int iID)
{
	if (iID <= 0)
	{
		EnsureCamera0();
		return;
	}
	if (DGKCamera* old = FindCamera(iID))
		ReleaseCameraTarget(*old);
	DGKCamera camera;
	camera.id = iID;
	camera.backdrop = true;                 // DBPro: non-zero cameras start with a green backdrop
	camera.backdropColor = { 0, 128, 0, 255 };
	camera.Update();
	cameraRef[iID] = camera;
	currentCamera = iID;
}

void dbDeleteCamera(int iID)
{
	if (iID == 0)
		return;
	auto it = cameraRef.find(iID);
	if (it == cameraRef.end())
		return;
	EndDraw();
	ReleaseCameraTarget(it->second);
	cameraRef.erase(it);
	if (currentCamera == iID)
		currentCamera = 0;
}

void dbSetCurrentCamera(int iID)
{
	if (CameraOrError(iID))
		currentCamera = iID;
}

int dbCameraExist(int iID) { return FindCamera(iID) != nullptr ? 1 : 0; }

void dbAutoCamOn(void) { autoCamOn = true; }
void dbAutoCamOff(void) { autoCamOn = false; }

// ---------------------------------------------------------------------------
// position and rotation
// ---------------------------------------------------------------------------
void dbPositionCamera(int iID, float fX, float fY, float fZ)
{
	if (DGKCamera* camera = CameraOrError(iID))
	{
		camera->position = { fX, fY, fZ };
		camera->Update();
	}
}
void dbPositionCamera(float fX, float fY, float fZ) { dbPositionCamera(currentCamera, fX, fY, fZ); }
void dbPositionCamera(int iID, int iVector)
{
	Vector3 v = GetVector3(iVector);
	dbPositionCamera(iID, v.x, v.y, v.z);
}

void dbRotateCamera(int iID, float fX, float fY, float fZ)
{
	if (DGKCamera* camera = CameraOrError(iID))
	{
		camera->freeFlight = false;
		camera->angle = { fX, fY, fZ };
		camera->Update();
	}
}
void dbRotateCamera(float fX, float fY, float fZ) { dbRotateCamera(currentCamera, fX, fY, fZ); }
void dbRotateCamera(int iID, int iVector)
{
	Vector3 v = GetVector3(iVector);
	dbRotateCamera(iID, v.x, v.y, v.z);
}

static void SetCameraAngle(int iID, int axis, float value)
{
	if (DGKCamera* camera = CameraOrError(iID))
	{
		camera->freeFlight = false;
		if (axis == 0) camera->angle.x = value;
		else if (axis == 1) camera->angle.y = value;
		else camera->angle.z = value;
		camera->Update();
	}
}
void dbXRotateCamera(int iID, float fX) { SetCameraAngle(iID, 0, fX); }
void dbXRotateCamera(float fX) { SetCameraAngle(currentCamera, 0, fX); }
void dbYRotateCamera(int iID, float fY) { SetCameraAngle(iID, 1, fY); }
void dbYRotateCamera(float fY) { SetCameraAngle(currentCamera, 1, fY); }
void dbZRotateCamera(int iID, float fZ) { SetCameraAngle(iID, 2, fZ); }
void dbZRotateCamera(float fZ) { SetCameraAngle(currentCamera, 2, fZ); }

void dbPointCamera(int iID, float fX, float fY, float fZ)
{
	if (DGKCamera* camera = CameraOrError(iID))
	{
		AngleFromPoint(camera->position, { fX, fY, fZ }, camera->angle);
		camera->freeFlight = false;
		camera->Update();
	}
}
void dbPointCamera(float fX, float fY, float fZ) { dbPointCamera(currentCamera, fX, fY, fZ); }

void dbMoveCamera(int iID, float fStep)
{
	if (DGKCamera* camera = CameraOrError(iID))
	{
		camera->position = Vector3Add(camera->position, Vector3Scale(camera->look, fStep));
		camera->Update();
	}
}
void dbMoveCamera(float fStep) { dbMoveCamera(currentCamera, fStep); }

void dbTurnCameraLeft(int iID, float fAngle) { FreeFlightRotate(iID, MatRotY(fAngle)); }
void dbTurnCameraLeft(float fAngle) { dbTurnCameraLeft(currentCamera, fAngle); }
void dbTurnCameraRight(int iID, float fAngle) { FreeFlightRotate(iID, MatRotY(-fAngle)); }
void dbTurnCameraRight(float fAngle) { dbTurnCameraRight(currentCamera, fAngle); }
void dbPitchCameraUp(int iID, float fAngle) { FreeFlightRotate(iID, MatRotX(fAngle)); }
void dbPitchCameraUp(float fAngle) { dbPitchCameraUp(currentCamera, fAngle); }
void dbPitchCameraDown(int iID, float fAngle) { FreeFlightRotate(iID, MatRotX(-fAngle)); }
void dbPitchCameraDown(float fAngle) { dbPitchCameraDown(currentCamera, fAngle); }
void dbRollCameraLeft(int iID, float fAngle) { FreeFlightRotate(iID, MatRotZ(-fAngle)); }
void dbRollCameraLeft(float fAngle) { dbRollCameraLeft(currentCamera, fAngle); }
void dbRollCameraRight(int iID, float fAngle) { FreeFlightRotate(iID, MatRotZ(fAngle)); }
void dbRollCameraRight(float fAngle) { dbRollCameraRight(currentCamera, fAngle); }

void dbSetCameraRotationXYZ(int iID)
{
	if (DGKCamera* camera = CameraOrError(iID))
	{
		camera->rotateXYZ = true;
		camera->Update();
	}
}
void dbSetCameraRotationXYZ(void) { dbSetCameraRotationXYZ(currentCamera); }
void dbSetCameraRotationZYX(int iID)
{
	if (DGKCamera* camera = CameraOrError(iID))
	{
		camera->rotateXYZ = false;
		camera->Update();
	}
}
void dbSetCameraRotationZYX(void) { dbSetCameraRotationZYX(currentCamera); }

void dbSetCameraToFollow(int iID, float fX, float fY, float fZ, float fAngle, float fDistance, float fHeight, float fSmooth, int iCollision)
{
	(void)iCollision; // DBPro's static collision for this command was never implemented either
	DGKCamera* camera = CameraOrError(iID);
	if (camera == nullptr)
		return;
	if (fSmooth == 0.0f)
		fSmooth = 1.0f;
	float angle = fAngle * DEG2RAD;
	float targetX = fX - std::sin(angle) * fDistance;
	float targetY = fY + fHeight;
	float targetZ = fZ - std::cos(angle) * fDistance;

	float dx = targetX - camera->position.x;
	float dy = targetY - camera->position.y;
	float dz = targetZ - camera->position.z;
	float moveAngle = std::atan2(dx, dz);
	float moveDist = std::sqrt(dx * dx + dz * dz);
	float speed = moveDist / fSmooth;
	float newX = camera->position.x + std::sin(moveAngle) * speed;
	float newY = camera->position.y + dy / fSmooth;
	float newZ = camera->position.z + std::cos(moveAngle) * speed;

	float lookAngle = std::atan2(fX - newX, fZ - newZ) * RAD2DEG;
	float current = camera->angle.y;
	float diff = lookAngle - current;
	if (diff < -180.0f) diff = (lookAngle + 360.0f) - current;
	if (diff > 180.0f) diff = lookAngle - (current + 360.0f);
	camera->angle.y = WrapAngle(current + diff / 1.5f);
	camera->position = { newX, newY, newZ };
	camera->Update();
}
void dbSetCameraToFollow(float fX, float fY, float fZ, float fAngle, float fDistance, float fHeight, float fSmooth, int iCollision)
{
	dbSetCameraToFollow(currentCamera, fX, fY, fZ, fAngle, fDistance, fHeight, fSmooth, iCollision);
}

void dbSetCameraToObjectOrientation(int iID, int iObjectID)
{
	DGKCamera* camera = CameraOrError(iID);
	DGKObject* object = FindObject(iObjectID);
	if (camera == nullptr || object == nullptr)
		return;
	camera->angle = object->rotation;
	camera->freeFlight = object->freeFlight;
	camera->freeFlightRotation = MatrixInvert(object->freeFlightRotation);
	camera->rotateXYZ = object->rotationOrder == 0;
	camera->Update();
}
void dbSetCameraToObjectOrientation(int iObjectID) { dbSetCameraToObjectOrientation(currentCamera, iObjectID); }

void dbControlCameraUsingArrowKeys(int iID, float fVelocity, float fTurnSpeed)
{
	DGKCamera* camera = CameraOrError(iID);
	if (camera == nullptr)
		return;
	if (IsKeyDown(KEY_UP))
		camera->position = Vector3Add(camera->position, Vector3Scale(camera->look, fVelocity));
	if (IsKeyDown(KEY_DOWN))
		camera->position = Vector3Subtract(camera->position, Vector3Scale(camera->look, fVelocity));
	if (IsKeyDown(KEY_LEFT))
		camera->angle.y -= fTurnSpeed;
	if (IsKeyDown(KEY_RIGHT))
		camera->angle.y += fTurnSpeed;
	camera->freeFlight = false;
	camera->angle.x = 0.0f;
	camera->angle.z = 0.0f;
	camera->Update();
}

// ---------------------------------------------------------------------------
// projection and view
// ---------------------------------------------------------------------------
void dbSetCameraFOV(int iID, float fAngle)
{
	if (DGKCamera* camera = CameraOrError(iID))
		camera->fov = fAngle;
}
void dbSetCameraFOV(float fAngle) { dbSetCameraFOV(currentCamera, fAngle); }

void dbSetCameraRange(int iID, float fFront, float fBack)
{
	if (DGKCamera* camera = CameraOrError(iID))
	{
		camera->nearRange = fFront;
		camera->farRange = fBack;
	}
}
void dbSetCameraRange(float fFront, float fBack) { dbSetCameraRange(currentCamera, fFront, fBack); }

void dbSetCameraView(int iID, int iLeft, int iTop, int iRight, int iBottom)
{
	if (DGKCamera* camera = CameraOrError(iID))
	{
		camera->viewSet = true;
		camera->viewLeft = iLeft;
		camera->viewTop = iTop;
		camera->viewRight = iRight;
		camera->viewBottom = iBottom;
	}
}
void dbSetCameraView(int iLeft, int iTop, int iRight, int iBottom) { dbSetCameraView(currentCamera, iLeft, iTop, iRight, iBottom); }

void dbSetCameraAspect(int iID, float fAspect)
{
	if (DGKCamera* camera = CameraOrError(iID))
		camera->aspectOverride = fAspect;
}
void dbSetCameraAspect(float fAspect) { dbSetCameraAspect(currentCamera, fAspect); }

void dbSetCameraClip(int iID, int iOnOff, float fX, float fY, float fZ, float fNX, float fNY, float fNZ)
{
	DGKCamera* camera = CameraOrError(iID);
	if (camera == nullptr)
		return;
	camera->clipOn = iOnOff != 0;
	// D3DXPlaneFromPointNormal: (n, -dot(p, n)); pixels on the negative side are clipped
	Vector3 n = Vector3Normalize({ fNX, fNY, fNZ });
	camera->clipPlane = { n.x, n.y, n.z, -(fX * n.x + fY * n.y + fZ * n.z) };
}

void dbSetCameraToImage(int iID, int iImage, int iWidth, int iHeight, int iGenAlpha)
{
	(void)iGenAlpha;
	DGKCamera* camera = CameraOrError(iID);
	if (camera == nullptr)
		return;
	EndDraw();
	ReleaseCameraTarget(*camera);
	if (iImage <= 0)
		return; // back to rendering on the screen

	iWidth = std::max(iWidth, 1);
	iHeight = std::max(iHeight, 1);
	if (DGKImage* previous = FindImage(iImage))
		if (previous->image.data != nullptr)
			DetachImageFromMeshes(iImage, previous->image);
	Image blank = GenImageColor(iWidth, iHeight, BLACK);
	StoreImage(iImage, blank, false);
	DGKImage* image = FindImage(iImage);
	if (image == nullptr)
		return;
	// the camera draws into the image's texture every sync, so the CPU copy is dropped
	UnloadImage(image->image);
	image->image = {};
	SetTextureFilter(image->texture, TEXTURE_FILTER_BILINEAR);

	unsigned int fbo = rlLoadFramebuffer();
	rlFramebufferAttach(fbo, image->texture.id, RL_ATTACHMENT_COLOR_CHANNEL0, RL_ATTACHMENT_TEXTURE2D, 0);
	unsigned int depth = rlLoadTextureDepth(iWidth, iHeight, true);
	rlFramebufferAttach(fbo, depth, RL_ATTACHMENT_DEPTH, RL_ATTACHMENT_RENDERBUFFER, 0);
	dgkgl::AddStencil(fbo, depth, iWidth, iHeight); // reflection and shadow shading
	if (!rlFramebufferComplete(fbo))
	{
		std::cerr << "DarkGameKit: dbSetCameraToImage could not create a render target\n";
		rlUnloadFramebuffer(fbo);
		return;
	}
	camera->targetFbo = fbo;
	camera->targetTexture = image->texture.id;
	camera->targetWidth = iWidth;
	camera->targetHeight = iHeight;
	camera->image = iImage;
	camera->viewSet = false;
}
void dbSetCameraToImage(int iID, int iImage, int iWidth, int iHeight) { dbSetCameraToImage(iID, iImage, iWidth, iHeight, 0); }

// ---------------------------------------------------------------------------
// stereoscopy (DBPro's SetCamerasToStereoscopic and Stereoscopics.cpp): both eye cameras
// must already render into images; the back and front images are made as render targets of
// the right camera's image size, and every sync the eyes are combined into them:
// mode 1 anaglyph (back: red of the left eye, green and blue of the right; front: cleared
// to red), mode 2 iZ3D (back: the average of both eyes; front: grey, the right eye's share
// of the brightness), mode 3 Philips WOWVX (back: grey from the left image's alpha; front:
// the left image and the grey side by side). The iZ3D sums are taken in linear light (DBPro
// samples and writes sRGB). A mode of zero (or below) changes nothing.
// ---------------------------------------------------------------------------
namespace
{
	struct Stereo
	{
		int mode = 0, left = 0, right = 0, back = 0, front = 0;
		unsigned int backFbo = 0, frontFbo = 0;
		unsigned int backTexture = 0, frontTexture = 0;
	} stereo;
	Shader stereoShader = {};
	int stereoModeLocation = -1, stereoRightLocation = -1;
	bool stereoHooked = false;

	void ReleaseStereoTargets()
	{
		if (stereo.backFbo) rlUnloadFramebuffer(stereo.backFbo);
		if (stereo.frontFbo) rlUnloadFramebuffer(stereo.frontFbo);
		stereo.backFbo = stereo.frontFbo = 0;
		stereo.backTexture = stereo.frontTexture = 0;
	}

	// Makes the image a render target of the given size (DBPro's MakeRenderTarget)
	bool MakeStereoTarget(int iImage, int width, int height, unsigned int& fbo, unsigned int& texture)
	{
		dbDeleteImage(iImage);
		StoreImage(iImage, GenImageColor(width, height, BLACK), false);
		DGKImage* image = FindImage(iImage);
		if (image == nullptr)
			return false;
		UnloadImage(image->image); // the GPU copy is the image from now on
		image->image = {};
		fbo = rlLoadFramebuffer();
		rlFramebufferAttach(fbo, image->texture.id, RL_ATTACHMENT_COLOR_CHANNEL0, RL_ATTACHMENT_TEXTURE2D, 0);
		if (!rlFramebufferComplete(fbo))
		{
			rlUnloadFramebuffer(fbo);
			fbo = 0;
			return false;
		}
		texture = image->texture.id;
		return true;
	}

	bool EnsureStereoShader()
	{
		if (stereoShader.id != 0)
			return true;
		static const char* fragment = R"(#version 330
in vec2 fragTexCoord;
uniform sampler2D texture0;
uniform sampler2D uRight;
uniform int uMode;
out vec4 finalColor;
vec3 Linear(vec3 c) { return mix(c / 12.92, pow((c + 0.055) / 1.055, vec3(2.4)), step(0.04045, c)); }
vec3 Encode(vec3 c) { return mix(c * 12.92, 1.055 * pow(c, vec3(1.0 / 2.4)) - 0.055, step(0.0031308, c)); }
void main()
{
	vec4 l = texture(texture0, fragTexCoord);
	vec4 r = texture(uRight, fragTexCoord);
	if (uMode == 1)          // anaglyph
		finalColor = vec4(l.r, r.g, r.b, l.a);
	else if (uMode == 2)     // iZ3D back
		finalColor = vec4(Encode((Linear(l.rgb) + Linear(r.rgb)) * 0.5), (l.a + r.a) * 0.5);
	else if (uMode == 3)     // iZ3D front
	{
		vec3 rl = Linear(r.rgb);
		float sum = dot(Linear(l.rgb) + rl, vec3(1.0));
		float share = sum - 1e-10 >= 0.0 ? dot(rl, vec3(1.0)) / sum : 0.5;
		finalColor = vec4(Encode(vec3(share)), share);
	}
	else                     // WOWVX grey (left alpha)
		finalColor = vec4(Encode(vec3(l.a)), l.a);
}
)";
		stereoShader = LoadShaderFromMemory(nullptr, DGKShaderSource(fragment).c_str());
		if (!IsShaderValid(stereoShader))
		{
			stereoShader = {};
			return false;
		}
		stereoModeLocation = GetShaderLocation(stereoShader, "uMode");
		stereoRightLocation = GetShaderLocation(stereoShader, "uRight");
		return true;
	}

	Texture2D EyeTexture(int iCamera)
	{
		auto it = cameraRef.find(iCamera);
		if (it == cameraRef.end() || it->second.targetFbo == 0)
			return {};
		DGKImage* image = FindImage(it->second.image);
		return image ? image->texture : Texture2D{};
	}

	DGKImage* TargetImage(int iImage, unsigned int texture)
	{
		DGKImage* image = FindImage(iImage);
		return image && image->texture.id == texture ? image : nullptr;
	}

	RenderTexture2D TargetOf(unsigned int fbo, const DGKImage& image)
	{
		RenderTexture2D rt = {};
		rt.id = fbo;
		rt.texture = image.texture;
		return rt;
	}

	// camera images are stored top row first; drawing into a render target flips them
	void DrawFlipped(Texture2D texture, Rectangle dest)
	{
		DrawTexturePro(texture, { 0, 0, (float)texture.width, -(float)texture.height }, dest, { 0, 0 }, 0.0f, WHITE);
	}

	void StereoPass(unsigned int fbo, DGKImage& target, int mode, Texture2D left, Texture2D right)
	{
		BeginTextureMode(TargetOf(fbo, target));
		rlSetBlendFactors(1, 0, 0x8006);
		BeginBlendMode(BLEND_CUSTOM); // no blending: the result replaces the target
		BeginShaderMode(stereoShader);
		SetShaderValue(stereoShader, stereoModeLocation, &mode, SHADER_UNIFORM_INT);
		SetShaderValueTexture(stereoShader, stereoRightLocation, right);
		DrawFlipped(left, { 0, 0, (float)target.texture.width, (float)target.texture.height });
		EndShaderMode();
		EndBlendMode();
		EndTextureMode();
	}
}

void ComposeStereo()
{
	if (stereo.mode <= 0)
		return;
	Texture2D left = EyeTexture(stereo.left);
	Texture2D right = stereo.mode == 3 ? left : EyeTexture(stereo.right);
	DGKImage* back = TargetImage(stereo.back, stereo.backTexture);
	DGKImage* front = TargetImage(stereo.front, stereo.frontTexture);
	if (left.id == 0 || right.id == 0 || back == nullptr || front == nullptr || !EnsureStereoShader())
		return;
	switch (stereo.mode)
	{
	case 1:
		StereoPass(stereo.backFbo, *back, 1, left, right);
		BeginTextureMode(TargetOf(stereo.frontFbo, *front));
		ClearBackground(RED);
		EndTextureMode();
		break;
	case 2:
		StereoPass(stereo.backFbo, *back, 2, left, right);
		StereoPass(stereo.frontFbo, *front, 3, left, right);
		break;
	default:
	{
		StereoPass(stereo.backFbo, *back, 4, left, left);
		float w = (float)front->texture.width, h = (float)front->texture.height;
		BeginTextureMode(TargetOf(stereo.frontFbo, *front));
		rlSetBlendFactors(1, 0, 0x8006);
		BeginBlendMode(BLEND_CUSTOM);
		DrawFlipped(left, { 0, 0, (float)(int)(w / 2), h });
		DrawFlipped(back->texture, { (float)(int)(w / 2), 0, w - (float)(int)(w / 2), h });
		EndBlendMode();
		EndTextureMode();
		break;
	}
	}
}

void dbSetCamerasToStereoscopic(int iMode, int iCameraLeft, int iCameraRight, int iBack, int iFront)
{
	if (iMode <= 0)
		return;
	if (iBack < 1 || iFront < 1)
	{
		std::cerr << "DarkGameKit: dbSetCamerasToStereoscopic: illegal image number\n";
		return;
	}
	DGKCamera* left = CameraOrError(iCameraLeft);
	if (left == nullptr)
		return;
	DGKCamera* right = left;
	if (iMode != 3 && (right = CameraOrError(iCameraRight)) == nullptr)
		return;
	if (left->targetFbo == 0 || right->targetFbo == 0)
	{
		std::cerr << "DarkGameKit: dbSetCamerasToStereoscopic: the cameras must render into images\n";
		return;
	}
	EndDraw();
	if (!stereoHooked)
	{
		stereoHooked = true;
		Register3DShutdownHook([] {
			ReleaseStereoTargets();
			if (stereoShader.id != 0)
				UnloadShader(stereoShader);
			stereoShader = {};
			stereo = {};
		});
	}
	ReleaseStereoTargets();
	stereo = {};
	int width = right->targetWidth, height = right->targetHeight;
	if (!MakeStereoTarget(iBack, width, height, stereo.backFbo, stereo.backTexture) ||
		!MakeStereoTarget(iFront, width, height, stereo.frontFbo, stereo.frontTexture))
	{
		ReleaseStereoTargets();
		return;
	}
	stereo.mode = iMode;
	stereo.left = iCameraLeft;
	stereo.right = iMode == 3 ? iCameraLeft : iCameraRight;
	stereo.back = iBack;
	stereo.front = iFront;
}

// Bit 1: locked objects keep camera 0's field of view (otherwise DBPro draws them with its
// default field of view)
void dbSetCameraSwitchBank(int iID, int iBank)
{
	if (DGKCamera* camera = CameraOrError(iID))
		camera->switchBank = (unsigned int)iBank;
}

void dbClearCameraView(int iID, unsigned int dwColorValue)
{
	if (DGKCamera* camera = CameraOrError(iID))
	{
		camera->clearPending = true;
		camera->clearColor = DGKColor(dwColorValue | 0xFF000000u);
	}
}
void dbClearCameraView(unsigned int dwColorValue) { dbClearCameraView(currentCamera, dwColorValue); }

// ---------------------------------------------------------------------------
// backdrop (camera 0's backdrop is the screen backdrop)
// ---------------------------------------------------------------------------
void dbBackdropOn(int iID)
{
	if (iID == 0)
		backdropOn = true;
	else if (DGKCamera* camera = CameraOrError(iID))
		camera->backdrop = true;
}
void dbBackdropOn(void) { dbBackdropOn(currentCamera); }

void dbBackdropOff(int iID)
{
	autoBackdropPending = false;
	if (iID == 0)
		backdropOn = false;
	else if (DGKCamera* camera = CameraOrError(iID))
		camera->backdrop = false;
}
void dbBackdropOff(void) { dbBackdropOff(currentCamera); }

void dbColorBackdrop(int iID, unsigned int dwColor)
{
	Color color = DGKColor(dwColor);
	color.a = 255;
	if (iID == 0)
	{
		backdropColor = color;
		backdropOn = true;
	}
	else if (DGKCamera* camera = CameraOrError(iID))
	{
		camera->backdropColor = color;
		camera->backdrop = true;
	}
}
void dbColorBackdrop(unsigned int dwColor) { dbColorBackdrop(currentCamera, dwColor); }

void dbTextureBackdrop(int iID, int iImage)
{
	if (DGKCamera* camera = CameraOrError(iID))
	{
		camera->backdropImage = iImage;
		dbBackdropOn(iID);
	}
}
void dbTextureBackdrop(int iImage) { dbTextureBackdrop(currentCamera, iImage); }

void dbScrollBackdrop(int iID, int iU, int iV)
{
	if (DGKCamera* camera = CameraOrError(iID))
	{
		camera->backdropScrollU = (float)iU;
		camera->backdropScrollV = (float)iV;
	}
}
void dbScrollBackdrop(int iU, int iV) { dbScrollBackdrop(currentCamera, iU, iV); }

// ---------------------------------------------------------------------------
// expressions
// ---------------------------------------------------------------------------
static const DGKCamera* CameraForQuery(int iID)
{
	return CameraOrError(iID);
}

float dbCameraPositionX(int iID) { const DGKCamera* c = CameraForQuery(iID); return c ? c->position.x : 0.0f; }
float dbCameraPositionY(int iID) { const DGKCamera* c = CameraForQuery(iID); return c ? c->position.y : 0.0f; }
float dbCameraPositionZ(int iID) { const DGKCamera* c = CameraForQuery(iID); return c ? c->position.z : 0.0f; }
float dbCameraAngleX(int iID) { const DGKCamera* c = CameraForQuery(iID); return c ? c->angle.x : 0.0f; }
float dbCameraAngleY(int iID) { const DGKCamera* c = CameraForQuery(iID); return c ? c->angle.y : 0.0f; }
float dbCameraAngleZ(int iID) { const DGKCamera* c = CameraForQuery(iID); return c ? c->angle.z : 0.0f; }
float dbCameraLookX(int iID) { const DGKCamera* c = CameraForQuery(iID); return c ? c->look.x : 0.0f; }
float dbCameraLookY(int iID) { const DGKCamera* c = CameraForQuery(iID); return c ? c->look.y : 0.0f; }
float dbCameraLookZ(int iID) { const DGKCamera* c = CameraForQuery(iID); return c ? c->look.z : 0.0f; }
float dbCameraPositionX(void) { return dbCameraPositionX(currentCamera); }
float dbCameraPositionY(void) { return dbCameraPositionY(currentCamera); }
float dbCameraPositionZ(void) { return dbCameraPositionZ(currentCamera); }
float dbCameraAngleX(void) { return dbCameraAngleX(currentCamera); }
float dbCameraAngleY(void) { return dbCameraAngleY(currentCamera); }
float dbCameraAngleZ(void) { return dbCameraAngleZ(currentCamera); }

void dbSetVector3ToCameraPosition(int iVector, int iID)
{
	if (const DGKCamera* c = CameraForQuery(iID))
		SetVector3(iVector, c->position);
}

void dbSetVector3ToCameraRotation(int iVector, int iID)
{
	if (const DGKCamera* c = CameraForQuery(iID))
		SetVector3(iVector, c->angle);
}
