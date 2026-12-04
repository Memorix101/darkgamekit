// Lights, ambient light and fog, following DarkBASIC Pro's light module (CLightC.cpp).
#include "DGKLight.h"
#include "DGK3D.h"

#include <cmath>
#include <iostream>
#include <set>

std::map<int, DGKLight> lightRef;
int ambientPercent = 25;
Color ambientColor = WHITE;     // scaled by ambientPercent when drawing
bool fogOn = false;
bool normalizeNormals = false;
Color fogColor = BLACK;
float fogStart = 0.0f, fogEnd = 3000.0f;

static void MakeDirectional(DGKLight& light, Vector3 direction)
{
	light.type = 3;
	light.diffuse = { 1, 1, 1, 1 };
	light.direction = direction;
	light.range = 5000.0f;
	light.att0 = 1.0f; light.att1 = 0.0f; light.att2 = 0.0f;
}

static void MakePoint(DGKLight& light, float range, Vector3 position)
{
	light.type = 1;
	light.diffuse = { 1, 1, 1, 1 };
	light.specular = { 1, 1, 1, 1 };
	light.position = position;
	light.range = range;
	light.att0 = 1.0f; light.att1 = 0.0f;
	light.att2 = 1.0f / std::pow(range / 3.0f, 2.0f);
}

void EnsureLight0()
{
	if (lightRef.count(0) == 0)
	{
		DGKLight light;
		light.id = 0;
		MakeDirectional(light, { 0.1f, -0.7f, 0.2f });
		lightRef[0] = light;
	}
}

static DGKLight* FindLight(int iID)
{
	EnsureLight0();
	auto it = lightRef.find(iID);
	return it != lightRef.end() ? &it->second : nullptr;
}

static DGKLight* LightOrError(int iID)
{
	DGKLight* light = FindLight(iID);
	if (light == nullptr)
	{
		static std::set<int> reported;
		if (reported.insert(iID).second)
			std::cerr << "DarkGameKit: light " << iID << " does not exist\n";
	}
	return light;
}

// ---------------------------------------------------------------------------
// lights
// ---------------------------------------------------------------------------
void dbMakeLight(int iID)
{
	EnsureLight0();
	if (iID < 0)
		return;
	DGKLight light;
	light.id = iID;
	light.range = 1000.0f;
	if (iID == 0)
		MakeDirectional(light, { 0.1f, -0.7f, 0.2f });
	else
		MakePoint(light, light.range, { 0, 0, 0 });
	lightRef[iID] = light;
}

void dbDeleteLight(int iID)
{
	if (iID == 0)
		return; // light 0 always exists
	lightRef.erase(iID);
}

int dbLightExist(int iID) { return FindLight(iID) != nullptr ? 1 : 0; }

void dbShowLight(int iID) { if (DGKLight* l = LightOrError(iID)) l->enabled = true; }
void dbHideLight(int iID) { if (DGKLight* l = LightOrError(iID)) l->enabled = false; }

void dbColorLight(int iID, int iR, int iG, int iB)
{
	if (DGKLight* l = LightOrError(iID))
	{
		l->diffuse = { iR / 255.0f, iG / 255.0f, iB / 255.0f, 1.0f };
		l->color = { (unsigned char)std::clamp(iR, 0, 255), (unsigned char)std::clamp(iG, 0, 255), (unsigned char)std::clamp(iB, 0, 255), 255 };
	}
}

void dbColorLight(int iID, unsigned int dwColor)
{
	dbColorLight(iID, (int)((dwColor >> 16) & 255), (int)((dwColor >> 8) & 255), (int)(dwColor & 255));
}

void dbPositionLight(int iID, float fX, float fY, float fZ)
{
	if (DGKLight* l = LightOrError(iID))
		l->position = { fX, fY, fZ };
}
void dbPositionLight(int iID, int iVector)
{
	Vector3 v = GetVector3(iVector);
	dbPositionLight(iID, v.x, v.y, v.z);
}

void dbRotateLight(int iID, float fX, float fY, float fZ)
{
	if (DGKLight* l = LightOrError(iID))
	{
		l->rotation = { fX, fY, fZ };
		l->direction = TransformCoord({ 0, 0, 1 }, EulerRotation(l->rotation, 0));
	}
}
void dbRotateLight(int iID, int iVector)
{
	Vector3 v = GetVector3(iVector);
	dbRotateLight(iID, v.x, v.y, v.z);
}

void dbPointLight(int iID, float fX, float fY, float fZ)
{
	if (DGKLight* l = LightOrError(iID))
		l->direction = Vector3Normalize(Vector3Subtract({ fX, fY, fZ }, l->position));
}

// the "set ... light" commands reset the light's colour to white, as DBPro does
void dbSetPointLight(int iID, float fX, float fY, float fZ)
{
	if (DGKLight* l = LightOrError(iID))
		MakePoint(*l, l->range, { fX, fY, fZ });
}

void dbSetSpotLight(int iID, float fInner, float fOuter)
{
	if (DGKLight* l = LightOrError(iID))
	{
		l->type = 2;
		l->diffuse = { 1, 1, 1, 1 };
		l->specular = { 1, 1, 1, 1 };
		l->position = { 0, 0, 0 };
		l->direction = { 0, -1, 0 };
		l->att0 = 1.0f; l->att1 = 0.0f; l->att2 = 0.0f;
		l->theta = fInner * DEG2RAD;
		l->phi = fOuter * DEG2RAD;
		l->falloff = 1.0f;
	}
}

void dbSetDirectionalLight(int iID, float fX, float fY, float fZ)
{
	if (DGKLight* l = LightOrError(iID))
		MakeDirectional(*l, { fX, fY, fZ });
}

void dbSetLightRange(int iID, float fRange)
{
	if (DGKLight* l = LightOrError(iID))
	{
		l->range = fRange;
		l->att0 = 1.0f;
		l->att2 = fRange != 0.0f ? 1.0f / std::pow(fRange / 3.0f, 2.0f) : 0.0f;
	}
}

void dbSetLightToObjectOrientation(int iID, int iObjectID)
{
	DGKLight* l = LightOrError(iID);
	DGKObject* object = FindObject(iObjectID);
	if (l && object)
		l->direction = object->look;
}

void dbSetLightToObjectPosition(int iID, int iObjectID)
{
	DGKLight* l = LightOrError(iID);
	DGKObject* object = FindObject(iObjectID);
	if (l && object)
		l->position = object->position;
}

// Direct3D 9 lights with the normals as the world matrix leaves them unless normalisation is
// on: scaled objects get brighter or darker, as in DBPro
void dbSetNormalizationOn(void) { normalizeNormals = true; }
void dbSetNormalizationOff(void) { normalizeNormals = false; }

float dbLightPositionX(int iID) { DGKLight* l = LightOrError(iID); return l ? l->position.x : 0.0f; }
float dbLightPositionY(int iID) { DGKLight* l = LightOrError(iID); return l ? l->position.y : 0.0f; }
float dbLightPositionZ(int iID) { DGKLight* l = LightOrError(iID); return l ? l->position.z : 0.0f; }
float dbLightDirectionX(int iID) { DGKLight* l = LightOrError(iID); return l ? l->direction.x : 0.0f; }
float dbLightDirectionY(int iID) { DGKLight* l = LightOrError(iID); return l ? l->direction.y : 0.0f; }
float dbLightDirectionZ(int iID) { DGKLight* l = LightOrError(iID); return l ? l->direction.z : 0.0f; }
float dbLightRange(int iID) { DGKLight* l = LightOrError(iID); return l ? l->range : 0.0f; }
int dbLightType(int iID) { DGKLight* l = LightOrError(iID); return l ? l->type : 0; }
int dbLightVisible(int iID) { DGKLight* l = LightOrError(iID); return l && l->enabled ? 1 : 0; }

void dbSetVector3ToLightPosition(int iVector, int iID)
{
	if (DGKLight* l = LightOrError(iID))
		SetVector3(iVector, l->position);
}

void dbSetVector3ToLightRotation(int iVector, int iID)
{
	if (DGKLight* l = LightOrError(iID))
		SetVector3(iVector, l->rotation);
}

// ---------------------------------------------------------------------------
// ambient light and fog
// ---------------------------------------------------------------------------
void dbSetAmbientLight(int iPercent) { ambientPercent = iPercent; }

void dbColorAmbientLight(unsigned int dwColor)
{
	ambientColor = { (unsigned char)((dwColor >> 16) & 255), (unsigned char)((dwColor >> 8) & 255), (unsigned char)(dwColor & 255), 255 };
}

int dbAmbientLight(void) { return ambientPercent; }

void dbFogOn(void) { fogOn = true; }
void dbFogOff(void) { fogOn = false; }

void dbFogColor(unsigned int dwColor)
{
	fogColor = { (unsigned char)((dwColor >> 16) & 255), (unsigned char)((dwColor >> 8) & 255), (unsigned char)(dwColor & 255), 255 };
}

void dbFogColor(int iR, int iG, int iB)
{
	fogColor = { (unsigned char)std::clamp(iR, 0, 255), (unsigned char)std::clamp(iG, 0, 255), (unsigned char)std::clamp(iB, 0, 255), 255 };
}

void dbFogDistance(int iDistance) { fogEnd = (float)iDistance; }

void dbFogDistance(int iStartDistance, int iFinishDistance)
{
	fogStart = (float)iStartDistance;
	fogEnd = (float)iFinishDistance;
}
