// Direct3D 9 effect files on OpenGL. See DGKEffectFX.h.
#include "DGKEffectFX.h"
#include "DGK3D.h"

#include <rlgl.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <regex>
#include <set>
#include <sstream>

#ifdef DGK_HLSL
#include "DGKEffectHLSL.h"
#endif

namespace
{
	std::string Lower(std::string s)
	{
		for (char& c : s)
			c = (char)std::tolower((unsigned char)c);
		return s;
	}

	std::string Upper(std::string s)
	{
		for (char& c : s)
			c = (char)std::toupper((unsigned char)c);
		return s;
	}

	std::string Trim(const std::string& s)
	{
		size_t b = s.find_first_not_of(" \t\r\n");
		size_t e = s.find_last_not_of(" \t\r\n");
		return b == std::string::npos ? std::string() : s.substr(b, e - b + 1);
	}

	const FXAnnotation* FindAnnotation(const std::vector<FXAnnotation>& list, const char* name)
	{
		std::string key = Lower(name);
		for (const FXAnnotation& a : list)
			if (Lower(a.name) == key)
				return &a;
		return nullptr;
	}

	// -----------------------------------------------------------------------
	// lexer
	// -----------------------------------------------------------------------
	struct Token
	{
		enum Type { Ident, Number, String, Punct, End } type = End;
		std::string text;        // strings without their quotes
		size_t begin = 0, end = 0;
	};

	std::vector<Token> Tokenize(const std::string& s)
	{
		std::vector<Token> tokens;
		size_t i = 0, n = s.size();
		bool lineStart = true;
		while (i < n)
		{
			char c = s[i];
			if (c == '\n')
			{
				lineStart = true;
				i++;
				continue;
			}
			if (std::isspace((unsigned char)c))
			{
				i++;
				continue;
			}
			if (c == '/' && i + 1 < n && s[i + 1] == '/')
			{
				while (i < n && s[i] != '\n')
					i++;
				continue;
			}
			if (c == '/' && i + 1 < n && s[i + 1] == '*')
			{
				size_t e = s.find("*/", i + 2);
				i = e == std::string::npos ? n : e + 2;
				continue;
			}
			if (c == '#' && lineStart)
			{
				// preprocessor line: glslang handles it, the effect parser skips it
				while (i < n && s[i] != '\n')
				{
					if (s[i] == '\\' && i + 1 < n && (s[i + 1] == '\n' || s[i + 1] == '\r'))
						i++;
					i++;
				}
				continue;
			}
			lineStart = false;

			Token t;
			t.begin = i;
			if (std::isalpha((unsigned char)c) || c == '_')
			{
				while (i < n && (std::isalnum((unsigned char)s[i]) || s[i] == '_'))
					i++;
				t.type = Token::Ident;
			}
			else if (std::isdigit((unsigned char)c) || (c == '.' && i + 1 < n && std::isdigit((unsigned char)s[i + 1])))
			{
				if (c == '0' && i + 1 < n && (s[i + 1] == 'x' || s[i + 1] == 'X'))
				{
					i += 2;
					while (i < n && std::isxdigit((unsigned char)s[i]))
						i++;
				}
				else
				{
					while (i < n && (std::isdigit((unsigned char)s[i]) || s[i] == '.'))
						i++;
					if (i < n && (s[i] == 'e' || s[i] == 'E'))
					{
						i++;
						if (i < n && (s[i] == '+' || s[i] == '-'))
							i++;
						while (i < n && std::isdigit((unsigned char)s[i]))
							i++;
					}
				}
				while (i < n && std::strchr("fFhHlLuU", s[i]) != nullptr)
					i++;
				t.type = Token::Number;
			}
			else if (c == '"')
			{
				i++;
				while (i < n && s[i] != '"')
				{
					if (s[i] == '\\')
						i++;
					i++;
				}
				i = std::min(i + 1, n);
				t.type = Token::String;
			}
			else
			{
				i++;
				t.type = Token::Punct;
			}
			t.end = std::min(i, n);
			t.text = s.substr(t.begin, t.end - t.begin);
			if (t.type == Token::String)
				t.text = t.text.size() >= 2 ? t.text.substr(1, t.text.size() - 2) : std::string();
			tokens.push_back(t);
		}
		Token end;
		end.begin = end.end = n;
		tokens.push_back(end);
		return tokens;
	}

	float ParseNumber(const std::string& text)
	{
		if (text.size() > 2 && text[0] == '0' && (text[1] == 'x' || text[1] == 'X'))
			return (float)std::strtoul(text.c_str(), nullptr, 16);
		return std::strtof(text.c_str(), nullptr);
	}

	// -----------------------------------------------------------------------
	// effect parser
	// -----------------------------------------------------------------------
	struct Edit
	{
		size_t begin, end;
		std::string text;
	};

	struct Parser
	{
		FXEffect& fx;
		const std::string& s;
		std::vector<Token> t;
		size_t i = 0;
		std::vector<Edit> edits;
		std::map<std::string, int> constants; // static const int values (array sizes)
		std::vector<std::pair<size_t, int>> samplerEdits; // edit index -> sampler parameter

		Parser(FXEffect& effect) : fx(effect), s(effect.text), t(Tokenize(effect.text)) {}

		const Token& Peek(size_t k = 0) const { return t[std::min(i + k, t.size() - 1)]; }
		bool AtEnd() const { return Peek().type == Token::End; }
		bool Is(const char* text, size_t k = 0) const
		{
			const Token& tok = Peek(k);
			return tok.type != Token::String && tok.type != Token::End && tok.text == text;
		}
		bool IsWord(const char* lower, size_t k = 0) const
		{
			const Token& tok = Peek(k);
			return tok.type == Token::Ident && Lower(tok.text) == lower;
		}

		// index of the token closing the bracket opened at `open`
		size_t Match(size_t open) const
		{
			const std::string& o = t[open].text;
			const char* c = o == "{" ? "}" : o == "(" ? ")" : o == "[" ? "]" : ">";
			int depth = 0;
			for (size_t k = open; k < t.size(); k++)
			{
				if (t[k].type == Token::Punct || t[k].type == Token::Ident)
				{
					if (t[k].text == o)
						depth++;
					else if (t[k].text == c && --depth == 0)
						return k;
				}
				if (t[k].type == Token::End)
					return k;
			}
			return t.size() - 1;
		}

		std::string Slice(size_t fromToken, size_t toToken) const // [from, to)
		{
			if (toToken <= fromToken)
				return std::string();
			return s.substr(t[fromToken].begin, t[toToken - 1].end - t[fromToken].begin);
		}

		std::vector<float> Numbers(size_t from, size_t to, std::string* text = nullptr) const
		{
			std::vector<float> values;
			bool negative = false;
			for (size_t k = from; k < to; k++)
			{
				const Token& tok = t[k];
				if (tok.type == Token::Punct && tok.text == "-")
					negative = !negative;
				else if (tok.type == Token::Number)
				{
					values.push_back(negative ? -ParseNumber(tok.text) : ParseNumber(tok.text));
					negative = false;
				}
				else if (tok.type == Token::Ident && (Lower(tok.text) == "true" || Lower(tok.text) == "false"))
				{
					values.push_back(Lower(tok.text) == "true" ? 1.0f : 0.0f);
					negative = false;
				}
				else if (tok.type == Token::String && text != nullptr)
					*text = tok.text;
			}
			return values;
		}

		// < string Name = "x"; float2 Ratio = { 1, 1 }; >
		void Annotations(size_t open, size_t close, std::vector<FXAnnotation>& out)
		{
			size_t k = open + 1;
			while (k < close)
			{
				size_t start = k;
				while (k < close && !(t[k].type == Token::Punct && t[k].text == ";"))
					k++;
				// type name = value
				size_t eq = start;
				while (eq < k && !(t[eq].type == Token::Punct && t[eq].text == "="))
					eq++;
				if (eq < k && eq >= start + 1)
				{
					FXAnnotation a;
					a.name = t[eq - 1].text;
					a.numbers = Numbers(eq + 1, k, &a.text);
					out.push_back(a);
				}
				k++;
			}
		}

		// sampler_state { Texture = <t>; MinFilter = Linear; }
		void SamplerState(size_t open, size_t close, FXParam& p)
		{
			size_t k = open + 1;
			while (k < close)
			{
				size_t start = k;
				while (k < close && !(t[k].type == Token::Punct && t[k].text == ";"))
					k++;
				if (k > start + 2 && t[start + 1].text == "=")
				{
					std::string key = Lower(t[start].text);
					std::string value;
					for (size_t v = start + 2; v < k; v++)
						if (t[v].type == Token::Ident || t[v].type == Token::Number)
						{
							value = t[v].text;
							break;
						}
					if (key == "texture")
						p.samplerTexture = value;
					else
						p.samplerStates[key] = Lower(value);
				}
				k++;
			}
		}

		static bool IsModifier(const std::string& word)
		{
			static const char* list[] = { "static", "uniform", "const", "extern", "shared", "volatile", "row_major",
			                              "column_major", "inline", "nointerpolation", "precise", "groupshared" };
			std::string w = Lower(word);
			for (const char* m : list)
				if (w == m)
					return true;
			return false;
		}

		static void Classify(FXParam& p)
		{
			std::string type = Lower(p.type);
			if (type.rfind("texture", 0) == 0)
				p.kind = FXKind::Texture;
			else if (type.rfind("sampler", 0) == 0)
				p.kind = FXKind::Sampler;
			else if (type == "string")
				p.kind = FXKind::String;
			else if (type == "vertexshader" || type == "pixelshader")
				p.kind = FXKind::Other;
			else if (type == "matrix")
			{
				p.kind = FXKind::Numeric;
				p.rows = p.cols = 4;
			}
			else if (type == "vector")
			{
				p.kind = FXKind::Numeric;
				p.cols = 4;
			}
			else
			{
				static const char* bases[] = { "float", "half", "double", "int", "uint", "bool", "dword", "min16float", "min10float" };
				for (const char* base : bases)
				{
					size_t len = std::strlen(base);
					if (type.compare(0, len, base) != 0)
						continue;
					std::string dims = type.substr(len);
					if (dims.empty())
						p.kind = FXKind::Numeric;
					else if (dims.size() == 1 && std::isdigit((unsigned char)dims[0]))
					{
						p.kind = FXKind::Numeric;
						p.cols = dims[0] - '0';
					}
					else if (dims.size() == 3 && dims[1] == 'x' && std::isdigit((unsigned char)dims[0]) && std::isdigit((unsigned char)dims[2]))
					{
						p.kind = FXKind::Numeric;
						p.rows = dims[0] - '0';
						p.cols = dims[2] - '0';
					}
					break;
				}
			}
		}

		// int2 -> float2: Direct3D 9 keeps integer and boolean constants as floats, and the
		// constants have to share one type to be packed into one float4 array
		static std::string FloatType(const std::string& type)
		{
			std::string lower = Lower(type);
			static const char* bases[] = { "int", "uint", "bool", "dword" };
			for (const char* base : bases)
			{
				size_t len = std::strlen(base);
				if (lower.compare(0, len, base) == 0 && (lower.size() == len || std::isdigit((unsigned char)lower[len])))
					return "float" + type.substr(len);
			}
			return type;
		}

		void Declaration()
		{
			size_t start = i;
			bool isStatic = false;
			std::string modifiers;
			while (Peek().type == Token::Ident && IsModifier(Peek().text))
			{
				std::string m = Lower(Peek().text);
				if (m == "static")
					isStatic = true;
				else if (m == "row_major" || m == "column_major")
					modifiers += m + " ";
				i++;
			}
			if (Peek().type != Token::Ident)
			{
				i++;
				return;
			}
			size_t typeToken = i++;
			if (Is("<"))
				i = Match(i) + 1;
			size_t typeEnd = i;
			if (Peek().type != Token::Ident)
			{
				SkipStatement();
				return;
			}
			size_t nameToken = i++;

			if (Is("("))
			{
				Function(start, typeToken, nameToken);
				return;
			}

			FXParam p;
			p.name = t[nameToken].text;
			p.type = Slice(typeToken, typeEnd);
			p.isStatic = isStatic;
			Classify(p);

			std::string arrayText;
			if (Is("["))
			{
				size_t close = Match(i);
				arrayText = Slice(i, close + 1);
				if (close == i + 2 && t[i + 1].type == Token::Number)
					p.arraySize = (int)ParseNumber(t[i + 1].text);
				else if (close == i + 2 && constants.count(t[i + 1].text))
					p.arraySize = constants[t[i + 1].text];
				i = close + 1;
			}
			while (Is(":"))
			{
				i++;
				if (IsWord("register") || IsWord("packoffset"))
				{
					i++;
					if (Is("("))
						i = Match(i) + 1;
				}
				else if (Peek().type == Token::Ident)
				{
					p.semantic = Peek().text;
					i++;
				}
			}
			if (Is("<"))
			{
				size_t close = Match(i);
				Annotations(i, close, p.annotations);
				i = close + 1;
			}
			if (Is("="))
			{
				i++;
				if (IsWord("sampler_state"))
				{
					i++;
					if (Is("{"))
					{
						size_t close = Match(i);
						SamplerState(i, close, p);
						i = close + 1;
					}
				}
				else if (IsWord("compile"))
				{
					// vertexshader vs = compile vs_2_0 VS();
					i += 2;
					size_t func = i;
					while (!AtEnd() && !Is("("))
						i++;
					size_t close = Match(i);
					fx.shaderVariables[p.name] = Slice(func, close + 1);
					i = close + 1;
				}
				else
				{
					size_t from = i;
					int depth = 0;
					while (!AtEnd() && !(depth == 0 && (Is(";") || Is(","))))
					{
						if (Is("{") || Is("("))
							depth++;
						else if (Is("}") || Is(")"))
							depth--;
						i++;
					}
					p.value = Numbers(from, i, &p.text);
				}
			}
			SkipStatement();
			size_t end = t[i - 1].end;

			if (p.kind == FXKind::Numeric)
			{
				size_t count = (size_t)p.Count();
				if (p.value.size() == 1 && count > 1 && p.arraySize == 0)
					p.value.assign(count, p.value[0]); // float4 c = 1;
				p.value.resize(count, 0.0f);
				if (p.isStatic)
				{
					std::string type = Lower(p.type);
					if ((type == "int" || type == "uint") && p.arraySize == 0 && !p.value.empty())
						constants[p.name] = (int)p.value[0];
				}
			}

			size_t from = t[start].begin;
			switch (p.kind)
			{
			case FXKind::Texture:
			case FXKind::String:
			case FXKind::Other:
				edits.push_back({ from, end, "" });
				break;
			case FXKind::Sampler:
				samplerEdits.push_back({ edits.size(), (int)fx.params.size() });
				edits.push_back({ from, end, "" });
				break;
			case FXKind::Numeric:
				if (!p.isStatic)
					edits.push_back({ from, end, modifiers + FloatType(p.type) + " " + p.name + arrayText + ";" });
				break;
			}
			if (p.kind != FXKind::Other || !fx.shaderVariables.count(p.name))
				fx.params.push_back(p);
		}

		void Function(size_t start, size_t typeToken, size_t nameToken)
		{
			FXEffect::Function f;
			f.name = t[nameToken].text;
			f.begin = t[start].begin;
			f.returnBegin = t[typeToken].begin;
			f.returnEnd = t[nameToken - 1].end;
			size_t open = i, close = Match(i);
			f.paramsBegin = t[open].end;
			f.paramsEnd = t[close].begin;
			i = close + 1;
			f.semanticBegin = t[close].end;
			while (!AtEnd() && !Is("{") && !Is(";"))
				i++;
			if (Is(";"))
			{
				i++;
				return; // prototype
			}
			f.semanticEnd = t[i].begin;
			size_t bodyClose = Match(i);
			f.bodyBegin = t[i].begin;
			f.bodyEnd = t[bodyClose].end;
			f.end = f.bodyEnd;
			i = bodyClose + 1;
			fx.functions.push_back(f);
		}

		void SkipStatement()
		{
			int depth = 0;
			while (!AtEnd())
			{
				if (Is("{") || Is("("))
					depth++;
				else if (Is("}") || Is(")"))
					depth--;
				else if (depth <= 0 && Is(";"))
				{
					i++;
					return;
				}
				i++;
			}
		}

		void Technique()
		{
			size_t start = i;
			i++;
			FXTechnique tech;
			if (Peek().type == Token::Ident)
				tech.name = t[i++].text;
			if (Is("<"))
			{
				size_t close = Match(i);
				Annotations(i, close, tech.annotations);
				i = close + 1;
			}
			if (!Is("{"))
				return;
			size_t close = Match(i);
			i++;
			while (i < close)
			{
				if (!IsWord("pass"))
				{
					i++;
					continue;
				}
				i++;
				FXPass pass;
				if (Peek().type == Token::Ident)
					pass.name = t[i++].text;
				if (Is("<"))
				{
					size_t c = Match(i);
					Annotations(i, c, pass.annotations);
					i = c + 1;
				}
				if (!Is("{"))
					continue;
				size_t passClose = Match(i);
				i++;
				while (i < passClose)
					State(pass, passClose);
				i = passClose + 1;
				pass.fixedFunction = pass.vsCall.empty() && pass.psCall.empty() && !pass.vsAsm && !pass.psAsm;
				tech.passes.push_back(pass);
			}
			i = close + 1;
			if (Is(";"))
				i++;
			edits.push_back({ t[start].begin, t[close].end, "" });
			fx.techniques.push_back(tech);
		}

		// Name[index] = value;
		void State(FXPass& pass, size_t passClose)
		{
			if (Peek().type != Token::Ident)
			{
				i++;
				return;
			}
			std::string name = Lower(t[i++].text);
			if (Is("["))
			{
				size_t c = Match(i);
				name += Slice(i, c + 1);
				i = c + 1;
			}
			if (!Is("="))
			{
				while (i < passClose && !Is(";"))
					i++;
				i++;
				return;
			}
			i++;
			bool shader = name == "vertexshader" || name == "pixelshader";
			if (IsWord("compile"))
			{
				i += 2; // compile profile
				size_t func = i;
				while (i < passClose && !Is("("))
					i++;
				size_t c = Match(i);
				(name == "vertexshader" ? pass.vsCall : pass.psCall) = Slice(func, c + 1);
				i = c + 1;
			}
			else if (IsWord("asm"))
			{
				i++;
				if (Is("{"))
					i = Match(i) + 1;
				(name == "vertexshader" ? pass.vsAsm : pass.psAsm) = true;
			}
			else
			{
				size_t from = i;
				int depth = 0;
				while (i < passClose && !(depth == 0 && Is(";")))
				{
					if (Is("{") || Is("("))
						depth++;
					else if (Is("}") || Is(")"))
						depth--;
					i++;
				}
				std::string value = Trim(Slice(from, i));
				if (shader)
				{
					// <vs>, (vs), vs or NULL
					std::string var;
					for (size_t k = from; k < i; k++)
						if (t[k].type == Token::Ident)
						{
							var = t[k].text;
							break;
						}
					auto it = fx.shaderVariables.find(var);
					if (it != fx.shaderVariables.end())
						(name == "vertexshader" ? pass.vsCall : pass.psCall) = it->second;
				}
				else
					pass.states.push_back({ name, value });
			}
			while (i < passClose && !Is(";"))
				i++;
			i++;
		}

		void Run()
		{
			while (!AtEnd())
			{
				if (IsWord("technique") || IsWord("technique9") || IsWord("technique10") || IsWord("technique11"))
					Technique();
				else if (IsWord("struct"))
				{
					i++;
					while (!AtEnd() && !Is("{") && !Is(";"))
						i++;
					if (Is("{"))
						i = Match(i) + 1;
					SkipStatement();
				}
				else if (IsWord("typedef") || IsWord("cbuffer") || IsWord("tbuffer"))
				{
					while (!AtEnd() && !Is("{") && !Is(";"))
						i++;
					if (Is("{"))
						i = Match(i) + 1;
					if (Is(";"))
						i++;
				}
				else if (Is(";"))
					i++;
				else
					Declaration();
			}
		}
	};

	// -----------------------------------------------------------------------
	// entry points: compile arguments bound to the uniform parameters
	// -----------------------------------------------------------------------
	std::vector<std::string> SplitTopLevel(const std::string& text)
	{
		std::vector<std::string> parts;
		int depth = 0;
		std::string current;
		for (char c : text)
		{
			if (c == '(' || c == '[' || c == '{')
				depth++;
			else if (c == ')' || c == ']' || c == '}')
				depth--;
			if (c == ',' && depth == 0)
			{
				parts.push_back(Trim(current));
				current.clear();
			}
			else
				current += c;
		}
		if (!Trim(current).empty())
			parts.push_back(Trim(current));
		return parts;
	}

	struct ParamInfo
	{
		std::string text, name;
		bool isUniform = false;
	};

	ParamInfo ParseFunctionParam(const std::string& text)
	{
		ParamInfo info;
		info.text = text;
		std::vector<Token> tokens = Tokenize(text);
		for (size_t k = 0; k < tokens.size(); k++)
		{
			const Token& tok = tokens[k];
			if (tok.type != Token::Ident)
			{
				if (tok.text == ":" || tok.text == "[" || tok.text == "=")
					break;
				continue;
			}
			if (Lower(tok.text) == "uniform")
				info.isUniform = true;
			info.name = tok.text; // the last identifier before : [ = is the name
		}
		return info;
	}

	// Returns the function to compile for a call like "PS(Samp, 0.25)", generating a copy of
	// the function with the uniform parameters replaced by the arguments when needed
	std::string EntryPoint(FXEffect& fx, const std::string& call, std::string& extra, int& counter, std::string& error)
	{
		size_t open = call.find('('), close = call.rfind(')');
		if (open == std::string::npos || close == std::string::npos || close < open)
		{
			error = "cannot read the shader call " + call;
			return std::string();
		}
		std::string name = Trim(call.substr(0, open));
		std::vector<std::string> args = SplitTopLevel(call.substr(open + 1, close - open - 1));

		for (const FXEffect::Function& f : fx.functions)
		{
			if (f.name != name)
				continue;
			std::vector<ParamInfo> params;
			for (const std::string& p : SplitTopLevel(fx.text.substr(f.paramsBegin, f.paramsEnd - f.paramsBegin)))
				if (Trim(p) != "void")
					params.push_back(ParseFunctionParam(p));
			size_t uniforms = 0;
			for (const ParamInfo& p : params)
				uniforms += p.isUniform ? 1 : 0;
			if (uniforms != args.size())
				continue;
			if (uniforms == 0)
				return name;

			std::map<std::string, std::string> bind;
			std::vector<std::string> kept;
			size_t a = 0;
			for (const ParamInfo& p : params)
			{
				if (!p.isUniform)
				{
					kept.push_back(p.text);
					continue;
				}
				const std::string& arg = args[a++];
				bool simple = std::all_of(arg.begin(), arg.end(), [](char c) { return std::isalnum((unsigned char)c) || c == '_' || c == '.'; });
				bind[p.name] = simple ? arg : "(" + arg + ")";
			}

			std::string body = fx.text.substr(f.bodyBegin, f.bodyEnd - f.bodyBegin);
			std::vector<Token> tokens = Tokenize(body);
			std::string out;
			size_t last = 0;
			for (size_t k = 0; k + 1 < tokens.size(); k++)
			{
				const Token& tok = tokens[k];
				out += body.substr(last, tok.begin - last);
				bool member = k > 0 && tokens[k - 1].text == "." && tokens[k - 1].type == Token::Punct;
				auto it = tok.type == Token::Ident && !member ? bind.find(tok.text) : bind.end();
				out += it != bind.end() ? it->second : body.substr(tok.begin, tok.end - tok.begin);
				last = tok.end;
			}
			out += body.substr(last);

			std::string entry = name + "__dgk" + std::to_string(counter++);
			std::string params2;
			for (size_t k = 0; k < kept.size(); k++)
				params2 += (k ? ", " : "") + kept[k];
			extra += "\n" + fx.text.substr(f.returnBegin, f.returnEnd - f.returnBegin) + " " + entry + "(" + params2 + ")" +
			         fx.text.substr(f.semanticBegin, f.semanticEnd - f.semanticBegin) + out + "\n";
			return entry;
		}
		error = "no function " + name + " with " + std::to_string(args.size()) + " uniform parameters";
		return std::string();
	}

	FXAuto AutoFromSemantic(const std::string& semantic)
	{
		static const std::map<std::string, FXAuto> table = {
			{ "world", FXAuto::World }, { "view", FXAuto::View }, { "projection", FXAuto::Projection },
			{ "worldview", FXAuto::WorldView }, { "viewprojection", FXAuto::ViewProjection },
			{ "worldviewprojection", FXAuto::WorldViewProjection },
			// DBPro hands the "IT" matrices out as plain inverses
			{ "worldviewit", FXAuto::WorldViewInverse }, { "worldit", FXAuto::WorldInverse }, { "viewit", FXAuto::ViewInverse },
			{ "worldinverse", FXAuto::WorldInverse }, { "worldtranspose", FXAuto::WorldTranspose },
			{ "worldinversetranspose", FXAuto::WorldInverseTranspose }, { "viewinverse", FXAuto::ViewInverse },
			{ "viewtranspose", FXAuto::ViewTranspose }, { "viewinversetranspose", FXAuto::ViewInverseTranspose },
			{ "projectiontranspose", FXAuto::ProjectionTranspose }, { "worldviewtranspose", FXAuto::WorldViewTranspose },
			{ "viewprojectiontranspose", FXAuto::ViewProjectionTranspose },
			{ "worldviewprojectiontranspose", FXAuto::WorldViewProjectionTranspose },
			{ "worldviewinverse", FXAuto::WorldViewInverse },
			{ "cameraposition", FXAuto::CameraPosition }, { "eyeposition", FXAuto::CameraPosition },
			{ "clipplane", FXAuto::ClipPlane }, { "time", FXAuto::Time }, { "sintime", FXAuto::SinTime },
			{ "deltatime", FXAuto::DeltaTime }, { "uvscaling", FXAuto::UVScaling }, { "alphaoverride", FXAuto::AlphaOverride },
			{ "bonecount", FXAuto::BoneCount }, { "bonematrixpalette", FXAuto::BonePalette }, { "viewsize", FXAuto::ViewSize },
		};
		auto it = table.find(Lower(semantic));
		return it != table.end() ? it->second : FXAuto::None;
	}

	void AssignAutoValues(FXEffect& fx)
	{
		for (FXParam& p : fx.params)
		{
			if (p.kind != FXKind::Numeric || p.isStatic)
				continue;
			if (!p.semantic.empty())
				p.autoValue = AutoFromSemantic(p.semantic);
			if (p.Annotation("UIDirectional"))
				p.autoValue = FXAuto::LightDirection;
			if (p.Annotation("UIDirectionalInv"))
				p.autoValue = FXAuto::LightDirectionInverse;
			if (p.Annotation("UIPosition"))
				p.autoValue = FXAuto::LightPosition;
			const FXAnnotation* object = p.Annotation("Object");
			if (object == nullptr)
				object = p.Annotation("UIObject");
			if (object != nullptr)
			{
				std::string type = Lower(object->text);
				if (type == "directionallight")
					p.autoValue = FXAuto::LightDirection;
				else if (type == "pointlight" || type == "spotlight")
					p.autoValue = FXAuto::LightPosition;
			}
		}
	}

	// Which texture each texture parameter shows, following DBPro's ParseEffect
	void AssignTextures(FXEffect& fx)
	{
		int meshTextures = 0, effectTextures = 0;
		for (FXParam& p : fx.params)
		{
			if (p.kind != FXKind::Texture)
				continue;
			const FXAnnotation* name = p.Annotation("ResourceName");
			if (name == nullptr)
				name = p.Annotation("Name");
			if (name == nullptr)
				name = p.Annotation("File");
			if (Lower(p.semantic) == "rendercolortarget")
			{
				p.renderTarget = true;
				meshTextures++;
				continue;
			}
			if (fx.useDefaultTextures)
			{
				std::string type = Lower(p.Annotation("ResourceType") ? p.Annotation("ResourceType")->text : "");
				if (name != nullptr && !name->text.empty() && (type.empty() || type == "2d"))
				{
					int w = 0, h = 0;
					p.texture = LoadModelTexture(fx.dir, name->text, &w, &h);
				}
				if (p.texture == 0)
					p.meshStage = effectTextures; // "dynamic": the object's own texture
				effectTextures++;
			}
			else
				p.meshStage = meshTextures++;
		}
		// samplers without a texture read the stage of their own number
		int samplerIndex = 0;
		for (FXParam& p : fx.params)
		{
			if (p.kind != FXKind::Sampler)
				continue;
			if (p.samplerTexture.empty())
				p.meshStage = samplerIndex;
			samplerIndex++;
		}
	}

	std::string SamplerGLType(const FXEffect& fx, const FXParam& sampler)
	{
		std::string type = Lower(sampler.type);
		if (type == "sampler2d" || type == "samplercube" || type == "sampler3d" || type == "sampler1d")
			return type == "samplercube" ? "samplerCUBE" : type == "sampler3d" ? "sampler3D" : type == "sampler1d" ? "sampler1D" : "sampler2D";
		int t = fx.FindParam(sampler.samplerTexture);
		if (t >= 0)
		{
			const FXParam& texture = fx.params[t];
			std::string ttype = Lower(texture.type);
			const FXAnnotation* a = texture.Annotation("ResourceType");
			if (a == nullptr)
				a = texture.Annotation("Type");
			if (a == nullptr)
				a = texture.Annotation("TextureType");
			std::string atype = a ? Lower(a->text) : "";
			if (ttype == "texturecube" || atype == "cube")
				return "samplerCUBE";
			if (ttype == "texture3d" || atype == "volume" || atype == "3d")
				return "sampler3D";
		}
		return "sampler2D";
	}

#ifdef DGK_HLSL
	using CompiledStage = HLSLStage;
	using StageVar = HLSLStageVar;

	CompiledStage CompileStage(const std::string& source, const std::string& entry, bool vertex)
	{
		return CompileHLSLStage(source, entry, vertex);
	}

	void InsertAfterVersion(std::string& glsl, const std::string& text)
	{
		// after "#version" and, in GLSL ES, the default precisions
		size_t at = 0;
		while (glsl.compare(at, 8, "#version") == 0 || glsl.compare(at, 10, "precision ") == 0)
		{
			size_t line = glsl.find('\n', at);
			if (line == std::string::npos)
				break;
			at = line + 1;
		}
		glsl.insert(at, text);
	}

	void InsertAtMainEnd(std::string& glsl, const std::string& text)
	{
		size_t brace = glsl.find_last_of('}');
		if (brace != std::string::npos)
			glsl.insert(brace, text);
	}

	std::string ConvertVarying(const std::string& from, const std::string& fromType, const std::string& toType)
	{
		auto size = [](const std::string& type) {
			return type.size() > 3 && std::isdigit((unsigned char)type.back()) ? type.back() - '0' : 1;
		};
		int n = size(fromType), m = size(toType);
		if (n == m)
			return from;
		if (m < n)
			return from + "." + std::string("xyzw").substr(0, m);
		std::string pad;
		for (int k = n; k < m; k++)
			pad += k == 3 ? ", 1.0" : ", 0.0";
		return toType + "(" + from + pad + ")";
	}

	// The fragment shader reads the vertex shader's outputs: same names, any size
	bool LinkStages(CompiledStage& vs, CompiledStage& ps, std::string& error)
	{
		bool position = false;
		for (const StageVar& v : vs.outputs)
			position |= v.key == "POSITION0";
		if (!position)
		{
			error = "the vertex shader writes no POSITION";
			return false;
		}
		std::string& v = vs.glsl;
		InsertAfterVersion(v, "uniform vec3 dgkClipFix;\n");
		const std::string fixup = "gl_Position.z = 2.0 * gl_Position.z - gl_Position.w;";
		size_t at = v.find(fixup);
		if (at != std::string::npos)
			v.erase(at, fixup.size());
		InsertAtMainEnd(v, "    gl_Position = dgkv_POSITION0;\n    gl_Position.xy += vec2(dgkClipFix.x, -dgkClipFix.y) * gl_Position.w;\n    gl_Position.y *= dgkClipFix.z;\n    gl_Position.z = 2.0 * gl_Position.z - gl_Position.w;\n");

		std::string& p = ps.glsl;
		std::string declarations, assignments;
		for (const StageVar& in : ps.inputs)
		{
			std::regex declaration("(layout\\(location = \\d+\\) )?(flat |noperspective )?in (\\w+) dgkp_" + in.key + ";");
			p = std::regex_replace(p, declaration, "$3 dgkp_" + in.key + ";");
			const StageVar* source = nullptr;
			for (const StageVar& out : vs.outputs)
				if (out.key == in.key)
					source = &out;
			if (source != nullptr)
				assignments += "    dgkp_" + in.key + " = " + ConvertVarying("dgkv_" + in.key, source->type, in.type) + ";\n";
			else
				assignments += "    dgkp_" + in.key + " = " + in.type + "(0.0);\n";
		}
		for (const StageVar& out : vs.outputs)
			declarations += "in " + out.type + " dgkv_" + out.key + ";\n";
		InsertAfterVersion(p, declarations + "uniform int dgkAlphaTest;\nuniform float dgkAlphaRef;\n");
		size_t main = p.find("void main()");
		size_t brace = main == std::string::npos ? std::string::npos : p.find('{', main);
		if (brace != std::string::npos)
			p.insert(brace + 2, assignments);
		if (p.find("dgkOut0") != std::string::npos)
			InsertAtMainEnd(p, "    if (dgkAlphaTest != 0 && dgkOut0.a * 255.0 <= dgkAlphaRef)\n        discard;\n");
		return true;
	}

	bool CompileTechnique(FXEffect& fx, FXTechnique& tech)
	{
		if (tech.compiled)
			return tech.valid;
		tech.compiled = true;
		tech.valid = !tech.passes.empty();
		std::map<std::string, CompiledStage> cache;
		std::map<std::pair<std::string, std::string>, FXPass*> programs;
		auto stage = [&](const std::string& entry, bool vertex) -> CompiledStage& {
			std::string key = (vertex ? "V:" : "P:") + entry;
			auto it = cache.find(key);
			if (it == cache.end())
				it = cache.emplace(key, CompileStage(fx.source, entry, vertex)).first;
			return it->second;
		};

		for (FXPass& pass : tech.passes)
		{
			if (pass.fixedFunction)
				continue;
			if (pass.vsAsm || pass.psAsm)
			{
				fx.error = "technique " + tech.name + ": assembly shaders are not supported";
				tech.valid = false;
				break;
			}
			if (pass.vsEntry.empty() || pass.psEntry.empty())
			{
				fx.error = "technique " + tech.name + ", pass " + pass.name + ": needs both a vertex and a pixel shader";
				tech.valid = false;
				break;
			}
			auto shared = programs.find({ pass.vsEntry, pass.psEntry });
			if (shared != programs.end())
			{
				FXPass& other = *shared->second;
				pass.program = other.program;
				pass.vsUniforms = other.vsUniforms;
				pass.psUniforms = other.psUniforms;
				pass.samplers = other.samplers;
				pass.clipFixLocation = other.clipFixLocation;
				pass.alphaTestLocation = other.alphaTestLocation;
				pass.alphaRefLocation = other.alphaRefLocation;
				continue;
			}
			CompiledStage vs = stage(pass.vsEntry, true);
			CompiledStage ps = stage(pass.psEntry, false);
			std::string error = !vs.ok ? vs.error : !ps.ok ? ps.error : std::string();
			if (error.empty())
				LinkStages(vs, ps, error);
			if (error.empty())
			{
				pass.program = rlLoadShaderProgram(vs.glsl.c_str(), ps.glsl.c_str());
				if (pass.program == 0)
				{
					error = "the translated GLSL does not compile";
					if (std::getenv("DGK_FX_DUMP") == nullptr)
						error += " (set DGK_FX_DUMP=1 to print it)";
				}
			}
			if (std::getenv("DGK_FX_DUMP") != nullptr)
				std::cerr << "--- " << fx.file << " " << tech.name << "/" << pass.name << " VS\n" << vs.glsl << "\n--- PS\n" << ps.glsl << "\n";
			if (!error.empty())
			{
				fx.error = "technique " + tech.name + ", pass " + pass.name + ": " + error;
				tech.valid = false;
				break;
			}

			auto uniforms = [&](const CompiledStage& compiled, FXStageUniforms& target, const char* name) {
				target.vec4Count = compiled.vec4Count;
				target.location = compiled.vec4Count > 0 ? rlGetLocationUniform(pass.program, name) : -1;
				for (const HLSLUniformMember& m : compiled.members)
				{
					FXUniformMember member;
					member.param = fx.FindParam(m.name);
					member.offset = m.offset;
					member.vecsize = m.vecsize;
					member.columns = m.columns;
					member.arraySize = m.arraySize;
					member.arrayStride = m.arrayStride;
					member.matrixStride = m.matrixStride;
					member.rowMajor = m.rowMajor;
					if (member.param >= 0)
						target.members.push_back(member);
				}
			};
			uniforms(vs, pass.vsUniforms, "dgkVS");
			uniforms(ps, pass.psUniforms, "dgkPS");
			std::set<std::string> seen;
			int unit = 0;
			rlEnableShader(pass.program);
			for (const std::vector<std::string>* list : { &vs.samplers, &ps.samplers })
				for (const std::string& name : *list)
				{
					if (!seen.insert(name).second)
						continue;
					FXSamplerBinding binding;
					binding.param = fx.FindParam(name);
					binding.location = rlGetLocationUniform(pass.program, name.c_str());
					binding.unit = unit++;
					if (binding.location >= 0)
						rlSetUniform(binding.location, &binding.unit, RL_SHADER_UNIFORM_INT, 1);
					pass.samplers.push_back(binding);
				}
			rlDisableShader();
			pass.clipFixLocation = rlGetLocationUniform(pass.program, "dgkClipFix");
			pass.alphaTestLocation = rlGetLocationUniform(pass.program, "dgkAlphaTest");
			pass.alphaRefLocation = rlGetLocationUniform(pass.program, "dgkAlphaRef");
			programs[{ pass.vsEntry, pass.psEntry }] = &pass;
		}
		if (!tech.valid)
		{
			std::set<unsigned int> released;
			for (FXPass& pass : tech.passes)
			{
				if (pass.program != 0 && released.insert(pass.program).second)
					rlUnloadShaderProgram(pass.program);
				pass.program = 0;
			}
		}
		return tech.valid;
	}
#else
	bool CompileTechnique(FXEffect& fx, FXTechnique& tech)
	{
		tech.compiled = true;
		tech.valid = false;
		fx.error = "built without HLSL support (DGK_HLSL)";
		return false;
	}
#endif

	// -----------------------------------------------------------------------
	// drawing
	// -----------------------------------------------------------------------
	bool StateBool(const std::string& value)
	{
		std::string v = Lower(Trim(value));
		if (v == "true")
			return true;
		if (v == "false")
			return false;
		return std::strtol(v.c_str(), nullptr, 0) != 0;
	}

	int StateInt(const std::string& value, const std::map<std::string, int>& names, int fallback)
	{
		std::string v = Lower(Trim(value));
		auto it = names.find(v);
		if (it != names.end())
			return it->second;
		if (!v.empty() && (std::isdigit((unsigned char)v[0]) || v[0] == '-'))
			return (int)std::strtol(v.c_str(), nullptr, 0);
		return fallback;
	}

	int GLBlend(int d3d)
	{
		switch (d3d)
		{
		case 1: return 0;          // ZERO
		case 2: return 1;          // ONE
		case 3: return 0x0300;     // SRCCOLOR
		case 4: return 0x0301;     // INVSRCCOLOR
		case 5: return 0x0302;     // SRCALPHA
		case 6: return 0x0303;     // INVSRCALPHA
		case 7: return 0x0304;     // DESTALPHA
		case 8: return 0x0305;     // INVDESTALPHA
		case 9: return 0x0306;     // DESTCOLOR
		case 10: return 0x0307;    // INVDESTCOLOR
		case 11: return 0x0308;    // SRCALPHASAT
		default: return 1;
		}
	}

	const std::map<std::string, int> blendNames = {
		{ "zero", 1 }, { "one", 2 }, { "srccolor", 3 }, { "invsrccolor", 4 }, { "srcalpha", 5 }, { "invsrcalpha", 6 },
		{ "destalpha", 7 }, { "invdestalpha", 8 }, { "destcolor", 9 }, { "invdestcolor", 10 }, { "srcalphasat", 11 },
	};
	const std::map<std::string, int> cullNames = { { "none", 1 }, { "cw", 2 }, { "ccw", 3 } };
	const std::map<std::string, int> fillNames = { { "point", 1 }, { "wireframe", 2 }, { "solid", 3 } };

	struct AlphaTest
	{
		bool on = false;
		float ref = 0.0f;
	};

	AlphaTest ApplyStates(const FXPass& pass, const FXDrawContext& context)
	{
		AlphaTest alpha;
		const std::string* blendOn = pass.State("alphablendenable");
		if (blendOn != nullptr)
		{
			if (StateBool(*blendOn))
			{
				const std::string* src = pass.State("srcblend");
				const std::string* dst = pass.State("destblend");
				int s = GLBlend(src ? StateInt(*src, blendNames, 2) : 2);
				int d = GLBlend(dst ? StateInt(*dst, blendNames, 1) : 1);
				rlEnableColorBlend();
				rlSetBlendFactors(s, d, 0x8006);
				rlSetBlendMode(RL_BLEND_CUSTOM);
			}
			else
				rlDisableColorBlend();
		}
		if (const std::string* z = pass.State("zenable"))
			StateBool(*z) ? rlEnableDepthTest() : rlDisableDepthTest();
		if (const std::string* z = pass.State("zwriteenable"))
			StateBool(*z) ? rlEnableDepthMask() : rlDisableDepthMask();
		if (const std::string* cull = pass.State("cullmode"))
		{
			int mode = StateInt(*cull, cullNames, 3);
			if (mode == 1)
				rlDisableBackfaceCulling();
			else
			{
				// as the engine's own drawing: Direct3D's counter-clockwise culling
				bool ccw = mode == 3;
				rlEnableBackfaceCulling();
				rlSetCullFace(ccw == context.flipY ? RL_CULL_FACE_BACK : RL_CULL_FACE_FRONT);
			}
		}
		if (const std::string* fill = pass.State("fillmode"))
			StateInt(*fill, fillNames, 3) == 2 ? rlEnableWireMode() : rlDisableWireMode();
		if (const std::string* mask = pass.State("colorwriteenable"))
		{
			int m = StateInt(*mask, {}, 15);
			rlColorMask(m & 1, m & 2, m & 4, m & 8);
		}
		if (const std::string* test = pass.State("alphatestenable"))
			alpha.on = StateBool(*test);
		if (const std::string* ref = pass.State("alpharef"))
			alpha.ref = (float)StateInt(*ref, {}, 0);
		return alpha;
	}

	void SetMatrixValue(FXParam& p, const Matrix& m)
	{
		float d[16];
		MatrixToD3D(m, d);
		int elements = p.arraySize > 0 ? p.arraySize : 1;
		for (int e = 0; e < elements; e++)
			for (int r = 0; r < p.rows; r++)
				for (int c = 0; c < p.cols; c++)
				{
					size_t index = (size_t)(e * p.ElementSize() + r * p.cols + c);
					if (index < p.value.size())
						p.value[index] = r < 4 && c < 4 ? d[r * 4 + c] : 0.0f;
				}
	}

	void SetVectorValue(FXParam& p, float x, float y, float z, float w)
	{
		float v[4] = { x, y, z, w };
		for (size_t k = 0; k < p.value.size() && k < 4; k++)
			p.value[k] = v[k];
	}

	void Normalize4(float* v)
	{
		float length = std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2] + v[3] * v[3]);
		if (length > 0.0f)
			for (int k = 0; k < 4; k++)
				v[k] /= length;
	}

	void UpdateAutoValues(FXEffect& fx, const FXDrawContext& context)
	{
		static double lastTime = GetTime();
		const Matrix& W = context.world;
		const Matrix& V = context.view;
		const Matrix& P = context.projection;
		Matrix WV = MatMul(W, V), VP = MatMul(V, P), WVP = MatMul(WV, P);
		Matrix Wi = MatrixInvert(W), Vi = MatrixInvert(V), WVi = MatrixInvert(WV);
		auto main = [&](FXParam& p, Matrix m) { SetMatrixValue(p, fx.transpose ? MatrixTranspose(m) : m); };

		// light 0, as DBPro reads it from the device
		DGKLight light;
		auto lit = lightRef.find(0);
		if (lit != lightRef.end())
			light = lit->second;
		float dir[4], pos[4];
		if (light.type == 3)
		{
			Vector3 d = Vector3Normalize(light.direction);
			dir[0] = d.x; dir[1] = d.y; dir[2] = d.z; dir[3] = 0.0f;
			pos[0] = -1000.0f * light.direction.x; pos[1] = -1000.0f * light.direction.y; pos[2] = -1000.0f * light.direction.z; pos[3] = 1.0f;
		}
		else
		{
			Vector3 w = MatrixTranslation(W);
			dir[0] = w.x - light.position.x; dir[1] = w.y - light.position.y; dir[2] = w.z - light.position.z; dir[3] = 1.0f;
			pos[0] = light.position.x; pos[1] = light.position.y; pos[2] = light.position.z; pos[3] = 1.0f;
		}

		double now = GetTime();
		for (FXParam& p : fx.params)
		{
			switch (p.autoValue)
			{
			case FXAuto::None: break;
			case FXAuto::World: main(p, W); break;
			case FXAuto::View: main(p, V); break;
			case FXAuto::Projection: main(p, P); break;
			case FXAuto::WorldView: main(p, WV); break;
			case FXAuto::ViewProjection: main(p, VP); break;
			case FXAuto::WorldViewProjection: main(p, WVP); break;
			case FXAuto::WorldInverse: main(p, Wi); break;
			case FXAuto::ViewInverse: main(p, Vi); break;
			case FXAuto::WorldViewInverse: main(p, WVi); break;
			case FXAuto::WorldTranspose: SetMatrixValue(p, MatrixTranspose(W)); break;
			case FXAuto::ViewTranspose: SetMatrixValue(p, MatrixTranspose(V)); break;
			case FXAuto::ProjectionTranspose: SetMatrixValue(p, MatrixTranspose(P)); break;
			case FXAuto::WorldViewTranspose: SetMatrixValue(p, MatrixTranspose(WV)); break;
			case FXAuto::ViewProjectionTranspose: SetMatrixValue(p, MatrixTranspose(VP)); break;
			case FXAuto::WorldViewProjectionTranspose: SetMatrixValue(p, MatrixTranspose(WVP)); break;
			case FXAuto::WorldInverseTranspose: SetMatrixValue(p, MatrixTranspose(Wi)); break;
			case FXAuto::ViewInverseTranspose: SetMatrixValue(p, MatrixTranspose(Vi)); break;
			case FXAuto::CameraPosition:
			{
				Vector3 eye = MatrixTranslation(Vi);
				SetVectorValue(p, eye.x, eye.y, eye.z, 1.0f);
				break;
			}
			case FXAuto::ClipPlane: SetVectorValue(p, 0, 0, 0, 0); break;
			case FXAuto::Time: SetVectorValue(p, (float)now, 0, 0, 0); break;
			case FXAuto::SinTime: SetVectorValue(p, (float)std::sin(now), 0, 0, 0); break;
			case FXAuto::DeltaTime: SetVectorValue(p, (float)(now - lastTime), 0, 0, 0); break;
			case FXAuto::UVScaling: SetVectorValue(p, 1, 1, 0, 0); break;
			case FXAuto::AlphaOverride: SetVectorValue(p, context.alpha, 0, 0, 0); break;
			case FXAuto::BoneCount: SetVectorValue(p, 0, 0, 0, 0); break;
			case FXAuto::BonePalette: SetMatrixValue(p, MatrixIdentity()); break; // skinning runs on the CPU
			case FXAuto::LightDirection: SetVectorValue(p, dir[0], dir[1], dir[2], dir[3]); break;
			case FXAuto::LightPosition: SetVectorValue(p, pos[0], pos[1], pos[2], pos[3]); break;
			case FXAuto::LightDirectionInverse:
			{
				float wi[16], v[4];
				MatrixToD3D(Wi, wi);
				for (int j = 0; j < 4; j++)
					v[j] = dir[0] * wi[j] + dir[1] * wi[4 + j] + dir[2] * wi[8 + j] + dir[3] * wi[12 + j];
				Normalize4(v);
				SetVectorValue(p, v[0], v[1], v[2], v[3]);
				break;
			}
			case FXAuto::ViewSize: SetVectorValue(p, context.viewSize.x, context.viewSize.y, 0, 0); break;
			}
		}
		lastTime = now;
	}

	void UploadUniforms(const FXEffect& fx, const FXStageUniforms& stage)
	{
		if (stage.location < 0 || stage.vec4Count <= 0)
			return;
		std::vector<float> buffer((size_t)stage.vec4Count * 4, 0.0f);
		auto put = [&](size_t byteOffset, float value) {
			size_t index = byteOffset / 4;
			if (index < buffer.size())
				buffer[index] = value;
		};
		for (const FXUniformMember& m : stage.members)
		{
			const FXParam& p = fx.params[m.param];
			int elements = m.arraySize > 0 ? m.arraySize : 1;
			for (int e = 0; e < elements; e++)
			{
				size_t base = m.offset + (size_t)e * m.arrayStride;
				size_t first = (size_t)e * p.ElementSize();
				if (m.columns <= 1)
				{
					for (int k = 0; k < m.vecsize; k++)
						if (first + k < p.value.size())
							put(base + k * 4, p.value[first + k]);
				}
				else
				{
					// SPIR-V column c holds HLSL row c (glslang swaps them)
					for (int c = 0; c < m.columns; c++)
						for (int r = 0; r < m.vecsize; r++)
						{
							size_t index = first + (size_t)(c * p.cols + r);
							if (index >= p.value.size() || r >= p.cols)
								continue;
							size_t at = m.rowMajor ? base + r * m.matrixStride + c * 4 : base + c * m.matrixStride + r * 4;
							put(at, p.value[index]);
						}
				}
			}
		}
		rlSetUniform(stage.location, buffer.data(), RL_SHADER_UNIFORM_VEC4, stage.vec4Count);
	}

	void BindSampler(const FXEffect& fx, const FXSamplerBinding& binding, const FXDrawContext& context)
	{
		if (binding.location < 0)
			return;
		unsigned int id = 0;
		bool mipmaps = false;
		const FXParam* sampler = binding.param >= 0 ? &fx.params[binding.param] : nullptr;
		int textureParam = sampler ? fx.FindParam(sampler->samplerTexture) : -1;
		int stage = sampler ? sampler->meshStage : -1;
		if (textureParam >= 0)
		{
			const FXParam& texture = fx.params[textureParam];
			if (texture.renderTarget && texture.target.id != 0)
				id = texture.target.texture.id;
			else if (texture.texture != 0)
			{
				id = texture.texture;
				mipmaps = true;
			}
			else
				stage = texture.meshStage;
		}
		if (id == 0 && stage >= 0 && stage < 8)
		{
			id = context.stages[stage].id;
			mipmaps = context.stages[stage].mipmaps;
		}
		if (id == 0)
			id = rlGetTextureIdDefault();

		auto state = [&](const char* name) -> std::string {
			if (sampler == nullptr)
				return std::string();
			auto it = sampler->samplerStates.find(name);
			return it != sampler->samplerStates.end() ? it->second : std::string();
		};
		auto wrap = [](const std::string& mode) {
			if (mode == "clamp" || mode == "border" || mode == "3" || mode == "4")
				return RL_TEXTURE_WRAP_CLAMP;
			if (mode == "mirror" || mode == "2")
				return RL_TEXTURE_WRAP_MIRROR_REPEAT;
			if (mode == "mirroronce" || mode == "5")
				return RL_TEXTURE_WRAP_MIRROR_CLAMP;
			return RL_TEXTURE_WRAP_REPEAT;
		};
		std::string minFilter = state("minfilter"), magFilter = state("magfilter"), mipFilter = state("mipfilter");
		bool minLinear = minFilter.empty() || (minFilter != "point" && minFilter != "1");
		bool magLinear = magFilter.empty() || (magFilter != "point" && magFilter != "1");
		bool useMips = mipmaps && mipFilter != "none" && mipFilter != "0";

		rlActiveTextureSlot(binding.unit);
		rlTextureParameters(id, RL_TEXTURE_WRAP_S, wrap(state("addressu")));
		rlTextureParameters(id, RL_TEXTURE_WRAP_T, wrap(state("addressv")));
		rlTextureParameters(id, RL_TEXTURE_MIN_FILTER, useMips ? (minLinear ? RL_TEXTURE_FILTER_MIP_LINEAR : RL_TEXTURE_FILTER_MIP_NEAREST)
		                                                       : (minLinear ? RL_TEXTURE_FILTER_LINEAR : RL_TEXTURE_FILTER_NEAREST));
		rlTextureParameters(id, RL_TEXTURE_MAG_FILTER, magLinear ? RL_TEXTURE_FILTER_LINEAR : RL_TEXTURE_FILTER_NEAREST);
		rlActiveTextureSlot(binding.unit);
		rlEnableTexture(id);
	}

	std::string ReadFile(const std::string& file)
	{
		std::ifstream in(file, std::ios::binary);
		if (!in)
			return std::string();
		std::stringstream buffer;
		buffer << in.rdbuf();
		return buffer.str();
	}
}

// ---------------------------------------------------------------------------
// public
// ---------------------------------------------------------------------------
const FXAnnotation* FXParam::Annotation(const char* name) const { return FindAnnotation(annotations, name); }
const FXAnnotation* FXPass::Annotation(const char* name) const { return FindAnnotation(annotations, name); }
const FXAnnotation* FXTechnique::Annotation(const char* name) const { return FindAnnotation(annotations, name); }

const std::string* FXPass::State(const char* name) const
{
	for (const auto& [key, value] : states)
		if (key == name)
			return &value;
	return nullptr;
}

int FXEffect::FindParam(const std::string& name) const
{
	for (size_t k = 0; k < params.size(); k++)
		if (params[k].name == name)
			return (int)k;
	return -1;
}

bool FXSupported()
{
#ifdef DGK_HLSL
	return true;
#else
	return false;
#endif
}

std::shared_ptr<FXEffect> LoadFXEffect(const std::string& file, bool useDefaultTextures)
{
	auto fx = std::make_shared<FXEffect>();
	fx->file = file;
	fx->dir = std::filesystem::path(file).parent_path().string();
	fx->useDefaultTextures = useDefaultTextures;
	fx->text = ReadFile(file);
	if (fx->text.empty())
		return nullptr;

	Parser parser(*fx);
	parser.Run();
	for (auto& [edit, param] : parser.samplerEdits)
		parser.edits[edit].text = "uniform " + SamplerGLType(*fx, fx->params[param]) + " " + fx->params[param].name + ";";
	std::sort(parser.edits.begin(), parser.edits.end(), [](const Edit& a, const Edit& b) { return a.begin < b.begin; });
	size_t last = 0;
	for (const Edit& edit : parser.edits)
	{
		if (edit.begin < last)
			continue;
		fx->source += fx->text.substr(last, edit.begin - last) + edit.text;
		last = edit.end;
	}
	fx->source += fx->text.substr(last);

	AssignAutoValues(*fx);
	AssignTextures(*fx);

	// entry points for every pass, generated functions appended to the source
	std::string extra;
	int counter = 0;
	for (FXTechnique& tech : fx->techniques)
		for (FXPass& pass : tech.passes)
		{
			std::string error;
			if (!pass.vsCall.empty())
				pass.vsEntry = EntryPoint(*fx, pass.vsCall, extra, counter, error);
			if (!pass.psCall.empty())
				pass.psEntry = EntryPoint(*fx, pass.psCall, extra, counter, error);
			if (!error.empty() && fx->error.empty())
				fx->error = error;
		}
	fx->source += extra;

	for (size_t k = 0; k < fx->techniques.size(); k++)
		if (CompileTechnique(*fx, fx->techniques[k]))
		{
			fx->technique = (int)k;
			fx->error.clear();
			break;
		}
	if (fx->technique < 0 && fx->error.empty())
		fx->error = "the effect has no technique";
	return fx;
}

void UnloadFXEffect(FXEffect& effect)
{
	std::set<unsigned int> released;
	for (FXTechnique& tech : effect.techniques)
		for (FXPass& pass : tech.passes)
		{
			if (pass.program != 0 && released.insert(pass.program).second)
				rlUnloadShaderProgram(pass.program);
			pass.program = 0;
		}
	for (FXParam& p : effect.params)
		if (p.target.id != 0)
		{
			UnloadRenderTexture(p.target);
			p.target = {};
		}
	effect.technique = -1;
}

bool SetFXTechnique(FXEffect& effect, const std::string& name)
{
	for (size_t k = 0; k < effect.techniques.size(); k++)
		if (effect.techniques[k].name == name)
		{
			if (!CompileTechnique(effect, effect.techniques[k]))
				return false;
			effect.technique = (int)k;
			return true;
		}
	return false;
}

void SetFXValue(FXEffect& effect, const std::string& name, const float* values, int count)
{
	int index = effect.FindParam(name);
	if (index < 0 || effect.params[index].kind != FXKind::Numeric)
		return;
	FXParam& p = effect.params[index];
	if (count == 16 && p.cols < 4)
	{
		// a matrix: the upper left rows x cols of the 4x4
		for (int r = 0; r < p.rows; r++)
			for (int c = 0; c < p.cols; c++)
				if ((size_t)(r * p.cols + c) < p.value.size())
					p.value[r * p.cols + c] = values[r * 4 + c];
		return;
	}
	for (int k = 0; k < count && (size_t)k < p.value.size(); k++)
		p.value[k] = values[k];
}

void PrepareFXTargets(FXEffect& effect, int width, int height)
{
	for (FXParam& p : effect.params)
	{
		if (!p.renderTarget)
			continue;
		int w = width, h = height;
		if (const FXAnnotation* ratio = p.Annotation("ViewportRatio"); ratio && ratio->numbers.size() >= 2)
		{
			w = (int)(width * ratio->numbers[0]);
			h = (int)(height * ratio->numbers[1]);
		}
		else
		{
			if (const FXAnnotation* a = p.Annotation("Width"); a && !a->numbers.empty())
				w = (int)a->numbers[0];
			if (const FXAnnotation* a = p.Annotation("Height"); a && !a->numbers.empty())
				h = (int)a->numbers[0];
		}
		w = std::max(w, 1);
		h = std::max(h, 1);
		if (p.target.id != 0 && p.target.texture.width == w && p.target.texture.height == h)
			continue;
		if (p.target.id != 0)
			UnloadRenderTexture(p.target);
		p.target = LoadRenderTexture(w, h);
	}
}

bool BeginFXPass(FXEffect& effect, int passIndex, const FXDrawContext& context)
{
	FXTechnique* tech = effect.Current();
	if (tech == nullptr || passIndex < 0 || passIndex >= (int)tech->passes.size())
		return false;
	FXPass& pass = tech->passes[passIndex];
	if (pass.program == 0)
		return false;

	AlphaTest alpha = ApplyStates(pass, context);
	rlEnableShader(pass.program); // after the blend states: changing them flushes raylib's batch
	UpdateAutoValues(effect, context);
	UploadUniforms(effect, pass.vsUniforms);
	UploadUniforms(effect, pass.psUniforms);
	// Direct3D 9 samples a pixel at its top left corner, OpenGL at its centre: moving the
	// geometry half a pixel right and down covers the pixels Direct3D would (so the shaders'
	// own half pixel corrections line texels up as they do there), then flip for images.
	// A hair less than half: an edge Direct3D puts exactly on a pixel's sample point stays
	// inside, whichever way OpenGL's fill rule treats it (wined3d does the same)
	const float half = 63.0f / 64.0f; // of the 2 / size clip units per pixel
	float clipFix[3] = { context.viewSize.x > 0.0f ? half / context.viewSize.x : 0.0f,
	                     context.viewSize.y > 0.0f ? half / context.viewSize.y : 0.0f,
	                     context.flipY ? -1.0f : 1.0f };
	if (pass.clipFixLocation >= 0)
		rlSetUniform(pass.clipFixLocation, clipFix, RL_SHADER_UNIFORM_VEC3, 1);
	int test = alpha.on ? 1 : 0;
	if (pass.alphaTestLocation >= 0)
		rlSetUniform(pass.alphaTestLocation, &test, RL_SHADER_UNIFORM_INT, 1);
	if (pass.alphaRefLocation >= 0)
		rlSetUniform(pass.alphaRefLocation, &alpha.ref, RL_SHADER_UNIFORM_FLOAT, 1);
	for (const FXSamplerBinding& binding : pass.samplers)
		BindSampler(effect, binding, context);
	return true;
}

void EndFXPass(FXEffect& effect, int passIndex)
{
	FXTechnique* tech = effect.Current();
	if (tech != nullptr && passIndex >= 0 && passIndex < (int)tech->passes.size())
		for (const FXSamplerBinding& binding : tech->passes[passIndex].samplers)
		{
			rlActiveTextureSlot(binding.unit);
			rlDisableTexture();
		}
	rlActiveTextureSlot(0);
	rlColorMask(true, true, true, true);
}
