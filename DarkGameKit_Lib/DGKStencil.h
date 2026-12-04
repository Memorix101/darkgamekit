#pragma once
// Stencil buffer access for DBPro's stencil effects (reflection and shadow shading).
// rlgl has no stencil API, so the few OpenGL calls needed are loaded with rlGetProcAddress.

namespace dgkgl
{
	// OpenGL enums used with the functions below
	constexpr unsigned int KEEP = 0x1E00, ZERO = 0, REPLACE = 0x1E01, INCR_WRAP = 0x8507, DECR_WRAP = 0x8508;
	constexpr unsigned int ALWAYS = 0x0207, EQUAL = 0x0202, NOTEQUAL = 0x0205;

	bool Available();                                         // the functions loaded (needs a GL context)
	// Replaces the framebuffer's depth buffer with a depth + stencil buffer. depthId is the
	// old renderbuffer (deleted) and receives the new one. False leaves the framebuffer as it was.
	bool AddStencil(unsigned int fbo, unsigned int& depthId, int width, int height);
	void Enable(bool on);
	void Func(unsigned int func, int ref, unsigned int mask);
	void Op(unsigned int fail, unsigned int zfail, unsigned int zpass);
	void Clear();                                             // clears the stencil buffer (scissor applies)
}
