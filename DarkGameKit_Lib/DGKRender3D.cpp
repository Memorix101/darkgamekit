// The 3D renderer: draws every camera's view with a shader that reproduces Direct3D 9's
// fixed-function lighting, texture stages, fog and alpha test as DarkBASIC Pro used them.
#include "DGK3D.h"
#include "DGKBasic3D.h"
#include "DGKBase.h"
#include "DGKEffectFX.h"
#include "DGKStencil.h"

#include <rlgl.h>

#include <cfloat>
#include <algorithm>
#include <cmath>
#include <memory>
#include <unordered_map>
#include <iostream>
#include <string>

int polygonsDrawn = 0;
int drawCalls = 0;

namespace
{
	const char* vertexShaderCode = R"(#version 330
in vec3 vertexPosition;
in vec2 vertexTexCoord;
in vec3 vertexNormal;
in vec4 vertexColor;
in vec2 vertexTexCoord2;
layout(location = 4) in vec3 vertexTangent;
layout(location = 6) in vec3 vertexBinormal;

uniform mat4 uWorld;       // Direct3D row-vector matrices: M * v in GLSL is v * M in Direct3D
uniform mat4 uWorldInv;
uniform mat4 uNormalMat;
uniform mat4 uViewProj;
uniform mat4 uView;
uniform vec3 uEyePos;
uniform int uNormalize;
uniform int uShade;
uniform vec4 uShadeLightDir;   // light 0 as DBPro hands it to its effects
uniform vec4 uShadeLightPos;

out vec3 vWorldPos;
out vec3 vNormal;
out float vNormalScale;
out vec2 vUV0;
out vec2 vUV1;
out vec4 vColor;
out float vViewZ;
out vec2 vSphere;      // D3DTSS_TCI_CAMERASPACENORMAL through DBPro's sphere map transform
out vec3 vReflect;     // D3DTSS_TCI_CAMERASPACEREFLECTIONVECTOR through the inverse view
out vec2 vShade0;      // shading mode coordinates (the built-in effects' oT0, oT1)
out vec2 vShade1;
out vec3 vTanLight;    // bump: tangent space light and half vectors (oT2, oT3)
out vec3 vTanHalf;

void main()
{
	vec4 world = uWorld * vec4(vertexPosition, 1.0);
	vWorldPos = world.xyz;
	vec3 n = mat3(uNormalMat) * vertexNormal;
	float len = length(n);
	vNormal = n;
	vNormalScale = uNormalize == 1 ? 1.0 : len;
	vec3 nd = uNormalize == 1 && len > 0.0 ? n / len : n;
	vUV0 = vertexTexCoord;
	vUV1 = vertexTexCoord2;
	vColor = vertexColor;
	vViewZ = (uView * world).z;
	gl_Position = uViewProj * world;

	vec3 nc = mat3(uView) * nd;
	vSphere = vec2(nc.x * 0.5 + 0.5, -nc.y * 0.5 + 0.5);
	vec3 e = normalize(uEyePos - world.xyz);
	vReflect = 2.0 * dot(e, nd) * nd - e;

	vShade0 = vec2(0.0);
	vShade1 = vec2(0.0);
	vTanLight = vec3(0.0);
	vTanHalf = vec3(0.0);
	if (uShade == 1)
	{
		// cartoon.fx
		vec3 r0 = normalize(mat3(uWorld) * vertexNormal);
		vShade0 = vec2(dot(r0, -uShadeLightDir.xyz), 0.0);
		vShade1 = vec2(dot(r0, e), 0.0);
	}
	else if (uShade == 2)
	{
		// rainbow.fx (its "WorldIT" is DBPro's plain world inverse)
		vec3 r0 = normalize(mat3(uWorldInv) * vertexNormal);
		vec3 h = normalize(r0 + e);
		vShade0 = vec2(dot(r0, e), dot(h, r0));
		vShade1 = vec2(e.x, h.y);
	}
	else if (uShade == 3)
	{
		// bump.fx technique tec0: light and eye in object space, then tangent space
		vec3 l = normalize((uWorldInv * vec4(uShadeLightPos.xyz, 1.0)).xyz - vertexPosition);
		vec3 lt = vec3(dot(l, vertexTangent), dot(l, vertexBinormal), dot(l, vertexNormal));
		vec3 v = normalize((uWorldInv * vec4(uEyePos, 1.0)).xyz - vertexPosition);
		vec3 vt = vec3(dot(v, vertexTangent), dot(v, vertexBinormal), dot(v, vertexNormal));
		vTanLight = lt;
		vTanHalf = normalize(vt + lt);
	}
}
)";

	const char* fragmentShaderCode = R"(#version 330
in vec3 vWorldPos;
in vec3 vNormal;
in float vNormalScale;
in vec2 vUV0;
in vec2 vUV1;
in vec4 vColor;
in float vViewZ;
in vec2 vSphere;
in vec3 vReflect;
in vec2 vShade0;
in vec2 vShade1;
in vec3 vTanLight;
in vec3 vTanHalf;

uniform sampler2D uTex0;
uniform sampler2D uTex1;
uniform sampler2D uFace0;  // cube map faces (stage 1)
uniform sampler2D uFace1;
uniform sampler2D uFace2;
uniform sampler2D uFace3;
uniform sampler2D uFace4;
uniform sampler2D uFace5;
uniform int uHasTex0;
uniform int uHasTex1;
uniform int uBlend0;
uniform int uBlend1;
uniform int uUVSet0;
uniform int uUVSet1;
uniform int uTexGen0;
uniform int uTexGen1;
uniform int uCube1;
uniform int uShade;

uniform int uLighting;
uniform int uVertexColor;
uniform vec4 uMatDiffuse;
uniform vec4 uMatAmbient;
uniform vec4 uMatSpecular;
uniform vec4 uMatEmissive;
uniform float uMatPower;
uniform vec3 uAmbient;
uniform vec3 uEyePos;

uniform int uLightCount;
uniform int uLightType[8];
uniform vec3 uLightPos[8];
uniform vec3 uLightDir[8];
uniform vec4 uLightDiffuse[8];
uniform vec4 uLightSpecular[8];
uniform vec4 uLightAtt[8];     // att0, att1, att2, range
uniform vec3 uLightSpot[8];    // cos(theta / 2), cos(phi / 2), falloff

uniform int uFog;
uniform vec3 uFogColor;
uniform vec2 uFogRange;

uniform int uAlphaTest;
uniform float uAlphaRef;
uniform float uAlphaFactor;
uniform int uOpaque;
uniform vec4 uTint;
uniform int uClip;
uniform vec4 uClipPlane;

out vec4 finalColor;

vec4 Stage(int op, vec4 tex, vec4 cur)
{
	if (op == 2) return tex;
	if (op == 3) return cur;
	if (op == 5) return tex * cur * 2.0;
	if (op == 6) return tex * cur * 4.0;
	if (op == 7) return tex + cur;
	if (op == 8) return tex + cur - 0.5;
	if (op == 9) return (tex + cur - 0.5) * 2.0;
	if (op == 10) return tex - cur;
	if (op == 11) return tex + cur - tex * cur;
	if (op == 13) return mix(cur, tex, tex.a);
	return tex * cur;
}

vec2 StageUV(int uvSet, int texGen)
{
	if (texGen == 1) return vSphere;
	if (texGen == 2) return vReflect.xy;   // a 2D texture reads the first two coordinates
	return uvSet == 1 ? vUV1 : vUV0;
}

// Direct3D's cube face selection (the same as OpenGL's): the face and its 0..1 coordinates
vec2 FaceUV(vec3 r, int face)
{
	vec2 sc;
	float ma;
	if (face == 0) { sc = vec2(-r.z, -r.y); ma = r.x; }
	else if (face == 1) { sc = vec2(r.z, -r.y); ma = -r.x; }
	else if (face == 2) { sc = vec2(r.x, r.z); ma = r.y; }
	else if (face == 3) { sc = vec2(r.x, -r.z); ma = -r.y; }
	else if (face == 4) { sc = vec2(r.x, -r.y); ma = r.z; }
	else { sc = vec2(-r.x, -r.y); ma = -r.z; }
	return sc / max(ma, 1e-6) * 0.5 + 0.5;
}

vec4 SampleCube(vec3 r)
{
	vec3 a = abs(r);
	int face;
	if (a.x >= a.y && a.x >= a.z) face = r.x >= 0.0 ? 0 : 1;
	else if (a.y >= a.z) face = r.y >= 0.0 ? 2 : 3;
	else face = r.z >= 0.0 ? 4 : 5;
	// gradients on the chosen face, so the mip level does not jump at the face edges
	vec2 uv = FaceUV(r, face);
	vec2 dx = FaceUV(r + dFdx(r), face) - uv;
	vec2 dy = FaceUV(r + dFdy(r), face) - uv;
	if (face == 0) return textureGrad(uFace0, uv, dx, dy);
	if (face == 1) return textureGrad(uFace1, uv, dx, dy);
	if (face == 2) return textureGrad(uFace2, uv, dx, dy);
	if (face == 3) return textureGrad(uFace3, uv, dx, dy);
	if (face == 4) return textureGrad(uFace4, uv, dx, dy);
	return textureGrad(uFace5, uv, dx, dy);
}

// fixed-function stages read white without a texture, pixel shaders read black
vec4 Tex0(vec2 uv, vec4 none) { return uHasTex0 == 1 ? texture(uTex0, uv) : none; }
vec4 Tex1(vec2 uv, vec4 none) { return uHasTex1 == 1 ? texture(uTex1, uv) : none; }

vec4 ShadeColour()
{
	if (uShade == 1)
	{
		// cartoon.fx: SelectArg1 Texture, then Modulate Texture Current
		vec4 colour = Tex0(vShade0, vec4(1.0));
		colour.rgb *= Tex1(vShade1, vec4(1.0)).rgb;
		return colour;
	}
	if (uShade == 2)
	{
		// rainbow.fx: Modulate2X Texture (Texture | AlphaReplicate), then AddSigned (Texture | AlphaReplicate) Current
		vec4 t0 = Tex0(vShade0, vec4(1.0));
		vec3 c = clamp(t0.rgb * t0.a * 2.0, 0.0, 1.0);
		float a1 = Tex1(vShade1, vec4(1.0)).a;
		return vec4(clamp(vec3(a1) + c - 0.5, 0.0, 1.0), t0.a);
	}
	// bump.fx tec0's ps.2.0: base * base + (N.H)^66 (the N.L term it computes is not used)
	vec4 base = Tex0(vUV0, vec4(0.0, 0.0, 0.0, 1.0));
	vec4 n = (Tex1(vUV0, vec4(0.0, 0.0, 0.0, 1.0)) - 0.5) * 2.0;
	vec3 h = normalize(vTanHalf);
	float spec = pow(clamp(dot(n.xyz, h), 0.0, 1.0), 66.0);
	return clamp(base * base + vec4(spec), 0.0, 1.0);
}

void main()
{
	if (uClip == 1 && dot(vec4(vWorldPos, 1.0), uClipPlane) < 0.0)
		discard;

	vec4 colour;
	vec3 specular = vec3(0.0);
	if (uShade != 0)
		colour = ShadeColour();
	else
	{
		vec4 vertexColour = uVertexColor == 1 ? vColor : vec4(1.0);
		vec4 diffuseSrc = uVertexColor == 1 ? vColor : uMatDiffuse;
		vec4 ambientSrc = uVertexColor == 1 ? vColor : uMatAmbient;
		vec4 lit;
		if (uLighting == 1)
		{
			// Direct3D lights per vertex with the normal's own length unless normalisation is on
			vec3 n = normalize(vNormal) * vNormalScale;
			vec3 toEye = normalize(uEyePos - vWorldPos);
			vec3 sum = uMatEmissive.rgb + ambientSrc.rgb * uAmbient;
			for (int i = 0; i < uLightCount; i++)
			{
				vec3 l;
				float atten = 1.0;
				if (uLightType[i] == 3)
					l = normalize(-uLightDir[i]);
				else
				{
					vec3 d = uLightPos[i] - vWorldPos;
					float dist = length(d);
					if (dist > uLightAtt[i].w)
						continue;
					l = d / max(dist, 0.0001);
					atten = 1.0 / max(uLightAtt[i].x + uLightAtt[i].y * dist + uLightAtt[i].z * dist * dist, 0.0001);
					if (uLightType[i] == 2)
					{
						float rho = dot(normalize(uLightDir[i]), -l);
						if (rho <= uLightSpot[i].y)
							atten = 0.0;
						else if (rho < uLightSpot[i].x)
							atten *= pow((rho - uLightSpot[i].y) / max(uLightSpot[i].x - uLightSpot[i].y, 0.0001), uLightSpot[i].z);
					}
				}
				float ndotl = max(dot(n, l), 0.0);
				sum += diffuseSrc.rgb * uLightDiffuse[i].rgb * ndotl * atten;
				if (uMatPower > 0.0 && ndotl > 0.0)
				{
					vec3 h = normalize(l + toEye);
					specular += uMatSpecular.rgb * uLightSpecular[i].rgb * pow(max(dot(n, h), 0.0), uMatPower) * atten;
				}
			}
			lit = vec4(clamp(sum, 0.0, 1.0), diffuseSrc.a);
		}
		else
			lit = vertexColour;

		colour = lit;
		if (uHasTex0 == 1)
		{
			vec4 tex = texture(uTex0, StageUV(uUVSet0, uTexGen0));
			colour = Stage(uBlend0, tex, lit);
			colour.a = tex.a * lit.a;
		}
		else if (uBlend0 == 3)
			colour = lit;
		if (uHasTex1 == 1)
		{
			vec4 tex = uCube1 == 1 ? SampleCube(vReflect) : texture(uTex1, StageUV(uUVSet1, uTexGen1));
			float a = colour.a;
			colour = Stage(uBlend1, tex, colour);
			colour.a = a;
		}
	}
	colour.rgb += specular;
	colour = clamp(colour, 0.0, 1.0) * uTint;
	colour.a *= uAlphaFactor;

	if (uAlphaTest == 1 && colour.a * 255.0 <= uAlphaRef)
		discard;

	if (uFog == 1)
	{
		float f = clamp((uFogRange.y - vViewZ) / max(uFogRange.y - uFogRange.x, 0.0001), 0.0, 1.0);
		colour.rgb = mix(uFogColor, colour.rgb, f);
	}
	if (uOpaque == 1)
		colour.a = 1.0;
	finalColor = colour;
}
)";

	struct ShaderLocations
	{
		int world, worldInv, normalMat, viewProj, view;
		int tex0, tex1, hasTex0, hasTex1, blend0, blend1, uvSet0, uvSet1;
		int face[6], texGen0, texGen1, cube1, shade, normalize, shadeLightDir, shadeLightPos;
		int lighting, vertexColor, matDiffuse, matAmbient, matSpecular, matEmissive, matPower, ambient, eyePos;
		int lightCount, lightType, lightPos, lightDir, lightDiffuse, lightSpecular, lightAtt, lightSpot;
		int fog, fogColor, fogRange, alphaTest, alphaRef, alphaFactor, opaque, tint, clip, clipPlane;
	};

	unsigned int shader = 0;
	ShaderLocations loc = {};
	std::vector<DGKRenderHook> hooks;
	std::vector<std::function<void()>> frameHooks;
	std::vector<std::function<void()>> shutdownHooks;

	// GL blend constants (rlgl takes raw GL enums)
	const int GL_ZERO_ = 0, GL_ONE_ = 1, GL_SRC_COLOR_ = 0x0300, GL_ONE_MINUS_SRC_COLOR_ = 0x0301;
	const int GL_SRC_ALPHA_ = 0x0302, GL_ONE_MINUS_SRC_ALPHA_ = 0x0303, GL_DST_COLOR_ = 0x0306;
	const int GL_FUNC_ADD_ = 0x8006;

	bool EnsureShader()
	{
		if (shader != 0)
			return true;
		shader = rlLoadShaderProgram(DGKShaderSource(vertexShaderCode).c_str(), DGKShaderSource(fragmentShaderCode).c_str());
		if (shader == 0)
		{
			std::cerr << "DarkGameKit: the 3D shader failed to compile\n";
			return false;
		}
		auto u = [](const char* name) { return rlGetLocationUniform(shader, name); };
		loc.world = u("uWorld"); loc.worldInv = u("uWorldInv"); loc.normalMat = u("uNormalMat"); loc.viewProj = u("uViewProj"); loc.view = u("uView");
		loc.tex0 = u("uTex0"); loc.tex1 = u("uTex1"); loc.hasTex0 = u("uHasTex0"); loc.hasTex1 = u("uHasTex1");
		loc.blend0 = u("uBlend0"); loc.blend1 = u("uBlend1"); loc.uvSet0 = u("uUVSet0"); loc.uvSet1 = u("uUVSet1");
		for (int f = 0; f < 6; f++)
			loc.face[f] = u(("uFace" + std::to_string(f)).c_str());
		loc.texGen0 = u("uTexGen0"); loc.texGen1 = u("uTexGen1"); loc.cube1 = u("uCube1"); loc.shade = u("uShade");
		loc.normalize = u("uNormalize"); loc.shadeLightDir = u("uShadeLightDir"); loc.shadeLightPos = u("uShadeLightPos");
		loc.lighting = u("uLighting"); loc.vertexColor = u("uVertexColor");
		loc.matDiffuse = u("uMatDiffuse"); loc.matAmbient = u("uMatAmbient"); loc.matSpecular = u("uMatSpecular");
		loc.matEmissive = u("uMatEmissive"); loc.matPower = u("uMatPower"); loc.ambient = u("uAmbient"); loc.eyePos = u("uEyePos");
		loc.lightCount = u("uLightCount"); loc.lightType = u("uLightType"); loc.lightPos = u("uLightPos");
		loc.lightDir = u("uLightDir"); loc.lightDiffuse = u("uLightDiffuse"); loc.lightSpecular = u("uLightSpecular");
		loc.lightAtt = u("uLightAtt"); loc.lightSpot = u("uLightSpot");
		loc.fog = u("uFog"); loc.fogColor = u("uFogColor"); loc.fogRange = u("uFogRange");
		loc.alphaTest = u("uAlphaTest"); loc.alphaRef = u("uAlphaRef"); loc.alphaFactor = u("uAlphaFactor");
		loc.opaque = u("uOpaque"); loc.tint = u("uTint"); loc.clip = u("uClip"); loc.clipPlane = u("uClipPlane");
		return true;
	}

	void SetInt(int location, int value) { rlSetUniform(location, &value, RL_SHADER_UNIFORM_INT, 1); }
	void SetFloat(int location, float value) { rlSetUniform(location, &value, RL_SHADER_UNIFORM_FLOAT, 1); }
	void SetVec2(int location, Vector2 v) { rlSetUniform(location, &v, RL_SHADER_UNIFORM_VEC2, 1); }
	void SetVec3(int location, Vector3 v) { rlSetUniform(location, &v, RL_SHADER_UNIFORM_VEC3, 1); }
	void SetVec4(int location, Vector4 v) { rlSetUniform(location, &v, RL_SHADER_UNIFORM_VEC4, 1); }

	Vector3 ColorToVec3(Color c) { return { c.r / 255.0f, c.g / 255.0f, c.b / 255.0f }; }

	// per-pass state
	const DGKCamera* passCamera = nullptr;
	Matrix passView = MatrixIdentity();
	Matrix passViewProj = MatrixIdentity();
	Matrix passProjection = MatrixIdentity();   // Direct3D style, for effects
	Vector2 passViewSize = { 0, 0 };
	bool passFlipY = false;
	bool passLocked = false;
	bool passReverseCull = false;   // mirrored view, or the back faces of a shadow volume
	bool passNoDepthWrite = false;  // stencil writes
	int passClip = 0;
	Vector4 passClipPlane = { 0, 0, 0, 0 };

	struct StageTexture
	{
		unsigned int id = 0;
		bool mipmaps = false;
	};

	StageTexture ResolveTexture(const DGKTextureStage& stage)
	{
		if (stage.image != 0)
		{
			Texture2D texture = ImageTexture3D(stage.image);
			if (passCamera != nullptr && passCamera->targetFbo != 0 && texture.id == passCamera->targetTexture)
				return {}; // a camera cannot sample the image it is drawing into
			DGKImage* image = FindImage(stage.image);
			bool mips = image != nullptr && image->image.data != nullptr; // camera targets have none
			return { texture.id, mips && texture.mipmaps > 1 };
		}
		if (stage.modelTexture != 0)
			return { stage.modelTexture, true };
		return {};
	}

	void BindStage(int slot, const DGKTextureStage& stage, const StageTexture& texture)
	{
		int wrap = RL_TEXTURE_WRAP_REPEAT;
		switch (stage.addressMode)
		{
		case 2: wrap = RL_TEXTURE_WRAP_MIRROR_REPEAT; break;
		case 3: case 4: wrap = RL_TEXTURE_WRAP_CLAMP; break;
		case 5: wrap = RL_TEXTURE_WRAP_MIRROR_CLAMP; break;
		default: break;
		}
		// rlTextureParameters binds and then unbinds the texture on the active unit, so the
		// unit has to be selected first or it would clear the texture of the other stage
		rlActiveTextureSlot(slot);
		rlTextureParameters(texture.id, RL_TEXTURE_WRAP_S, wrap);
		rlTextureParameters(texture.id, RL_TEXTURE_WRAP_T, wrap);
		bool linear = stage.filter != 0;
		int minFilter = linear ? (texture.mipmaps && stage.mipmaps ? RL_TEXTURE_FILTER_MIP_LINEAR : RL_TEXTURE_FILTER_LINEAR)
		                       : (texture.mipmaps && stage.mipmaps ? RL_TEXTURE_FILTER_MIP_NEAREST : RL_TEXTURE_FILTER_NEAREST);
		rlTextureParameters(texture.id, RL_TEXTURE_MIN_FILTER, minFilter);
		rlTextureParameters(texture.id, RL_TEXTURE_MAG_FILTER, linear ? RL_TEXTURE_FILTER_LINEAR : RL_TEXTURE_FILTER_NEAREST);
		rlActiveTextureSlot(slot);
		rlEnableTexture(texture.id);
	}

	void UploadLights()
	{
		EnsureLight0();
		int types[8] = {};
		Vector3 pos[8] = {}, dir[8] = {};
		Vector4 diffuse[8] = {}, specular[8] = {}, att[8] = {};
		Vector3 spot[8] = {};
		int count = 0;
		for (const auto& [id, light] : lightRef)
		{
			if (!light.enabled || count >= 8)
				continue;
			types[count] = light.type;
			pos[count] = light.position;
			dir[count] = light.direction;
			diffuse[count] = light.diffuse;
			specular[count] = light.specular;
			att[count] = { light.att0, light.att1, light.att2, light.type == 3 ? FLT_MAX : light.range };
			spot[count] = { std::cos(light.theta / 2.0f), std::cos(light.phi / 2.0f), light.falloff };
			count++;
		}
		SetInt(loc.lightCount, count);
		rlSetUniform(loc.lightType, types, RL_SHADER_UNIFORM_INT, 8);
		rlSetUniform(loc.lightPos, pos, RL_SHADER_UNIFORM_VEC3, 8);
		rlSetUniform(loc.lightDir, dir, RL_SHADER_UNIFORM_VEC3, 8);
		rlSetUniform(loc.lightDiffuse, diffuse, RL_SHADER_UNIFORM_VEC4, 8);
		rlSetUniform(loc.lightSpecular, specular, RL_SHADER_UNIFORM_VEC4, 8);
		rlSetUniform(loc.lightAtt, att, RL_SHADER_UNIFORM_VEC4, 8);
		rlSetUniform(loc.lightSpot, spot, RL_SHADER_UNIFORM_VEC3, 8);
		float level = ambientPercent / 100.0f;
		SetVec3(loc.ambient, { ambientColor.r / 255.0f * level, ambientColor.g / 255.0f * level, ambientColor.b / 255.0f * level });
		SetInt(loc.fog, 0);
		SetVec3(loc.fogColor, ColorToVec3(fogColor));
		SetVec2(loc.fogRange, { fogStart, fogEnd });
	}

	// light 0 as DBPro passes it to its built-in effects: the "Light Direction" (UIDirectional)
	// and "Light Position" (UIPosition) parameters (see DGKEffectFX's automatic values)
	void ShadeLight(const Matrix& world, Vector4& dir, Vector4& pos)
	{
		DGKLight light;
		auto it = lightRef.find(0);
		if (it != lightRef.end())
			light = it->second;
		if (light.type == 3)
		{
			Vector3 d = Vector3Normalize(light.direction);
			dir = { d.x, d.y, d.z, 0.0f };
			pos = { -1000.0f * light.direction.x, -1000.0f * light.direction.y, -1000.0f * light.direction.z, 1.0f };
		}
		else
		{
			Vector3 w = MatrixTranslation(world);
			dir = { w.x - light.position.x, w.y - light.position.y, w.z - light.position.z, 1.0f };
			pos = { light.position.x, light.position.y, light.position.z, 1.0f };
		}
	}

	void ApplyBlend(const DGKMesh& mesh, bool transparent)
	{
		if (mesh.ghost)
		{
			int src = GL_ONE_, dst = GL_ONE_MINUS_SRC_COLOR_;
			switch (mesh.ghostMode)
			{
			case 1: src = GL_ZERO_; dst = GL_SRC_COLOR_; break;
			case 2: src = GL_SRC_COLOR_; dst = GL_ONE_; break;
			case 3: src = GL_SRC_ALPHA_; dst = GL_SRC_ALPHA_; break;
			case 4: src = GL_SRC_COLOR_; dst = GL_DST_COLOR_; break;
			case 5: src = GL_DST_COLOR_; dst = GL_SRC_COLOR_; break;
			default: break;
			}
			rlEnableColorBlend();
			rlSetBlendFactorsSeparate(src, dst, GL_ZERO_, GL_ONE_, GL_FUNC_ADD_, GL_FUNC_ADD_);
			rlSetBlendMode(RL_BLEND_CUSTOM_SEPARATE);
		}
		else if (transparent)
		{
			rlEnableColorBlend();
			rlSetBlendFactorsSeparate(GL_SRC_ALPHA_, GL_ONE_MINUS_SRC_ALPHA_, GL_ONE_, GL_ONE_MINUS_SRC_ALPHA_, GL_FUNC_ADD_, GL_FUNC_ADD_);
			rlSetBlendMode(RL_BLEND_CUSTOM_SEPARATE);
		}
		else
			rlDisableColorBlend();
	}
}

void Register3DRenderHook(DGKRenderHook hook)
{
	hooks.push_back(std::move(hook));
}

void Register3DFrameHook(std::function<void()> hook)
{
	frameHooks.push_back(std::move(hook));
}

void Register3DShutdownHook(std::function<void()> hook)
{
	shutdownHooks.push_back(std::move(hook));
}

bool Has3DContent()
{
	return !objectRef.empty() || !hooks.empty() || cameraRef.size() > 1;
}

// glClear leaves the depth buffer alone while depth writes are off, as a ghosted or no-zwrite
// mesh leaves them: without this, the clear before locked objects would keep the scene's depth
static void ClearBuffers()
{
	rlEnableDepthMask();
	rlClearScreenBuffers();
}

// ---------------------------------------------------------------------------
// one mesh
// ---------------------------------------------------------------------------
static void ApplyMeshStates(const DGKMesh& mesh, bool transparent)
{
	if (mesh.zread)
		rlEnableDepthTest();
	else
		rlDisableDepthTest();
	if (mesh.zwrite && !mesh.ghost && !passNoDepthWrite)
		rlEnableDepthMask();
	else
		rlDisableDepthMask();
	if (mesh.cull)
	{
		rlEnableBackfaceCulling();
		rlSetCullFace(passFlipY != passReverseCull ? RL_CULL_FACE_BACK : RL_CULL_FACE_FRONT); // Direct3D culls counter-clockwise faces
	}
	else
		rlDisableBackfaceCulling();
	if (mesh.wireframe)
		rlEnableWireMode();
	else
		rlDisableWireMode();
	ApplyBlend(mesh, transparent);
}

static void CountDraw(const DGKMesh& mesh, int start, int count)
{
	if (mesh.gpuIndexed)
		rlDrawVertexArrayElements(start, count, nullptr);
	else
		rlDrawVertexArray(start, count);
	polygonsDrawn += count / 3;
	drawCalls++;
}

static void DrawMeshFixed(DGKMesh& mesh, const Matrix& world, Color tint)
{
	bool transparent = mesh.transparency || mesh.alphaFactor < 1.0f || tint.a < 255;
	bool blended = transparent || mesh.ghost;

	ApplyMeshStates(mesh, transparent);
	// a blend mode change makes raylib draw its pending 2D batch, which ends with
	// glUseProgram(0): select the 3D shader again
	rlEnableShader(shader);

	// matrices
	Matrix worldInv = MatrixInvert(world);
	rlSetUniformMatrix(loc.world, world);
	rlSetUniformMatrix(loc.worldInv, worldInv);
	rlSetUniformMatrix(loc.normalMat, MatrixTranspose(worldInv));
	SetInt(loc.normalize, normalizeNormals ? 1 : 0);

	// the built-in shading effects (cartoon, rainbow, bump) replace lighting and texture stages
	int shade = mesh.shade;
	SetInt(loc.shade, shade);
	if (shade != SHADE_NONE)
	{
		Vector4 dir, pos;
		ShadeLight(world, dir, pos);
		SetVec4(loc.shadeLightDir, dir);
		SetVec4(loc.shadeLightPos, pos);
	}

	// fixed states
	SetInt(loc.lighting, mesh.light ? 1 : 0);
	SetInt(loc.fog, fogOn && mesh.fog ? 1 : 0);
	int alphaTest = transparent || mesh.alphaTest > 0 ? 1 : 0;
	SetInt(loc.alphaTest, alphaTest);
	SetFloat(loc.alphaRef, (float)mesh.alphaTest);
	SetFloat(loc.alphaFactor, mesh.alphaFactor);
	SetInt(loc.opaque, blended ? 0 : 1);
	SetVec4(loc.tint, { tint.r / 255.0f, tint.g / 255.0f, tint.b / 255.0f, tint.a / 255.0f });

	auto applyMaterial = [&](const DGKMaterial& material, bool usesMaterial, bool textured) {
		bool vertexColour = mesh.hasColor && !usesMaterial;
		DGKMaterial m = usesMaterial ? material : DGKMaterial();
		SetInt(loc.vertexColor, vertexColour ? 1 : 0);
		SetVec4(loc.matDiffuse, m.diffuse);
		SetVec4(loc.matAmbient, m.ambient);
		SetVec4(loc.matSpecular, m.specular);
		SetVec4(loc.matEmissive, m.emissive);
		SetFloat(loc.matPower, m.power > 0.0f && (m.specular.x + m.specular.y + m.specular.z) > 0.0f ? m.power : 0.0f);
		if (!mesh.ambient)
		{
			// DBPro with ambient off: textured meshes show their texture at full brightness
			Vector3 a = textured ? Vector3{ 1, 1, 1 } : Vector3{ 0, 0, 0 };
			SetVec3(loc.ambient, a);
		}
	};
	// the effects' sampler states: cartoon.fx clamps, rainbow.fx and bump.fx wrap; all filter linearly
	auto effectSampler = [&](DGKTextureStage stage) {
		if (shade != SHADE_NONE)
		{
			stage.addressMode = shade == SHADE_CARTOON ? 3 : 0;
			stage.filter = 1;
			stage.mipmaps = true;
		}
		return stage;
	};
	bool cubeBound = false;
	auto bindStages = [&](const DGKTextureStage& stage0In) {
		DGKTextureStage stage0 = effectSampler(stage0In);
		StageTexture t0 = ResolveTexture(stage0);
		SetInt(loc.blend0, stage0.blend);
		SetInt(loc.uvSet0, stage0.uvSet);
		SetInt(loc.texGen0, shade == SHADE_NONE ? stage0.texGen : 0);
		SetInt(loc.hasTex0, t0.id != 0 ? 1 : 0);
		if (t0.id != 0)
			BindStage(0, stage0, t0);
		DGKTextureStage stage1 = effectSampler(mesh.stages[1]);
		bool cube = stage1.cube && shade == SHADE_NONE;
		StageTexture t1;
		if (cube)
		{
			// the six images are sampled directly, so camera targets and animations stay live
			for (int f = 0; f < 6; f++)
			{
				DGKTextureStage face = stage1;
				face.image = stage1.cubeFaces[f];
				face.modelTexture = 0;
				face.addressMode = 3;
				StageTexture tf = ResolveTexture(face);
				if (tf.id != 0)
				{
					BindStage(2 + f, face, tf);
					t1 = tf;
				}
				else
				{
					rlActiveTextureSlot(2 + f);
					rlDisableTexture();
				}
			}
			cubeBound = true;
		}
		else
			t1 = ResolveTexture(stage1);
		SetInt(loc.cube1, cube ? 1 : 0);
		SetInt(loc.hasTex1, t1.id != 0 ? 1 : 0);
		if (t1.id != 0)
		{
			SetInt(loc.blend1, stage1.blend);
			SetInt(loc.uvSet1, stage1.uvSet);
			SetInt(loc.texGen1, stage1.texGen);
			if (!cube)
				BindStage(1, stage1, t1);
		}
		return t0.id != 0;
	};
	auto draw = [&](int start, int count) { CountDraw(mesh, start, count); };

	rlEnableVertexArray(mesh.vao);
	if (mesh.subsets.empty())
	{
		bool textured = bindStages(mesh.stages[0]);
		applyMaterial(mesh.material, mesh.usesMaterial, textured);
		draw(0, mesh.gpuCount);
	}
	else
	{
		for (const DGKSubset& subset : mesh.subsets)
		{
			DGKTextureStage stage0 = subset.texture;
			stage0.blend = mesh.stages[0].blend;
			if (mesh.stages[0].image != 0 && subset.texture.image == 0 && subset.texture.modelTexture == 0)
				stage0 = mesh.stages[0];
			bool textured = bindStages(stage0);
			applyMaterial(subset.material, mesh.usesMaterial, textured);
			draw(subset.indexStart, subset.indexCount);
		}
	}
	rlDisableVertexArray();
	if (cubeBound)
		for (int f = 0; f < 6; f++)
		{
			rlActiveTextureSlot(2 + f);
			rlDisableTexture();
		}
	rlActiveTextureSlot(1);
	rlDisableTexture();
	rlActiveTextureSlot(0);
	rlDisableTexture();
	if (!mesh.ambient)
	{
		float level = ambientPercent / 100.0f;
		SetVec3(loc.ambient, { ambientColor.r / 255.0f * level, ambientColor.g / 255.0f * level, ambientColor.b / 255.0f * level });
	}
}

// A mesh with an HLSL effect: every pass of the effect's technique, each with its own
// states and program (fixed-function passes draw the way meshes without effects do)
static void DrawMeshWithEffect(DGKMesh& mesh, const Matrix& world, Color tint, FXEffect& fx)
{
	FXTechnique* tech = fx.Current();
	bool transparent = mesh.transparency || mesh.alphaFactor < 1.0f || tint.a < 255;
	FXDrawContext context;
	context.world = world;
	context.view = passView;
	context.projection = passProjection;
	context.flipY = passFlipY;
	context.viewSize = passViewSize;
	context.alpha = mesh.alphaFactor * tint.a / 255.0f;
	for (int s = 0; s < DGK_MAX_STAGES && s < 8; s++)
	{
		StageTexture t = ResolveTexture(mesh.stages[s]);
		context.stages[s] = { t.id, t.mipmaps };
	}

	for (int p = 0; p < (int)tech->passes.size(); p++)
	{
		if (tech->passes[p].fixedFunction)
		{
			DrawMeshFixed(mesh, world, tint);
			continue;
		}
		auto drawRange = [&](int start, int count) {
			ApplyMeshStates(mesh, transparent);
			if (!BeginFXPass(fx, p, context))
				return;
			rlEnableVertexArray(mesh.vao); // after the states: changing them flushes raylib's batch
			CountDraw(mesh, start, count);
			rlDisableVertexArray();
			EndFXPass(fx, p);
		};
		if (mesh.subsets.empty())
			drawRange(0, mesh.gpuCount);
		else
			for (const DGKSubset& subset : mesh.subsets)
			{
				DGKTextureStage stage0 = subset.texture;
				if (mesh.stages[0].image != 0 && subset.texture.image == 0 && subset.texture.modelTexture == 0)
					stage0 = mesh.stages[0];
				StageTexture t = ResolveTexture(stage0);
				context.stages[0] = { t.id, t.mipmaps };
				drawRange(subset.indexStart, subset.indexCount);
			}
	}
	rlEnableShader(shader); // the camera's later uniforms go to the engine's own program
}

void Draw3DMesh(const DGKMesh& constMesh, const Matrix& world, const DGKCamera& camera, bool flipY, Color tint)
{
	(void)camera;
	(void)flipY;
	DGKMesh& mesh = const_cast<DGKMesh&>(constMesh);
	mesh.Upload();
	if (mesh.vao == 0 || mesh.gpuCount == 0)
		return;
	if (mesh.effect != 0)
		if (FXEffect* fx = FindFXEffect(mesh.effect))
		{
			DrawMeshWithEffect(mesh, world, tint, *fx);
			return;
		}
	DrawMeshFixed(mesh, world, tint);
}

// ---------------------------------------------------------------------------
// cameras
// ---------------------------------------------------------------------------
static void CollectItems(const DGKCamera& camera, std::vector<DGKDrawItem>& items)
{
	for (auto& [id, ptr] : objectRef)
	{
		DGKObject& object = *ptr;
		if (!object.visible || object.excluded)
			continue;
		if (camera.id < 32 && (object.cameraMask & (1u << camera.id)) == 0)
			continue;
		const DGKObject* source = object.Source();
		for (size_t f = 0; f < source->frames.size(); f++)
		{
			const DGKFrame& frame = source->frames[f];
			if (!frame.mesh || !frame.mesh->visible || frame.excluded)
				continue;
			DGKDrawItem item;
			item.mesh = frame.mesh.get();
			item.world = frame.mesh->bones.empty() ? MatMul(frame.combined, object.world) : object.world;
			item.transparent = frame.mesh->transparency || frame.mesh->ghost || frame.mesh->alphaFactor < 1.0f;
			item.noZ = object.noZDepth;
			item.locked = object.locked;
			item.object = &object;
			Vector3 center = TransformCoord(frame.mesh->center, item.world);
			item.distance = Vector3Distance(center, camera.position);
			items.push_back(item);
		}
	}
	for (DGKRenderHook& hook : hooks)
		hook(camera, items);
}

// ---------------------------------------------------------------------------
// stencil effects
// ---------------------------------------------------------------------------
namespace
{
	// a quad covering the viewport (clip space), for DBPro's stencil fills
	DGKMesh* FillQuad()
	{
		static DGKMesh* quad = nullptr;
		if (quad == nullptr)
		{
			quad = new DGKMesh();
			quad->pos = { { -1, -1, 0 }, { 1, -1, 0 }, { 1, 1, 0 }, { -1, 1, 0 } };
			quad->normal.assign(4, { 0, 0, -1 });
			quad->uv.assign(4, { 0, 0 });
			quad->indices = { 0, 1, 2, 0, 2, 3 };
			quad->light = false;
			quad->cull = false;
			quad->CalculateBounds();
			Register3DShutdownHook([] { delete quad; quad = nullptr; });
		}
		return quad;
	}

	// DBPro's DoPrepareFillRender + DrawPrimitive: the colour over the whole viewport where the
	// stencil test passes, opaque or blended with its alpha
	void DrawFill(Color colour, bool blend)
	{
		DGKMesh& quad = *FillQuad();
		quad.Upload();
		rlDisableDepthTest();
		rlDisableDepthMask();
		rlDisableBackfaceCulling();
		rlDisableWireMode();
		if (blend)
		{
			rlEnableColorBlend();
			rlSetBlendFactorsSeparate(GL_SRC_ALPHA_, GL_ONE_MINUS_SRC_ALPHA_, GL_ZERO_, GL_ONE_, GL_FUNC_ADD_, GL_FUNC_ADD_);
			rlSetBlendMode(RL_BLEND_CUSTOM_SEPARATE);
		}
		else
			rlDisableColorBlend();
		rlEnableShader(shader);
		rlSetUniformMatrix(loc.world, MatrixIdentity());
		rlSetUniformMatrix(loc.worldInv, MatrixIdentity());
		rlSetUniformMatrix(loc.normalMat, MatrixIdentity());
		rlSetUniformMatrix(loc.viewProj, MatrixIdentity());
		SetInt(loc.shade, 0);
		SetInt(loc.lighting, 0);
		SetInt(loc.vertexColor, 0);
		SetInt(loc.hasTex0, 0);
		SetInt(loc.hasTex1, 0);
		SetInt(loc.blend0, STAGE_MODULATE);
		SetInt(loc.fog, 0);
		SetInt(loc.alphaTest, 0);
		SetFloat(loc.alphaFactor, 1.0f);
		SetInt(loc.opaque, blend ? 0 : 1);
		SetInt(loc.clip, 0);
		SetVec4(loc.tint, { colour.r / 255.0f, colour.g / 255.0f, colour.b / 255.0f, colour.a / 255.0f });
		rlEnableVertexArray(quad.vao);
		rlDrawVertexArrayElements(0, quad.gpuCount, nullptr);
		rlDisableVertexArray();
		rlSetUniformMatrix(loc.viewProj, passViewProj);
		SetInt(loc.clip, passClip);
		SetVec4(loc.clipPlane, passClipPlane);
	}

	// D3DXMatrixReflect
	Matrix ReflectionMatrix(Vector4 plane)
	{
		float a = plane.x, b = plane.y, c = plane.z, d = plane.w;
		float f[16] = { -2 * a * a + 1, -2 * b * a, -2 * c * a, 0,
		                -2 * a * b, -2 * b * b + 1, -2 * c * b, 0,
		                -2 * a * c, -2 * b * c, -2 * c * c + 1, 0,
		                -2 * a * d, -2 * b * d, -2 * c * d, 1 };
		return MatrixFromD3D(f);
	}

	// DBPro's CPU shadow volume (CastShadowGeometryToShadowMesh), in the mesh's own space: the
	// silhouette edges of the faces turned to the light, each with a quad stretched away from
	// it (to range units from the mesh origin, as DBPro does) and a triangle to the centre in
	// front and to the far end behind
	void BuildShadowVolume(const DGKMesh& mesh, Vector3 light, float range, DGKMesh& out)
	{
		if (range == -1.0f)
			range = 2000.0f;
		struct Edge { unsigned int a = 0, b = 0; int count = 0; size_t order = 0; };
		std::unordered_map<unsigned long long, Edge> edges;
		size_t order = 0;
		auto addEdge = [&](unsigned int a, unsigned int b) {
			unsigned long long key = a < b ? ((unsigned long long)a << 32) | b : ((unsigned long long)b << 32) | a;
			Edge& e = edges[key];
			e.count++;
			if (e.count % 2 == 1)
			{
				e.a = a;
				e.b = b;
				e.order = order++;
			}
		};
		size_t vertexCount = mesh.pos.size();
		for (size_t i = 0; i + 2 < mesh.indices.size(); i += 3)
		{
			unsigned int f0 = mesh.indices[i], f1 = mesh.indices[i + 1], f2 = mesh.indices[i + 2];
			if (f0 >= vertexCount || f1 >= vertexCount || f2 >= vertexCount)
				continue;
			Vector3 v0 = mesh.pos[f0], v1 = mesh.pos[f1], v2 = mesh.pos[f2];
			Vector3 n = Vector3CrossProduct(Vector3Subtract(v2, v1), Vector3Subtract(v1, v0));
			if (Vector3DotProduct(n, light) > 0.0f)
			{
				addEdge(f0, f1);
				addEdge(f1, f2);
				addEdge(f2, f0);
			}
		}
		std::vector<const Edge*> silhouette;
		for (auto& [key, e] : edges)
			if (e.count % 2 == 1)
				silhouette.push_back(&e);
		std::sort(silhouette.begin(), silhouette.end(), [](const Edge* x, const Edge* y) { return x->order < y->order; });

		Vector3 front = mesh.center;
		Vector3 back = Vector3Scale(Vector3Normalize(Vector3Subtract(front, light)), range);
		out.pos.clear();
		for (const Edge* e : silhouette)
		{
			Vector3 v1 = mesh.pos[e->a], v2 = mesh.pos[e->b];
			Vector3 v3 = Vector3Scale(Vector3Normalize(Vector3Subtract(v1, light)), range);
			Vector3 v4 = Vector3Scale(Vector3Normalize(Vector3Subtract(v2, light)), range);
			for (Vector3 v : { v1, v2, v3, v2, v4, v3, front, v2, v1, back, v3, v4 })
				out.pos.push_back(v);
		}
		size_t count = out.pos.size();
		out.normal.assign(count, { 0, 0, 0 });
		out.uv.assign(count, { 0, 0 });
		out.indices.resize(count);
		for (size_t i = 0; i < count; i++)
			out.indices[i] = (unsigned int)i;
		out.light = false;
		out.fog = false;
		out.cull = true;
		out.gpuDirty = true;
	}

	std::unordered_map<const DGKMesh*, std::unique_ptr<DGKMesh>> shadowVolumes;
}

static void RenderCamera(DGKCamera& camera, int targetWidth, int targetHeight, bool flipY)
{
	rlDrawRenderBatchActive(); // 2D drawing queued so far goes below the 3D scene
	int vx, vy, vw, vh;
	CameraViewport(camera, vx, vy, vw, vh);
	int glY = flipY ? vy : targetHeight - (vy + vh);

	rlEnableScissorTest();
	rlScissor(vx, glY, vw, vh);
	bool backdrop = camera.id == 0 ? backdropOn : camera.backdrop;
	Color clear = camera.id == 0 ? backdropColor : camera.backdropColor;
	if (camera.clearPending)
	{
		backdrop = true;
		clear = camera.clearColor;
		camera.clearPending = false;
	}
	if (backdrop)
	{
		rlClearColor(clear.r, clear.g, clear.b, 255);
		ClearBuffers();
		if (camera.backdropImage != 0)
		{
			Texture2D texture = ImageTexture3D(camera.backdropImage);
			if (texture.id != 0 && !flipY)
			{
				rlDisableScissorTest();
				Rectangle src = { camera.backdropScrollU, camera.backdropScrollV, (float)texture.width, (float)texture.height };
				DrawTexturePro(texture, src, { (float)vx, (float)vy, (float)vw, (float)vh }, { 0, 0 }, 0.0f, WHITE);
				rlDrawRenderBatchActive();
				rlEnableScissorTest();
				rlScissor(vx, glY, vw, vh);
			}
		}
	}
	else
	{
		rlColorMask(false, false, false, false);
		ClearBuffers();
		rlColorMask(true, true, true, true);
	}
	rlDisableScissorTest();
	rlViewport(vx, glY, vw, vh);

	std::vector<DGKDrawItem> items;
	CollectItems(camera, items);

	Matrix view = CameraView(camera);
	Matrix projection = ToGLProjection(CameraProjectionMatrix(camera), flipY);
	passCamera = &camera;
	passFlipY = flipY;
	passProjection = CameraProjectionMatrix(camera);
	passViewSize = { (float)vw, (float)vh };

	rlEnableShader(shader);
	int slot0 = 0, slot1 = 1;
	rlSetUniform(loc.tex0, &slot0, RL_SHADER_UNIFORM_INT, 1);
	rlSetUniform(loc.tex1, &slot1, RL_SHADER_UNIFORM_INT, 1);
	for (int f = 0; f < 6; f++)
	{
		int slot = 2 + f;
		rlSetUniform(loc.face[f], &slot, RL_SHADER_UNIFORM_INT, 1);
	}
	UploadLights();
	SetVec3(loc.eyePos, camera.position);
	passClip = camera.clipOn ? 1 : 0;
	passClipPlane = camera.clipPlane;
	SetInt(loc.clip, passClip);
	SetVec4(loc.clipPlane, passClipPlane);

	// DBPro draws locked objects with its default field of view, unless camera 0's switch bank
	// has bit 1 set
	Matrix lockedProjection = projection, lockedProjectionD3D = passProjection;
	{
		const float defaultFov = 180.0f / 2.905f;
		auto camera0 = cameraRef.find(0);
		bool keepFov = camera0 != cameraRef.end() && (camera0->second.switchBank & 1u) != 0;
		if (!keepFov && !camera.overrideMatrices && camera.fov != defaultFov)
		{
			DGKCamera copy = camera;
			copy.fov = defaultFov;
			copy.UpdateProjection();
			lockedProjectionD3D = copy.projection;
			lockedProjection = ToGLProjection(copy.projection, flipY);
		}
	}

	auto setPass = [&](bool locked) {
		passLocked = locked;
		Matrix v = locked ? MatrixIdentity() : view;
		passView = v;
		passProjection = locked ? lockedProjectionD3D : CameraProjectionMatrix(camera);
		passViewProj = MatMul(v, locked ? lockedProjection : projection);
		rlSetUniformMatrix(loc.view, v);
		rlSetUniformMatrix(loc.viewProj, passViewProj);
		SetVec3(loc.eyePos, locked ? Vector3{ 0, 0, 0 } : camera.position);
	};

	// opaque, then transparent back to front, then objects without depth, then locked objects.
	// Reflective objects are only drawn into the stencil buffer (as in DBPro).
	std::vector<const DGKDrawItem*> opaque, transparent, noZ, locked, mirrors;
	for (const DGKDrawItem& item : items)
	{
		if (item.object != nullptr && item.object->reflective)
			mirrors.push_back(&item);
		else if (item.locked)
			locked.push_back(&item);
		else if (item.noZ)
			noZ.push_back(&item);
		else if (item.transparent)
			transparent.push_back(&item);
		else
			opaque.push_back(&item);
	}
	std::sort(transparent.begin(), transparent.end(), [](const DGKDrawItem* a, const DGKDrawItem* b) { return a->distance > b->distance; });

	setPass(false);
	for (const DGKDrawItem* item : opaque)
		Draw3DMesh(*item->mesh, item->world, camera, flipY, item->tint);

	bool stencil = dgkgl::Available();
	auto clearStencil = [&] {
		rlDrawRenderBatchActive();
		rlEnableScissorTest();
		rlScissor(vx, glY, vw, vh);
		dgkgl::Clear();
		rlDisableScissorTest();
	};

	// reflection shading, phase 0: the mirror's visible pixels into the stencil buffer
	bool mirrorReady = false;
	Vector4 mirrorPlane = { 0, 0, 0, 0 };
	if (stencil && stencilMode == STENCIL_REFLECTION && !mirrors.empty())
	{
		const DGKObject* first = mirrors.front()->object;
		Vector3 n = Vector3Normalize(first->look);
		mirrorPlane = { n.x, n.y, n.z, -Vector3DotProduct(first->position, n) };
		clearStencil();
		dgkgl::Enable(true);
		dgkgl::Func(dgkgl::ALWAYS, 1, 0xFF);
		dgkgl::Op(dgkgl::ZERO, dgkgl::KEEP, dgkgl::REPLACE);
		rlColorMask(false, false, false, false);
		passNoDepthWrite = true;
		for (const DGKDrawItem* item : mirrors)
			Draw3DMesh(*item->mesh, item->world, camera, flipY, item->tint);
		rlDrawRenderBatchActive();
		passNoDepthWrite = false;
		rlColorMask(true, true, true, true);
		dgkgl::Enable(false);
		mirrorReady = true;
	}

	// shadow shading: shadow volumes counted into the stencil buffer (depth fail), then the
	// shadow colour where the count is not zero
	if (stencil && stencilMode == STENCIL_SHADOW)
	{
		std::vector<const DGKDrawItem*> casters;
		for (const DGKDrawItem& item : items)
			if (item.object != nullptr && item.object->castsShadow && !item.object->hideShadow && !item.locked)
				casters.push_back(&item);
		if (!casters.empty())
		{
			Vector3 lightPos = shadowPosition;
			float range = -1.0f;
			bool fixed = shadowLight == -1;
			if (!fixed)
			{
				DGKLight light;
				auto it = lightRef.find(shadowLight);
				if (it != lightRef.end())
					light = it->second;
				lightPos = light.position;
				range = light.range;
			}
			std::unordered_map<const DGKMesh*, std::unique_ptr<DGKMesh>> used;
			clearStencil();
			dgkgl::Enable(true);
			dgkgl::Func(dgkgl::ALWAYS, 1, 0xFF);
			rlColorMask(false, false, false, false);
			passNoDepthWrite = true;
			for (const DGKDrawItem* item : casters)
			{
				auto it = shadowVolumes.find(item->mesh);
				std::unique_ptr<DGKMesh> volume = it != shadowVolumes.end() ? std::move(it->second) : std::make_unique<DGKMesh>();
				if (it != shadowVolumes.end())
					shadowVolumes.erase(it);
				Vector3 local = TransformCoord(lightPos, MatrixInvert(item->world));
				BuildShadowVolume(*item->mesh, local, fixed ? item->object->shadowRange : range, *volume);
				if (!volume->pos.empty())
				{
					dgkgl::Op(dgkgl::KEEP, dgkgl::INCR_WRAP, dgkgl::KEEP);
					Draw3DMesh(*volume, item->world, camera, flipY, WHITE);
					rlDrawRenderBatchActive();
					passReverseCull = true;
					dgkgl::Op(dgkgl::KEEP, dgkgl::DECR_WRAP, dgkgl::KEEP);
					Draw3DMesh(*volume, item->world, camera, flipY, WHITE);
					rlDrawRenderBatchActive();
					passReverseCull = false;
				}
				used[item->mesh] = std::move(volume);
			}
			shadowVolumes = std::move(used); // volumes of meshes no longer casting go
			passNoDepthWrite = false;
			rlColorMask(true, true, true, true);
			dgkgl::Func(dgkgl::NOTEQUAL, 0, 0xFF);
			dgkgl::Op(dgkgl::KEEP, dgkgl::KEEP, dgkgl::KEEP);
			DrawFill({ 0, 0, 0, 64 }, true); // DBPro's default shadow colour and strength
			dgkgl::Enable(false);
		}
		else
			shadowVolumes.clear();
	}

	for (const DGKDrawItem* item : transparent)
		Draw3DMesh(*item->mesh, item->world, camera, flipY, item->tint);

	// reflection shading, phase 1: the scene again through the mirror, inside the stencil
	if (mirrorReady)
	{
		rlDrawRenderBatchActive();
		rlColorMask(false, false, false, false);
		rlEnableScissorTest();
		rlScissor(vx, glY, vw, vh);
		ClearBuffers(); // depth only
		rlDisableScissorTest();
		rlColorMask(true, true, true, true);
		dgkgl::Enable(true);
		dgkgl::Func(dgkgl::EQUAL, 1, 0xFF);
		dgkgl::Op(dgkgl::KEEP, dgkgl::KEEP, dgkgl::KEEP);
		DrawFill({ 0, 0, 0x88, 255 }, false);

		Matrix reflect = ReflectionMatrix(mirrorPlane);
		passView = MatMul(reflect, view);
		passViewProj = MatMul(passView, projection);
		rlEnableShader(shader);
		rlSetUniformMatrix(loc.view, passView);
		rlSetUniformMatrix(loc.viewProj, passViewProj);
		SetVec3(loc.eyePos, TransformCoord(camera.position, reflect));
		passClip = 1;
		passClipPlane = mirrorPlane;
		SetInt(loc.clip, passClip);
		SetVec4(loc.clipPlane, passClipPlane);
		passReverseCull = true;
		for (const DGKDrawItem* item : opaque)
			Draw3DMesh(*item->mesh, item->world, camera, flipY, item->tint);
		for (const DGKDrawItem* item : transparent)
			Draw3DMesh(*item->mesh, item->world, camera, flipY, item->tint);
		passReverseCull = false;
		DrawFill({ 0, 0, 0, 64 }, true); // DBPro's reflection colour darkens the mirror image
		dgkgl::Enable(false);

		passClip = camera.clipOn ? 1 : 0;
		passClipPlane = camera.clipPlane;
		rlEnableShader(shader);
		SetInt(loc.clip, passClip);
		SetVec4(loc.clipPlane, passClipPlane);
		setPass(false);
	}
	if (!noZ.empty())
	{
		rlColorMask(false, false, false, false);
		rlEnableScissorTest();
		rlScissor(vx, glY, vw, vh);
		ClearBuffers();
		rlDisableScissorTest();
		rlColorMask(true, true, true, true);
		for (const DGKDrawItem* item : noZ)
			Draw3DMesh(*item->mesh, item->world, camera, flipY, item->tint);
	}
	if (!locked.empty())
	{
		rlColorMask(false, false, false, false);
		rlEnableScissorTest();
		rlScissor(vx, glY, vw, vh);
		ClearBuffers();
		rlDisableScissorTest();
		rlColorMask(true, true, true, true);
		setPass(true);
		for (const DGKDrawItem* item : locked)
			Draw3DMesh(*item->mesh, item->world, camera, flipY, item->tint);
	}
	rlDisableShader();

	// back to raylib's 2D defaults
	rlDisableDepthTest();
	rlEnableDepthMask();
	rlEnableBackfaceCulling();
	rlSetCullFace(RL_CULL_FACE_BACK);
	rlDisableWireMode();
	rlEnableColorBlend();
	rlSetBlendMode(RL_BLEND_ALPHA);
	rlViewport(0, 0, targetWidth, targetHeight);
	passCamera = nullptr;
}

static void PrepareFrame()
{
	for (auto& hook : frameHooks)
		hook();
	UpdateAnimationCycle();
	dbCalculateAutomaticCollision();
	for (auto& [id, ptr] : objectRef)
	{
		DGKObject& object = *ptr;
		if (object.poseDirty && object.Source() == &object)
			UpdateObjectPose(object);
	}
	for (auto& [id, ptr] : objectRef)
		CalculateObjectWorld(*ptr);
}

void Render3DTargets()
{
	if (!Has3DContent() || !EnsureShader())
		return;
	polygonsDrawn = 0;
	drawCalls = 0;
	PrepareFrame();
	for (auto& [id, camera] : cameraRef)
	{
		if (camera.targetFbo == 0 || camera.manualSync)
			continue;
		DGKImage* image = FindImage(camera.image);
		if (image == nullptr || image->texture.id != camera.targetTexture)
		{
			ReleaseCameraTarget(camera); // the image was deleted
			continue;
		}
		if (id < 32 && (syncCameraMask & (1u << id)) == 0)
			continue;
		rlDrawRenderBatchActive();
		rlEnableFramebuffer(camera.targetFbo);
		rlViewport(0, 0, camera.targetWidth, camera.targetHeight);
		RenderCamera(camera, camera.targetWidth, camera.targetHeight, true);
		rlDisableFramebuffer();
	}
	ComposeStereo();
}

void RenderCameraNow(int iCamera)
{
	auto it = cameraRef.find(iCamera);
	if (it == cameraRef.end() || it->second.targetFbo == 0)
		return;
	DGKCamera& camera = it->second;
	DGKImage* image = FindImage(camera.image);
	if (image == nullptr || image->texture.id != camera.targetTexture)
		return;
	RenderCameraInto(iCamera, camera.targetFbo, camera.targetWidth, camera.targetHeight);
}

void RenderCameraInto(int iCamera, unsigned int fbo, int width, int height)
{
	if (!Has3DContent() || !EnsureShader())
		return;
	auto it = cameraRef.find(iCamera);
	if (it == cameraRef.end())
		return;
	DGKCamera& camera = it->second;
	EndDraw();
	for (auto& [id, ptr] : objectRef)
	{
		DGKObject& object = *ptr;
		if (object.poseDirty && object.Source() == &object)
			UpdateObjectPose(object);
		CalculateObjectWorld(object);
	}
	rlDrawRenderBatchActive();
	rlEnableFramebuffer(fbo);
	rlViewport(0, 0, width, height);
	RenderCamera(camera, width, height, true);
	rlDisableFramebuffer();
}

void Render3D(RenderTexture2D& backbuffer)
{
	if (!Has3DContent() || !EnsureShader())
		return;
	rlDrawRenderBatchActive();
	EnsureCamera0();
	int width = backbuffer.texture.width, height = backbuffer.texture.height;
	for (auto& [id, camera] : cameraRef)
	{
		if (camera.targetFbo != 0)
			continue;
		if (id < 32 && (syncCameraMask & (1u << id)) == 0)
			continue;
		RenderCamera(camera, width, height, false);
	}
}

// ---------------------------------------------------------------------------
// screen quad (dbSetScreenEffect): DBPro draws a quad with corners at -1..1, which the
// effect's vertex shader passes through as clip space positions
// ---------------------------------------------------------------------------
static DGKMeshPtr screenQuadMesh;

bool DrawScreenEffect(int effect, const int textures[2], int width, int height)
{
	FXEffect* fx = FindFXEffect(effect);
	if (fx == nullptr || !EnsureShader())
		return false;
	if (!screenQuadMesh)
	{
		screenQuadMesh = std::make_shared<DGKMesh>();
		DGKMesh& m = *screenQuadMesh;
		m.pos = { { -1, 1, 0 }, { 1, 1, 0 }, { -1, -1, 0 }, { 1, -1, 0 } };
		m.normal.assign(4, { 0, 0, -1 });
		m.uv = { { 0, 0 }, { 1, 0 }, { 0, 1 }, { 1, 1 } };
		m.indices = { 0, 1, 2, 2, 1, 3 };
		m.cull = false;
		m.light = false;
		m.fog = false;
		m.zread = false;
		m.zwrite = false;
		m.CalculateBounds();
	}
	DGKMesh& quad = *screenQuadMesh;
	quad.effect = effect;
	for (int s = 0; s < 2; s++)
	{
		quad.stages[s] = {};
		quad.stages[s].image = textures[s];
	}
	quad.Upload();
	if (quad.vao == 0)
		return false;
	rlDrawRenderBatchActive();
	rlViewport(0, 0, width, height);
	passCamera = nullptr;
	passView = MatrixIdentity();
	passViewProj = MatrixIdentity();
	passProjection = MatrixIdentity();
	passViewSize = { (float)width, (float)height };
	passFlipY = false;
	passLocked = false;
	passReverseCull = false;
	passNoDepthWrite = false;
	passClip = 0;
	DrawMeshWithEffect(quad, MatrixIdentity(), WHITE, *fx);
	rlDisableShader();
	// back to raylib's 2D defaults
	rlDisableDepthTest();
	rlEnableDepthMask();
	rlEnableBackfaceCulling();
	rlSetCullFace(RL_CULL_FACE_BACK);
	rlDisableWireMode();
	rlEnableColorBlend();
	rlSetBlendMode(RL_BLEND_ALPHA);
	return true;
}

void Shutdown3D()
{
	for (auto& hook : shutdownHooks)
		hook(); // modules release their meshes while the GL context still exists
	shutdownHooks.clear();
	frameHooks.clear();
	shadowVolumes.clear();
	screenQuadMesh.reset();
	objectRef.clear();
	meshRef.clear();
	for (auto& [id, camera] : cameraRef)
		ReleaseCameraTarget(camera);
	cameraRef.clear();
	hooks.clear();
	ShutdownModelTextures();
	if (shader != 0)
		rlUnloadShaderProgram(shader);
	shader = 0;
}
