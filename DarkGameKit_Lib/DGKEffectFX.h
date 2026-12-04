#pragma once
// Direct3D 9 effect files (.fx, Dark Shader's .dbs) on OpenGL.
//
// The effect framework part (parameters with semantics, annotations and default values,
// textures and sampler states, techniques and passes with their render states) is parsed
// here. The shader code itself is HLSL: glslang compiles each pass's vertex and pixel
// shader to SPIR-V and SPIRV-Cross turns that into GLSL 330. Built without DGK_HLSL, effects
// load and keep their parameters, but no technique is valid.
//
// Conventions, as in Direct3D:
// - matrices are set and kept in Direct3D order (row vectors, mul(v, M)), the values the
//   effect sees are exactly the ones DBPro's SetMatrix would give it
// - clip space is Direct3D's (z 0..w); the translated vertex shader remaps it for OpenGL and
//   flips y when it draws into an image, so render targets keep Direct3D's row order
// - pixels are sampled where Direct3D 9 samples them (their top left corner; the vertex
//   shader moves the geometry half a pixel), so the half pixel offsets post-processing
//   shaders add line up the same way
#include <raylib.h>
#include <raymath.h>

#include <map>
#include <memory>
#include <string>
#include <vector>

struct FXAnnotation
{
	std::string name;
	std::string text;            // string value
	std::vector<float> numbers;  // numeric value(s)
};

enum class FXKind { Numeric, Texture, Sampler, String, Other };

// Values an engine fills in on its own, from a parameter's semantic or annotations
enum class FXAuto
{
	None, World, View, Projection, WorldView, ViewProjection, WorldViewProjection,
	WorldInverse, ViewInverse, WorldViewInverse,
	WorldTranspose, ViewTranspose, ProjectionTranspose, WorldViewTranspose, ViewProjectionTranspose,
	WorldViewProjectionTranspose, WorldInverseTranspose, ViewInverseTranspose,
	CameraPosition, ClipPlane, Time, SinTime, DeltaTime, UVScaling, AlphaOverride,
	BoneCount, BonePalette, LightDirection, LightDirectionInverse, LightPosition, ViewSize
};

struct FXParam
{
	std::string name, type, semantic;
	FXKind kind = FXKind::Other;
	int rows = 1, cols = 1;      // float: 1x1, float3: 1x3, float4x3: 4x3
	int arraySize = 0;           // 0 when not an array
	bool isStatic = false;
	FXAuto autoValue = FXAuto::None;
	std::vector<FXAnnotation> annotations;
	std::vector<float> value;    // rows * cols per element, row after row (Direct3D math order)
	std::string text;            // string value

	// samplers
	std::string samplerTexture;  // the texture parameter it reads
	std::string samplerType;     // sampler2D, samplerCUBE, sampler3D
	std::map<std::string, std::string> samplerStates; // lower-case name -> lower-case value

	// textures
	unsigned int texture = 0;    // loaded from the effect's own annotations (not owned)
	int meshStage = -1;          // otherwise the mesh texture stage that supplies it
	bool renderTarget = false;   // RENDERCOLORTARGET: the effect draws into it
	RenderTexture2D target = {};

	const FXAnnotation* Annotation(const char* name) const; // case-insensitive
	int ElementSize() const { return rows * cols; }
	int Count() const { return ElementSize() * (arraySize > 0 ? arraySize : 1); }
};

// one float4 uniform array per shader stage, filled from the parameters at their SPIR-V offsets
struct FXUniformMember
{
	int param = -1;
	unsigned offset = 0;         // bytes
	int vecsize = 1, columns = 1;
	int arraySize = 0;
	unsigned arrayStride = 0, matrixStride = 0;
	bool rowMajor = false;
};

struct FXStageUniforms
{
	int location = -1;
	int vec4Count = 0;
	std::vector<FXUniformMember> members;
};

struct FXSamplerBinding
{
	int param = -1;              // sampler parameter
	int location = -1;
	int unit = 0;
};

struct FXPass
{
	std::string name;
	std::vector<FXAnnotation> annotations;
	std::vector<std::pair<std::string, std::string>> states; // lower-case name -> value
	std::string vsCall, psCall;  // "VS()", "PSBlur(Samp, 0.25)"; empty for NULL / fixed function
	std::string vsEntry, psEntry; // function compiled for it (uniform arguments bound)
	bool vsAsm = false, psAsm = false;
	bool fixedFunction = false;  // neither shader: drawn the way the engine draws without effects

	unsigned int program = 0;
	FXStageUniforms vsUniforms, psUniforms;
	std::vector<FXSamplerBinding> samplers;
	int clipFixLocation = -1, alphaTestLocation = -1, alphaRefLocation = -1;

	const FXAnnotation* Annotation(const char* name) const;
	const std::string* State(const char* name) const;
};

struct FXTechnique
{
	std::string name;
	std::vector<FXAnnotation> annotations;
	std::vector<FXPass> passes;
	bool compiled = false, valid = false;

	const FXAnnotation* Annotation(const char* name) const;
};

struct FXEffect
{
	std::string file, dir;
	std::string source;          // HLSL for glslang: the effect file without the effect syntax
	std::vector<FXParam> params;
	std::vector<FXTechnique> techniques;
	int technique = -1;          // in use, -1 when none is valid
	bool useDefaultTextures = false;
	bool transpose = false;      // dbSetEffectTranspose
	std::string error;

	struct Function
	{
		std::string name;
		size_t begin = 0, end = 0;               // whole definition in the file text
		size_t returnBegin = 0, returnEnd = 0;   // return type
		size_t paramsBegin = 0, paramsEnd = 0;   // inside the parentheses
		size_t semanticBegin = 0, semanticEnd = 0; // ") : COLOR {" -> " : COLOR "
		size_t bodyBegin = 0, bodyEnd = 0;       // including the braces
	};
	std::string text;            // the file as loaded
	std::vector<Function> functions;
	std::map<std::string, std::string> shaderVariables; // vertexshader v = compile ...; -> call

	int FindParam(const std::string& name) const;
	FXTechnique* Current() { return technique >= 0 ? &techniques[technique] : nullptr; }
};

// Everything a pass needs from the engine for one draw
struct FXDrawContext
{
	Matrix world = MatrixIdentity(), view = MatrixIdentity(), projection = MatrixIdentity(); // Direct3D style
	bool flipY = false;          // drawing into an image (keeps Direct3D's row order)
	Vector2 viewSize = { 0, 0 };
	float alpha = 1.0f;
	struct Stage { unsigned int id = 0; bool mipmaps = false; } stages[8];
};

// Parses the file, loads its default textures (when asked) and compiles the first technique
// that works. Returns null if the file cannot be read; check technique for a usable effect.
std::shared_ptr<FXEffect> LoadFXEffect(const std::string& file, bool useDefaultTextures);
void UnloadFXEffect(FXEffect& effect);
bool SetFXTechnique(FXEffect& effect, const std::string& name);
void SetFXValue(FXEffect& effect, const std::string& name, const float* values, int count);
bool FXSupported();

// Render targets of a post-processing effect, sized against the image it finally draws into
void PrepareFXTargets(FXEffect& effect, int width, int height);

// Sets the pass's render states, program, constants and textures. Draw, then call EndFXPass.
bool BeginFXPass(FXEffect& effect, int pass, const FXDrawContext& context);
void EndFXPass(FXEffect& effect, int pass);
