#pragma once
// Dark Shader's camera effects (ShaderData.h in Dark GDK). A camera effect makes the camera
// draw into an image the size of the screen; dbSyncCamera draws it at that moment, and
// dbSync leaves such cameras alone. The scene goes into the technique's RenderColorTarget,
// then every pass draws a full screen quad into its own target, the last one into the image
// (see DGKEffectFX.h for how the HLSL runs).

void dbShaderDataStart(void);
void dbLoadCameraEffect(const char* szFilename, int iEffectID, int iUseDefaultTextures);
void dbDeleteCameraEffect(int iEffectID);
int dbCameraEffectExist(int iEffectID);
void dbSetCameraEffect(int iCameraID, int iEffectID, int iImage);
void dbSyncCamera(int iCameraID);
