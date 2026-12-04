#pragma once
// HLSL -> SPIR-V (glslang) -> GLSL 330 (SPIRV-Cross) for one shader stage of an effect.
// Kept apart from raylib's headers: SPIRV-Cross's spv::ImageFormat clashes with raylib's
// ImageFormat function.
//
// Naming in the GLSL it returns:
//   vertex inputs   dgka_<SEMANTIC>, at the engine's attribute locations (POSITION 0,
//                   TEXCOORD0 1, NORMAL 2, COLOR0 3, TANGENT 4, TEXCOORD1 5, BINORMAL 6)
//   vertex outputs  dgkv_<SEMANTIC> (POSITION0 included; the caller writes gl_Position)
//   pixel inputs    dgkp_<SEMANTIC>
//   pixel outputs   dgkOut<n> for COLORn
//   constants       one vec4 array, dgkVS or dgkPS, laid out as the members describe
// Semantic keys are upper case with their index: TEXCOORD0, COLOR1 (SPECULAR), POSITION0.
#include <string>
#include <vector>

struct HLSLStageVar
{
	std::string key;             // TEXCOORD0, COLOR1, POSITION0
	std::string type;            // GLSL type
};

struct HLSLUniformMember
{
	std::string name;
	unsigned offset = 0;         // bytes into the vec4 array
	int vecsize = 1, columns = 1; // SPIR-V: a matrix has `columns` vectors of `vecsize`
	int arraySize = 0;
	unsigned arrayStride = 0, matrixStride = 0;
	bool rowMajor = false;
};

struct HLSLStage
{
	bool ok = false;
	std::string glsl, error;
	std::vector<HLSLStageVar> inputs, outputs;
	std::vector<HLSLUniformMember> members;
	int vec4Count = 0;
	std::vector<std::string> samplers;
};

HLSLStage CompileHLSLStage(const std::string& source, const std::string& entry, bool vertex);
