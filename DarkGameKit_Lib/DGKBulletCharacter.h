/*
Bullet Continuous Collision Detection and Physics Library
Copyright (c) 2003-2008 Erwin Coumans  http://bulletphysics.com

This software is provided 'as-is', without any express or implied warranty.
In no event will the authors be held liable for any damages arising from the use of this software.
Permission is granted to anyone to use this software for any purpose,
including commercial applications, and to alter it and redistribute it freely,
subject to the following restrictions:

1. The origin of this software must not be misrepresented; you must not claim that you wrote the original software. If you use this software in a product, an acknowledgment in the product documentation would be appreciated but is not required.
2. Altered source versions must be plainly marked as such, and must not be misrepresented as being the original software.
3. This notice may not be removed or altered from any source distribution.
*/

// ALTERED SOURCE: btKinematicCharacterController of Bullet 2.81 as modified for DarkBASIC
// Professional's Bullet module (fall distance, floor hits, ducking, thrust, water line), renamed
// to DGKCharacterController and moved to the Bullet 3 API by DarkGameKit.
#pragma once
#ifdef DGK_BULLET

#include "LinearMath/btVector3.h"
#include "BulletDynamics/Dynamics/btActionInterface.h"
#include "BulletCollision/BroadphaseCollision/btCollisionAlgorithm.h"

class btCollisionShape;
class btConvexShape;
class btCollisionWorld;
class btPairCachingGhostObject;

ATTRIBUTE_ALIGNED16(class) DGKCharacterController : public btActionInterface
{
public:
	// added for DBPro (Reloaded)
	int iHitFloor;
	float fLastFloorYPos;
	float fThisFloorYPos;
	float fFallDistance;
	bool m_bCurrentlyDucked;
	btScalar m_fThrustUpwards;

protected:
	btPairCachingGhostObject* m_ghostObject;
	btConvexShape* m_convexShape; // also in m_ghostObject, but it needs to be convex
	btScalar m_verticalVelocity;
	btScalar m_verticalOffset;
	btScalar m_fallSpeed;
	btScalar m_jumpSpeed;
	btScalar m_maxJumpHeight;
	btScalar m_maxSlopeRadians;
	btScalar m_maxSlopeCosine;
	btScalar m_gravity;
	btScalar m_waterGravityMultiplier;
	btScalar m_fWaterLineY;
	btScalar m_turnAngle;
	btScalar m_stepHeight;
	btScalar m_addedMargin;
	btVector3 m_walkDirection;
	btVector3 m_normalizedDirection;
	btVector3 m_currentPosition;
	btScalar m_currentStepOffset;
	btVector3 m_targetPosition;
	btManifoldArray m_manifoldArray;
	bool m_touchingContact;
	btVector3 m_touchingNormal;
	bool m_wasOnGround;
	bool m_wasJumping;
	int m_iJumpImmunity;
	bool m_useGhostObjectSweepTest;
	bool m_useWalkDirection;
	btScalar m_velocityTimeInterval;
	int m_upAxis;
	btScalar m_worldScale; // DBPro's gSc

	static btVector3* getUpAxisDirections();
	btVector3 computeReflectionDirection(const btVector3& direction, const btVector3& normal);
	btVector3 parallelComponent(const btVector3& direction, const btVector3& normal);
	btVector3 perpindicularComponent(const btVector3& direction, const btVector3& normal);
	bool recoverFromPenetration(btCollisionWorld* collisionWorld);
	void stepUp(btCollisionWorld* collisionWorld);
	void updateTargetPositionBasedOnCollision(const btVector3& hit_normal, btScalar tangentMag = btScalar(0.0), btScalar normalMag = btScalar(1.0));
	void stepForwardAndStrafe(btCollisionWorld* collisionWorld, const btVector3& walkMove);
	void stepDown(btCollisionWorld* collisionWorld, btScalar dt);

public:
	BT_DECLARE_ALIGNED_ALLOCATOR();

	DGKCharacterController(btPairCachingGhostObject* ghostObject, btConvexShape* convexShape, btScalar stepHeight, btScalar worldScale, int upAxis = 1);
	~DGKCharacterController();

	void updateAction(btCollisionWorld* collisionWorld, btScalar deltaTime) override
	{
		preStep(collisionWorld);
		playerStep(collisionWorld, deltaTime);
	}
	void debugDraw(btIDebugDraw* debugDrawer) override;

	void SetConvexShape(btConvexShape* convexShape) { m_convexShape = convexShape; } // ducking swaps the capsule
	void setWalkDirection(const btVector3& walkDirection);
	void setVelocityForTimeInterval(const btVector3& velocity, btScalar timeInterval);
	void reset();
	void resetFallStuff();
	void warp(const btVector3& origin);
	void preStep(btCollisionWorld* collisionWorld);
	void playerStep(btCollisionWorld* collisionWorld, btScalar dt);
	void setWaterLineY(btScalar waterliney);
	void setFallSpeed(btScalar fallSpeed);
	void setJumpSpeed(btScalar jumpSpeed);
	void setMaxJumpHeight(btScalar maxJumpHeight);
	bool canJump() const;
	bool wasOnGround() const { return m_wasOnGround; }
	void jump();
	void setGravity(btScalar gravity);
	btScalar getGravity() const;
	void setMaxSlope(btScalar slopeRadians);
	btScalar getMaxSlope() const;
	btPairCachingGhostObject* getGhostObject();
	bool onGround() const;
};

#endif
