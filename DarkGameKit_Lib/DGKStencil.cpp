// Stencil buffer access (see DGKStencil.h)
#include "DGKStencil.h"

#include <rlgl.h>

#if defined(__EMSCRIPTEN__)
#include <GLES3/gl3.h> // WebGL 2 has all of these; rlGetProcAddress only knows extensions there
#endif

namespace
{
#if defined(_WIN32)
#define DGKGL_API __stdcall
#else
#define DGKGL_API
#endif
	using EnableFn = void(DGKGL_API*)(unsigned int);
	using StencilFuncFn = void(DGKGL_API*)(unsigned int, int, unsigned int);
	using StencilOpFn = void(DGKGL_API*)(unsigned int, unsigned int, unsigned int);
	using StencilMaskFn = void(DGKGL_API*)(unsigned int);
	using ClearStencilFn = void(DGKGL_API*)(int);
	using ClearFn = void(DGKGL_API*)(unsigned int);
	using GenRenderbuffersFn = void(DGKGL_API*)(int, unsigned int*);
	using DeleteRenderbuffersFn = void(DGKGL_API*)(int, const unsigned int*);
	using BindRenderbufferFn = void(DGKGL_API*)(unsigned int, unsigned int);
	using RenderbufferStorageFn = void(DGKGL_API*)(unsigned int, unsigned int, int, int);
	using FramebufferRenderbufferFn = void(DGKGL_API*)(unsigned int, unsigned int, unsigned int, unsigned int);
	using BindFramebufferFn = void(DGKGL_API*)(unsigned int, unsigned int);
	using GetIntegervFn = void(DGKGL_API*)(unsigned int, int*);
	using CheckFramebufferStatusFn = unsigned int(DGKGL_API*)(unsigned int);

#if !defined(__EMSCRIPTEN__)
	const unsigned int GL_STENCIL_TEST = 0x0B90, GL_STENCIL_BUFFER_BIT = 0x0400;
	const unsigned int GL_RENDERBUFFER = 0x8D41, GL_DEPTH24_STENCIL8 = 0x88F0, GL_FRAMEBUFFER = 0x8D40;
	const unsigned int GL_DEPTH_ATTACHMENT = 0x8D00, GL_DEPTH_STENCIL_ATTACHMENT = 0x821A;
	const unsigned int GL_FRAMEBUFFER_BINDING = 0x8CA6, GL_FRAMEBUFFER_COMPLETE = 0x8CD5;
#endif

	struct Functions
	{
		EnableFn enable = nullptr, disable = nullptr;
		StencilFuncFn stencilFunc = nullptr;
		StencilOpFn stencilOp = nullptr;
		StencilMaskFn stencilMask = nullptr;
		ClearStencilFn clearStencil = nullptr;
		ClearFn clear = nullptr;
		GenRenderbuffersFn genRenderbuffers = nullptr;
		DeleteRenderbuffersFn deleteRenderbuffers = nullptr;
		BindRenderbufferFn bindRenderbuffer = nullptr;
		RenderbufferStorageFn renderbufferStorage = nullptr;
		FramebufferRenderbufferFn framebufferRenderbuffer = nullptr;
		BindFramebufferFn bindFramebuffer = nullptr;
		GetIntegervFn getIntegerv = nullptr;
		CheckFramebufferStatusFn checkFramebufferStatus = nullptr;
		bool loaded = false, ok = false;
	} gl;

	template <typename T> void Load(T& fn, const char* name) { fn = reinterpret_cast<T>(rlGetProcAddress(name)); }

	bool Ensure()
	{
		if (gl.loaded)
			return gl.ok;
		gl.loaded = true;
#if defined(__EMSCRIPTEN__)
		gl.enable = glEnable;
		gl.disable = glDisable;
		gl.stencilFunc = glStencilFunc;
		gl.stencilOp = glStencilOp;
		gl.stencilMask = glStencilMask;
		gl.clearStencil = glClearStencil;
		gl.clear = glClear;
		gl.genRenderbuffers = glGenRenderbuffers;
		gl.deleteRenderbuffers = glDeleteRenderbuffers;
		gl.bindRenderbuffer = glBindRenderbuffer;
		gl.renderbufferStorage = glRenderbufferStorage;
		gl.framebufferRenderbuffer = glFramebufferRenderbuffer;
		gl.bindFramebuffer = glBindFramebuffer;
		gl.getIntegerv = glGetIntegerv;
		gl.checkFramebufferStatus = glCheckFramebufferStatus;
		gl.ok = true;
		return true;
#endif
		Load(gl.enable, "glEnable");
		Load(gl.disable, "glDisable");
		Load(gl.stencilFunc, "glStencilFunc");
		Load(gl.stencilOp, "glStencilOp");
		Load(gl.stencilMask, "glStencilMask");
		Load(gl.clearStencil, "glClearStencil");
		Load(gl.clear, "glClear");
		Load(gl.genRenderbuffers, "glGenRenderbuffers");
		Load(gl.deleteRenderbuffers, "glDeleteRenderbuffers");
		Load(gl.bindRenderbuffer, "glBindRenderbuffer");
		Load(gl.renderbufferStorage, "glRenderbufferStorage");
		Load(gl.framebufferRenderbuffer, "glFramebufferRenderbuffer");
		Load(gl.bindFramebuffer, "glBindFramebuffer");
		Load(gl.getIntegerv, "glGetIntegerv");
		Load(gl.checkFramebufferStatus, "glCheckFramebufferStatus");
		gl.ok = gl.enable && gl.disable && gl.stencilFunc && gl.stencilOp && gl.stencilMask && gl.clearStencil &&
		        gl.clear && gl.genRenderbuffers && gl.deleteRenderbuffers && gl.bindRenderbuffer &&
		        gl.renderbufferStorage && gl.framebufferRenderbuffer && gl.bindFramebuffer && gl.getIntegerv &&
		        gl.checkFramebufferStatus;
		return gl.ok;
	}
}

namespace dgkgl
{
	bool Available() { return Ensure(); }

	bool AddStencil(unsigned int fbo, unsigned int& depthId, int width, int height)
	{
		if (!Ensure() || fbo == 0)
			return false;
		int previous = 0;
		gl.getIntegerv(GL_FRAMEBUFFER_BINDING, &previous);
		unsigned int rb = 0;
		gl.genRenderbuffers(1, &rb);
		gl.bindRenderbuffer(GL_RENDERBUFFER, rb);
		gl.renderbufferStorage(GL_RENDERBUFFER, GL_DEPTH24_STENCIL8, width, height);
		gl.bindRenderbuffer(GL_RENDERBUFFER, 0);
		gl.bindFramebuffer(GL_FRAMEBUFFER, fbo);
		gl.framebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, 0);
		gl.framebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_RENDERBUFFER, rb);
		bool complete = gl.checkFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
		if (!complete)
		{
			// keep the old depth buffer
			gl.framebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_RENDERBUFFER, 0);
			gl.framebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, depthId);
			gl.deleteRenderbuffers(1, &rb);
		}
		gl.bindFramebuffer(GL_FRAMEBUFFER, (unsigned int)previous);
		if (!complete)
			return false;
		if (depthId != 0)
			gl.deleteRenderbuffers(1, &depthId);
		depthId = rb;
		return true;
	}

	void Enable(bool on)
	{
		if (!Ensure())
			return;
		if (on)
			gl.enable(GL_STENCIL_TEST);
		else
			gl.disable(GL_STENCIL_TEST);
	}

	void Func(unsigned int func, int ref, unsigned int mask)
	{
		if (Ensure())
			gl.stencilFunc(func, ref, mask);
	}

	void Op(unsigned int fail, unsigned int zfail, unsigned int zpass)
	{
		if (Ensure())
			gl.stencilOp(fail, zfail, zpass);
	}

	void Clear()
	{
		if (!Ensure())
			return;
		gl.stencilMask(0xFFFFFFFFu);
		gl.clearStencil(0);
		gl.clear(GL_STENCIL_BUFFER_BIT);
	}
}
