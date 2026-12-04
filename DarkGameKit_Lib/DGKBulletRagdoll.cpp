// Ragdolls of DBPro's Bullet module: a port of DBProRagDoll, DBProRagDollBone, DBProRagdollManager
// and DBProJoints (Stab In The Dark Software's Bullet wrapper inside DarkBASIC Professional).
// Each bone is a capsule between two limbs; the limbs assigned to a bone follow its rigid body
// through the frame matrices (DBPro's bCustomBoneMatrix).
#ifdef DGK_BULLET

#include "DGKBulletInternal.h"
#include "DGKBasic3D.h"
#include <cmath>

namespace dgkbullet
{
	std::map<int, std::unique_ptr<Ragdoll>> ragdolls;
	Ragdoll* currentRagdoll = nullptr;

	static btVector3 LimbPosition(int object, int limb)
	{
		return btVector3(dbLimbPositionX(object, limb), dbLimbPositionY(object, limb), dbLimbPositionZ(object, limb));
	}

	static btMatrix3x3 EulerYPR(float xDeg, float yDeg, float zDeg)
	{
		btMatrix3x3 m;
		m.setEulerYPR(btRadians(zDeg), btRadians(yDeg), btRadians(xDeg));
		return m;
	}

	static btMatrix3x3 LimbRotation(int object, int limb)
	{
		return EulerYPR(dbLimbDirectionX(object, limb), dbLimbDirectionY(object, limb), dbLimbDirectionZ(object, limb));
	}

	static btMatrix3x3 ObjectRotationBT(int object)
	{
		return EulerYPR(dbObjectAngleX(object), dbObjectAngleY(object), dbObjectAngleZ(object));
	}

	// ---------------------------------------------------------------------------
	// Ragdoll
	// ---------------------------------------------------------------------------
	Ragdoll::Ragdoll(int ragdollID) : id(ragdollID)
	{
	}

	Ragdoll::~Ragdoll()
	{
		for (auto& joint : joints)
			world->removeConstraint(joint.get());
		joints.clear();
		for (auto& bone : bones)
			world->removeRigidBody(bone->body.get());
		bones.clear();
	}

	int Ragdoll::AddBone(int startLimb, int endLimb, btScalar diameter, btScalar lengthmod, int group, int mask)
	{
		auto bone = std::make_unique<RagdollBone>();
		bone->objectID = id;
		bone->startLimb = startLimb;
		bone->endLimb = endLimb;
		bone->diameter = diameter;
		bone->lengthmod = lengthmod;

		btVector3 joint1 = LimbPosition(id, startLimb);
		btVector3 joint2 = LimbPosition(id, endLimb);
		btVector3 resultVec = joint1 - joint2;
		btVector3 boneVec = resultVec;
		bone->normVec = boneVec.fuzzyZero() ? btVector3(0, 0, 0) : boneVec.normalize();
		btScalar height = resultVec.length() * lengthmod;
		bone->volume = diameter * diameter * height;
		resultVec = resultVec / 2;
		btVector3 positionVec = joint1 - resultVec;

		// DBPro made a temporary capsule object, positioned it between the limbs and pointed it at
		// the end limb, only to read its angles back (and deleted it): the point-at angles
		Vector3 angles = { 0, 0, 0 };
		AngleFromPoint({ (float)positionVec.x(), (float)positionVec.y(), (float)positionVec.z() },
		               { (float)joint2.x(), (float)joint2.y(), (float)joint2.z() }, angles);

		bone->shape = std::make_unique<btCapsuleShapeZ>(btScalar(diameter / gSc / 2), btScalar((height - diameter) / gSc));
		btTransform boneTrans;
		boneTrans.setIdentity();
		boneTrans.setOrigin(positionVec / gSc);
		boneTrans.setBasis(EulerYPR(angles.x, angles.y, angles.z));

		btScalar mass = 1.0f;
		btVector3 localInertia(0, 0, 0);
		bone->shape->calculateLocalInertia(mass, localInertia);
		bone->motionState = std::make_unique<btDefaultMotionState>(boneTrans);
		btRigidBody::btRigidBodyConstructionInfo info(mass, bone->motionState.get(), bone->shape.get(), localInertia);
		bone->body = std::make_unique<btRigidBody>(info);
		bone->body->setUserIndex(id); // collision messages report the ragdoll's object
		world->addRigidBody(bone->body.get(), group, mask);
		bone->initialRotation = bone->body->getWorldTransform().getBasis();
		bones.push_back(std::move(bone));
		return (int)bones.size() - 1;
	}

	static void CreateLocalTransforms(btRigidBody* a, btRigidBody* b, const btTransform& jointTrans, btTransform& localA, btTransform& localB)
	{
		localA = a->getWorldTransform().inverse() * jointTrans;
		localB = b->getWorldTransform().inverse() * jointTrans;
	}

	static btTransform JointTransform(int object, int limb, const btVector3& jointRotation)
	{
		btVector3 jointPosition = LimbPosition(object, limb) / gSc;
		btMatrix3x3 jointMatrix;
		jointMatrix.setEulerZYX(btRadians(jointRotation.getY()), btRadians(jointRotation.getX()), btRadians(jointRotation.getZ()));
		btTransform jointTrans;
		jointTrans.setIdentity();
		jointTrans.setBasis(jointMatrix);
		btTransform limbRotationTrans;
		limbRotationTrans.setIdentity();
		limbRotationTrans.setBasis(LimbRotation(object, limb)); // this rotation works for the model's limb rotations
		jointTrans = limbRotationTrans * jointTrans;
		jointTrans.setOrigin(jointPosition);
		return jointTrans;
	}

	void Ragdoll::AddHingeJoint(int boneA, int boneB, int limbID, const btVector3& jointRotation, btScalar minRotation, btScalar maxRotation)
	{
		if (boneA < 0 || boneA >= (int)bones.size() || boneB < 0 || boneB >= (int)bones.size())
			return Warn("Bullet: ragdoll bone does not exist");
		btRigidBody* a = bones[boneA]->body.get();
		btRigidBody* b = bones[boneB]->body.get();
		btTransform localA, localB;
		CreateLocalTransforms(a, b, JointTransform(id, limbID, jointRotation), localA, localB);
		const btVector3 &n1 = bones[boneA]->normVec, &n2 = bones[boneB]->normVec;
		btScalar ang = n1.fuzzyZero() || n2.fuzzyZero() ? btScalar(0) : n1.angle(n2);
		btScalar minLimit = btRadians(minRotation) - std::fabs(ang);
		btScalar maxLimit = btRadians(maxRotation) - std::fabs(ang);
		auto hinge = std::make_unique<btHingeConstraint>(*a, *b, localA, localB);
		hinge->setLimit(minLimit, maxLimit);
		world->addConstraint(hinge.get(), true);
		joints.push_back(std::move(hinge));
	}

	void Ragdoll::AddTwistConstraint(int boneA, int boneB, int limbID, const btVector3& jointRotation, const btVector3& limits)
	{
		if (boneA < 0 || boneA >= (int)bones.size() || boneB < 0 || boneB >= (int)bones.size())
			return Warn("Bullet: ragdoll bone does not exist");
		btRigidBody* a = bones[boneA]->body.get();
		btRigidBody* b = bones[boneB]->body.get();
		btTransform localA, localB;
		CreateLocalTransforms(a, b, JointTransform(id, limbID, jointRotation), localA, localB);
		auto cone = std::make_unique<btConeTwistConstraint>(*a, *b, localA, localB);
		cone->setLimit(btRadians(limits.getZ()), btRadians(limits.getY()), btRadians(limits.getX()));
		world->addConstraint(cone.get(), true);
		joints.push_back(std::move(cone));
	}

	void Ragdoll::AssignLimbIDToBone(int boneIndex, int limbID)
	{
		if (boneIndex < 0 || boneIndex >= (int)bones.size())
			return Warn("Bullet: ragdoll bone does not exist");
		RagdollBone& bone = *bones[boneIndex];
		bone.limbIDs.push_back(limbID);
		btVector3 limbWorldPosition = LimbPosition(id, limbID) / gSc;
		const btTransform& bodyTrans = bone.body->getWorldTransform();
		btVector3 limbOffset = limbWorldPosition - bodyTrans.getOrigin();
		bone.limbOffsets.push_back(limbOffset * bodyTrans.getBasis());
		btVector3 objectTranslation = btVector3(dbObjectPositionX(id), dbObjectPositionY(id), dbObjectPositionZ(id)) / gSc;
		bone.centerOfObjectOffsets.push_back(limbWorldPosition - objectTranslation);
		bone.limbInitialRotation.push_back(LimbRotation(id, limbID));
	}

	void Ragdoll::Finalize()
	{
		for (auto& bone : bones)
			totalVolume += bone->volume;
		totalDensity = totalVolume > 0 ? totalWeight / totalVolume : 0;
		for (auto& bone : bones)
		{
			btScalar mass = totalDensity * bone->volume;
			btVector3 localInertia(0, 0, 0);
			bone->body->getCollisionShape()->calculateLocalInertia(mass, localInertia);
			bone->body->setMassProps(mass, localInertia);
			bone->body->setFriction(0.75f);
			bone->body->setDamping(linearDamping, angularDamping);
			bone->body->setDeactivationTime(deactivationTime);
			bone->body->setSleepingThresholds(linearSleeping, angularSleeping);
		}
		if (DGKObject* object = FindObject(id))
			object->customBones = true;
	}

	void Ragdoll::Activate()
	{
		for (auto& bone : bones)
			bone->body->activate();
	}

	void Ragdoll::ApplyForce(int limb, const btVector3& start, const btVector3& end, float forceValue)
	{
		for (auto& bone : bones)
		{
			btVector3 force = end - start;
			if (force.fuzzyZero())
				return;
			force = force / force.length() / gSc;
			force = force * (forceValue / gSc);
			btVector3 relPos(0, 0, 0);
			if (limb == -1)
				bone->body->applyForce(force, relPos);
			else
				for (int boneLimb : bone->limbIDs)
					if (boneLimb == limb)
						bone->body->applyForce(force, relPos);
		}
	}

	void Ragdoll::Update()
	{
		needsCullingUpdate = true;
		DGKObject* object = FindObject(id);
		if (object == nullptr)
			return;

		btTransform modelTrans, modelTransRot, limbInitialRotationTrans;
		modelTrans.setIdentity();
		modelTransRot.setIdentity();
		limbInitialRotationTrans.setIdentity();
		modelTransRot.setBasis(ObjectRotationBT(id));
		btVector3 modelPosition = -btVector3(object->position.x, object->position.y, object->position.z) / gSc;
		modelTrans.setOrigin(modelPosition);

		bool stillMoving = false;
		for (auto& bonePtr : bones)
		{
			RagdollBone& bone = *bonePtr;
			btTransform boneWorldTransform = bone.body->getWorldTransform();
			btTransform boneRotatedWorldTransform;
			boneRotatedWorldTransform.setIdentity();
			boneRotatedWorldTransform.setBasis(boneWorldTransform.getBasis() * bone.initialRotation.inverse());
			for (size_t j = 0; j < bone.limbOffsets.size(); j++)
			{
				btVector3 finalWorldPosition = boneWorldTransform * bone.limbOffsets[j];
				finalWorldPosition = modelTrans * finalWorldPosition;
				btTransform newLimbWorldTransform;
				newLimbWorldTransform.setOrigin(finalWorldPosition * gSc);
				newLimbWorldTransform.setBasis(boneRotatedWorldTransform.getBasis());
				limbInitialRotationTrans.setBasis(bone.limbInitialRotation[j]);
				limbInitialRotationTrans = limbInitialRotationTrans * modelTransRot.inverse();
				newLimbWorldTransform = newLimbWorldTransform * limbInitialRotationTrans;
				newLimbWorldTransform = modelTransRot.inverse() * (newLimbWorldTransform * modelTransRot);
				int limb = bone.limbIDs[j];
				if (limb >= 0 && limb < (int)object->frames.size())
					object->frames[limb].combined = ToMatrix(newLimbWorldTransform);
			}
			const float epsilonToFreezeLin = 0.04f;
			const float epsilonToFreezeAng = 0.30f;
			btVector3 lin = bone.body->getLinearVelocity();
			btVector3 ang = bone.body->getAngularVelocity();
			if (std::fabs(lin.getX()) + std::fabs(lin.getY()) + std::fabs(lin.getZ()) > epsilonToFreezeLin)
				stillMoving = true;
			if (std::fabs(ang.getX()) + std::fabs(ang.getY()) + std::fabs(ang.getZ()) > epsilonToFreezeAng)
				stillMoving = true;
		}
		object->poseDirty = true; // skinning follows the new frame matrices
		if (!stillMoving)
			SetStatic(true);
	}

	bool Ragdoll::IsSleeping() const
	{
		bool sleeping = true;
		for (auto& bone : bones)
			sleeping = sleeping && !bone->body->isActive();
		return sleeping;
	}

	void Ragdoll::SetStatic(bool on)
	{
		isStatic = on;
		for (auto& bone : bones)
		{
			btScalar mass = on ? 0.0f : totalDensity * bone->volume;
			btVector3 localInertia(0, 0, 0);
			bone->body->getCollisionShape()->calculateLocalInertia(mass, localInertia);
			bone->body->setMassProps(mass, localInertia);
		}
	}

	void Ragdoll::SetFriction(btScalar friction)
	{
		for (auto& bone : bones)
		{
			bone->body->setFriction(friction);
			bone->body->setAnisotropicFriction(btVector3(friction, friction, friction), 1);
		}
	}

	bool Ragdoll::IsBoneObject(int objectID) const
	{
		for (auto& bone : bones)
			if (bone->objectID == objectID)
				return true;
		return false;
	}

	void Ragdoll::ResetForAnimation()
	{
		if (DGKObject* object = FindObject(id))
		{
			object->customBones = false;
			object->poseDirty = true;
		}
	}

	Ragdoll* FindRagdoll(int id)
	{
		auto it = ragdolls.find(id);
		return it == ragdolls.end() ? nullptr : it->second.get();
	}

	void UpdateRagdolls()
	{
		for (auto& [id, ragdoll] : ragdolls)
		{
			// travel per update of the ragdoll's centre (ODE_GetBodyTravelDistance)
			btVector3 centre(0, 0, 0);
			for (auto& bone : ragdoll->bones)
				centre += bone->body->getWorldTransform().getOrigin();
			if (!ragdoll->bones.empty())
				centre /= (btScalar)ragdoll->bones.size();
			ragdoll->travel = ragdoll->hasCentre ? (centre - ragdoll->lastCentre) * gSc : btVector3(0, 0, 0);
			ragdoll->lastCentre = centre;
			ragdoll->hasCentre = true;

			if (!ragdoll->IsSleeping())
				ragdoll->Update();
			if (ragdoll->responseMode == 2) // ODE_SetBodyResponse 2: the ragdoll does not move
				for (auto& bone : ragdoll->bones)
					bone->body->setLinearVelocity(btVector3(0, 0, 0));
		}
	}

	void DeleteAllRagdolls()
	{
		for (auto& [id, ragdoll] : ragdolls)
			ragdoll->ResetForAnimation();
		ragdolls.clear();
		delete currentRagdoll;
		currentRagdoll = nullptr;
	}
}

#endif
