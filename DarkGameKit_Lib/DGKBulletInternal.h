#pragma once
// Internal state shared by DGKBullet.cpp and DGKBulletRagdoll.cpp (not part of the public API).
#ifdef DGK_BULLET

#include "DGK3D.h"
#include "btBulletDynamicsCommon.h"
#include <map>
#include <memory>
#include <vector>

namespace dgkbullet
{
	constexpr float gSc = 40.0f;   // DBPro's world scale: Bullet works in units / 40
	constexpr float gMs = 50.0f;   // mass = volume / gMs

	extern btDiscreteDynamicsWorld* world;

	void Warn(const char* text);
	Matrix ToMatrix(const btTransform& t);        // DBPro's BT2DX_MATRIX: rotation then translation (Direct3D layout)
	Matrix ToMatrix(const btQuaternion& q);       // D3DXMatrixRotationQuaternion
	btQuaternion EulerQuaternion(float xRad, float yRad, float zRad); // D3DX QuatX * QuatY * QuatZ

	// ragdolls (port of DBPro's DBProRagDoll / DBProRagDollBone / DBProRagdollManager)
	struct RagdollBone
	{
		int objectID = 0, startLimb = 0, endLimb = 0;
		btScalar diameter = 0, lengthmod = 1;
		btVector3 normVec;
		btScalar volume = 0;
		btMatrix3x3 initialRotation;
		std::unique_ptr<btCollisionShape> shape;
		std::unique_ptr<btDefaultMotionState> motionState;
		std::unique_ptr<btRigidBody> body;
		std::vector<int> limbIDs;
		std::vector<btVector3> limbOffsets;
		std::vector<btMatrix3x3> limbInitialRotation;
		std::vector<btVector3> centerOfObjectOffsets;
	};

	struct Ragdoll
	{
		int id = 0;
		std::vector<std::unique_ptr<RagdollBone>> bones;
		std::vector<std::unique_ptr<btTypedConstraint>> joints;
		btScalar totalWeight = 0, totalVolume = 0, totalDensity = 0;
		btScalar linearDamping = 0.05f, angularDamping = 0.85f;
		btScalar linearSleeping = 1.6f, angularSleeping = 2.5f;
		btScalar deactivationTime = 0.8f;
		bool isStatic = false;
		bool needsCullingUpdate = false;
		btVector3 lastCentre = btVector3(0, 0, 0); // travel distance (ODE_GetBodyTravelDistance)
		btVector3 travel = btVector3(0, 0, 0);
		bool hasCentre = false;
		int responseMode = 0;

		explicit Ragdoll(int ragdollID);
		~Ragdoll();
		int AddBone(int startLimb, int endLimb, btScalar diameter, btScalar lengthmod, int group, int mask);
		void AddHingeJoint(int boneA, int boneB, int limbID, const btVector3& jointRotation, btScalar minRotation, btScalar maxRotation);
		void AddTwistConstraint(int boneA, int boneB, int limbID, const btVector3& jointRotation, const btVector3& limits);
		void AssignLimbIDToBone(int bone, int limbID);
		void Finalize();
		void Activate();
		void ApplyForce(int limb, const btVector3& start, const btVector3& end, float force);
		void Update();
		bool IsSleeping() const;
		void SetStatic(bool on);
		void SetFriction(btScalar friction);
		bool IsBoneObject(int objectID) const;
		void ResetForAnimation();
	};

	extern std::map<int, std::unique_ptr<Ragdoll>> ragdolls;
	extern Ragdoll* currentRagdoll;               // between BPhys_RagDollBegin and BPhys_RagDollEnd
	Ragdoll* FindRagdoll(int id);
	void UpdateRagdolls();
	void DeleteAllRagdolls();
}

#endif
