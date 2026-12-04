// Basic3D commands around the object system: device capabilities, statistics, the static
// universe (collision boxes), HLSL effects and the stencil shading modes. Direct3D assembly
// vertex and pixel shaders keep enough state for the "exist" queries and report "not
// implemented" once.
#include "DGKBasic3D.h"
#include "DGK3D.h"
#include "DGKBase.h"
#include "DGKEffectFX.h"
#include "DGKStencil.h"

#include <filesystem>
#include <fstream>
#include <iostream>
#include <algorithm>
#include <cmath>
#include <map>
#include <set>
#include <regex>
#include <sstream>
#include <string>
#include <vector>

namespace
{
	struct DGKEffect
	{
		std::string file;
		std::vector<std::string> textures;     // ResourceName of each texture, when default textures are used
		std::shared_ptr<FXEffect> fx;          // the parsed and translated effect
		bool Runs() const { return fx && fx->technique >= 0; }
	};
	std::map<int, DGKEffect> effectRef;
	int nextInternalEffect = 1 << 30;      // dbSetEffectOn makes effects of its own
	bool effectShutdownHooked = false;
	std::map<int, std::string> vertexShaderRef;
	std::map<int, std::string> pixelShaderRef;
	int mipmapMode = 1;

	template <typename Fn>
	void ForEachMesh(int iID, Fn fn)
	{
		DGKObject* object = ObjectOrError(iID);
		if (object == nullptr)
			return;
		for (DGKFrame& frame : object->frames)
			if (frame.mesh)
				fn(*frame.mesh);
	}
}

// ---------------------------------------------------------------------------
// capabilities (the OpenGL 3.3 renderer supports what DBPro asks for, except
// volume and cube maps and the Direct3D shader models)
// ---------------------------------------------------------------------------
int dbAlphaBlendingAvailable(void) { return 1; }
int dbFilteringAvailable(void) { return 1; }
int dbFogAvailable(void) { return 1; }
int dbGetDeviceType(void) { return 1; } // D3DDEVTYPE_HAL
int dbGetMaximumLights(void) { return 8; }
int dbGetMaximumTextureWidth(void) { return 8192; }
int dbGetMaximumTextureHeight(void) { return 8192; }
int dbGetMaximumVolumeExtent(void) { return 0; }
int dbGetMaximumVertexShaderConstants(void) { return 0; }
float dbGetMaximumPixelShaderValue(void) { return 0.0f; }
// effects compile as shader model 3 (with DGK_HLSL); the built-in shading effects need 1.1
#ifdef DGK_HLSL
float dbGetMaximumPixelShaderVersion(void) { return 3.0f; }
float dbGetMaximumVertexShaderVersion(void) { return 3.0f; }
#else
float dbGetMaximumPixelShaderVersion(void) { return 2.0f; }
float dbGetMaximumVertexShaderVersion(void) { return 1.1f; }
#endif

bool dbAlphaAvailable(void) { return true; }
bool dbAnistropicfilteringAvailable(void) { return true; }
bool dbAntiAliasAvailable(void) { return true; }
bool dbBlitSysToLocalAvailable(void) { return true; }
bool dbCalibrateGammaAvailable(void) { return false; }
bool dbClipAndScalePointsAvailable(void) { return true; }
bool dbClipTLVertsAvailable(void) { return true; }
bool dbColorPerspectiveAvailable(void) { return true; }
bool dbColorWriteEnableAvailable(void) { return true; }
bool dbCubeMapAvailable(void) { return true; }
bool dbCullCCWAvailable(void) { return true; }
bool dbCullCWAvailable(void) { return true; }
bool dbDitherAvailable(void) { return true; }
bool dbFogRangeAvailable(void) { return true; }
bool dbFogTableAvailable(void) { return true; }
bool dbFogVertexAvailable(void) { return true; }
bool dbFullScreenGammaAvailable(void) { return false; }
bool dbMipCubeMapAvailable(void) { return false; }
bool dbMipMapAvailable(void) { return true; }
bool dbMipMapLODBiasAvailable(void) { return true; }
bool dbMipMapVolumeAvailable(void) { return false; }
bool dbNonLocalVideoMemoryAvailable(void) { return true; }
bool dbNonPowTexturesAvailable(void) { return true; }
bool dbOnlySquareTexturesAvailable(void) { return false; }
bool dbPerspectiveTexturesAvailable(void) { return true; }
bool dbProjectedTexturesAvailable(void) { return false; }
bool dbRenderAfterFlipAvailable(void) { return false; }
bool dbRenderWindowedAvailable(void) { return true; }
bool dbSeparateTextureMemoriesAvailable(void) { return false; }
bool dbTLVertexSystemMemoryAvailable(void) { return true; }
bool dbTLVertexVideoMemoryAvailable(void) { return true; }
bool dbTNLAvailable(void) { return true; }
bool dbTextureSystemMemoryAvailable(void) { return false; }
bool dbTextureVideoMemoryAvailable(void) { return true; }
bool dbVolumeMapAvailable(void) { return false; }
bool dbWBufferAvailable(void) { return false; }
bool dbWFogAvailable(void) { return true; }
bool dbZBufferAvailable(void) { return true; }
bool dbZFogAvailable(void) { return true; }

void dbEnableTNL(void) {}        // obsolete in DBPro as well
void dbDisableTNL(void) {}
void dbFlushVideoMemory(void) {} // OpenGL manages video memory
void dbSetMipmapMode(int iMode) { mipmapMode = iMode; } // textures are always trilinear mipmapped

// statistic codes of DBPro's GetStatistic
int dbStatistic(int iCode)
{
	switch (iCode)
	{
	case 1: return polygonsDrawn;   // polygons drawn in the last frame
	case 2: return dgkgl::Available() ? 1 : 0; // stencil buffer available
	case 5: return drawCalls;       // draw calls in the last frame
	default: return 0;              // universe (static world) statistics
	}
}

// ---------------------------------------------------------------------------
// static universe: DarkGDK has no commands that add geometry to it (DBPro's MAKE STATIC
// OBJECT), so only the invisible collision boxes exist; attaching objects, occlusion and
// wireframe act on the universe in DBPro and do nothing without one. DBPro's box tests are
// in a library without source: the sliding adjustment below is reconstructed
// ---------------------------------------------------------------------------
namespace
{
	struct StaticBox { Vector3 min, max; };
	std::vector<StaticBox> staticBoxes;
	std::set<int> staticAttached;
	Vector3 staticCollision = { 0, 0, 0 };
	Vector3 staticSight = { 0, 0, 0 };
	bool staticOcclusion = false;
	bool staticWireframe = false;

	StaticBox MakeBox(float x1, float y1, float z1, float x2, float y2, float z2)
	{
		return { { std::min(x1, x2), std::min(y1, y2), std::min(z1, z2) }, { std::max(x1, x2), std::max(y1, y2), std::max(z1, z2) } };
	}

	bool Overlaps(const StaticBox& a, const StaticBox& b)
	{
		return a.min.x < b.max.x && a.max.x > b.min.x && a.min.y < b.max.y && a.max.y > b.min.y &&
		       a.min.z < b.max.z && a.max.z > b.min.z;
	}
}

void dbAttachObjectToStatic(int iID)
{
	if (ObjectOrError(iID))
		staticAttached.insert(iID);
}
void dbDetachObjectFromStatic(int iID) { staticAttached.erase(iID); }
void dbDeleteStaticObjects(void)
{
	staticBoxes.clear();
	staticAttached.clear();
}
void dbSaveStaticObjects(const char* pFilename) { (void)pFilename; } // the universe has no geometry to save
void dbEnableStaticOcclusion(void) { staticOcclusion = true; }
void dbDisableStaticOcclusion(void) { staticOcclusion = false; }
void dbSetStaticObjectsWireframeOn(void) { staticWireframe = true; }
void dbSetStaticObjectsWireframeOff(void) { staticWireframe = false; }

void dbMakeStaticCollisionBox(float fX1, float fY1, float fZ1, float fX2, float fY2, float fZ2)
{
	staticBoxes.push_back(MakeBox(fX1, fY1, fZ1, fX2, fY2, fZ2));
}

// A box moving from the old to the new bounds hits the collision boxes it overlaps at the new
// bounds. The adjustment (GET STATIC COLLISION X/Y/Z, to add to the new position) pushes it
// back out along the axes on which the old bounds were clear of the box, so movement along
// the other axes slides; a box that started inside is pushed out the shortest way.
int dbGetStaticCollisionHit(float fOldX1, float fOldY1, float fOldZ1, float fOldX2, float fOldY2, float fOldZ2,
	float fNX1, float fNY1, float fNZ1, float fNX2, float fNY2, float fNZ2)
{
	StaticBox old = MakeBox(fOldX1, fOldY1, fOldZ1, fOldX2, fOldY2, fOldZ2);
	StaticBox now = MakeBox(fNX1, fNY1, fNZ1, fNX2, fNY2, fNZ2);
	Vector3 adjust = { 0, 0, 0 };
	int hit = 0;
	for (const StaticBox& box : staticBoxes)
	{
		if (!Overlaps(now, box))
			continue;
		hit = 1;
		float push[3] = { 0, 0, 0 };
		bool clear[3] = { false, false, false };
		const float* oMin = &old.min.x; const float* oMax = &old.max.x;
		const float* nMin = &now.min.x; const float* nMax = &now.max.x;
		const float* bMin = &box.min.x; const float* bMax = &box.max.x;
		bool any = false;
		for (int a = 0; a < 3; a++)
		{
			if (oMax[a] <= bMin[a]) { push[a] = bMin[a] - nMax[a]; clear[a] = true; }
			else if (oMin[a] >= bMax[a]) { push[a] = bMax[a] - nMin[a]; clear[a] = true; }
			else
			{
				float down = bMin[a] - nMax[a], up = bMax[a] - nMin[a];
				push[a] = std::fabs(down) < std::fabs(up) ? down : up;
			}
			any = any || clear[a];
		}
		float delta[3] = { 0, 0, 0 };
		if (any)
		{
			for (int a = 0; a < 3; a++)
				if (clear[a])
					delta[a] = push[a];
		}
		else
		{
			int best = 0;
			for (int a = 1; a < 3; a++)
				if (std::fabs(push[a]) < std::fabs(push[best]))
					best = a;
			delta[best] = push[best];
		}
		float* nMinW = &now.min.x; float* nMaxW = &now.max.x; float* adj = &adjust.x;
		for (int a = 0; a < 3; a++)
		{
			nMinW[a] += delta[a];
			nMaxW[a] += delta[a];
			adj[a] += delta[a];
		}
	}
	staticCollision = adjust;
	return hit;
}
float dbGetStaticCollisionX(void) { return staticCollision.x; }
float dbGetStaticCollisionY(void) { return staticCollision.y; }
float dbGetStaticCollisionZ(void) { return staticCollision.z; }

// Steps a box of the given width from the start to the end, Accuracy units at a time; the
// first step that overlaps a collision box is the point of sight returned by X/Y/Z
int dbStaticLineOfSight(float fSx, float fSy, float fSz, float fDx, float fDy, float fDz, float fWidth, float fAccuracy)
{
	Vector3 start = { fSx, fSy, fSz }, end = { fDx, fDy, fDz };
	Vector3 d = { end.x - start.x, end.y - start.y, end.z - start.z };
	float length = std::sqrt(d.x * d.x + d.y * d.y + d.z * d.z);
	float step = fAccuracy > 0.0f ? fAccuracy : 1.0f;
	int steps = std::min(1000000, (int)std::ceil(length / step));
	float half = std::fabs(fWidth) * 0.5f;
	staticSight = end;
	for (int i = 0; i <= steps; i++)
	{
		float t = steps > 0 ? std::min(1.0f, (float)i / steps) : 1.0f;
		Vector3 p = { start.x + d.x * t, start.y + d.y * t, start.z + d.z * t };
		StaticBox probe = MakeBox(p.x - half, p.y - half, p.z - half, p.x + half, p.y + half, p.z + half);
		if (half == 0.0f)
			probe = { { p.x, p.y, p.z }, { p.x, p.y, p.z } };
		for (const StaticBox& box : staticBoxes)
		{
			bool inside = half == 0.0f
				? p.x >= box.min.x && p.x <= box.max.x && p.y >= box.min.y && p.y <= box.max.y && p.z >= box.min.z && p.z <= box.max.z
				: Overlaps(probe, box);
			if (inside)
			{
				staticSight = p;
				return 1;
			}
		}
	}
	return 0;
}
float dbStaticLineOfSightX(void) { return staticSight.x; }
float dbStaticLineOfSightY(void) { return staticSight.y; }
float dbStaticLineOfSightZ(void) { return staticSight.z; }

// ---------------------------------------------------------------------------
// HLSL effects (DGKEffectFX translates them to GLSL)
// ---------------------------------------------------------------------------
// The textures an effect names in its ResourceName annotations, in declaration order
// (used when the effect cannot run: DBPro loads them into the texture stages).
static std::vector<std::string> EffectDefaultTextures(const std::string& file)
{
	std::vector<std::string> names;
	std::ifstream in(file, std::ios::binary);
	if (!in)
		return names;
	std::stringstream buffer;
	buffer << in.rdbuf();
	std::string text = buffer.str();
	static const std::regex declaration(R"(\btexture\s+\w+[^;{]*?<([^>]*)>)", std::regex::icase);
	static const std::regex resource(R"re(ResourceName\s*=\s*"([^"]*)")re", std::regex::icase);
	for (auto it = std::sregex_iterator(text.begin(), text.end(), declaration); it != std::sregex_iterator(); ++it)
	{
		std::string annotations = (*it)[1];
		std::smatch name;
		names.push_back(std::regex_search(annotations, name, resource) ? name[1].str() : std::string());
	}
	return names;
}

FXEffect* FindFXEffect(int iEffectID)
{
	auto it = effectRef.find(iEffectID);
	return it != effectRef.end() && it->second.Runs() ? it->second.fx.get() : nullptr;
}

static void LoadEffectInto(int iEffectID, const char* pFilename, int iUseDefaultTextures)
{
	if (!effectShutdownHooked)
	{
		// the programs and render targets go while the GL context still exists
		Register3DShutdownHook([] {
			for (auto& [id, effect] : effectRef)
				if (effect.fx)
					UnloadFXEffect(*effect.fx);
			effectRef.clear();
		});
		effectShutdownHooked = true;
	}
	auto old = effectRef.find(iEffectID);
	if (old != effectRef.end() && old->second.fx)
		UnloadFXEffect(*old->second.fx);

	DGKEffect effect;
	effect.file = pFilename ? pFilename : "";
	effect.fx = LoadFXEffect(effect.file, iUseDefaultTextures != 0);
	if (!effect.fx)
		std::cerr << "DarkGameKit: cannot read effect " << effect.file << "\n";
	else if (!effect.Runs())
		std::cerr << "DarkGameKit: effect " << effect.file << " cannot run (" << effect.fx->error << "), drawn without it\n";
	if (iUseDefaultTextures && !effect.Runs())
		effect.textures = EffectDefaultTextures(effect.file);
	effectRef[iEffectID] = effect;
}

void dbLoadEffect(const char* pFilename, int iEffectID, int iUseDefaultTextures)
{
	LoadEffectInto(iEffectID, pFilename, iUseDefaultTextures);
}
void dbDeleteEffect(int iEffectID)
{
	auto it = effectRef.find(iEffectID);
	if (it == effectRef.end())
		return;
	if (it->second.fx)
		UnloadFXEffect(*it->second.fx);
	effectRef.erase(it);
	for (auto& entry : objectRef)
		for (DGKFrame& frame : entry.second->frames)
			if (frame.mesh && frame.mesh->effect == iEffectID)
				frame.mesh->effect = 0;
}
int dbEffectExist(int iEffectID) { return effectRef.count(iEffectID) ? 1 : 0; }
void dbSetObjectEffect(int iID, int iEffectID)
{
	auto it = effectRef.find(iEffectID);
	ForEachMesh(iID, [&](DGKMesh& m) {
		m.effect = iEffectID;
		m.shade = SHADE_NONE; // an effect replaces the built-in shading effects, as in DBPro
		if (it == effectRef.end() || it->second.Runs())
			return;
		// an effect that cannot run: its default textures go into the stages it declares them for
		std::string dir = std::filesystem::path(it->second.file).parent_path().string();
		for (size_t i = 0; i < it->second.textures.size() && i < 2; i++)
		{
			const std::string& name = it->second.textures[i];
			if (name.empty())
				continue;
			DGKTextureStage& stage = m.stages[i];
			stage.modelTexture = LoadModelTexture(dir, name, &stage.modelWidth, &stage.modelHeight);
			if (stage.modelTexture != 0)
			{
				stage.image = 0;
				stage.name = name;
				stage.blend = STAGE_MODULATE;
				stage.uvSet = 0;
			}
		}
	});
}
void dbSetLimbEffect(int iID, int iLimbID, int iEffectID)
{
	DGKObject* object = ObjectOrError(iID);
	if (object && iLimbID >= 0 && iLimbID < (int)object->frames.size() && object->frames[iLimbID].mesh)
	{
		object->frames[iLimbID].mesh->effect = iEffectID;
		object->frames[iLimbID].mesh->shade = SHADE_NONE;
	}
}
void dbSetEffectOn(int iID, const char* pFilename, int iUseDefaultTextures)
{
	int id = nextInternalEffect++;
	LoadEffectInto(id, pFilename, iUseDefaultTextures);
	dbSetObjectEffect(iID, id);
}

static void SetConstant(int iEffectID, const char* pConstantName, const float* values, int count)
{
	auto it = effectRef.find(iEffectID);
	if (it == effectRef.end() || !it->second.fx || pConstantName == nullptr)
		return;
	SetFXValue(*it->second.fx, pConstantName, values, count);
}
void dbSetEffectConstantBoolean(int iEffectID, const char* pConstantName, int iValue)
{
	float v = iValue ? 1.0f : 0.0f;
	SetConstant(iEffectID, pConstantName, &v, 1);
}
void dbSetEffectConstantInteger(int iEffectID, const char* pConstantName, int iValue)
{
	float v = (float)iValue;
	SetConstant(iEffectID, pConstantName, &v, 1);
}
void dbSetEffectConstantFloat(int iEffectID, const char* pConstantName, float fValue)
{
	SetConstant(iEffectID, pConstantName, &fValue, 1);
}
void dbSetEffectConstantVector(int iEffectID, const char* pConstantName, int iValue)
{
	float v[16] = {};
	int count = GetMathsValue(iValue, v);
	if (count > 0 && count <= 4)
		SetConstant(iEffectID, pConstantName, v, 4); // D3DX SetVector always writes four components
}
void dbSetEffectConstantMatrix(int iEffectID, const char* pConstantName, int iValue)
{
	float m[16] = {};
	if (GetMathsValue(iValue, m) == 16)
		SetConstant(iEffectID, pConstantName, m, 16);
}
void dbSetEffectTechnique(int iEffectID, const char* pTechniqueName)
{
	auto it = effectRef.find(iEffectID);
	if (it != effectRef.end() && it->second.fx && pTechniqueName)
		SetFXTechnique(*it->second.fx, pTechniqueName);
}
void dbSetEffectTranspose(int iEffectID, int iTransposeFlag)
{
	auto it = effectRef.find(iEffectID);
	if (it != effectRef.end() && it->second.fx)
		it->second.fx->transpose = iTransposeFlag != 0;
}
void dbPerformChecklistForEffectValues(int iEffectID)
{
	checklist.clear();
	auto it = effectRef.find(iEffectID);
	if (it == effectRef.end() || !it->second.fx)
		return;
	for (const FXParam& p : it->second.fx->params)
	{
		if (p.kind != FXKind::Numeric || p.isStatic)
			continue;
		DGKChecklistItem item;
		item.text = p.name;
		item.a = p.autoValue != FXAuto::None ? 1 : 0; // 1: the engine fills it in
		checklist.push_back(item);
	}
}
void dbPerformChecklistForEffectErrors(void) { checklist.clear(); }
void dbPerformChecklistForEffectErrors(int iEffectID)
{
	checklist.clear();
	auto it = effectRef.find(iEffectID);
	if (it == effectRef.end())
		return;
	std::string error = !it->second.fx ? "cannot read " + it->second.file : it->second.fx->error;
	if (!error.empty())
	{
		DGKChecklistItem item;
		item.text = error;
		checklist.push_back(item);
	}
}

// ---------------------------------------------------------------------------
// vertex and pixel shaders (Direct3D assembly)
// ---------------------------------------------------------------------------
void dbCreateVertexShaderFromFile(int iID, const char* szFile) { vertexShaderRef[iID] = szFile ? szFile : ""; DGK_NOT_IMPLEMENTED(); }
void dbDeleteVertexShader(int iShader) { vertexShaderRef.erase(iShader); }
bool dbVertexShaderExist(int iShader) { return vertexShaderRef.count(iShader) != 0; }
void dbSetVertexShaderOn(int iID, int iShader) { (void)iID; (void)iShader; DGK_NOT_IMPLEMENTED(); }
void dbSetVertexShaderOff(int iID) { (void)iID; }
void dbSetVertexShaderMatrix(int iID, unsigned int dwRegister, int iMatrix, unsigned int dwConstantCount) { (void)iID; (void)dwRegister; (void)iMatrix; (void)dwConstantCount; }
void dbSetVertexShaderVector(int iID, unsigned int dwRegister, int iVector, unsigned int dwConstantCount) { (void)iID; (void)dwRegister; (void)iVector; (void)dwConstantCount; }
void dbSetVertexShaderStream(int iID, int iStreamPos, int iData, int iDataType) { (void)iID; (void)iStreamPos; (void)iData; (void)iDataType; }
void dbSetVertexShaderStreamCount(int iID, int iCount) { (void)iID; (void)iCount; }
void dbCreatePixelShaderFromFile(int iID, const char* szFile) { pixelShaderRef[iID] = szFile ? szFile : ""; DGK_NOT_IMPLEMENTED(); }
void dbDeletePixelShader(int iShader) { pixelShaderRef.erase(iShader); }
bool dbPixelShaderExist(int iShader) { return pixelShaderRef.count(iShader) != 0; }
void dbSetPixelShaderOn(int iID, int iShader) { (void)iID; (void)iShader; DGK_NOT_IMPLEMENTED(); }
void dbSetPixelShaderOff(int iID) { (void)iID; }
void dbSetPixelShaderTexture(int iShader, int iSlot, int iTexture) { (void)iShader; (void)iSlot; (void)iTexture; }

// ---------------------------------------------------------------------------
// effect-based shading modes
// ---------------------------------------------------------------------------
// (bump, cartoon, rainbow, sphere and cube mapping are in DGKObjectLook.cpp)

// ---------------------------------------------------------------------------
// stencil effects (DBPro's SetReflectionOn / SetShadowOnEx / SetShadingOff); the renderer
// draws them in DGKRender3D.cpp
// ---------------------------------------------------------------------------
int stencilMode = STENCIL_NONE;
int shadowLight = 0;
Vector3 shadowPosition = { 0, 0, 0 };

void UpdateStencilMode()
{
	bool reflections = false, shadows = false;
	for (auto& [id, object] : objectRef)
	{
		reflections = reflections || object->reflective;
		shadows = shadows || object->castsShadow;
	}
	if ((stencilMode == STENCIL_REFLECTION && !reflections) || (stencilMode == STENCIL_SHADOW && !shadows))
		stencilMode = reflections ? STENCIL_REFLECTION : shadows ? STENCIL_SHADOW : STENCIL_NONE;
}

void dbSetReflectionShadingOn(int iID)
{
	DGKObject* object = ObjectOrError(iID);
	if (object == nullptr)
		return;
	object->castsShadow = false; // the object's previous stencil effect goes
	object->reflective = true;
	stencilMode = STENCIL_REFLECTION;
}

// The mesh number (another mesh casting the shadow) is not used: objects cast their own
// shadow. With or without the shader the volume is built on the CPU, as DBPro does without it.
void dbSetShadowShadingOn(int iID, int iMesh, int iRange, int iUseShader)
{
	(void)iMesh;
	DGKObject* object = ObjectOrError(iID);
	if (object == nullptr)
		return;
	if (object->castsShadow && object->hideShadow)
	{
		object->hideShadow = false;
		if (iUseShader == 1 && iRange != -1)
			object->shadowRange = (float)iRange;
		return;
	}
	object->reflective = false;
	object->castsShadow = true;
	object->hideShadow = false;
	object->shadowRange = iUseShader == 1 && iRange == -1 ? 1000.0f : (float)iRange;
	stencilMode = STENCIL_SHADOW;
}
void dbSetShadowShadingOn(int iID) { dbSetShadowShadingOn(iID, 0, -1, 0); }

void dbSetShadowShadingOff(int iID)
{
	DGKObject* object = ObjectOrError(iID);
	if (object == nullptr)
		return;
	object->castsShadow = false;
	object->reflective = false;
	UpdateStencilMode();
}

void dbSetShadowPosition(int iMode, float fX, float fY, float fZ)
{
	shadowLight = iMode;
	if (iMode == -1)
		shadowPosition = { fX, fY, fZ };
}
void dbSetTextureMD3(int iID, int iH0, int iH1, int iL0, int iL1, int iL2, int iU0)
{
	(void)iID; (void)iH0; (void)iH1; (void)iL0; (void)iL1; (void)iL2; (void)iU0;
	DGK_NOT_IMPLEMENTED();
}
