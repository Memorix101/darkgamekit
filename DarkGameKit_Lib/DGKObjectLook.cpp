// 3D objects: appearance (render states, materials, textures), limbs and vertex data.
#include "DGKBasic3D.h"
#include "DGK3D.h"
#include "DGKBase.h"

#include <cmath>
#include <map>
#include <tuple>
#include <iostream>

template <typename Fn>
static void ForEachMesh(int iID, Fn fn)
{
	DGKObject* object = ObjectOrError(iID);
	if (object == nullptr)
		return;
	for (DGKFrame& frame : object->frames)
		if (frame.mesh)
			fn(*frame.mesh);
}

static DGKFrame* Limb(int iID, int iLimbID)
{
	DGKObject* object = ObjectOrError(iID);
	if (object == nullptr)
		return nullptr;
	if (iLimbID < 0 || iLimbID >= (int)object->frames.size())
	{
		std::cerr << "DarkGameKit: limb " << iLimbID << " of object " << iID << " does not exist\n";
		return nullptr;
	}
	return &object->frames[iLimbID];
}

static Vector4 ColorVector(unsigned int dwRGB)
{
	Color c = DGKColor(dwRGB);
	return { c.r / 255.0f, c.g / 255.0f, c.b / 255.0f, c.a / 255.0f };
}

// ---------------------------------------------------------------------------
// visibility and render states
// ---------------------------------------------------------------------------
void dbShowObject(int iID) { if (DGKObject* o = ObjectOrError(iID)) o->visible = true; }
void dbHideObject(int iID) { if (DGKObject* o = ObjectOrError(iID)) o->visible = false; }
void dbExcludeObjectOn(int iID) { if (DGKObject* o = ObjectOrError(iID)) o->excluded = true; }
void dbExcludeObjectOff(int iID) { if (DGKObject* o = ObjectOrError(iID)) o->excluded = false; }
void dbSetObjectMask(int iID, int iMask) { if (DGKObject* o = ObjectOrError(iID)) o->cameraMask = (unsigned int)iMask; }

void dbSetObjectWireframe(int iID, bool bFlag) { ForEachMesh(iID, [&](DGKMesh& m) { m.wireframe = bFlag; }); }
void dbSetObjectCull(int iID, bool bCull) { ForEachMesh(iID, [&](DGKMesh& m) { m.cull = bCull; }); }
void dbSetObjectLight(int iID, bool bLight) { ForEachMesh(iID, [&](DGKMesh& m) { m.light = bLight; }); }
void dbSetObjectFog(int iID, bool bFog) { ForEachMesh(iID, [&](DGKMesh& m) { m.fog = bFog; }); }
void dbSetObjectAmbient(int iID, bool bAmbient) { ForEachMesh(iID, [&](DGKMesh& m) { m.ambient = bAmbient; }); }

void dbSetObjectFilter(int iID, int iFilter)
{
	ForEachMesh(iID, [&](DGKMesh& m) {
		for (DGKTextureStage& stage : m.stages)
			stage.filter = iFilter;
		for (DGKSubset& subset : m.subsets)
			subset.texture.filter = iFilter;
	});
}

void dbSetObjectTransparency(int iID, int iFlag)
{
	DGKObject* o = ObjectOrError(iID);
	if (o == nullptr)
		return;
	bool on = iFlag != 0 && iFlag != 7;
	o->transparencyMode = iFlag;
	ForEachMesh(iID, [&](DGKMesh& m) {
		m.transparency = on;
		m.alphaTest = (iFlag == 4 || iFlag == 6) ? 0xCF : 0;
	});
}

// The wireframe flag reads the other way round: 0 shows the wireframe, 1 the solid object
void dbSetObject(int iID, bool bWireframe, bool bTransparency, bool bCull)
{
	dbSetObjectWireframe(iID, !bWireframe);
	dbSetObjectTransparency(iID, bTransparency ? 1 : 0);
	dbSetObjectCull(iID, bCull);
}
void dbSetObject(int iID, bool bWireframe, bool bTransparency, bool bCull, int iFilter)
{
	dbSetObject(iID, bWireframe, bTransparency, bCull);
	dbSetObjectFilter(iID, iFilter);
}
void dbSetObject(int iID, bool bWireframe, bool bTransparency, bool bCull, int iFilter, bool bLight)
{
	dbSetObject(iID, bWireframe, bTransparency, bCull, iFilter);
	dbSetObjectLight(iID, bLight);
}
void dbSetObject(int iID, bool bWireframe, bool bTransparency, bool bCull, int iFilter, bool bLight, bool bFog)
{
	dbSetObject(iID, bWireframe, bTransparency, bCull, iFilter, bLight);
	dbSetObjectFog(iID, bFog);
}
void dbSetObject(int iID, bool bWireframe, bool bTransparency, bool bCull, int iFilter, bool bLight, bool bFog, bool bAmbient)
{
	dbSetObject(iID, bWireframe, bTransparency, bCull, iFilter, bLight, bFog);
	dbSetObjectAmbient(iID, bAmbient);
}

void dbGhostObjectOn(int iID, int iFlag)
{
	ForEachMesh(iID, [&](DGKMesh& m) {
		m.ghost = true;
		m.ghostMode = iFlag;
	});
}
void dbGhostObjectOn(int iID) { dbGhostObjectOn(iID, 0); }
void dbGhostObjectOff(int iID) { ForEachMesh(iID, [&](DGKMesh& m) { m.ghost = false; }); }

void dbEnableObjectZDepth(int iID) { if (DGKObject* o = ObjectOrError(iID)) o->noZDepth = false; }
void dbDisableObjectZDepth(int iID) { if (DGKObject* o = ObjectOrError(iID)) o->noZDepth = true; }
void dbEnableObjectZRead(int iID) { ForEachMesh(iID, [&](DGKMesh& m) { m.zread = true; }); }
void dbDisableObjectZRead(int iID) { ForEachMesh(iID, [&](DGKMesh& m) { m.zread = false; }); }
void dbEnableObjectZWrite(int iID) { ForEachMesh(iID, [&](DGKMesh& m) { m.zwrite = true; }); }
void dbDisableObjectZWrite(int iID) { ForEachMesh(iID, [&](DGKMesh& m) { m.zwrite = false; }); }
void dbEnableObjectZBias(int iID, float fSlopeScale, float fDepth) { (void)iID; (void)fSlopeScale; (void)fDepth; }
void dbDisableObjectZBias(int iID) { (void)iID; }

void dbSetObjectFOV(int iID, float fRadius) { if (DGKObject* o = ObjectOrError(iID)) o->fov = fRadius; }
void dbShowObjectBounds(int iID) { if (DGKObject* o = ObjectOrError(iID)) o->showBounds = true; }
void dbShowObjectBounds(int iID, int iBoxOnly) { (void)iBoxOnly; dbShowObjectBounds(iID); }
void dbHideObjectBounds(int iID) { if (DGKObject* o = ObjectOrError(iID)) o->showBounds = false; }
void dbConvertObjectFVF(int iID, unsigned int dwFVF) { (void)iID; (void)dwFVF; } // the vertex layout is always complete

// ---------------------------------------------------------------------------
// colour and material
// ---------------------------------------------------------------------------
static void ResetMaterial(DGKMaterial& material)
{
	material = DGKMaterial();
}

// DBPro's SetDiffuse: vertex colours become grey, otherwise the material is reset to the level
static void SetDiffuseLevel(DGKMesh& m, float level)
{
	if (m.hasColor)
	{
		unsigned char v = (unsigned char)std::clamp(level * 255.0f, 0.0f, 255.0f);
		for (Color& c : m.color)
			c = { v, v, v, v };
		m.gpuDirty = true;
		return;
	}
	m.usesMaterial = true;
	m.material.diffuse = { level, level, level, 1.0f };
	m.material.ambient = { level, level, level, 1.0f };
	m.material.specular = { 0, 0, 0, 0 };
	m.material.emissive = { 0, 0, 0, 0 };
}

static void SetBaseColor(DGKMesh& m, unsigned int dwRGB)
{
	for (DGKTextureStage& stage : m.stages)
		stage = DGKTextureStage();
	m.stages[0].blend = STAGE_SELECTARG2; // the lit colour only
	for (DGKSubset& subset : m.subsets)
	{
		subset.texture = DGKTextureStage();
		ResetMaterial(subset.material);
		subset.material.diffuse = ColorVector(dwRGB);
	}
	m.usesMaterial = true;
	ResetMaterial(m.material);
	m.material.diffuse = ColorVector(dwRGB);
}

void dbColorObject(int iID, unsigned int dwRGB)
{
	ForEachMesh(iID, [&](DGKMesh& m) {
		SetDiffuseLevel(m, 1.0f);
		SetBaseColor(m, dwRGB);
	});
}

void dbColorLimb(int iID, int iLimbID, unsigned int dwColor)
{
	DGKFrame* frame = Limb(iID, iLimbID);
	if (frame && frame->mesh)
		SetBaseColor(*frame->mesh, dwColor);
}

void dbFadeObject(int iID, float iPercentage)
{
	ForEachMesh(iID, [&](DGKMesh& m) { SetDiffuseLevel(m, iPercentage / 100.0f); });
}

void dbSetAlphaMappingOn(int iID, float fPercentage)
{
	ForEachMesh(iID, [&](DGKMesh& m) {
		m.alphaFactor = std::clamp(fPercentage / 100.0f, 0.0f, 1.0f);
		m.transparency = m.alphaFactor < 1.0f || m.transparency;
	});
}

template <typename Fn>
static void ForEachMaterial(int iID, Fn fn)
{
	ForEachMesh(iID, [&](DGKMesh& m) {
		m.usesMaterial = true;
		fn(m.material);
		for (DGKSubset& subset : m.subsets)
			fn(subset.material);
	});
}

void dbSetObjectDiffuse(int iID, unsigned int dwRGB) { ForEachMaterial(iID, [&](DGKMaterial& mat) { mat.diffuse = ColorVector(dwRGB); }); }
void dbSetObjectDiffuse(int iID, unsigned int dwRGB, int iMaterialOnly) { (void)iMaterialOnly; dbSetObjectDiffuse(iID, dwRGB); }
void dbSetObjectAmbience(int iID, unsigned int dwRGB) { ForEachMaterial(iID, [&](DGKMaterial& mat) { mat.ambient = ColorVector(dwRGB); }); }
void dbSetObjectSpecular(int iID, unsigned int dwRGB) { ForEachMaterial(iID, [&](DGKMaterial& mat) { mat.specular = ColorVector(dwRGB); }); }
void dbSetObjectSpecular(int iID, unsigned int dwRGB, float fPower)
{
	ForEachMaterial(iID, [&](DGKMaterial& mat) { mat.specular = ColorVector(dwRGB); mat.power = fPower; });
}
void dbSetObjectEmissive(int iID, unsigned int dwRGB) { ForEachMaterial(iID, [&](DGKMaterial& mat) { mat.emissive = ColorVector(dwRGB); }); }
void dbSetObjectSpecularPower(int iID, float fPower) { ForEachMaterial(iID, [&](DGKMaterial& mat) { mat.power = fPower; }); }

// ---------------------------------------------------------------------------
// textures
// ---------------------------------------------------------------------------
static void SetStageImage(DGKMesh& m, int iStage, int iImage)
{
	if (iStage < 0 || iStage >= DGK_MAX_STAGES)
		return;
	DGKTextureStage& stage = m.stages[iStage];
	stage.image = iImage;
	stage.modelTexture = 0;
	stage.name.clear();
	if (iStage == 0)
	{
		stage.blend = STAGE_MODULATE;
		// a texture replaces the per-subset textures of multi-material meshes
		for (DGKSubset& subset : m.subsets)
		{
			subset.texture.image = iImage;
			subset.texture.modelTexture = 0;
		}
	}
}

void dbTextureObject(int iID, int iStage, int iImage) { ForEachMesh(iID, [&](DGKMesh& m) { SetStageImage(m, iStage, iImage); }); }
// Without a stage DBPro first resets the base stage (ClearTextureSettings): the alpha
// override, any effect or shading mode and the stage's texture coordinate mode go;
// the other stages stay
void dbTextureObject(int iID, int iImage)
{
	ForEachMesh(iID, [&](DGKMesh& m) {
		m.alphaFactor = 1.0f;
		m.effect = 0;
		m.shade = SHADE_NONE;
		m.stages[0].texGen = 0;
		m.stages[0].cube = false;
		SetStageImage(m, 0, iImage);
	});
}

void dbTextureLimb(int iID, int iLimbID, int iStage, int iImageID)
{
	DGKFrame* frame = Limb(iID, iLimbID);
	if (frame && frame->mesh)
		SetStageImage(*frame->mesh, iStage, iImageID);
}
void dbTextureLimb(int iID, int iLimbID, int iImageID) { dbTextureLimb(iID, iLimbID, 0, iImageID); }

static void SetTextureMode(DGKMesh& m, int iStage, int iMode, int iMipGeneration)
{
	if (iStage < 0 || iStage >= DGK_MAX_STAGES)
		return;
	m.stages[iStage].addressMode = iMode;
	m.stages[iStage].mipmaps = iMipGeneration != 0 || iMipGeneration == -1;
	if (iStage == 0)
		for (DGKSubset& subset : m.subsets)
		{
			subset.texture.addressMode = iMode;
			subset.texture.mipmaps = m.stages[0].mipmaps;
		}
}

void dbSetObjectTexture(int iID, int iStage, int iMode, int iMipGeneration)
{
	ForEachMesh(iID, [&](DGKMesh& m) { SetTextureMode(m, iStage, iMode, iMipGeneration); });
}
void dbSetObjectTexture(int iID, int iMode, int iMipGeneration) { dbSetObjectTexture(iID, 0, iMode, iMipGeneration); }

static void ScaleUV(DGKMesh& m, int iStage, float fU, float fV, bool scroll)
{
	std::vector<Vector2>& uvs = (iStage == 1 && m.hasUV2) ? m.uv2 : m.uv;
	if (iStage > 1)
		return;
	for (Vector2& uv : uvs)
	{
		if (scroll)
			uv.x += fU, uv.y += fV;
		else
			uv.x *= fU, uv.y *= fV;
	}
	m.gpuDirty = true;
}

void dbScaleObjectTexture(int iID, int iStage, float fU, float fV) { ForEachMesh(iID, [&](DGKMesh& m) { ScaleUV(m, iStage, fU, fV, false); }); }
void dbScaleObjectTexture(int iID, float fU, float fV) { dbScaleObjectTexture(iID, 0, fU, fV); }
void dbScrollObjectTexture(int iID, float fU, float fV) { ForEachMesh(iID, [&](DGKMesh& m) { ScaleUV(m, 0, fU, fV, true); }); }

void dbScaleLimbTexture(int iID, int iLimbID, float fU, float fV)
{
	DGKFrame* frame = Limb(iID, iLimbID);
	if (frame && frame->mesh)
		ScaleUV(*frame->mesh, 0, fU, fV, false);
}

void dbScrollLimbTexture(int iID, int iLimbID, float fU, float fV)
{
	DGKFrame* frame = Limb(iID, iLimbID);
	if (frame && frame->mesh)
		ScaleUV(*frame->mesh, 0, fU, fV, true);
}

static void SetMultiTexture(DGKMesh& m, int iStage, int blend, int uvSet, int iImage, int texCoordMode = 0)
{
	if (iStage < 0 || iStage >= DGK_MAX_STAGES)
		return;
	DGKTextureStage& stage = m.stages[iStage];
	stage.image = iImage;
	stage.modelTexture = 0;
	stage.name.clear();
	stage.blend = blend;
	stage.uvSet = uvSet;
	stage.texGen = texCoordMode == 1 || texCoordMode == 2 ? texCoordMode : 0;
	stage.cube = false;
}

void dbSetLightMappingOn(int iID, int iImage)
{
	ForEachMesh(iID, [&](DGKMesh& m) { SetMultiTexture(m, 1, STAGE_MODULATE, m.hasUV2 ? 1 : 0, iImage); });
}

void dbSetDetailMappingOn(int iID, int iImage)
{
	ForEachMesh(iID, [&](DGKMesh& m) { SetMultiTexture(m, 1, STAGE_ADDSIGNED, m.hasUV2 ? 1 : 0, iImage); });
}

void dbSetBlendMappingOn(int iID, int iStage, int iImage, int iTexCoordMode, int iMode)
{
	ForEachMesh(iID, [&](DGKMesh& m) {
		SetMultiTexture(m, iStage, iMode, UVSetForMode(iStage, iTexCoordMode, m.hasUV2), iImage, iTexCoordMode);
	});
}
void dbSetBlendMappingOn(int iID, int iImage, int iMode) { dbSetBlendMappingOn(iID, 1, iImage, 3, iMode); }

// ---------------------------------------------------------------------------
// sphere and cube mapping (DBPro's SetSphereMap / SetCubeMap: stage 1, modulate)
// ---------------------------------------------------------------------------
void dbSetSphereMappingOn(int iID, int iSphereImage)
{
	ForEachMesh(iID, [&](DGKMesh& m) { SetMultiTexture(m, 1, STAGE_MODULATE, 0, iSphereImage, 1); });
}

void dbSetCubeMappingOn(int iID, int i1, int i2, int i3, int i4, int i5, int i6)
{
	ForEachMesh(iID, [&](DGKMesh& m) {
		SetMultiTexture(m, 1, STAGE_MODULATE, 0, 0, 2);
		m.stages[1].cube = true;
		m.stages[1].cubeFaces = { i1, i2, i3, i4, i5, i6 };
	});
}

// ---------------------------------------------------------------------------
// shading effects: DBPro draws these with bump.fx, cartoon.fx and rainbow.fx; the renderer
// reproduces those effects (DGKRender3D.cpp). Like an effect, each replaces the one before.
// ---------------------------------------------------------------------------
static void SetShade(DGKMesh& m, int shade)
{
	m.effect = 0;
	m.shade = shade;
	for (int s = 0; s < 2; s++)
	{
		m.stages[s].texGen = 0;
		m.stages[s].cube = false;
	}
}

void dbSetBumpMappingOn(int iID, int iBumpMap)
{
	ForEachMesh(iID, [&](DGKMesh& m) {
		SetShade(m, SHADE_BUMP);
		SetMultiTexture(m, 1, STAGE_MODULATE, 0, iBumpMap);
	});
}

void dbSetCartoonShadingOn(int iID, int iStandardImage, int iEdgeImage)
{
	ForEachMesh(iID, [&](DGKMesh& m) {
		SetShade(m, SHADE_CARTOON);
		SetStageImage(m, 0, iStandardImage);
		SetMultiTexture(m, 1, STAGE_MODULATE, 0, iEdgeImage);
	});
}

void dbSetRainbowShadingOn(int iID, int iStandardImage)
{
	ForEachMesh(iID, [&](DGKMesh& m) {
		SetShade(m, SHADE_RAINBOW);
		SetStageImage(m, 0, iStandardImage);
		SetMultiTexture(m, 1, STAGE_MODULATE, 0, iStandardImage);
	});
}

// ---------------------------------------------------------------------------
// normals
// ---------------------------------------------------------------------------
static void SmoothMesh(DGKMesh& m, float angleDegrees)
{
	// rebuilds the normals, averaging faces that meet at a shared position within the angle
	size_t count = m.pos.size();
	std::vector<Vector3> faceNormal(m.indices.size() / 3);
	for (size_t t = 0; t < faceNormal.size(); t++)
	{
		Vector3 a = m.pos[m.indices[t * 3]], b = m.pos[m.indices[t * 3 + 1]], c = m.pos[m.indices[t * 3 + 2]];
		faceNormal[t] = Vector3Normalize(Vector3CrossProduct(Vector3Subtract(b, a), Vector3Subtract(c, a)));
	}
	std::vector<std::vector<size_t>> facesOfVertex(count);
	for (size_t t = 0; t < faceNormal.size(); t++)
		for (int k = 0; k < 3; k++)
			facesOfVertex[m.indices[t * 3 + k]].push_back(t);
	std::map<std::tuple<float, float, float>, std::vector<size_t>> samePosition;
	for (size_t v = 0; v < count; v++)
		samePosition[{ m.pos[v].x, m.pos[v].y, m.pos[v].z }].push_back(v);
	float cosLimit = std::cos(angleDegrees * DEG2RAD);
	m.normal.assign(count, { 0, 1, 0 });
	for (size_t t = 0; t < faceNormal.size(); t++)
		for (int k = 0; k < 3; k++)
		{
			unsigned int v = m.indices[t * 3 + k];
			Vector3 sum = { 0, 0, 0 };
			for (size_t other : samePosition[{ m.pos[v].x, m.pos[v].y, m.pos[v].z }])
				for (size_t f : facesOfVertex[other])
					if (Vector3DotProduct(faceNormal[f], faceNormal[t]) >= cosLimit)
						sum = Vector3Add(sum, faceNormal[f]);
			m.normal[v] = Vector3Normalize(sum);
		}
	m.gpuDirty = true;
}

void dbSetObjectSmoothing(int iID, float fAngle) { ForEachMesh(iID, [&](DGKMesh& m) { SmoothMesh(m, fAngle); }); }
void dbSetObjectNormals(int iID) { ForEachMesh(iID, [&](DGKMesh& m) { m.GenerateNormals(); }); }

void dbSetLimbSmoothing(int iID, int iLimbID, float fPercentage)
{
	DGKFrame* frame = Limb(iID, iLimbID);
	if (frame && frame->mesh)
		SmoothMesh(*frame->mesh, fPercentage / 100.0f * 180.0f);
}

void dbSetLimbNormals(int iID, int iLimbID)
{
	DGKFrame* frame = Limb(iID, iLimbID);
	if (frame && frame->mesh)
		frame->mesh->GenerateNormals();
}

// ---------------------------------------------------------------------------
// limbs
// ---------------------------------------------------------------------------
int dbLimbExist(int iID, int iLimbID)
{
	DGKObject* o = FindObject(iID);
	return o && iLimbID >= 0 && iLimbID < (int)o->frames.size() ? 1 : 0;
}

static void LimbChanged(int iID)
{
	if (DGKObject* o = FindObject(iID))
	{
		o->poseDirty = true;
		UpdateObjectPose(*o);
	}
}

void dbOffsetLimb(int iID, int iLimbID, float fX, float fY, float fZ)
{
	if (DGKFrame* f = Limb(iID, iLimbID))
	{
		f->offset = { fX, fY, fZ };
		f->UpdateUserMatrix();
		LimbChanged(iID);
	}
}

void dbRotateLimb(int iID, int iLimbID, float fX, float fY, float fZ)
{
	if (DGKFrame* f = Limb(iID, iLimbID))
	{
		f->rotation = { fX, fY, fZ };
		f->UpdateUserMatrix();
		LimbChanged(iID);
	}
}

void dbScaleLimb(int iID, int iLimbID, float fX, float fY, float fZ)
{
	if (DGKFrame* f = Limb(iID, iLimbID))
	{
		f->scale = { fX / 100.0f, fY / 100.0f, fZ / 100.0f };
		f->UpdateUserMatrix();
		LimbChanged(iID);
	}
}

void dbOffsetLimb(int iID, int iLimbID, float fX, float fY, float fZ, int iBoundFlag)
{
	dbOffsetLimb(iID, iLimbID, fX, fY, fZ);
	if (iBoundFlag != 0)
		if (DGKObject* o = FindObject(iID))
			CalculateObjectBounds(*o);
}

void dbRotateLimb(int iID, int iLimbID, float fX, float fY, float fZ, int iBoundFlag)
{
	dbRotateLimb(iID, iLimbID, fX, fY, fZ);
	if (iBoundFlag != 0)
		if (DGKObject* o = FindObject(iID))
			CalculateObjectBounds(*o);
}

void dbScaleLimb(int iID, int iLimbID, float fX, float fY, float fZ, int iBoundFlag)
{
	dbScaleLimb(iID, iLimbID, fX, fY, fZ);
	if (iBoundFlag != 0)
		if (DGKObject* o = FindObject(iID))
			CalculateObjectBounds(*o);
}

void dbHideLimb(int iID, int iLimbID)
{
	if (DGKFrame* f = Limb(iID, iLimbID))
		if (f->mesh)
			f->mesh->visible = false;
}

void dbShowLimb(int iID, int iLimbID)
{
	if (DGKFrame* f = Limb(iID, iLimbID))
		if (f->mesh)
			f->mesh->visible = true;
}

void dbExcludeLimbOn(int iID, int iLimbID) { if (DGKFrame* f = Limb(iID, iLimbID)) f->excluded = true; }
void dbExcludeLimbOff(int iID, int iLimbID) { if (DGKFrame* f = Limb(iID, iLimbID)) f->excluded = false; }

int dbLimbVisible(int iID, int iLimbID)
{
	DGKFrame* f = Limb(iID, iLimbID);
	return f && f->mesh && f->mesh->visible ? 1 : 0;
}

float dbLimbOffsetX(int iID, int iLimbID) { DGKFrame* f = Limb(iID, iLimbID); return f ? f->offset.x : 0.0f; }
float dbLimbOffsetY(int iID, int iLimbID) { DGKFrame* f = Limb(iID, iLimbID); return f ? f->offset.y : 0.0f; }
float dbLimbOffsetZ(int iID, int iLimbID) { DGKFrame* f = Limb(iID, iLimbID); return f ? f->offset.z : 0.0f; }
float dbLimbAngleX(int iID, int iLimbID) { DGKFrame* f = Limb(iID, iLimbID); return f ? f->rotation.x : 0.0f; }
float dbLimbAngleY(int iID, int iLimbID) { DGKFrame* f = Limb(iID, iLimbID); return f ? f->rotation.y : 0.0f; }
float dbLimbAngleZ(int iID, int iLimbID) { DGKFrame* f = Limb(iID, iLimbID); return f ? f->rotation.z : 0.0f; }
float dbLimbScaleX(int iID, int iLimbID) { DGKFrame* f = Limb(iID, iLimbID); return f ? f->scale.x * 100.0f : 0.0f; }
float dbLimbScaleY(int iID, int iLimbID) { DGKFrame* f = Limb(iID, iLimbID); return f ? f->scale.y * 100.0f : 0.0f; }
float dbLimbScaleZ(int iID, int iLimbID) { DGKFrame* f = Limb(iID, iLimbID); return f ? f->scale.z * 100.0f : 0.0f; }

static Matrix LimbWorld(int iID, int iLimbID)
{
	DGKObject* o = FindObject(iID);
	if (!o)
		return MatrixIdentity();
	if (o->poseDirty)
		UpdateObjectPose(*o);
	CalculateObjectWorld(*o);
	return FrameWorld(*o, iLimbID);
}

float dbLimbPositionX(int iID, int iLimbID) { return Limb(iID, iLimbID) ? LimbWorld(iID, iLimbID).m12 : 0.0f; }
float dbLimbPositionY(int iID, int iLimbID) { return Limb(iID, iLimbID) ? LimbWorld(iID, iLimbID).m13 : 0.0f; }
float dbLimbPositionZ(int iID, int iLimbID) { return Limb(iID, iLimbID) ? LimbWorld(iID, iLimbID).m14 : 0.0f; }

static Vector3 LimbDirection(int iID, int iLimbID)
{
	if (!Limb(iID, iLimbID))
		return { 0, 0, 0 };
	Matrix m = LimbWorld(iID, iLimbID);
	Vector3 x = Vector3Normalize({ m.m0, m.m1, m.m2 });
	Vector3 y = Vector3Normalize({ m.m4, m.m5, m.m6 });
	Vector3 z = Vector3Normalize({ m.m8, m.m9, m.m10 });
	float f[16] = { x.x, x.y, x.z, 0, y.x, y.y, y.z, 0, z.x, z.y, z.z, 0, 0, 0, 0, 1 };
	Vector3 angles;
	AnglesFromMatrix(MatrixFromD3D(f), angles);
	return angles;
}

float dbLimbDirectionX(int iID, int iLimbID) { return LimbDirection(iID, iLimbID).x; }
float dbLimbDirectionY(int iID, int iLimbID) { return LimbDirection(iID, iLimbID).y; }
float dbLimbDirectionZ(int iID, int iLimbID) { return LimbDirection(iID, iLimbID).z; }

char* dbLimbName(int iID, int iLimbID)
{
	DGKFrame* f = Limb(iID, iLimbID);
	return DGKReturnString(f ? f->name : "");
}

int dbLimbTexture(int iID, int iLimbID)
{
	DGKFrame* f = Limb(iID, iLimbID);
	return f && f->mesh ? f->mesh->stages[0].image : 0;
}

char* dbLimbTextureName(int iID, int iLimbID)
{
	DGKFrame* f = Limb(iID, iLimbID);
	std::string name;
	if (f && f->mesh)
	{
		name = f->mesh->stages[0].name;
		if (name.empty() && !f->mesh->subsets.empty())
			name = f->mesh->subsets[0].texture.name;
	}
	return DGKReturnString(name);
}

int dbCheckLimbLink(int iID, int iLimbID)
{
	DGKFrame* f = Limb(iID, iLimbID);
	return f && f->parent >= 0 ? 1 : 0;
}

void dbLinkLimb(int iID, int iParentID, int iLimbID)
{
	DGKObject* o = ObjectOrError(iID);
	if (!o || iLimbID <= 0 || iLimbID >= (int)o->frames.size() || iParentID < 0 || iParentID >= (int)o->frames.size() || iParentID == iLimbID)
		return;
	DGKFrame& limb = o->frames[iLimbID];
	if (limb.parent >= 0)
	{
		auto& siblings = o->frames[limb.parent].children;
		siblings.erase(std::remove(siblings.begin(), siblings.end(), iLimbID), siblings.end());
	}
	limb.parent = iParentID;
	o->frames[iParentID].children.push_back(iLimbID);
	// parents must come before children for the pose pass
	if (iParentID > iLimbID)
	{
		std::cerr << "DarkGameKit: dbLinkLimb: limb " << iLimbID << " is linked to a later limb; link order is kept as created\n";
	}
	LimbChanged(iID);
}

void dbAddLimb(int iID, int iLimbID, int iMeshID)
{
	DGKObject* o = ObjectOrError(iID);
	auto it = meshRef.find(iMeshID);
	if (!o || it == meshRef.end())
		return;
	if (iLimbID != (int)o->frames.size())
	{
		std::cerr << "DarkGameKit: dbAddLimb: limb " << iLimbID << " must follow the last limb (" << o->frames.size() - 1 << ")\n";
		return;
	}
	DGKFrame frame;
	frame.name = "limb" + std::to_string(iLimbID);
	frame.parent = 0;
	frame.mesh = CloneMesh(*it->second);
	o->frames[0].children.push_back(iLimbID);
	o->frames.push_back(frame);
	LimbChanged(iID);
	CalculateObjectBounds(*o);
}

void dbRemoveLimb(int iID, int iLimbID)
{
	DGKObject* o = ObjectOrError(iID);
	if (!o || iLimbID <= 0 || iLimbID >= (int)o->frames.size())
		return;
	// DBPro keeps the numbering: the limb loses its mesh and children move to its parent
	DGKFrame& limb = o->frames[iLimbID];
	limb.mesh.reset();
	for (int child : limb.children)
	{
		o->frames[child].parent = limb.parent;
		if (limb.parent >= 0)
			o->frames[limb.parent].children.push_back(child);
	}
	limb.children.clear();
	limb.excluded = true;
	LimbChanged(iID);
	CalculateObjectBounds(*o);
}

void dbChangeMesh(int iObjectID, int iLimbID, int iMeshID)
{
	DGKFrame* f = Limb(iObjectID, iLimbID);
	auto it = meshRef.find(iMeshID);
	if (!f || it == meshRef.end())
		return;
	f->mesh = CloneMesh(*it->second);
	if (DGKObject* o = FindObject(iObjectID))
		CalculateObjectBounds(*o);
}

void dbPerformCheckListForObjectLimbs(int iID)
{
	checklist.clear();
	DGKObject* o = ObjectOrError(iID);
	if (!o)
		return;
	for (size_t i = 0; i < o->frames.size(); i++)
	{
		// value a is the depth of the limb in the hierarchy
		int depth = 0;
		for (int p = o->frames[i].parent; p >= 0; p = o->frames[p].parent)
			depth++;
		DGKChecklistItem item;
		item.text = o->frames[i].name;
		item.a = depth;
		checklist.push_back(item);
	}
}

int dbGetLimbPolygonCount(int iID, int iLimbID)
{
	DGKFrame* f = Limb(iID, iLimbID);
	return f && f->mesh ? f->mesh->TriangleCount() : 0;
}

int dbGetObjectPolygonCount(int iID)
{
	DGKObject* o = ObjectOrError(iID);
	int count = 0;
	if (o)
		for (const DGKFrame& f : o->Source()->frames)
			if (f.mesh)
				count += f.mesh->TriangleCount();
	return count;
}

int dbGetObjectVertexCount(int iID)
{
	DGKObject* o = ObjectOrError(iID);
	int count = 0;
	if (o)
		for (const DGKFrame& f : o->Source()->frames)
			if (f.mesh)
				count += (int)f.mesh->pos.size();
	return count;
}

int dbGetMultimaterialCount(int iID)
{
	DGKObject* o = ObjectOrError(iID);
	if (o)
		for (const DGKFrame& f : o->Source()->frames)
			if (f.mesh && !f.mesh->subsets.empty())
				return (int)f.mesh->subsets.size();
	return 0;
}

void dbCalculateObjectBounds(int iID)
{
	if (DGKObject* o = ObjectOrError(iID))
	{
		UpdateObjectPose(*o);
		CalculateObjectBounds(*o);
	}
}
void dbCalculateObjectBounds(int iID, int iOnlyUpdateFrames) { (void)iOnlyUpdateFrames; dbCalculateObjectBounds(iID); }

// ---------------------------------------------------------------------------
// vertex data
// ---------------------------------------------------------------------------
static DGKMesh* lockedMesh = nullptr;
static DGKMeshPtr lockedMeshRef;          // keeps the mesh alive while locked
static int lockedObject = 0;

void dbLockVertexDataForLimb(int iID, int iLimbID, int iReplaceOrUpdate)
{
	(void)iReplaceOrUpdate;
	DGKFrame* f = Limb(iID, iLimbID);
	if (!f || !f->mesh)
		return;
	lockedMeshRef = f->mesh;
	lockedMesh = f->mesh.get();
	lockedObject = iID;
}
void dbLockVertexDataForLimb(int iID, int iLimbID) { dbLockVertexDataForLimb(iID, iLimbID, 0); }

void dbLockVertexDataForMesh(int iID)
{
	auto it = meshRef.find(iID);
	if (it == meshRef.end())
		return;
	lockedMeshRef = it->second;
	lockedMesh = it->second.get();
	lockedObject = 0;
}

void dbUnlockVertexData(void)
{
	if (lockedMesh)
	{
		lockedMesh->CalculateBounds();
		lockedMesh->gpuDirty = true;
		if (lockedMesh->bones.size() > 0)
			lockedMesh->basePos.clear(), lockedMesh->baseNormal.clear();
		if (DGKObject* o = FindObject(lockedObject))
			CalculateObjectBounds(*o);
	}
	lockedMesh = nullptr;
	lockedMeshRef.reset();
	lockedObject = 0;
}

static bool ValidVertex(int iVertex) { return lockedMesh && iVertex >= 0 && iVertex < (int)lockedMesh->pos.size(); }
static bool ValidIndex(int iIndex) { return lockedMesh && iIndex >= 0 && iIndex < (int)lockedMesh->indices.size(); }

int dbGetVertexDataVertexCount(void) { return lockedMesh ? (int)lockedMesh->pos.size() : 0; }
int dbGetVertexDataIndexCount(void) { return lockedMesh ? (int)lockedMesh->indices.size() : 0; }

void dbSetVertexDataPosition(int iVertex, float fX, float fY, float fZ)
{
	if (ValidVertex(iVertex))
		lockedMesh->pos[iVertex] = { fX, fY, fZ }, lockedMesh->gpuDirty = true;
}

void dbSetVertexDataNormals(int iVertex, float fNX, float fNY, float fNZ)
{
	if (!ValidVertex(iVertex))
		return;
	lockedMesh->normal.resize(lockedMesh->pos.size(), { 0, 1, 0 });
	lockedMesh->normal[iVertex] = { fNX, fNY, fNZ };
	lockedMesh->gpuDirty = true;
}

void dbSetVertexDataUV(int iVertex, int iIndex, float fU, float fV)
{
	if (!ValidVertex(iVertex))
		return;
	std::vector<Vector2>& uvs = iIndex == 1 ? lockedMesh->uv2 : lockedMesh->uv;
	uvs.resize(lockedMesh->pos.size(), { 0, 0 });
	uvs[iVertex] = { fU, fV };
	if (iIndex == 1)
		lockedMesh->hasUV2 = true;
	lockedMesh->gpuDirty = true;
}
void dbSetVertexDataUV(int iVertex, float fU, float fV) { dbSetVertexDataUV(iVertex, 0, fU, fV); }

void dbSetVertexDataDiffuse(int iVertex, unsigned int dwDiffuse)
{
	if (!ValidVertex(iVertex))
		return;
	if (!lockedMesh->hasColor)
	{
		lockedMesh->color.assign(lockedMesh->pos.size(), WHITE);
		lockedMesh->hasColor = true;
	}
	lockedMesh->color[iVertex] = { (unsigned char)((dwDiffuse >> 16) & 255), (unsigned char)((dwDiffuse >> 8) & 255),
	                               (unsigned char)(dwDiffuse & 255), (unsigned char)((dwDiffuse >> 24) & 255) };
	lockedMesh->gpuDirty = true;
}

float dbGetVertexDataPositionX(int iVertex) { return ValidVertex(iVertex) ? lockedMesh->pos[iVertex].x : 0.0f; }
float dbGetVertexDataPositionY(int iVertex) { return ValidVertex(iVertex) ? lockedMesh->pos[iVertex].y : 0.0f; }
float dbGetVertexDataPositionZ(int iVertex) { return ValidVertex(iVertex) ? lockedMesh->pos[iVertex].z : 0.0f; }
static Vector3 NormalAt(int iVertex) { return ValidVertex(iVertex) && iVertex < (int)lockedMesh->normal.size() ? lockedMesh->normal[iVertex] : Vector3{ 0, 0, 0 }; }
float dbGetVertexDataNormalsX(int iVertex) { return NormalAt(iVertex).x; }
float dbGetVertexDataNormalsY(int iVertex) { return NormalAt(iVertex).y; }
float dbGetVertexDataNormalsZ(int iVertex) { return NormalAt(iVertex).z; }

static Vector2 UVAt(int iVertex, int iIndex)
{
	if (!ValidVertex(iVertex))
		return { 0, 0 };
	const std::vector<Vector2>& uvs = iIndex == 1 ? lockedMesh->uv2 : lockedMesh->uv;
	return iVertex < (int)uvs.size() ? uvs[iVertex] : Vector2{ 0, 0 };
}
float dbGetVertexDataU(int iVertex) { return UVAt(iVertex, 0).x; }
float dbGetVertexDataV(int iVertex) { return UVAt(iVertex, 0).y; }
float dbGetVertexDataU(int iVertex, int iIndex) { return UVAt(iVertex, iIndex).x; }
float dbGetVertexDataV(int iVertex, int iIndex) { return UVAt(iVertex, iIndex).y; }

unsigned int dbGetVertexDataDiffuse(int iVertex)
{
	if (!ValidVertex(iVertex))
		return 0;
	Color c = lockedMesh->hasColor && iVertex < (int)lockedMesh->color.size() ? lockedMesh->color[iVertex] : WHITE;
	return DGKColorToDWORD(c);
}

void dbSetIndexData(int iIndex, int iValue)
{
	if (ValidIndex(iIndex))
		lockedMesh->indices[iIndex] = (unsigned int)iValue, lockedMesh->gpuDirty = true;
}

int dbGetIndexData(int iIndex) { return ValidIndex(iIndex) ? (int)lockedMesh->indices[iIndex] : 0; }

void dbAddMeshToVertexData(int iMeshID)
{
	auto it = meshRef.find(iMeshID);
	if (!lockedMesh || it == meshRef.end())
		return;
	const DGKMesh& add = *it->second;
	unsigned int base = (unsigned int)lockedMesh->pos.size();
	size_t oldCount = lockedMesh->pos.size();
	lockedMesh->normal.resize(oldCount, { 0, 1, 0 });
	lockedMesh->uv.resize(oldCount, { 0, 0 });
	for (size_t i = 0; i < add.pos.size(); i++)
	{
		lockedMesh->pos.push_back(add.pos[i]);
		lockedMesh->normal.push_back(i < add.normal.size() ? add.normal[i] : Vector3{ 0, 1, 0 });
		lockedMesh->uv.push_back(i < add.uv.size() ? add.uv[i] : Vector2{ 0, 0 });
	}
	if (lockedMesh->hasColor || add.hasColor)
	{
		lockedMesh->color.resize(oldCount, WHITE);
		for (size_t i = 0; i < add.pos.size(); i++)
			lockedMesh->color.push_back(add.hasColor && i < add.color.size() ? add.color[i] : WHITE);
		lockedMesh->hasColor = true;
	}
	for (unsigned int index : add.indices)
		lockedMesh->indices.push_back(base + index);
	lockedMesh->gpuDirty = true;
}

void dbDeleteMeshFromVertexData(int iVertex1, int iVertex2, int iIndex1, int iIndex2)
{
	if (!lockedMesh)
		return;
	// removes the index range [iIndex1, iIndex2) and the vertex range [iVertex1, iVertex2)
	int vertexCount = (int)lockedMesh->pos.size();
	iVertex1 = std::clamp(iVertex1, 0, vertexCount);
	iVertex2 = std::clamp(iVertex2, iVertex1, vertexCount);
	int indexCount = (int)lockedMesh->indices.size();
	iIndex1 = std::clamp(iIndex1, 0, indexCount);
	iIndex2 = std::clamp(iIndex2, iIndex1, indexCount);
	lockedMesh->indices.erase(lockedMesh->indices.begin() + iIndex1, lockedMesh->indices.begin() + iIndex2);
	int removed = iVertex2 - iVertex1;
	if (removed > 0)
	{
		auto eraseRange = [&](auto& v) {
			if ((int)v.size() >= iVertex2)
				v.erase(v.begin() + iVertex1, v.begin() + iVertex2);
		};
		eraseRange(lockedMesh->pos);
		eraseRange(lockedMesh->normal);
		eraseRange(lockedMesh->uv);
		eraseRange(lockedMesh->uv2);
		eraseRange(lockedMesh->color);
		for (unsigned int& index : lockedMesh->indices)
			if ((int)index >= iVertex2)
				index -= removed;
	}
	lockedMesh->gpuDirty = true;
}
