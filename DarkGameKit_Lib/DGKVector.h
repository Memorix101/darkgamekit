#pragma once
// DarkGDK 3D maths: vector2/3/4 and matrix4 values stored by number.
// Vectors and matrices share one number range, like DarkBASIC Pro. Angles are in radians
// (the D3DX functions these commands map to take radians).

bool dbMakeVector2(int iID);
bool dbMakeVector3(int iID);
bool dbMakeVector4(int iID);
bool dbMakeMatrix4(int iID);
bool dbDeleteVector2(int iID);
bool dbDeleteVector3(int iID);
bool dbDeleteVector4(int iID);
bool dbDeleteMatrix4(int iID);

void dbSetVector2(int iID, float fX, float fY);
void dbSetVector3(int iID, float fX, float fY, float fZ);
void dbSetVector4(int iID, float fX, float fY, float fZ, float fW);
void dbCopyVector2(int iSource, int iDestination);
void dbCopyVector3(int iSource, int iDestination);
void dbCopyVector4(int iSource, int iDestination);
void dbCopyMatrix4(int iSource, int iDestination);

float dbXVector2(int iID);
float dbYVector2(int iID);
float dbXVector3(int iID);
float dbYVector3(int iID);
float dbZVector3(int iID);
float dbXVector4(int iID);
float dbYVector4(int iID);
float dbZVector4(int iID);
float dbWVector4(int iID);

void dbAddVector2(int iResult, int iA, int iB);
void dbAddVector3(int iResult, int iA, int iB);
void dbAddVector4(int iResult, int iA, int iB);
void dbSubtractVector2(int iResult, int iA, int iB);
void dbSubtractVector3(int iResult, int iA, int iB);
void dbSubtractVector4(int iResult, int iA, int iB);
void dbMultiplyVector2(int iID, float fValue);
void dbMultiplyVector3(int iID, float fValue);
void dbMultiplyVector4(int iID, float fValue);
void dbDivideVector2(int iID, float fValue);
void dbDivideVector3(int iID, float fValue);
void dbDivideVector4(int iID, float fValue);
void dbScaleVector2(int iResult, int iSource, float s);
void dbScaleVector3(int iResult, int iSource, float s);
void dbScaleVector4(int iResult, int iSource, float s);
bool dbIsEqualVector2(int iA, int iB);
bool dbIsEqualVector3(int iA, int iB);
bool dbIsEqualVector4(int iA, int iB);

float dbLengthVector2(int iID);
float dbLengthVector3(int iID);
float dbLengthVector4(int iID);
float dbSquaredLengthVector2(int iID);
float dbSquaredLengthVector3(int iID);
float dbSquaredLengthVector4(int iID);
void dbNormalizeVector2(int iResult, int iSource);
void dbNormalizeVector3(int iResult, int iSource);
void dbNormalizeVector4(int iResult, int iSource);
float dbDotProductVector2(int iA, int iB);
float dbDotProductVector3(int iA, int iB);
void dbCrossProductVector3(int iResult, int iA, int iB);
float dbCCWVector2(int iA, int iB);

void dbMaximizeVector2(int iResult, int iA, int iB);
void dbMaximizeVector3(int iResult, int iA, int iB);
void dbMaximizeVector4(int iResult, int iA, int iB);
void dbMinimizeVector2(int iResult, int iA, int iB);
void dbMinimizeVector3(int iResult, int iA, int iB);
void dbMinimizeVector4(int iResult, int iA, int iB);
void dbLinearInterpolateVector2(int iResult, int iA, int iB, float s);
void dbLinearInterpolateVector3(int iResult, int iA, int iB, float s);
void dbLinearInterpolateVector4(int iResult, int iA, int iB, float s);
void dbBCCVector2(int iResult, int iA, int iB, int iC, float f, float g);
void dbBCCVector3(int iResult, int iA, int iB, int iC, float f, float g);
void dbBCCVector4(int iResult, int iA, int iB, int iC, float f, float g);
void dbCatmullRomVector2(int iResult, int iA, int iB, int iC, int iD, float s);
void dbCatmullRomVector3(int iResult, int iA, int iB, int iC, int iD, float s);
void dbCatmullRomVector4(int iResult, int iA, int iB, int iC, int iD, float s);
void dbHermiteVector2(int iResult, int iA, int iB, int iC, int iD, float s);
void dbHermiteVector3(int iResult, int iA, int iB, int iC, int iD, float s);
void dbHermiteVector4(int iResult, int iA, int iB, int iC, int iD, float s);

void dbTransformCoordsVector2(int iResult, int iSource, int iMatrix);
void dbTransformCoordsVector3(int iResult, int iSource, int iMatrix);
void dbTransformNormalsVector3(int iResult, int iSource, int iMatrix);
void dbTransformVector4(int iResult, int iSource, int iMatrix);
void dbProjectVector3(int iResult, int iSource, int iProjectionMatrix, int iViewMatrix, int iWorldMatrix);

// matrix4
void dbSetIdentityMatrix4(int iID);
bool dbIsIdentityMatrix4(int iID);
bool dbIsEqualMatrix4(int iA, int iB);
void dbAddMatrix4(int iResult, int iA, int iB);
void dbSubtractMatrix4(int iResult, int iA, int iB);
void dbMultiplyMatrix4(int iResult, int iA, int iB);
void dbMultiplyMatrix4(int iID, float fValue);
void dbDivideMatrix4(int iID, float fValue);
void dbTransposeMatrix4(int iResult, int iSource);
float dbInverseMatrix4(int iResult, int iSource);    // returns the determinant
void dbTranslateMatrix4(int iID, float fX, float fY, float fZ);
void dbScaleMatrix4(int iID, float fX, float fY, float fZ);
void dbRotateXMatrix4(int iID, float fAngle);
void dbRotateYMatrix4(int iID, float fAngle);
void dbRotateZMatrix4(int iID, float fAngle);
void dbRotateYPRMatrix4(int iID, float fYaw, float fPitch, float fRoll);
void dbBuildRotationAxisMatrix4(int iResult, int iVectorAxis, float fAngle);
void dbBuildLookAtLHMatrix4(int iResult, int iVectorEye, int iVectorAt, int iVectorUp);
void dbBuildLookAtRHMatrix4(int iResult, int iVectorEye, int iVectorAt, int iVectorUp);
void dbBuildFovLHMatrix4(int iResult, float fFOV, float fAspect, float fZNear, float fZFar);
void dbBuildFovRHMatrix4(int iResult, float fFOV, float fAspect, float fZNear, float fZFar);
void dbBuildPerspectiveLHMatrix4(int iResult, float fWidth, float fHeight, float fZNear, float fZFar);
void dbBuildPerspectiveRHMatrix4(int iResult, float fWidth, float fHeight, float fZNear, float fZFar);
void dbBuildOrthoLHMatrix4(int iResult, float fWidth, float fHeight, float fZNear, float fZFar);
void dbBuildOrthoRHMatrix4(int iResult, float fWidth, float fHeight, float fZNear, float fZFar);
void dbBuildReflectionMatrix4(int iResult, float a, float b, float c, float d);
void dbProjectionMatrix4(int iID);     // the current camera's projection
void dbViewMatrix4(int iID);           // the current camera's view
void dbWorldMatrix4(int iID);          // identity (objects carry their own world matrix)
float dbGetMatrix4Element(int iID, int iElement);  // 0..15, row by row
void dbSetMatrix4Element(int iID, int iElement, float fValue);
int dbMatrix4Exist(int iID);
int dbVectorExist(int iID);
