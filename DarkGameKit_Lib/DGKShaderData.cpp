// Dark Shader camera effects. See DGKShaderData.h.
#include "DGKShaderData.h"
#include "DGK3D.h"
#include "DGKBase.h"
#include "DGKCamera.h"
#include "DGKDisplay.h"
#include "DGKEffectFX.h"

#include <rlgl.h>

#include <iostream>
#include <map>
#include <memory>
#include <string>

namespace
{
	struct CameraEffect
	{
		std::string file;
		std::shared_ptr<FXEffect> fx;
		bool Runs() const { return fx && fx->technique >= 0; }
	};

	std::map<int, CameraEffect> cameraEffectRef;
	std::map<int, int> effectOfCamera;     // camera -> camera effect
	DGKMeshPtr quad;                       // the full screen quad the passes draw
	bool hooked = false;

	void Hook()
	{
		if (hooked)
			return;
		hooked = true;
		Register3DShutdownHook([] {
			for (auto& [id, effect] : cameraEffectRef)
				if (effect.fx)
					UnloadFXEffect(*effect.fx);
			cameraEffectRef.clear();
			effectOfCamera.clear();
			quad.reset();
		});
	}

	DGKMesh& Quad()
	{
		if (!quad)
		{
			// clip space corners, texture coordinates with Direct3D's top left origin
			quad = std::make_shared<DGKMesh>();
			quad->pos = { { -1, 1, 0 }, { 1, 1, 0 }, { 1, -1, 0 }, { -1, -1, 0 } };
			quad->normal = { { 0, 0, -1 }, { 0, 0, -1 }, { 0, 0, -1 }, { 0, 0, -1 } };
			quad->uv = { { 0, 0 }, { 1, 0 }, { 1, 1 }, { 0, 1 } };
			quad->indices = { 0, 1, 2, 0, 2, 3 };
		}
		quad->Upload();
		return *quad;
	}

	RenderTexture2D* Target(FXEffect& fx, const FXAnnotation* annotation)
	{
		if (annotation == nullptr || annotation->text.empty())
			return nullptr;
		int param = fx.FindParam(annotation->text);
		if (param < 0 || !fx.params[param].renderTarget || fx.params[param].target.id == 0)
			return nullptr;
		return &fx.params[param].target;
	}

	// The camera draws its scene into the technique's render target, then each pass draws a
	// full screen quad into its own target; the last one ("") is the camera's image.
	void RenderWithEffect(DGKCamera& camera, FXEffect& fx)
	{
		int width = camera.targetWidth, height = camera.targetHeight;
		PrepareFXTargets(fx, width, height);
		FXTechnique* tech = fx.Current();
		RenderTexture2D* scene = Target(fx, tech->Annotation("RenderColorTarget"));
		if (scene != nullptr)
			RenderCameraInto(camera.id, scene->id, scene->texture.width, scene->texture.height);
		else
			RenderCameraNow(camera.id);

		DGKMesh& mesh = Quad();
		FXDrawContext context;
		context.view = CameraView(camera);
		context.projection = CameraProjectionMatrix(camera);
		context.flipY = true; // render targets keep Direct3D's row order
		if (scene != nullptr)
			context.stages[0] = { scene->texture.id, false };

		rlDrawRenderBatchActive();
		for (int p = 0; p < (int)tech->passes.size(); p++)
		{
			FXPass& pass = tech->passes[p];
			if (pass.fixedFunction)
				continue;
			RenderTexture2D* target = Target(fx, pass.Annotation("RenderColorTarget"));
			unsigned int fbo = target ? target->id : camera.targetFbo;
			int w = target ? target->texture.width : width, h = target ? target->texture.height : height;
			// ViewSize is the size of the image the pass draws into: the effects turn pixel
			// offsets into texture offsets with it (Bloom's 3x3 box and 13 tap blur)
			context.viewSize = { (float)w, (float)h };
			rlEnableFramebuffer(fbo);
			rlViewport(0, 0, w, h);
			rlDisableDepthTest();
			rlDisableDepthMask();
			rlDisableBackfaceCulling();
			rlDisableColorBlend();
			if (BeginFXPass(fx, p, context))
			{
				rlEnableVertexArray(mesh.vao);
				rlDrawVertexArrayElements(0, 6, nullptr);
				rlDisableVertexArray();
				EndFXPass(fx, p);
			}
			rlDisableFramebuffer();
		}

		// back to raylib's 2D defaults
		rlDisableShader();
		rlEnableDepthMask();
		rlEnableBackfaceCulling();
		rlSetCullFace(RL_CULL_FACE_BACK);
		rlDisableWireMode();
		rlEnableColorBlend();
		rlSetBlendMode(RL_BLEND_ALPHA);
		rlViewport(0, 0, GetScreenWidth(), GetScreenHeight());
	}
}

void dbShaderDataStart(void)
{
}

void dbLoadCameraEffect(const char* szFilename, int iEffectID, int iUseDefaultTextures)
{
	Hook();
	auto old = cameraEffectRef.find(iEffectID);
	if (old != cameraEffectRef.end() && old->second.fx)
		UnloadFXEffect(*old->second.fx);
	CameraEffect effect;
	effect.file = szFilename ? szFilename : "";
	effect.fx = LoadFXEffect(effect.file, iUseDefaultTextures != 0);
	if (!effect.fx)
		std::cerr << "DarkGameKit: cannot read camera effect " << effect.file << "\n";
	else if (!effect.Runs())
		std::cerr << "DarkGameKit: camera effect " << effect.file << " cannot run (" << effect.fx->error << "), the camera shows its plain view\n";
	cameraEffectRef[iEffectID] = effect;
}

void dbDeleteCameraEffect(int iEffectID)
{
	auto it = cameraEffectRef.find(iEffectID);
	if (it == cameraEffectRef.end())
		return;
	if (it->second.fx)
		UnloadFXEffect(*it->second.fx);
	cameraEffectRef.erase(it);
	for (auto c = effectOfCamera.begin(); c != effectOfCamera.end();)
		c = c->second == iEffectID ? effectOfCamera.erase(c) : std::next(c);
}

int dbCameraEffectExist(int iEffectID)
{
	return cameraEffectRef.count(iEffectID) ? 1 : 0;
}

void dbSetCameraEffect(int iCameraID, int iEffectID, int iImage)
{
	if (cameraEffectRef.count(iEffectID) == 0)
	{
		std::cerr << "DarkGameKit: camera effect " << iEffectID << " does not exist\n";
		return;
	}
	DGKCamera* camera = FindCamera(iCameraID);
	if (camera == nullptr)
	{
		std::cerr << "DarkGameKit: camera " << iCameraID << " does not exist\n";
		return;
	}
	dbSetCameraToImage(iCameraID, iImage, dbScreenWidth(), dbScreenHeight());
	camera = FindCamera(iCameraID);
	if (camera != nullptr)
		camera->manualSync = true;
	effectOfCamera[iCameraID] = iEffectID;
}

void dbSyncCamera(int iCameraID)
{
	DGKCamera* camera = FindCamera(iCameraID);
	auto link = effectOfCamera.find(iCameraID);
	if (camera != nullptr && camera->targetFbo != 0 && link != effectOfCamera.end())
	{
		auto it = cameraEffectRef.find(link->second);
		if (it != cameraEffectRef.end() && it->second.Runs())
		{
			RenderWithEffect(*camera, *it->second.fx);
			return;
		}
	}
	RenderCameraNow(iCameraID);
}
