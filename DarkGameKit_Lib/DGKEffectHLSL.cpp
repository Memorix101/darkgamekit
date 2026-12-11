// HLSL -> SPIR-V -> GLSL. See DGKEffectHLSL.h.
#include "DGKEffectHLSL.h"

#ifdef DGK_HLSL
#include <glslang/Public/ResourceLimits.h>
#include <glslang/Public/ShaderLang.h>
#include <SPIRV/GlslangToSpv.h>
#include <spirv_glsl.hpp>

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <map>

namespace
{
	std::string SemanticKey(const std::string& semantic)
	{
		std::string s = semantic;
		for (char& c : s)
			c = (char)std::toupper((unsigned char)c);
		if (s.rfind("SV_", 0) == 0)
			s = s.substr(3);
		size_t digits = s.size();
		while (digits > 0 && std::isdigit((unsigned char)s[digits - 1]))
			digits--;
		std::string base = s.substr(0, digits);
		int index = digits < s.size() ? std::atoi(s.c_str() + digits) : 0;
		if (base == "SPECULAR")
		{
			base = "COLOR";
			index = 1;
		}
		else if (base == "TARGET" || base == "DIFFUSE")
			base = "COLOR";
		return base + std::to_string(index);
	}

	int AttributeLocation(const std::string& key, int& next)
	{
		static const std::map<std::string, int> table = {
			{ "POSITION0", 0 }, { "TEXCOORD0", 1 }, { "NORMAL0", 2 }, { "COLOR0", 3 }, { "TANGENT0", 4 },
			{ "TEXCOORD1", 5 }, { "BINORMAL0", 6 }, { "BLENDWEIGHT0", 7 }, { "BLENDINDICES0", 8 },
		};
		auto it = table.find(key);
		if (it != table.end())
			return it->second;
		return std::min(next++, 15); // no data: the attribute reads (0, 0, 0, 1)
	}

	std::string GLSLType(const spirv_cross::SPIRType& type)
	{
		bool isInt = type.basetype == spirv_cross::SPIRType::Int;
		bool isUInt = type.basetype == spirv_cross::SPIRType::UInt;
		if (type.vecsize <= 1)
			return isInt ? "int" : isUInt ? "uint" : "float";
		return std::string(isInt ? "i" : isUInt ? "u" : "") + "vec" + std::to_string(type.vecsize);
	}

	void EnsureGlslang()
	{
		static bool initialised = false;
		if (!initialised)
		{
			glslang::InitializeProcess();
			initialised = true;
		}
	}
}

HLSLStage CompileHLSLStage(const std::string& source, const std::string& entry, bool vertex)
{
	HLSLStage out;
	EnsureGlslang();
	EShLanguage stage = vertex ? EShLangVertex : EShLangFragment;
	glslang::TShader shader(stage);
	const char* text = source.c_str();
	shader.setStrings(&text, 1);
	shader.setEntryPoint(entry.c_str());
	shader.setSourceEntryPoint(entry.c_str());
	shader.setEnvInput(glslang::EShSourceHlsl, stage, glslang::EShClientOpenGL, 100);
	shader.setEnvClient(glslang::EShClientOpenGL, glslang::EShTargetOpenGL_450);
	shader.setEnvTarget(glslang::EShTargetSpv, glslang::EShTargetSpv_1_0);
	shader.setHlslIoMapping(true);
	shader.setAutoMapLocations(true);
	shader.setAutoMapBindings(true);
	shader.setEnvTargetHlslFunctionality1(); // keeps the semantics in the SPIR-V
	EShMessages messages = (EShMessages)(EShMsgReadHlsl | EShMsgHlslDX9Compatible | EShMsgHlslLegalization);
	if (!shader.parse(GetDefaultResources(), 100, false, messages))
	{
		out.error = entry + ": " + shader.getInfoLog();
		return out;
	}
	glslang::TProgram program;
	program.addShader(&shader);
	if (!program.link(messages))
	{
		out.error = entry + ": " + program.getInfoLog();
		return out;
	}
	std::vector<unsigned int> spirv;
	glslang::SpvOptions spvOptions;
	spvOptions.disableOptimizer = true;
	glslang::GlslangToSpv(*program.getIntermediate(stage), spirv, &spvOptions);

	try
	{
		spirv_cross::CompilerGLSL glsl(std::move(spirv));
		spirv_cross::CompilerGLSL::Options options;
#if defined(__EMSCRIPTEN__)
		options.version = 300; // WebGL 2
		options.es = true;
		options.fragment.default_float_precision = spirv_cross::CompilerGLSL::Options::Highp;
#else
		options.version = 330;
		options.es = false;
#endif
		options.enable_420pack_extension = false;
		options.vertex.fixup_clipspace = vertex;
		glsl.set_common_options(options);
		spirv_cross::ShaderResources res = glsl.get_shader_resources();

		int nextLocation = 10;
		for (const spirv_cross::Resource& v : res.stage_inputs)
		{
			std::string key = SemanticKey(glsl.get_decoration_string(v.id, spv::DecorationUserSemantic));
			out.inputs.push_back({ key, GLSLType(glsl.get_type(v.type_id)) });
			if (vertex)
			{
				glsl.set_name(v.id, "dgka_" + key);
				glsl.set_decoration(v.id, spv::DecorationLocation, (uint32_t)AttributeLocation(key, nextLocation));
			}
			else
			{
				glsl.set_name(v.id, "dgkp_" + key);
				glsl.unset_decoration(v.id, spv::DecorationLocation);
			}
		}
		for (const spirv_cross::Resource& v : res.stage_outputs)
		{
			std::string key = SemanticKey(glsl.get_decoration_string(v.id, spv::DecorationUserSemantic));
			out.outputs.push_back({ key, GLSLType(glsl.get_type(v.type_id)) });
			if (vertex)
			{
				glsl.set_name(v.id, "dgkv_" + key);
				glsl.unset_decoration(v.id, spv::DecorationLocation);
			}
			else
				glsl.set_name(v.id, "dgkOut" + key.substr(key.find_first_of("0123456789")));
		}
		for (const spirv_cross::Resource& v : res.uniform_buffers)
		{
			// the constants ($Global) become one vec4 array: one upload, any layout
			const char* name = vertex ? "dgkVS" : "dgkPS";
			glsl.set_name(v.id, name);
			glsl.set_name(v.base_type_id, name);
			const spirv_cross::SPIRType& type = glsl.get_type(v.base_type_id);
			out.vec4Count = (int)((glsl.get_declared_struct_size(type) + 15) / 16);
			for (uint32_t m = 0; m < (uint32_t)type.member_types.size(); m++)
			{
				const spirv_cross::SPIRType& mt = glsl.get_type(type.member_types[m]);
				HLSLUniformMember member;
				member.name = glsl.get_member_name(v.base_type_id, m);
				member.offset = glsl.type_struct_member_offset(type, m);
				member.vecsize = (int)mt.vecsize;
				member.columns = (int)mt.columns;
				member.arraySize = mt.array.empty() ? 0 : (int)mt.array[0];
				member.arrayStride = mt.array.empty() ? 0 : glsl.type_struct_member_array_stride(type, m);
				member.matrixStride = mt.columns > 1 ? glsl.type_struct_member_matrix_stride(type, m) : 0;
				member.rowMajor = glsl.has_member_decoration(v.base_type_id, m, spv::DecorationRowMajor);
				out.members.push_back(member);
			}
			glsl.flatten_buffer_block(v.id);
		}
		for (const spirv_cross::Resource& v : res.sampled_images)
			out.samplers.push_back(glsl.get_name(v.id));
		out.glsl = glsl.compile();
		out.ok = true;
	}
	catch (const std::exception& e)
	{
		out.error = entry + ": " + e.what();
	}
	return out;
}
#else
HLSLStage CompileHLSLStage(const std::string& source, const std::string& entry, bool vertex)
{
	(void)source;
	(void)vertex;
	HLSLStage out;
	out.error = entry + ": built without HLSL support (DGK_HLSL)";
	return out;
}
#endif
