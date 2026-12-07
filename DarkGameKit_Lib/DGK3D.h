#pragma once
// Internal 3D state shared between the 3D modules (objects, cameras, lights, matrices,
// terrain, particles). Not part of the public DarkGDK-style API.
//
// Coordinates follow DarkBASIC Pro / Direct3D: left-handed, row vectors (v * M), angles in
// degrees. raymath's MatrixMultiply, MatrixRotateX/Y/Z, MatrixTranslate, MatrixScale and
// QuaternionToMatrix produce exactly the D3DX matrices when a raylib Matrix field mK is
// read as the Direct3D element [K / 4][K % 4] (so _41/_42/_43, the translation, are m12/m13/m14).

#include "DGKGlobals.h"

#include <raymath.h>

#include <algorithm>
#include <array>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

// ---------------------------------------------------------------------------
// math helpers (Direct3D conventions)
// ---------------------------------------------------------------------------
inline Matrix MatRotX(float degrees) { return MatrixRotateX(degrees * DEG2RAD); }
inline Matrix MatRotY(float degrees) { return MatrixRotateY(degrees * DEG2RAD); }
inline Matrix MatRotZ(float degrees) { return MatrixRotateZ(degrees * DEG2RAD); }
inline Matrix MatMul(const Matrix& a, const Matrix& b) { return MatrixMultiply(a, b); } // a then b

inline Vector3 TransformCoord(Vector3 v, const Matrix& m)
{
	float x = v.x * m.m0 + v.y * m.m4 + v.z * m.m8 + m.m12;
	float y = v.x * m.m1 + v.y * m.m5 + v.z * m.m9 + m.m13;
	float z = v.x * m.m2 + v.y * m.m6 + v.z * m.m10 + m.m14;
	float w = v.x * m.m3 + v.y * m.m7 + v.z * m.m11 + m.m15;
	if (w != 0.0f && w != 1.0f)
		return { x / w, y / w, z / w };
	return { x, y, z };
}

inline Vector3 TransformNormal(Vector3 v, const Matrix& m)
{
	return { v.x * m.m0 + v.y * m.m4 + v.z * m.m8,
	         v.x * m.m1 + v.y * m.m5 + v.z * m.m9,
	         v.x * m.m2 + v.y * m.m6 + v.z * m.m10 };
}

inline Vector3 MatrixTranslation(const Matrix& m) { return { m.m12, m.m13, m.m14 }; }

// D3DXMATRIX memory (_11, _12, ... _44) <-> raylib Matrix
Matrix MatrixFromD3D(const float* f);
void MatrixToD3D(const Matrix& m, float* f);

float WrapAngle(float degrees);                                         // 0 <= result < 360
void AnglesFromMatrix(const Matrix& m, Vector3& angles);               // DBPro's euler extraction
void AngleFromPoint(Vector3 from, Vector3 to, Vector3& angles);         // DBPro's point-at angles
Matrix EulerRotation(Vector3 degrees, int order);                       // 0 XYZ, 1 ZYX, 2 ZXY
Matrix PerspectiveFovLH(float fovYRadians, float aspect, float zn, float zf); // D3D clip space (z 0..1)
Matrix ToGLProjection(const Matrix& d3dProjection, bool flipY);         // remaps z to -1..1, optional y flip

// ---------------------------------------------------------------------------
// meshes
// ---------------------------------------------------------------------------
struct DGKMaterial
{
	Vector4 diffuse = { 1, 1, 1, 1 };
	Vector4 ambient = { 1, 1, 1, 1 };
	Vector4 specular = { 0, 0, 0, 0 };
	Vector4 emissive = { 0, 0, 0, 0 };
	float power = 0.0f;
};

enum DGKStageBlend           // Direct3D 9 texture stage operations (D3DTOP_*)
{
	STAGE_SELECTARG1 = 2,    // texture only
	STAGE_SELECTARG2 = 3,    // previous stage only
	STAGE_MODULATE = 4,
	STAGE_MODULATE2X = 5,
	STAGE_MODULATE4X = 6,
	STAGE_ADD = 7,
	STAGE_ADDSIGNED = 8,
	STAGE_ADDSIGNED2X = 9,
	STAGE_SUBTRACT = 10,
	STAGE_ADDSMOOTH = 11,
	STAGE_BLENDTEXTUREALPHA = 13,
};

struct DGKTextureStage
{
	int image = 0;           // DarkGDK image number, 0 for none
	std::string name;        // file name from the model (loaded into the model texture cache)
	unsigned int modelTexture = 0; // texture id of a model texture (not owned)
	int modelWidth = 0, modelHeight = 0;
	int blend = STAGE_MODULATE;
	int uvSet = 0;           // 0 first texture coordinates, 1 second set
	int addressMode = 0;     // D3DTADDRESS: 0/1 wrap, 2 mirror, 3 clamp, 4 border, 5 mirror once
	int filter = 1;          // 0 point, 1+ linear
	bool mipmaps = true;
	int texGen = 0;          // DBPro texture coordinate generation: 1 sphere map, 2 reflection (cube map)
	bool cube = false;       // samples the cube map built from cubeFaces (dbSetCubeMappingOn)
	std::array<int, 6> cubeFaces = {}; // images of the +X, -X, +Y, -Y, +Z, -Z faces

	bool HasTexture() const { return image != 0 || modelTexture != 0 || cube; }
};

enum DGKShade                // the shading modes DBPro draws with its built-in effects
{
	SHADE_NONE = 0,
	SHADE_CARTOON = 1,       // cartoon.fx: light and edge ramps
	SHADE_RAINBOW = 2,       // rainbow.fx: view dependent colour ramp
	SHADE_BUMP = 3,          // bump.fx: tangent space normal map
};

constexpr int DGK_MAX_STAGES = 4;

// DBPro's texture coordinate modes (dwTexCoordMode) -> the UV set a stage samples:
// 0 the set matching the stage, 3 the first set, 10 + n set n. Sphere (1) and cube (2)
// mapping generate their coordinates (DGKTextureStage::texGen); the set is then unused.
// Meshes keep two sets; a missing second set reads the first.
inline int UVSetForMode(int stage, int texCoordMode, bool hasUV2)
{
	int set = stage;
	if (texCoordMode == 3)
		set = 0;
	else if (texCoordMode >= 10 && texCoordMode <= 17)
		set = texCoordMode - 10;
	return set == 1 && hasUV2 ? 1 : 0;
}

struct DGKSubset             // a range of the index list with its own material and texture (multi-material meshes)
{
	int indexStart = 0;
	int indexCount = 0;
	DGKMaterial material;
	DGKTextureStage texture;
};

struct DGKBone
{
	std::string name;
	int frame = -1;          // frame index in the owning object, resolved after loading
	Matrix offset = MatrixIdentity();
	std::vector<unsigned int> vertices;
	std::vector<float> weights;
};

struct DGKMesh
{
	std::vector<Vector3> pos;
	std::vector<Vector3> normal;
	std::vector<Vector2> uv;
	std::vector<Vector2> uv2;
	std::vector<Color> color;    // vertex diffuse
	bool hasColor = false;
	bool hasUV2 = false;
	std::vector<unsigned int> indices; // triangle list

	// bones (skinned meshes keep the bind pose in basePos / baseNormal)
	std::vector<DGKBone> bones;
	std::vector<Vector3> basePos;
	std::vector<Vector3> baseNormal;

	// materials and textures
	DGKMaterial material;
	bool usesMaterial = false;   // false: lit with a white material, or the vertex colours if present
	std::vector<DGKSubset> subsets;
	std::array<DGKTextureStage, DGK_MAX_STAGES> stages;

	// render states (DBPro keeps them per mesh)
	bool visible = true;
	bool wireframe = false;
	bool light = true;
	bool cull = true;
	bool fog = true;
	bool ambient = true;
	bool transparency = false;
	int alphaTest = 0;           // 0 = greater than zero when transparent, else the reference value (0..255)
	bool ghost = false;
	int ghostMode = 0;
	bool zread = true;
	bool zwrite = true;
	float alphaFactor = 1.0f;    // dbFadeObject / dbSetAlphaMappingOn
	int effect = 0;              // dbSetObjectEffect
	int shade = SHADE_NONE;      // dbSetCartoonShadingOn, dbSetRainbowShadingOn, dbSetBumpMappingOn

	// bounds in mesh space
	Vector3 boundMin = { 0, 0, 0 };
	Vector3 boundMax = { 0, 0, 0 };
	Vector3 center = { 0, 0, 0 };
	float radius = 0.0f;

	// GPU copy
	unsigned int vao = 0, vbo = 0, ebo = 0;
	int gpuCount = 0;            // indices (indexed) or vertices (expanded) to draw
	bool gpuIndexed = false;
	bool gpuDirty = true;        // vertex data changed
	bool gpuTangents = false;    // the GPU copy holds tangents and binormals

	bool WantsTangents() const { return effect != 0 || shade == SHADE_BUMP; }

	~DGKMesh();
	void CalculateBounds();
	void Upload();               // (re)creates the GPU buffers when dirty
	void ReleaseGPU();
	void GenerateNormals();
	int TriangleCount() const { return (int)indices.size() / 3; }
};
using DGKMeshPtr = std::shared_ptr<DGKMesh>;

DGKMeshPtr CloneMesh(const DGKMesh& mesh);  // deep copy without GPU buffers

// ---------------------------------------------------------------------------
// objects
// ---------------------------------------------------------------------------
struct DGKFrame              // a limb
{
	std::string name;
	int parent = -1;
	std::vector<int> children;
	Matrix original = MatrixIdentity();   // transform from the model file
	Vector3 offset = { 0, 0, 0 };         // dbOffsetLimb / dbRotateLimb / dbScaleLimb
	Vector3 rotation = { 0, 0, 0 };
	Vector3 scale = { 1, 1, 1 };
	Matrix user = MatrixIdentity();
	Matrix transformed = MatrixIdentity();
	Matrix combined = MatrixIdentity();   // relative to the object
	DGKMeshPtr mesh;
	int animation = -1;                   // index into DGKObject::animations
	float limbFrame = -1.0f;              // dbSetObjectFrame per limb override, -1 none
	bool excluded = false;

	void UpdateUserMatrix();
};

struct DGKPositionKey { float time; Vector3 value; };
struct DGKRotationKey { float time; Quaternion value; };
struct DGKMatrixKey   { float time; Matrix value; };

struct DGKAnimation          // the keys of one frame
{
	std::string frameName;
	int frame = -1;
	bool linear = true;
	std::vector<DGKPositionKey> positionKeys;
	std::vector<DGKRotationKey> rotationKeys;
	std::vector<DGKPositionKey> scaleKeys;
	std::vector<DGKMatrixKey> matrixKeys;
};

struct DGKObject
{
	int id = 0;
	std::vector<DGKFrame> frames;          // frames[0] is the root, parents come before children
	std::vector<DGKAnimation> animations;
	float animationLength = 0.0f;
	std::string fileName;
	int instanceOf = 0;                    // dbInstanceObject: draws the meshes of another object

	// position
	Vector3 position = { 0, 0, 0 };
	Vector3 rotation = { 0, 0, 0 };
	Vector3 scale = { 1, 1, 1 };
	int rotationOrder = 0;
	bool freeFlight = false;
	Matrix freeFlightRotation = MatrixIdentity();
	Vector3 look = { 0, 0, 1 }, up = { 0, 1, 0 }, right = { 1, 0, 0 };
	bool applyPivot = false;
	Matrix pivot = MatrixIdentity();
	Matrix world = MatrixIdentity();
	int gluedTo = 0;
	int gluedLimb = 0;
	int glueMode = 0;
	bool customWorld = false;              // DBPro's bCustomWorldMatrix: physics sets the world matrix
	Matrix customWorldMatrix = MatrixIdentity();
	bool customBones = false;              // DBPro's bCustomBoneMatrix: physics sets the frame matrices (ragdolls)

	// animation
	bool playing = false;
	bool looping = false;
	float frame = 0.0f;
	float speed = 1.0f;
	float loopStart = 0.0f;
	float frameEnd = 0.0f;
	float totalFrames = 0.0f;
	float interpolation = 1.0f;            // dbSetObjectInterpolation (0..1)
	bool slerping = false;
	float slerpStart = 0.0f, slerpEnd = 0.0f, slerpTime = 0.0f;
	bool poseDirty = true;                 // frame matrices / skinning need updating

	// state
	bool visible = true;
	bool excluded = false;                 // dbExcludeObjectOn: skipped by drawing and collision
	unsigned int cameraMask = 0xFFFFFFFFu; // dbSetObjectMask: cameras that draw the object
	bool locked = false;                   // dbLockObjectOn: fixed to the camera
	bool noZDepth = false;                 // dbDisableObjectZDepth
	int transparencyMode = 0;
	float fov = 0.0f;                      // dbSetObjectFOV, 0 uses the camera's
	bool showBounds = false;
	bool castsShadow = false;              // dbSetShadowShadingOn (stencil shadow volume)
	bool hideShadow = false;
	float shadowRange = -1.0f;             // -1: DBPro's default extrusion
	bool reflective = false;               // dbSetReflectionShadingOn (stencil mirror)

	// bounds (object space, unscaled) and collision
	Vector3 boundMin = { 0, 0, 0 };
	Vector3 boundMax = { 0, 0, 0 };
	Vector3 center = { 0, 0, 0 };
	float radius = 0.0f;
	bool collisionOn = true;
	int collisionType = 0;                 // 0 spheres, 1 boxes, 2 polygons
	bool fixedBox = false;                 // dbMakeObjectCollisionBox
	Vector3 boxMin = { 0, 0, 0 }, boxMax = { 0, 0, 0 };
	bool rotatedBox = false;
	float collisionRadius = -1.0f;         // dbSetObjectRadius
	Vector3 lastPosition = { 0, 0, 0 };
	float autoCollisionRadius = 0.0f;      // dbAutomaticObjectCollision
	int autoCollisionResponse = 0;

	const DGKObject* Source() const;       // the object whose frames are drawn (itself unless an instance)
};

extern std::map<int, std::unique_ptr<DGKObject>> objectRef;
extern std::map<int, DGKMeshPtr> meshRef;   // dbLoadMesh / dbMakeMeshFromObject

DGKObject* FindObject(int iID);
DGKObject* ObjectOrError(int iID);          // logs a warning when missing
DGKObject* CreateObjectSlot(int iID, const char* kind); // replaces any existing object, adds a root frame
void FinishNewObject(DGKObject& object, float autoCamRadius); // bounds, default position, autocam
void DeleteObjectSlot(int iID);

void CalculateObjectWorld(DGKObject& object);
void RegenerateLookVectors(DGKObject& object);
void CheckRotationConversion(DGKObject& object, bool freeFlight);
void UpdateObjectPose(DGKObject& object);   // animation keys -> frame matrices -> skinning
void CalculateObjectBounds(DGKObject& object);
Matrix FrameWorld(const DGKObject& object, int frame); // limb matrix in world space
void UpdateAnimationCycle();                // advances playing animations (once per sync)
void ResolveBonesAndAnimations(DGKObject& object);

// model files
bool LoadModelFile(const std::string& fileName, DGKObject& object);  // .x .3ds .dbo .obj .gltf .glb .iqm .m3d
bool LoadXFile(const std::string& fileName, DGKObject& object);
// an .x file already in memory; modelDir is where its textures are looked for, fileName names it in messages
bool LoadXData(const std::vector<unsigned char>& data, const std::string& modelDir, const std::string& fileName, DGKObject& object);
bool Load3DSFile(const std::string& fileName, DGKObject& object); // through .x text, as DBPro's Conv3DS
bool LoadDBOFile(const std::string& fileName, DGKObject& object);
bool SaveDBOFile(const std::string& fileName, const DGKObject& object);
unsigned int LoadModelTexture(const std::string& modelDir, const std::string& name, int* width, int* height);
unsigned int StoreModelTexture(const std::string& key, const Image& image); // texture from pixels (embedded textures)
void ShutdownModelTextures();
void DetachImageFromMeshes(int iImage, const Image& pixels); // meshes keep this picture when the image number is reused
void DetachImageFromMatrices(int iImage, const std::function<unsigned int()>& texture, int width, int height); // DGKMatrix.cpp

// primitives (mesh space, DBPro layouts)
DGKMeshPtr MakeMeshBox(float w, float h, float d);
DGKMeshPtr MakeMeshSphere(float radius, int rings, int segments);
DGKMeshPtr MakeMeshCylinder(float size);
DGKMeshPtr MakeMeshCone(float size);
DGKMeshPtr MakeMeshPlain(float width, float height, bool alternative);
DGKMeshPtr MakeMeshTriangle(Vector3 a, Vector3 b, Vector3 c);

// ---------------------------------------------------------------------------
// cameras
// ---------------------------------------------------------------------------
struct DGKCamera
{
	int id = 0;
	Vector3 position = { 0, 0, 0 };
	Vector3 angle = { 0, 0, 0 };
	bool rotateXYZ = true;               // false: ZYX order
	bool freeFlight = false;
	Matrix freeFlightRotation = MatrixIdentity();
	Vector3 look = { 0, 0, 1 }, up = { 0, 1, 0 }, right = { 1, 0, 0 };
	Matrix view = MatrixIdentity();
	Matrix projection = MatrixIdentity(); // Direct3D style
	float fov = 61.9655f;                 // DBPro default: 180 / 2.905 degrees
	float aspect = 4.0f / 3.0f;
	float aspectOverride = 0.0f;
	float nearRange = 1.0f, farRange = 3000.0f;
	bool viewSet = false;                 // false: the view covers the whole screen (or target image)
	int viewLeft = 0, viewTop = 0, viewRight = 0, viewBottom = 0;
	bool backdrop = false;                // camera 0 uses the global backdropOn / backdropColor
	Color backdropColor = { 0, 128, 0, 255 };
	int backdropImage = 0;
	float backdropScrollU = 0.0f, backdropScrollV = 0.0f;
	bool clearPending = false;            // dbClearCameraView, applied when the camera renders next
	Color clearColor = BLACK;
	bool clipOn = false;
	Vector4 clipPlane = { 0, 0, 0, 0 };
	int image = 0;                        // dbSetCameraToImage: renders into this image's texture
	unsigned int targetFbo = 0;           // framebuffer around the image texture (the image owns the texture)
	unsigned int targetTexture = 0;
	int targetWidth = 0, targetHeight = 0;
	bool overrideMatrices = false;        // view/projection set from matrix4s
	unsigned int switchBank = 0;          // dbSetCameraSwitchBank
	Matrix overrideView = MatrixIdentity();
	Matrix overrideProjection = MatrixIdentity();
	bool manualSync = false;              // drawn by dbSyncCamera only (Dark Shader camera effects)

	void Update();                        // rebuilds look vectors and the view matrix
	void UpdateProjection();
};

extern std::map<int, DGKCamera> cameraRef;
extern int currentCamera;
extern bool autoCamOn;
extern bool autoBackdropPending;      // the first 3D object switches the backdrop on

DGKCamera& Camera0();
DGKCamera* FindCamera(int iID);
DGKCamera& CurrentCamera();
void EnsureCamera0();
void CameraViewport(const DGKCamera& camera, int& x, int& y, int& w, int& h); // in target pixels
void ReleaseCameraTarget(DGKCamera& camera);
extern unsigned int syncCameraMask;   // dbSyncMask
void NewObjectAutoCam(Vector3 center, float radius);
Matrix CameraView(const DGKCamera& camera);
Matrix CameraProjectionMatrix(const DGKCamera& camera); // D3D style
bool ProjectToScreen(const DGKCamera& camera, Vector3 world, float& sx, float& sy); // screen pixels
Ray ScreenRay(const DGKCamera& camera, float sx, float sy);

// ---------------------------------------------------------------------------
// lights and fog
// ---------------------------------------------------------------------------
struct DGKLight
{
	int id = 0;
	int type = 3;                         // 1 point, 2 spot, 3 directional (D3DLIGHTTYPE)
	bool enabled = true;
	Vector3 position = { 0, 0, 0 };
	Vector3 direction = { 0, 0, 1 };
	Vector3 rotation = { 0, 0, 0 };
	Color color = WHITE;
	Vector4 diffuse = { 1, 1, 1, 1 };
	Vector4 specular = { 1, 1, 1, 1 };
	float range = 1000.0f;
	float att0 = 1.0f, att1 = 0.0f, att2 = 0.0f;
	float theta = 0.0f, phi = 0.0f, falloff = 1.0f; // spot cone (radians)
};

extern std::map<int, DGKLight> lightRef;
extern int ambientPercent;
extern Color ambientColor;
extern bool fogOn;
extern bool normalizeNormals;  // D3DRS_NORMALIZENORMALS (dbSetNormalizationOn), off by default

// DBPro's stencil effects: one mode at a time, the last switched on (g_pGlob->dwStencilMode)
enum DGKStencilMode { STENCIL_NONE = 0, STENCIL_SHADOW = 1, STENCIL_REFLECTION = 2 };
extern int stencilMode;
extern int shadowLight;          // dbSetShadowPosition mode: the light shadows are cast from, -1 the fixed position
extern Vector3 shadowPosition;
void UpdateStencilMode();        // after an object lost its stencil effect
extern Color fogColor;
extern float fogStart, fogEnd;

void EnsureLight0();

// ---------------------------------------------------------------------------
// vectors (dbMakeVector3 ...), used by the "int iVector" overloads of other modules
// ---------------------------------------------------------------------------
bool Vector3Exists(int iVector);
Vector3 GetVector3(int iVector);
void SetVector3(int iVector, Vector3 value);
bool Vector4Exists(int iVector);
Vector4 GetVector4(int iVector);
bool Matrix4Exists(int iMatrix);
Matrix GetMatrix4(int iMatrix);

// ---------------------------------------------------------------------------
// rendering
// ---------------------------------------------------------------------------
struct DGKDrawItem           // anything the 3D renderer draws in the object passes
{
	const DGKMesh* mesh = nullptr;
	Matrix world = MatrixIdentity();
	bool transparent = false;
	bool noZ = false;
	bool locked = false;
	float distance = 0.0f;
	Color tint = WHITE;
	const DGKObject* object = nullptr; // the object the mesh belongs to (none for terrain, particles...)
};

using DGKRenderHook = std::function<void(const DGKCamera& camera, std::vector<DGKDrawItem>& items)>;
void Register3DRenderHook(DGKRenderHook hook);    // matrices, terrain and particles add their meshes here
void Register3DFrameHook(std::function<void()> hook); // called once per drawn frame, before the cameras
void Register3DShutdownHook(std::function<void()> hook); // called by Shutdown3D before the GL context closes
void ComposeStereo();                              // dbSetCamerasToStereoscopic, after the camera images are drawn
void Render3DTargets();                           // cameras that draw into images (before the screen is composed)
void Render3D(RenderTexture2D& backbuffer);       // the screen cameras, called by RenderFrame
void RenderCameraNow(int iCamera);                // draws a camera that renders into an image immediately
void RenderCameraInto(int iCamera, unsigned int fbo, int width, int height); // same, into another framebuffer
bool Has3DContent();
void Shutdown3D();
Texture2D ImageTexture3D(int iImage);             // texture for an image number (empty if none)
void RefreshImageTexture3D(int iImage);           // its pixels changed in place (not while drawing)
void Draw3DMesh(const DGKMesh& mesh, const Matrix& world, const DGKCamera& camera, bool flipY, Color tint);

// HLSL effects (DGK3DExtras), drawn through DGKEffectFX
struct FXEffect;
FXEffect* FindFXEffect(int iEffectID);            // null unless the effect exists and has a working technique
int GetMathsValue(int iID, float* out);           // vector (2-4) or matrix (16, Direct3D order) components

extern int polygonsDrawn;
extern int drawCalls;
