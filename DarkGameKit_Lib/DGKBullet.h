#pragma once
#include "DGKBase.h"
#include <cstdint>

// Physics: DBPro's Bullet Physics module (DarkSDK/Bullet, the "ODE ..." and "BPhys_..." commands).
// DarkGDK has no wrappers for these, so the functions keep the names of DBPro's DLL functions.
// Values DBPro returns as float bits in a DWORD are returned as float here.
// Positions, sizes and velocities are in world units; Bullet works in units / 40 (see DGKBullet.cpp).
// Built on Bullet Physics when DarkGameKit is configured with DGK_BULLET (the default).

// world
void ODE_Start(void);
void ODE_End(void);
void ODE_Update(void);
void ODE_Update(float fManualStep);
void ODE_SetWorldGravity(float fX, float fY, float fZ);
void ODE_SetWorldERP(float fValue);
void ODE_SetWorldCFM(float fValue);
void ODE_SetWorldStep(float fStep);
void ODE_SetWorldQuickStepNumIterations(int iValue);
void ODE_SetStepMode(int iMode);
void ODE_SetWaterLine(float fWaterLineY);
void ODE_CreateStaticUniverse(void);

// static bodies
void ODE_CreateStaticSphere(int iObjectNumber);
void ODE_CreateStaticBox(int iObjectNumber);
void ODE_CreateStaticBox(int iObjectNumber, int iLimbNumber);
void ODE_CreateStaticCylinder(int iObjectNumber);
void ODE_CreateStaticCylinder(int iObjectNumber, float fXPos, float fYPos, float fZPos, float fXSize, float fYSize, float fZSize, float fXRot, float fYRot, float fZRot);
void ODE_CreateStaticCapsule(int iObjectNumber);
void ODE_CreateStaticTriangleMesh(int iObjectNumber);
void ODE_CreateStaticTriangleMesh(int iObjectNumber, int iLimbNumber);
void ODE_CreateStaticTriangleMesh(int iObjectNumber, int iLimbNumber, int iCollisionScaling);
void ODE_CreateStaticTriangleMesh(int iObjectNumber, int iLimbNumber, int iCollisionScaling, int iHullReductionMode);
void ODE_CreateStaticTerrainMesh(int iObjectNumber);
void ODE_CreateStaticTerrain(int iObjectNumber, int iWidth, int iLength, uintptr_t dwMemBlockPtr);
void ODE_UpdateStaticTerrain(int iObjectNumber, int iWidth, int iLength, uintptr_t dwMemBlockPtr, int iX1, int iZ1, int iX2, int iZ2);
void ODE_CreateTreeCylinder(int iObjectNumber);
void ODE_StartStaticObject(int iObjectNumber);
void ODE_AddStaticObjectBox(int iObjectNumber, int iStaticBoxObject);
void ODE_EndStaticObject(int iObjectNumber, int iTerrainMaterial);

// dynamic bodies
void ODE_CreateDynamicSphere(int iObjectNumber);
void ODE_CreateDynamicBox(int iObjectNumber);
void ODE_CreateDynamicBox(int iObjectNumber, float fXSize, float fYSize, float fZSize);
void ODE_CreateDynamicBox(int iObjectNumber, int iLimbNumber, int iTipOverMode);
void ODE_CreateDynamicBox(int iObjectNumber, int iLimbNumber, int iTipOverMode, float fWeight, float fFriction, float fRestitution);
void ODE_CreateDynamicBoxManual(int iObjectNumber, float fX, float fY, float fZ, float fXSize, float fYSize, float fZSize, float fXAng, float fYAng, float fZAng);
void ODE_CreateDynamicCylinder(int iObjectNumber);
void ODE_CreateDynamicCapsule(int iObjectNumber, float fScaleModifier, float fRaised);
void ODE_CreateDynamicTriangleMesh(int iObjectNumber);
void ODE_DestroyObject(int iObjectNumber);

// body state
void ODE_SetLinearVelocity(int iObject, float fX, float fY, float fZ);
void ODE_SetAngularVelocity(int iObject, float fX, float fY, float fZ);
void ODE_AddBodyForce(int iObject, float fX, float fY, float fZ, float fPX, float fPY, float fPZ);
void ODE_SetBodyPosition(int iObjectNumber, float fX, float fY, float fZ);
void ODE_SetBodyRotation(int iObjectNumber, float fX, float fY, float fZ);
void ODE_SetBodyMass(int iObject, float fPercentage);
void ODE_SetBodyFriction(int iObject, float fFriction);
void ODE_SetBodyResponse(int iObject, int iResponseMode);
void ODE_SetNoGravity(int iObjectNumber, int iGravity);
void ODE_SetGravity(int iObject, int iMode);
void ODE_SetActive(int iObjectNumber, int iMode);
void ODE_SetEnabled(int iObject, int iEnabled);
float ODE_GetBodyLinearVelocityX(int iObjectNumber);
float ODE_GetBodyLinearVelocityY(int iObjectNumber);
float ODE_GetBodyLinearVelocityZ(int iObjectNumber);
float ODE_GetBodyHeight(int iObject);
float ODE_GetBodyAdjustmentX(int iObject);
float ODE_GetBodyAdjustmentY(int iObject);
float ODE_GetBodyAdjustmentZ(int iObject);
float ODE_GetBodyTravelDistanceX(int iObject);
float ODE_GetBodyTravelDistanceY(int iObject);
float ODE_GetBodyTravelDistanceZ(int iObject);

// contact surfaces (ODE's per body contact parameters)
void ODE_SetSurfaceMode(int iObject, int iMode, int iState);
void ODE_SetSurfaceModeContactMu2(int iObject, int iState);
void ODE_SetSurfaceModeContactFDir1(int iObject, int iState);
void ODE_SetSurfaceModeContactBounce(int iObject, int iState);
void ODE_SetSurfaceModeContactSoftERP(int iObject, int iState);
void ODE_SetSurfaceModeContactSoftCFM(int iObject, int iState);
void ODE_SetSurfaceModeContactMotion1(int iObject, int iState);
void ODE_SetSurfaceModeContactMotion2(int iObject, int iState);
void ODE_SetSurfaceModeContactSlip1(int iObject, int iState);
void ODE_SetSurfaceModeContactSlip2(int iObject, int iState);
void ODE_SetSurfaceModeContactApprox0(int iObject, int iState);
void ODE_SetSurfaceModeContactApprox11(int iObject, int iState);
void ODE_SetSurfaceModeContactApprox12(int iObject, int iState);
void ODE_SetSurfaceModeContactApprox1(int iObject, int iState);
void ODE_SetContact(int iObject, int iMode, float fValue);
void ODE_SetContactMu2(int iObject, float fValue);
void ODE_SetContactFDir1(int iObject, float fValue);
void ODE_SetContactBounce(int iObject, float fValue);
void ODE_SetContactVelocity(int iObject, float fValue);
void ODE_SetContactBounceVelocity(int iObject, float fValue);
void ODE_SetContactSoftERP(int iObject, float fValue);
void ODE_SetContactSoftCFM(int iObject, float fValue);
void ODE_SetContactMotion1(int iObject, float fValue);
void ODE_SetContactMotion2(int iObject, float fValue);
void ODE_SetContactSlip1(int iObject, float fValue);
void ODE_SetContactSlip2(int iObject, float fValue);

// collision messages
int ODE_CollisionMessageExists(void);
void ODE_CollisionGetMessage(void);
int ODE_GetObjectA(void);
int ODE_GetObjectB(void);
float ODE_GetObjectAContact(void);
float ODE_GetObjectBContact(void);
float ODE_GetObjectAVelocityX(void);
float ODE_GetObjectAVelocityY(void);
float ODE_GetObjectAVelocityZ(void);
float ODE_GetObjectBVelocityX(void);
float ODE_GetObjectBVelocityY(void);
float ODE_GetObjectBVelocityZ(void);
float ODE_GetObjectAAngularVelocityX(void);
float ODE_GetObjectAAngularVelocityY(void);
float ODE_GetObjectAAngularVelocityZ(void);
float ODE_GetObjectBAngularVelocityX(void);
float ODE_GetObjectBAngularVelocityY(void);
float ODE_GetObjectBAngularVelocityZ(void);

// joints
void ODE_CreateHingeJoint(int iJoint, int iObject1, int iObject2, float fAxisX, float fAxisY, float fAxisZ, float fPosX, float fPosY, float fPosZ);
void ODE_CreateBallJoint(int iJoint, int iObject1, int iObject2, float fPosX, float fPosY, float fPosZ);
void ODE_SetHingeJointLimit(int iJoint, float fLow, float fHigh);
int ODE_CreateSwingDoorHinge(int iObjectNumber, float fX, float fY, float fZ, float fAng);

// rays
int ODE_RayCast(int iObject, float fX, float fY, float fZ, float fToX, float fToY, float fToZ);
void ODE_SetRayCast(int iObject, int iMode);
int ODE_RayTerrain(float fX, float fY, float fZ, float fToX, float fToY, float fToZ);
int ODE_RayTerrainEx(float fX, float fY, float fZ, float fToX, float fToY, float fToZ, int iCollisionType);
int ODE_RayForce(float fX, float fY, float fZ, float fToX, float fToY, float fToZ, float fForceValue);
float ODE_GetRayCollisionX(void);
float ODE_GetRayCollisionY(void);
float ODE_GetRayCollisionZ(void);
float ODE_GetRayNormalX(void);
float ODE_GetRayNormalY(void);
float ODE_GetRayNormalZ(void);
int ODE_GetRayObjectHit(void);

// character controller (one per world)
void ODE_CreateDynamicCharacterController(int iObjectNumber, float fGravity, float fFallSpeed, float fMaxSlope);
void ODE_SetDynamicCharacterController(int iObjectNumber, float fWaterLineY, float fRes1, float fRes2, float fRes3, float fRes4, float fRes5, float fRes6);
void ODE_ControlDynamicCharacterController(int iObjectNumber, float fAngleY, float fAngleX, float fSpeed, float fJump, float fDucking, float fPushAngle, float fPushForce, float fThrustUpwards);
float ODE_GetCharacterControllerDucking(int iObjectNumber);
int ODE_GetCharacterHitFloor(void);
float ODE_GetCharacterFallDistance(void);

// ragdolls
void ODE_CreateRagdollFromBoneModel(int iObjectNumber, float fScale);
void ODE_CreateRagdollFromBoneModel(int iObjectNumber, float fScale, int iDebugObject);
void ODE_DestroyRagdoll(int iObjectNumber);
void ODE_SetRagdollMode(int iOneIsOn);
void BPhys_RagDollBegin(int objectID, float objTotalWeight);
int BPhys_RagDollAddBone(int startLimbID, int endLimbID, float diameter, int collisionGroup, int collisionMask);
int BPhys_RagDollAddBone2(int startLimbID, int endLimbID, float diameter, float lengthmod, int collisionGroup, int collisionMask);
void BPhys_RagDollBoneAddLimbID(int boneID, int limbID);
void BPhys_RagDollAddHingeJoint(int boneAID, int boneBID, int limbID, int jointRotationVec3, int limitsVec2);
void BPhys_RagDollAddTwistJoint(int boneAID, int boneBID, int limbID, int jointRotationVec3, int limitsVec3);
void BPhys_RagDollSetDamping(float linear, float angular);
void BPhys_RagDollSetSleepingThresholds(float linear, float angular);
void BPhys_RagDollSetDeactivationTime(float time);
void BPhys_RagDollEnd(void);
void BPhys_RagDollApplyForce(int ragdollID, int iLimbNumber, float fFX, float fFY, float fFZ, float fTX, float fTY, float fTZ, float fForce);
int BPhys_RagDollGetIDFromBoneObject(int objectID);
int BPhys_RagdollGetBoneObjID(int ragdollID, int boneIndex);
int BPhys_RagdollExist(int ragdollID);
int BPhys_DeleteRagdoll(int ragdollID);
int BPhys_RagdollIsStatic(int ragdollID);
int BPhys_RagdollSetStatic(int ragdollID, int isStatic);
int BPhys_RagDollHideBones(int ragdollID);
int BPhys_RagDollShowBones(int ragdollID);
