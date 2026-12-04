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

// ALTERED SOURCE: see DGKBulletCharacter.h.
#ifdef DGK_BULLET

#include "DGKBulletCharacter.h"
#include "LinearMath/btIDebugDraw.h"
#include "BulletCollision/CollisionDispatch/btGhostObject.h"
#include "BulletCollision/CollisionShapes/btConvexShape.h"
#include "BulletCollision/BroadphaseCollision/btOverlappingPairCache.h"
#include "BulletCollision/BroadphaseCollision/btCollisionAlgorithm.h"
#include "BulletCollision/CollisionDispatch/btCollisionWorld.h"
#include "BulletCollision/NarrowPhaseCollision/btPersistentManifold.h"
#include <cmath>

static btVector3 getNormalizedVector(const btVector3& v)
{
	// Bullet 2.81 returned a zero vector for a zero input; Bullet 3 asserts
	if (v.fuzzyZero())
		return btVector3(0, 0, 0);
	btVector3 n = v.normalized();
	if (n.length() < SIMD_EPSILON)
		n.setValue(0, 0, 0);
	return n;
}

class DGKClosestNotMeConvexResultCallback : public btCollisionWorld::ClosestConvexResultCallback
{
public:
	DGKClosestNotMeConvexResultCallback(btCollisionObject* me, const btVector3& up, btScalar minSlopeDot)
		: btCollisionWorld::ClosestConvexResultCallback(btVector3(0.0, 0.0, 0.0), btVector3(0.0, 0.0, 0.0)), m_me(me), m_up(up), m_minSlopeDot(minSlopeDot)
	{
	}

	btScalar addSingleResult(btCollisionWorld::LocalConvexResult& convexResult, bool normalInWorldSpace) override
	{
		if (convexResult.m_hitCollisionObject == m_me)
			return btScalar(1.0);
		btVector3 hitNormalWorld;
		if (normalInWorldSpace)
			hitNormalWorld = convexResult.m_hitNormalLocal;
		else
			hitNormalWorld = convexResult.m_hitCollisionObject->getWorldTransform().getBasis() * convexResult.m_hitNormalLocal;
		btScalar dotUp = m_up.dot(hitNormalWorld);
		if (dotUp < m_minSlopeDot)
			return btScalar(1.0);
		return ClosestConvexResultCallback::addSingleResult(convexResult, normalInWorldSpace);
	}

	// DBPro's modified Bullet kept the arbitrary value of the hit object here (the floor
	// material reported by ODE_GetCharacterHitFloor). DarkGameKit objects have none.
	int GetArbValue() const { return 0; }

protected:
	btCollisionObject* m_me;
	const btVector3 m_up;
	btScalar m_minSlopeDot;
};

btVector3 DGKCharacterController::computeReflectionDirection(const btVector3& direction, const btVector3& normal)
{
	return direction - (btScalar(2.0) * direction.dot(normal)) * normal;
}

btVector3 DGKCharacterController::parallelComponent(const btVector3& direction, const btVector3& normal)
{
	btScalar magnitude = direction.dot(normal);
	return normal * magnitude;
}

btVector3 DGKCharacterController::perpindicularComponent(const btVector3& direction, const btVector3& normal)
{
	return direction - parallelComponent(direction, normal);
}

DGKCharacterController::DGKCharacterController(btPairCachingGhostObject* ghostObject, btConvexShape* convexShape, btScalar stepHeight, btScalar worldScale, int upAxis)
{
	iHitFloor = 0;
	fLastFloorYPos = 0.0f;
	fThisFloorYPos = 0.0f;
	fFallDistance = 0.0f;
	m_bCurrentlyDucked = false;
	m_upAxis = upAxis;
	m_addedMargin = 0.02f;
	m_walkDirection.setValue(0, 0, 0);
	m_normalizedDirection.setValue(0, 0, 0);
	m_currentPosition.setValue(0, 0, 0);
	m_targetPosition.setValue(0, 0, 0);
	m_touchingNormal.setValue(0, 0, 0);
	m_currentStepOffset = 0.0;
	m_touchingContact = false;
	m_useGhostObjectSweepTest = true;
	m_ghostObject = ghostObject;
	m_stepHeight = stepHeight;
	m_turnAngle = btScalar(0.0);
	m_convexShape = convexShape;
	m_useWalkDirection = true;
	m_velocityTimeInterval = 0.0;
	m_verticalVelocity = 0.0;
	m_verticalOffset = 0.0;
	m_fThrustUpwards = 0.0f;
	m_gravity = 9.8f * 3; // 3G acceleration
	m_waterGravityMultiplier = 1.0;
	m_fallSpeed = 55.0f;  // terminal velocity of a sky diver in m/s
	m_jumpSpeed = 10.0f;
	m_maxJumpHeight = 0.0f;
	m_wasOnGround = false;
	m_wasJumping = false;
	m_iJumpImmunity = 0;
	m_fWaterLineY = 480.0f;
	m_worldScale = worldScale;
	setMaxSlope(btRadians(45.0));
}

DGKCharacterController::~DGKCharacterController()
{
}

btPairCachingGhostObject* DGKCharacterController::getGhostObject()
{
	return m_ghostObject;
}

bool DGKCharacterController::recoverFromPenetration(btCollisionWorld* collisionWorld)
{
	// refresh the pair cache first: the previous recovery may have moved us into a new AABB overlap
	btVector3 minAabb, maxAabb;
	m_convexShape->getAabb(m_ghostObject->getWorldTransform(), minAabb, maxAabb);
	collisionWorld->getBroadphase()->setAabb(m_ghostObject->getBroadphaseHandle(), minAabb, maxAabb, collisionWorld->getDispatcher());

	bool penetration = false;
	collisionWorld->getDispatcher()->dispatchAllCollisionPairs(m_ghostObject->getOverlappingPairCache(), collisionWorld->getDispatchInfo(), collisionWorld->getDispatcher());
	m_currentPosition = m_ghostObject->getWorldTransform().getOrigin();

	btScalar maxPen = btScalar(0.0);
	for (int i = 0; i < m_ghostObject->getOverlappingPairCache()->getNumOverlappingPairs(); i++)
	{
		m_manifoldArray.resize(0);
		btBroadphasePair* collisionPair = &m_ghostObject->getOverlappingPairCache()->getOverlappingPairArray()[i];
		if (collisionPair->m_algorithm)
			collisionPair->m_algorithm->getAllContactManifolds(m_manifoldArray);
		for (int j = 0; j < m_manifoldArray.size(); j++)
		{
			btPersistentManifold* manifold = m_manifoldArray[j];
			btScalar directionSign = manifold->getBody0() == m_ghostObject ? btScalar(-1.0) : btScalar(1.0);
			for (int p = 0; p < manifold->getNumContacts(); p++)
			{
				const btManifoldPoint& pt = manifold->getContactPoint(p);
				btScalar dist = pt.getDistance();
				if (dist < 0.0)
				{
					if (dist < maxPen)
					{
						maxPen = dist;
						m_touchingNormal = pt.m_normalWorldOnB * directionSign;
					}
					m_currentPosition += pt.m_normalWorldOnB * directionSign * dist * btScalar(0.2);
					penetration = true;
				}
			}
		}
	}
	btTransform newTrans = m_ghostObject->getWorldTransform();
	newTrans.setOrigin(m_currentPosition);
	m_ghostObject->setWorldTransform(newTrans);
	return penetration;
}

void DGKCharacterController::stepUp(btCollisionWorld* world)
{
	// phase 1: up
	btTransform start, end;
	m_targetPosition = m_currentPosition + getUpAxisDirections()[m_upAxis] * (m_stepHeight + (m_verticalOffset > 0.f ? m_verticalOffset : 0.f));
	start.setIdentity();
	end.setIdentity();
	start.setOrigin(m_currentPosition + getUpAxisDirections()[m_upAxis] * (m_convexShape->getMargin() + m_addedMargin));
	end.setOrigin(m_targetPosition);

	DGKClosestNotMeConvexResultCallback callback(m_ghostObject, -getUpAxisDirections()[m_upAxis], btScalar(0.7071));
	callback.m_collisionFilterGroup = getGhostObject()->getBroadphaseHandle()->m_collisionFilterGroup;
	callback.m_collisionFilterMask = getGhostObject()->getBroadphaseHandle()->m_collisionFilterMask;
	if (m_useGhostObjectSweepTest)
		m_ghostObject->convexSweepTest(m_convexShape, start, end, callback, world->getDispatchInfo().m_allowedCcdPenetration);
	else
		world->convexSweepTest(m_convexShape, start, end, callback);

	if (callback.hasHit())
	{
		// only modify the position if the hit was a slope and not a wall or ceiling
		if (callback.m_hitNormalWorld.dot(getUpAxisDirections()[m_upAxis]) > 0.0)
		{
			m_currentStepOffset = m_stepHeight * callback.m_closestHitFraction;
			m_currentPosition.setInterpolate3(m_currentPosition, m_targetPosition, callback.m_closestHitFraction);
		}
		if (m_wasJumping == false && m_fThrustUpwards == 0)
		{
			m_verticalVelocity = 0.0;
			m_verticalOffset = 0.0;
		}
	}
	else
	{
		m_currentStepOffset = m_stepHeight;
		m_currentPosition = m_targetPosition;
	}
}

void DGKCharacterController::updateTargetPositionBasedOnCollision(const btVector3& hitNormal, btScalar tangentMag, btScalar normalMag)
{
	(void)tangentMag; // DBPro disabled the tangent part
	btVector3 movementDirection = m_targetPosition - m_currentPosition;
	btScalar movementLength = movementDirection.length();
	if (movementLength > SIMD_EPSILON)
	{
		movementDirection.normalize();
		btVector3 reflectDir = computeReflectionDirection(movementDirection, hitNormal);
		if (reflectDir.fuzzyZero())
			return;
		reflectDir.normalize();
		btVector3 perpindicularDir = perpindicularComponent(reflectDir, hitNormal);
		m_targetPosition = m_currentPosition;
		if (normalMag != 0.0)
		{
			btVector3 perpComponent = perpindicularDir * btScalar(normalMag * movementLength);
			m_targetPosition += perpComponent;
		}
	}
}

void DGKCharacterController::stepForwardAndStrafe(btCollisionWorld* collisionWorld, const btVector3& walkMove)
{
	// phase 2: forward and strafe
	btTransform start, end;
	m_targetPosition = m_currentPosition + walkMove;
	start.setIdentity();
	end.setIdentity();

	btScalar fraction = 1.0;
	btScalar distance2;
	if (m_touchingContact && m_normalizedDirection.dot(m_touchingNormal) > btScalar(0.0))
		updateTargetPositionBasedOnCollision(m_touchingNormal);

	int maxIter = 10;
	while (fraction > btScalar(0.01) && maxIter-- > 0)
	{
		start.setOrigin(m_currentPosition);
		end.setOrigin(m_targetPosition);
		btVector3 sweepDirNegative(m_currentPosition - m_targetPosition);

		DGKClosestNotMeConvexResultCallback callback(m_ghostObject, sweepDirNegative, btScalar(0.0));
		callback.m_collisionFilterGroup = getGhostObject()->getBroadphaseHandle()->m_collisionFilterGroup;
		callback.m_collisionFilterMask = getGhostObject()->getBroadphaseHandle()->m_collisionFilterMask;

		btScalar margin = m_convexShape->getMargin();
		m_convexShape->setMargin(margin + m_addedMargin);
		if (m_useGhostObjectSweepTest)
			m_ghostObject->convexSweepTest(m_convexShape, start, end, callback, collisionWorld->getDispatchInfo().m_allowedCcdPenetration);
		else
			collisionWorld->convexSweepTest(m_convexShape, start, end, callback, collisionWorld->getDispatchInfo().m_allowedCcdPenetration);
		m_convexShape->setMargin(margin);

		fraction -= callback.m_closestHitFraction;
		if (callback.hasHit())
		{
			// we moved only a fraction
			updateTargetPositionBasedOnCollision(callback.m_hitNormalWorld);
			btVector3 currentDir = m_targetPosition - m_currentPosition;
			distance2 = currentDir.length2();
			if (distance2 > SIMD_EPSILON)
			{
				currentDir.normalize();
				// Quake2: if velocity is against the original velocity, stop to avoid tiny oscillations in sloping corners
				if (currentDir.dot(m_normalizedDirection) <= btScalar(0.0))
					break;
			}
			else
				break;
		}
		else
			m_currentPosition = m_targetPosition; // we moved the whole way
	}
}

void DGKCharacterController::stepDown(btCollisionWorld* collisionWorld, btScalar dt)
{
	// phase 3: down
	btTransform start, end;
	btScalar downVelocity = (m_verticalVelocity < 0.f ? -m_verticalVelocity : 0.f) * dt;
	btVector3 step_drop = getUpAxisDirections()[m_upAxis] * (m_currentStepOffset + downVelocity);
	m_targetPosition -= step_drop;
	start.setIdentity();
	end.setIdentity();
	start.setOrigin(m_currentPosition);
	end.setOrigin(m_targetPosition);

	DGKClosestNotMeConvexResultCallback callback(m_ghostObject, getUpAxisDirections()[m_upAxis], m_maxSlopeCosine);
	callback.m_collisionFilterGroup = getGhostObject()->getBroadphaseHandle()->m_collisionFilterGroup;
	callback.m_collisionFilterMask = getGhostObject()->getBroadphaseHandle()->m_collisionFilterMask;
	if (m_useGhostObjectSweepTest)
		m_ghostObject->convexSweepTest(m_convexShape, start, end, callback, collisionWorld->getDispatchInfo().m_allowedCcdPenetration);
	else
		collisionWorld->convexSweepTest(m_convexShape, start, end, callback, collisionWorld->getDispatchInfo().m_allowedCcdPenetration);

	// m_iJumpImmunity: do not detect the floor right after leaping up
	if (callback.hasHit() && m_iJumpImmunity == 0)
	{
		// we dropped a fraction of the height -> hit floor
		m_currentPosition.setInterpolate3(m_currentPosition, m_targetPosition, callback.m_closestHitFraction);
		if (m_fThrustUpwards == 0)
		{
			m_verticalVelocity = 0.0;
			m_verticalOffset = 0.0;
		}
		m_wasJumping = false;
		// when we hit the floor, we report the distance dropped
		if (iHitFloor == 0)
		{
			fLastFloorYPos = fThisFloorYPos;
			fThisFloorYPos = m_currentPosition.getY();
			fFallDistance = (fLastFloorYPos - fThisFloorYPos);
			iHitFloor = 1 + callback.GetArbValue();
		}
	}
	else
		m_currentPosition = m_targetPosition; // we dropped the full height and are still going
}

void DGKCharacterController::setWalkDirection(const btVector3& walkDirection)
{
	m_useWalkDirection = true;
	m_walkDirection = walkDirection;
	m_normalizedDirection = getNormalizedVector(m_walkDirection);
}

void DGKCharacterController::setVelocityForTimeInterval(const btVector3& velocity, btScalar timeInterval)
{
	m_useWalkDirection = false;
	m_walkDirection = velocity;
	m_normalizedDirection = getNormalizedVector(m_walkDirection);
	m_velocityTimeInterval = timeInterval;
}

void DGKCharacterController::reset()
{
}

void DGKCharacterController::warp(const btVector3& origin)
{
	btTransform xform;
	xform.setIdentity();
	xform.setOrigin(origin);
	m_ghostObject->setWorldTransform(xform);
}

void DGKCharacterController::preStep(btCollisionWorld* collisionWorld)
{
	int numPenetrationLoops = 0;
	m_touchingContact = false;
	while (recoverFromPenetration(collisionWorld))
	{
		numPenetrationLoops++;
		m_touchingContact = true;
		if (numPenetrationLoops > 4)
			break;
	}
	m_currentPosition = m_ghostObject->getWorldTransform().getOrigin();
	m_targetPosition = m_currentPosition;
}

void DGKCharacterController::playerStep(btCollisionWorld* collisionWorld, btScalar dt)
{
	if (!m_useWalkDirection && m_velocityTimeInterval <= 0.0)
		return; // no motion

	m_wasOnGround = onGround();

	// the controller sinks slowly in water (DBPro: 480 = waterline 500 - player height 40 + swim offset 20)
	float fWaterLine = m_fWaterLineY / m_worldScale;
	float fDiff = fWaterLine - m_currentPosition.getY();
	if (fDiff > 0)
	{
		m_waterGravityMultiplier = 0.001f;
		// slower movement deeper in the water, no vertical walking
		float fAmount = 1 - (fDiff * m_worldScale) / 25.0f;
		if (fAmount < 0.5f)
			fAmount = 0.5f;
		m_walkDirection *= fAmount;
		m_walkDirection.setY(0);
	}
	else
		m_waterGravityMultiplier = 1.0f;

	// fall velocity
	m_verticalVelocity -= m_gravity * m_waterGravityMultiplier * dt;
	if (m_verticalVelocity > 0.0 && m_verticalVelocity > m_jumpSpeed)
		m_verticalVelocity = m_jumpSpeed;
	if (m_verticalVelocity < 0.0 && btFabs(m_verticalVelocity) > btFabs(m_fallSpeed))
		m_verticalVelocity = -btFabs(m_fallSpeed);

	// a jump only detects the floor once the velocity changes direction
	if (m_wasJumping == true && m_iJumpImmunity > 0)
	{
		m_verticalVelocity = m_jumpSpeed;
		m_iJumpImmunity--;
	}

	// thrust
	if (m_fThrustUpwards > 0)
	{
		// record the altitude while thrusting so fall damage can be assessed
		if (btFabs(m_verticalVelocity) < btFabs(m_fallSpeed) / 2.0f)
			fThisFloorYPos = m_currentPosition.getY();
		m_verticalVelocity += m_fThrustUpwards * 40 * dt;
		if (m_verticalVelocity > m_jumpSpeed / 2)
			m_verticalVelocity = m_jumpSpeed / 2;
	}

	m_verticalOffset = m_verticalVelocity * dt;

	btTransform xform = m_ghostObject->getWorldTransform();
	stepUp(collisionWorld);
	if (m_useWalkDirection)
		stepForwardAndStrafe(collisionWorld, m_walkDirection);
	else
	{
		btScalar dtMoving = (dt < m_velocityTimeInterval) ? dt : m_velocityTimeInterval;
		m_velocityTimeInterval -= dt;
		btVector3 move = m_walkDirection * dtMoving;
		stepForwardAndStrafe(collisionWorld, move);
	}
	stepDown(collisionWorld, dt);
	xform.setOrigin(m_currentPosition);
	m_ghostObject->setWorldTransform(xform);
}

void DGKCharacterController::setWaterLineY(btScalar waterliney)
{
	m_fWaterLineY = waterliney;
}

void DGKCharacterController::setFallSpeed(btScalar fallSpeed)
{
	m_fallSpeed = fallSpeed;
}

void DGKCharacterController::setJumpSpeed(btScalar jumpSpeed)
{
	m_jumpSpeed = jumpSpeed;
}

void DGKCharacterController::setMaxJumpHeight(btScalar maxJumpHeight)
{
	m_maxJumpHeight = maxJumpHeight;
}

bool DGKCharacterController::canJump() const
{
	return onGround();
}

void DGKCharacterController::jump()
{
	if (!canJump())
		return;
	m_verticalVelocity = m_jumpSpeed;
	m_wasJumping = true;
	m_iJumpImmunity = 5;
	fLastFloorYPos = m_currentPosition.getY() + m_maxJumpHeight;
}

void DGKCharacterController::setGravity(btScalar gravity)
{
	m_gravity = gravity;
}

btScalar DGKCharacterController::getGravity() const
{
	return m_gravity;
}

void DGKCharacterController::setMaxSlope(btScalar slopeRadians)
{
	m_maxSlopeRadians = slopeRadians;
	m_maxSlopeCosine = btCos(slopeRadians);
}

btScalar DGKCharacterController::getMaxSlope() const
{
	return m_maxSlopeRadians;
}

bool DGKCharacterController::onGround() const
{
	// about to fall or running up a slope: can jump; in a full fall or on a steep slope: cannot
	return std::fabs(m_verticalVelocity) < m_fallSpeed / 2 && m_wasJumping == false;
}

btVector3* DGKCharacterController::getUpAxisDirections()
{
	static btVector3 sUpAxisDirection[3] = { btVector3(1.0f, 0.0f, 0.0f), btVector3(0.0f, 1.0f, 0.0f), btVector3(0.0f, 0.0f, 1.0f) };
	return sUpAxisDirection;
}

void DGKCharacterController::debugDraw(btIDebugDraw* debugDrawer)
{
	(void)debugDrawer;
}

void DGKCharacterController::resetFallStuff()
{
	// reset when the player controller is reset
	iHitFloor = 0;
	fLastFloorYPos = 0;
	fThisFloorYPos = 0;
	fFallDistance = 0;
}

#endif
