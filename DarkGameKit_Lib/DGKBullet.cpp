// Physics: DBPro's Bullet module (DarkSDK/Bullet, Shared/Bullet/BulletPhysics.cpp) on Bullet Physics 3.
//
// DBPro 7.x replaced its ODE physics with Bullet but kept the "ODE ..." command names. Its DLL
// exports more commands than the Bullet code implements: those come from the older ODE module
// and are mapped onto Bullet here following the ODE code (world ERP/CFM, contact parameters,
// collision messages, hinge and ball joints, gravity per body, ray casts against one object).
// The rest behaves as in DBPro, including its no-ops (ODE_SetActive, ODE_SetNoGravity,
// ODE_SetBodyMass) and its quirks (ODE_SetWorldGravity only changes the character controller).
//
// Units: Bullet works in world units / gSc (40); a body's mass is its volume / gMs (50).
// Rotations follow DBPro: D3DX quaternions QuatX * QuatY * QuatZ (X, then Y, then Z).
#include "DGKBullet.h"

#ifdef DGK_BULLET

#include "DGKBulletInternal.h"
#include "DGKBulletCharacter.h"
#include "DGKBasic3D.h"
#include "DGKVector.h"
#include "BulletCollision/CollisionShapes/btHeightfieldTerrainShape.h"
#include "BulletCollision/CollisionDispatch/btGhostObject.h"
#include <cmath>
#include <cstring>
#include <deque>
#include <set>
#include <string>

namespace dgkbullet
{
	btDiscreteDynamicsWorld* world = nullptr;

	void Warn(const char* text)
	{
		static std::set<std::string> reported;
		if (reported.insert(text).second)
			std::cerr << "DarkGameKit: " << text << "\n";
	}

	Matrix ToMatrix(const btQuaternion& q)
	{
		return QuaternionToMatrix({ (float)q.x(), (float)q.y(), (float)q.z(), (float)q.w() });
	}

	Matrix ToMatrix(const btTransform& t)
	{
		Matrix m = ToMatrix(t.getRotation());
		m.m12 = (float)t.getOrigin().x();
		m.m13 = (float)t.getOrigin().y();
		m.m14 = (float)t.getOrigin().z();
		return m;
	}

	btQuaternion EulerQuaternion(float xRad, float yRad, float zRad)
	{
		// D3DXQUATERNION QuatX * QuatY * QuatZ (D3DX multiplies in reverse order)
		btQuaternion qx(btVector3(1, 0, 0), xRad), qy(btVector3(0, 1, 0), yRad), qz(btVector3(0, 0, 1), zRad);
		return qz * qy * qx;
	}
}

using namespace dgkbullet;

namespace
{
	enum CollisionTypes { COL_NOTHING = 0, COL_TERRAIN = 1, COL_OBJECT = 2, COL_CAPSULECHAR = 4 };
	const short collidesWith = COL_OBJECT | COL_CAPSULECHAR | COL_TERRAIN;

	// ODE's surface mode bits (ODE_SetSurfaceMode modes 0..12)
	enum SurfaceBits { SURF_MU2 = 1, SURF_FDIR1 = 2, SURF_BOUNCE = 4, SURF_SOFTERP = 8, SURF_SOFTCFM = 16 };

	struct PhysObject
	{
		int id = 0;
		btRigidBody* body = nullptr;
		bool dynamicUpdate = false;
		btDefaultMotionState* motionState = nullptr;
		bool capsuleControl = false;
		bool buoyant = false;
		// mesh vertices or terrain heights, and mesh indices: Bullet points into them, so they
		// live on the heap and stay put when the object list grows
		std::unique_ptr<std::vector<float>> mem1;
		std::unique_ptr<std::vector<unsigned int>> mem2;
		float scaled = 1.0f;
		float raised = 1.0f;
		Vector3 size = { 0, 0, 0 };       // body size in world units (ODE_GetBodyHeight)
		// ODE extras
		int responseMode = 0;
		float contact[10] = {};
		bool contactSet[10] = {};
		unsigned int surfaceMode = 0;
		float restitution = 0.0f;
		bool grab = false;
		btMatrix3x3 grabBasis;
		bool rayCast = false;
	};

	struct CollisionMessage
	{
		int objectA = 0, objectB = 0;
		float contactA = 0, contactB = 0;
		btVector3 velocityA = btVector3(0, 0, 0), velocityB = btVector3(0, 0, 0);
		btVector3 angularA = btVector3(0, 0, 0), angularB = btVector3(0, 0, 0);
	};

	std::vector<PhysObject> objects;
	std::vector<btCollisionShape*> shapes;
	std::vector<btTriangleIndexVertexArray*> indexArrays;
	std::vector<btTypedConstraint*> otherConstraints;      // swing door hinges
	std::map<int, btTypedConstraint*> joints;               // ODE_CreateHingeJoint / ODE_CreateBallJoint
	btDefaultCollisionConfiguration* collisionConfiguration = nullptr;
	btCollisionDispatcher* dispatcher = nullptr;
	btAxisSweep3* sweepBP = nullptr;
	btSequentialImpulseConstraintSolver* solver = nullptr;
	btGhostPairCallback* ghostPairCallback = nullptr;
	btPairCachingGhostObject* ghostObject = nullptr;
	DGKCharacterController* character = nullptr;
	int characterControlObject = 0;
	float characterGravity = 900.0f;
	float characterFallSpeed = 5000.0f;
	float characterMaxSlope = 70.0f;
	float waterLineY = 500.0f;
	int hitObjectNumber = 0;
	btVector3 hitPointWorld(0, 0, 0);
	btVector3 hitNormalWorld(0, 0, 0);
	btCompoundShape* importerCompoundShape = nullptr;
	std::deque<CollisionMessage> collisionStack;            // newest at the back (ODE's std::stack)
	CollisionMessage collisionMessage;
	const size_t maxCollisionMessages = 4096;
	float worldStep = 0.0f;
	int stepMode = 0;
	int ragdollMode = 1;

	bool NoWorld()
	{
		if (world == nullptr)
		{
			Warn("Bullet: ODE_Start has not been called");
			return true;
		}
		return false;
	}

	PhysObject* FindPhys(int id)
	{
		for (PhysObject& o : objects)
			if (o.id == id)
				return &o;
		return nullptr;
	}

	// DBPro reads the object's collision bounds (unscaled), scale, position and angles
	struct Placement
	{
		float xSize, ySize, zSize, xPos, yPos, zPos, xRot, yRot, zRot;
	};

	Placement ObjectPlacement(const DGKObject& o)
	{
		Placement p;
		p.xSize = (o.boundMax.x - o.boundMin.x) * o.scale.x;
		p.ySize = (o.boundMax.y - o.boundMin.y) * o.scale.y;
		p.zSize = (o.boundMax.z - o.boundMin.z) * o.scale.z;
		p.xPos = o.position.x;
		p.yPos = o.position.y;
		p.zPos = o.position.z;
		p.xRot = o.rotation.x * DEG2RAD;
		p.yRot = o.rotation.y * DEG2RAD;
		p.zRot = o.rotation.z * DEG2RAD;
		return p;
	}

	// centre of the collision box relative to the object's position, rotated X then Y then Z
	Vector3 CentreOffset(const DGKObject& o, const Placement& p)
	{
		Vector3 offset = { o.boundMin.x * o.scale.x + p.xSize / 2.0f, o.boundMin.y * o.scale.y + p.ySize / 2.0f, o.boundMin.z * o.scale.z + p.zSize / 2.0f };
		offset = TransformCoord(offset, MatrixRotateX(p.xRot));
		offset = TransformCoord(offset, MatrixRotateY(p.yRot));
		offset = TransformCoord(offset, MatrixRotateZ(p.zRot));
		return offset;
	}

	btTransform StartTransform(float x, float y, float z, float xRot, float yRot, float zRot)
	{
		btTransform t;
		t.setIdentity();
		t.setOrigin(btVector3(x, y, z));
		t.setRotation(EulerQuaternion(xRot, yRot, zRot));
		return t;
	}

	void AddObject(int id, btRigidBody* body, int isDynamic, btDefaultMotionState* motionState, bool capsuleMode = false, bool buoyant = false,
	               float scaled = 1.0f, float raised = 1.0f, Vector3 size = { 0, 0, 0 })
	{
		PhysObject object;
		object.id = id;
		object.body = body;
		object.dynamicUpdate = isDynamic == 1;
		object.motionState = motionState;
		object.capsuleControl = capsuleMode;
		object.buoyant = buoyant;
		object.scaled = scaled;
		object.raised = raised;
		object.size = size;
		if (body)
		{
			body->setUserIndex(id);
			body->setSleepingThresholds(1.0f, 0.25f);
			body->setFriction(0.9f);
			body->setAnisotropicFriction(btVector3(0.9f, 0.9f, 0.9f), 1);
			body->setDamping(0.001f, 0.005f);
			object.restitution = (float)body->getRestitution();
			if (body->getInvMass() > 0.0)
			{
				// DBPro reads the box dimensions whatever the shape: the dimensions of a convex
				// shape (a sphere's are its radius), the first child of a compound
				const btCollisionShape* shape = body->getCollisionShape();
				if (shape->isCompound() && ((const btCompoundShape*)shape)->getNumChildShapes() > 0)
					shape = ((const btCompoundShape*)shape)->getChildShape(0);
				if (shape->isConvex())
				{
					btVector3 bb = ((const btConvexInternalShape*)shape)->getImplicitShapeDimensions();
					btScalar diameter = bb.getX();
					diameter = bb.getY() > 0.0 && bb.getY() < diameter ? bb.getY() : diameter;
					diameter = bb.getZ() > 0.0 && bb.getZ() < diameter ? bb.getZ() : diameter;
					body->setCcdMotionThreshold(diameter / 2.0f);
					body->setCcdSweptSphereRadius(diameter);
				}
			}
		}
		objects.push_back(std::move(object));
	}

	void RemoveConstraintsOf(btRigidBody* body)
	{
		for (int i = world->getNumConstraints() - 1; i >= 0; i--)
		{
			btTypedConstraint* c = world->getConstraint(i);
			if (&c->getRigidBodyA() != body && &c->getRigidBodyB() != body)
				continue;
			world->removeConstraint(c);
			for (auto it = joints.begin(); it != joints.end(); ++it)
				if (it->second == c)
				{
					joints.erase(it);
					break;
				}
			for (auto it = otherConstraints.begin(); it != otherConstraints.end(); ++it)
				if (*it == c)
				{
					otherConstraints.erase(it);
					break;
				}
			delete c;
		}
	}

	void DestroyThisObject(PhysObject& phys)
	{
		delete phys.motionState;
		if (phys.body)
		{
			btCollisionShape* shape = phys.body->getCollisionShape();
			RemoveConstraintsOf(phys.body);
			world->removeRigidBody(phys.body);
			delete phys.body;
			for (btCollisionShape*& s : shapes)
				if (s == shape)
				{
					s = nullptr;
					delete shape;
					break;
				}
		}
		phys.mem1.reset();
		phys.mem2.reset();
		if (DGKObject* object = FindObject(phys.id))
		{
			object->customWorld = false;
			CalculateObjectWorld(*object);
		}
		phys.body = nullptr;
		phys.motionState = nullptr;
	}

	btRigidBody* MakeBody(float mass, btDefaultMotionState* motionState, btCollisionShape* shape, bool dynamic)
	{
		btVector3 localInertia(0, 0, 0);
		if (dynamic)
			shape->calculateLocalInertia(mass, localInertia);
		btRigidBody::btRigidBodyConstructionInfo info(mass, motionState, shape, localInertia);
		return new btRigidBody(info);
	}

	void ApplySurface(PhysObject& phys)
	{
		if (phys.body == nullptr)
			return;
		if (phys.contactSet[0])
			phys.body->setFriction(phys.contact[0]); // ODE's mu
		phys.body->setRestitution((phys.surfaceMode & SURF_BOUNCE) && phys.contactSet[2] ? phys.contact[2] : phys.restitution);
	}

	// ---------------------------------------------------------------------------
	// shapes (DBPro's CreateBox, CreateSphere, CreateCylinder, CreateMesh, CreateTerrain, CreateCapsule)
	// ---------------------------------------------------------------------------
	void CreateBox(int iObjectNumber, int isDynamic, int iLimbNumber, int iTipOverMode, float fWeight, float fFriction, float fRestitution,
	               bool manual, float fXIN, float fYIN, float fZIN, float fXSizeIN, float fYSizeIN, float fZSizeIN, float fXAngIN, float fYAngIN, float fZAngIN)
	{
		if (NoWorld())
			return;
		if (fWeight == -1)
			fWeight = 100.0f;
		if (fFriction == -1)
			fFriction = 100.0f;
		if (fRestitution == -1)
			fRestitution = 0.0f;
		DGKObject* object = FindObject(iObjectNumber);
		if (object == nullptr)
			return;
		CalculateObjectWorld(*object);
		float fXSize, fYSize, fZSize, fXPos, fYPos, fZPos, fXRot, fYRot, fZRot;
		if (manual)
		{
			fXPos = fXIN, fYPos = fYIN, fZPos = fZIN;
			fXSize = fXSizeIN, fYSize = fYSizeIN, fZSize = fZSizeIN;
			fXRot = fXAngIN * DEG2RAD, fYRot = fYAngIN * DEG2RAD, fZRot = fZAngIN * DEG2RAD;
		}
		else
		{
			Placement p = ObjectPlacement(*object);
			fXSize = p.xSize, fYSize = p.ySize, fZSize = p.zSize;
			fXRot = p.xRot, fYRot = p.yRot, fZRot = p.zRot;
			Vector3 offset = CentreOffset(*object, p);
			fXPos = p.xPos + offset.x, fYPos = p.yPos + offset.y, fZPos = p.zPos + offset.z;
		}
		const DGKObject* source = object->Source();
		if (iLimbNumber != -1 && iLimbNumber >= 0 && iLimbNumber < (int)source->frames.size())
		{
			const DGKMesh* mesh = source->frames[iLimbNumber].mesh.get();
			if (mesh)
			{
				fXSize = mesh->boundMax.x - mesh->boundMin.x;
				fYSize = mesh->boundMax.y - mesh->boundMin.y;
				fZSize = mesh->boundMax.z - mesh->boundMin.z;
				Vector3 limbCentre = { mesh->boundMin.x + fXSize / 2, mesh->boundMin.y + fYSize / 2, mesh->boundMin.z + fZSize / 2 };
				limbCentre = TransformCoord(limbCentre, FrameWorld(*object, iLimbNumber));
				fXPos = limbCentre.x, fYPos = limbCentre.y, fZPos = limbCentre.z;
				fXSize *= object->scale.x;
				fYSize *= object->scale.y;
				fZSize *= object->scale.z;
			}
		}
		if (fXSize < 3)
			fXSize = 3;
		if (fYSize < 6)
			fYSize = 6;
		if (fZSize < 6)
			fZSize = 6;
		Vector3 size = { fXSize, fYSize, fZSize };
		fXSize /= gSc, fYSize /= gSc, fZSize /= gSc;
		fXPos /= gSc, fYPos /= gSc, fZPos /= gSc;
		float fVolume = fXSize * fYSize * fZSize * (fWeight / 100.0f);

		bool doNotMoveOtherObjects = false;
		if (iTipOverMode == 11)
		{
			doNotMoveOtherObjects = true;
			iTipOverMode = 0;
		}
		btCollisionShape* boxShape;
		if (iTipOverMode == 0)
			boxShape = new btBoxShape(btVector3(fXSize / 2.0f, fYSize / 2.0f, fZSize / 2.0f));
		else
		{
			// a second, wider box on two axes keeps the body from tipping over the third
			btCompoundShape* compound = new btCompoundShape();
			btTransform localTrans;
			localTrans.setIdentity();
			btCollisionShape* shape1 = new btBoxShape(btVector3(fXSize / 2.0f, fYSize / 2.0f, fZSize / 2.0f));
			float fXSize2 = fXSize * 1.5f, fYSize2 = fYSize * 1.5f, fZSize2 = fZSize * 1.5f;
			if (iTipOverMode == 1)
				fXSize2 = 0.005f / gSc;
			if (iTipOverMode == 2)
				fYSize2 = 0.005f / gSc;
			if (iTipOverMode == 3)
				fZSize2 = 0.005f / gSc;
			btCollisionShape* shape2 = new btBoxShape(btVector3(fXSize2 / 2.0f, fYSize2 / 2.0f, fZSize2 / 2.0f));
			compound->addChildShape(localTrans, shape1);
			compound->addChildShape(localTrans, shape2);
			shapes.push_back(shape1);
			shapes.push_back(shape2);
			boxShape = compound;
		}
		shapes.push_back(boxShape);
		if (isDynamic == 0)
			fVolume = 0;
		btScalar mass(fVolume / gMs);
		btVector3 localInertia(0, 0, 0);
		if (isDynamic == 1)
			boxShape->calculateLocalInertia(mass, localInertia);
		btDefaultMotionState* motionState = new btDefaultMotionState(StartTransform(fXPos, fYPos, fZPos, fXRot, fYRot, fZRot));
		btRigidBody::btRigidBodyConstructionInfo info(mass, motionState, boxShape, localInertia);
		info.m_restitution = fRestitution / 100.0f;
		info.m_friction = fFriction / 50.0f;
		btRigidBody* body = new btRigidBody(info);
		if (doNotMoveOtherObjects)
			body->setCollisionFlags(btCollisionObject::CF_NO_CONTACT_RESPONSE);
		world->addRigidBody(body, COL_OBJECT, collidesWith);
		AddObject(iObjectNumber, body, isDynamic, motionState, false, isDynamic == 1, 1.0f, 1.0f, size);
	}

	void CreateSphere(int iObjectNumber, int isDynamic)
	{
		if (NoWorld())
			return;
		DGKObject* object = FindObject(iObjectNumber);
		if (object == nullptr)
			return;
		CalculateObjectWorld(*object);
		Placement p = ObjectPlacement(*object);
		float fRadius = (object->collisionRadius >= 0.0f ? object->collisionRadius : object->radius) * object->scale.x;
		Vector3 colCentre = TransformNormal(object->center, object->world); // DBPro's vecColCenter
		float fXPos = (p.xPos + colCentre.x) / gSc, fYPos = (p.yPos + colCentre.y) / gSc, fZPos = (p.zPos + colCentre.z) / gSc;
		Vector3 size = { fRadius * 2, fRadius * 2, fRadius * 2 };
		fRadius /= gSc;
		float fVolume = ((4.0f / 3.0f) * fRadius * fRadius * fRadius) * 3.14159f;
		btCollisionShape* shape = new btSphereShape(fRadius);
		shapes.push_back(shape);
		if (isDynamic == 0)
			fVolume = 0;
		btDefaultMotionState* motionState = new btDefaultMotionState(StartTransform(fXPos, fYPos, fZPos, p.xRot, p.yRot, p.zRot));
		btRigidBody* body = MakeBody(fVolume / gMs, motionState, shape, isDynamic == 1);
		world->addRigidBody(body, COL_OBJECT, collidesWith);
		AddObject(iObjectNumber, body, isDynamic, motionState, false, isDynamic == 1, 1.0f, 1.0f, size);
	}

	void CreateCylinder(int iObjectNumber, int isDynamic, float fXPos, float fYPos, float fZPos, float fXSize, float fYSize, float fZSize, float fXRot, float fYRot, float fZRot)
	{
		if (NoWorld())
			return;
		if (FindObject(iObjectNumber) == nullptr)
			return;
		Vector3 size = { fXSize, fYSize, fZSize };
		fXSize /= gSc, fYSize /= gSc, fZSize /= gSc;
		fXPos /= gSc, fYPos /= gSc, fZPos /= gSc;
		float fVolume = fXSize * fYSize * fZSize;
		btCollisionShape* shape = new btCylinderShape(btVector3(fXSize / 2.0f, fYSize / 2.0f, fZSize / 2.0f));
		shapes.push_back(shape);
		if (isDynamic == 0)
			fVolume = 0;
		btDefaultMotionState* motionState = new btDefaultMotionState(StartTransform(fXPos, fYPos, fZPos, fXRot, fYRot, fZRot));
		btRigidBody* body = MakeBody(fVolume / gMs, motionState, shape, isDynamic == 1);
		world->addRigidBody(body, COL_OBJECT, collidesWith);
		AddObject(iObjectNumber, body, isDynamic, motionState, false, isDynamic == 1, 1.0f, 1.0f, size);
	}

	void CreateCylinder(int iObjectNumber, int isDynamic)
	{
		DGKObject* object = FindObject(iObjectNumber);
		if (object == nullptr || NoWorld())
			return;
		Placement p = ObjectPlacement(*object);
		// DBPro adds the unrotated centre offset here
		p.xPos += object->boundMin.x * object->scale.x + p.xSize / 2.0f;
		p.yPos += object->boundMin.y * object->scale.y + p.ySize / 2.0f;
		p.zPos += object->boundMin.z * object->scale.z + p.zSize / 2.0f;
		CreateCylinder(iObjectNumber, isDynamic, p.xPos, p.yPos, p.zPos, p.xSize, p.ySize, p.zSize, p.xRot, p.yRot, p.zRot);
	}

	void CreateMesh(int iObjectNumber, int isDynamic, int iTerrainMesh, int iCollisionScaling)
	{
		if (NoWorld())
			return;
		DGKObject* object = FindObject(iObjectNumber);
		if (object == nullptr)
			return;
		const DGKObject* source = object->Source();
		float scaling = (float)iCollisionScaling / 100.0f;
		Placement p = ObjectPlacement(*object);
		Vector3 size = { p.xSize * scaling, p.ySize * scaling, p.zSize * scaling };
		float fVolume = (size.x / gSc) * (size.y / gSc) * (size.z / gSc);

		// the lowest LOD frame (lod_0 < lod_1 < lod_2) stands for the whole model
		int chooseLowLOD = -1, bestLowLOD = 0;
		for (int f = 0; f < (int)source->frames.size(); f++)
		{
			const std::string& name = source->frames[f].name;
			auto is = [&](const char* lod) { return TextIsEqual(TextToLower(name.c_str()), lod); };
			if (is("lod_0") && bestLowLOD < 1)
				chooseLowLOD = f, bestLowLOD = 1;
			if (is("lod_1") && bestLowLOD < 2)
				chooseLowLOD = f, bestLowLOD = 2;
			if (is("lod_2") && bestLowLOD < 3)
				chooseLowLOD = f, bestLowLOD = 3;
		}

		auto verticesPtr = std::make_unique<std::vector<float>>();
		auto indicesPtr = std::make_unique<std::vector<unsigned int>>();
		std::vector<float>& vertices = *verticesPtr;
		std::vector<unsigned int>& indices = *indicesPtr;
		Matrix scale = MatrixScale(object->scale.x * scaling / gSc, object->scale.y * scaling / gSc, object->scale.z * scaling / gSc);
		for (int f = 0; f < (int)source->frames.size(); f++)
		{
			if (chooseLowLOD != -1 && chooseLowLOD != f)
				continue;
			const DGKFrame& frame = source->frames[f];
			const DGKMesh* mesh = frame.mesh.get();
			if (mesh == nullptr)
				continue;
			Matrix final = frame.combined;
			if (!mesh->bones.empty())
				final = MatMul(mesh->bones[0].offset, frame.combined);
			final = MatMul(final, scale);
			const std::vector<Vector3>& pos = mesh->basePos.empty() ? mesh->pos : mesh->basePos;
			unsigned int base = (unsigned int)(vertices.size() / 4);
			for (const Vector3& v : pos)
			{
				Vector3 w = TransformCoord(v, final);
				vertices.insert(vertices.end(), { w.x, w.y, w.z, 1.0f });
			}
			for (unsigned int i : mesh->indices)
				indices.push_back(base + i);
		}
		int totalVerts = (int)(vertices.size() / 4);
		if (indices.empty())
			for (int n = 0; n < totalVerts; n++)
				indices.push_back(n);
		if (indices.size() < 3)
			return Warn("Bullet: the object has no triangles for a triangle mesh body");

		btIndexedMesh btMesh;
		btMesh.m_numVertices = totalVerts;
		btMesh.m_vertexBase = (const unsigned char*)vertices.data();
		btMesh.m_vertexStride = sizeof(float) * 4;
		btMesh.m_numTriangles = (int)indices.size() / 3;
		btMesh.m_triangleIndexBase = (const unsigned char*)indices.data();
		btMesh.m_triangleIndexStride = 3 * sizeof(unsigned int);
		btMesh.m_indexType = PHY_INTEGER;
		btTriangleIndexVertexArray* indexVertexArray = new btTriangleIndexVertexArray();
		indexVertexArray->addIndexedMesh(btMesh, PHY_INTEGER);
		indexArrays.push_back(indexVertexArray);
		// DBPro passes the object's unscaled bounds as the quantization box; Bullet measures the
		// vertices instead, so scaled objects keep working
		btBvhTriangleMeshShape* trimesh = new btBvhTriangleMeshShape(indexVertexArray, true, true);
		shapes.push_back(trimesh);
		if (isDynamic == 0)
			fVolume = 0;
		btDefaultMotionState* motionState = new btDefaultMotionState(StartTransform(p.xPos / gSc, p.yPos / gSc, p.zPos / gSc, p.xRot, p.yRot, p.zRot));
		// Bullet has no inertia for moving concave meshes (DBPro's call returns zero after an assert)
		btRigidBody* body = MakeBody(fVolume / gMs, motionState, trimesh, false);
		world->addRigidBody(body, iTerrainMesh == 1 ? COL_TERRAIN : COL_OBJECT, collidesWith);
		AddObject(iObjectNumber, body, isDynamic, motionState, false, isDynamic == 1, 1.0f, 1.0f, size);
		objects.back().mem1 = std::move(verticesPtr);
		objects.back().mem2 = std::move(indicesPtr);
	}

	btHeightfieldTerrainShape* MakeTerrainShape(int gridSize, const float* heights)
	{
		auto* shape = new btHeightfieldTerrainShape(gridSize, gridSize, heights, 0.0f, 0.0f, 50000.0f / gSc, 1, PHY_FLOAT, true);
		shape->setLocalScaling(btVector3(50.0f / gSc, 1.0f, 50.0f / gSc));
		return shape;
	}

	void CreateTerrain(int iObjectNumber, int isDynamic, int iWidth, uintptr_t memblockPtr)
	{
		if (NoWorld())
			return;
		DGKObject* object = FindObject(iObjectNumber);
		if (object == nullptr)
			return;
		if (memblockPtr == 0 || iWidth <= 1)
			return Warn("Bullet: terrain height data missing");
		Placement p = ObjectPlacement(*object);
		auto heights = std::make_unique<std::vector<float>>((size_t)iWidth * iWidth);
		const float* src = (const float*)memblockPtr;
		for (size_t t = 0; t < heights->size(); t++)
			(*heights)[t] = src[t] / gSc;
		btHeightfieldTerrainShape* shape = MakeTerrainShape(iWidth, heights->data());
		shapes.push_back(shape);
		btTransform start;
		start.setIdentity();
		start.setOrigin(btVector3(p.xPos / gSc, p.yPos / gSc, p.zPos / gSc));
		btDefaultMotionState* motionState = new btDefaultMotionState(start);
		btRigidBody* body = MakeBody(0, motionState, shape, false);
		world->addRigidBody(body, COL_TERRAIN, collidesWith);
		AddObject(iObjectNumber, body, isDynamic, motionState, false, isDynamic == 1, 1.0f, 1.0f, { p.xSize, p.ySize, p.zSize });
		objects.back().mem1 = std::move(heights);
	}

	void UpdateTerrain(int iObjectNumber, int iWidth, uintptr_t memblockPtr, int iX1, int iZ1, int iX2, int iZ2)
	{
		if (NoWorld() || FindObject(iObjectNumber) == nullptr)
			return;
		PhysObject* phys = FindPhys(iObjectNumber);
		if (phys == nullptr || phys->body == nullptr || !phys->mem1 || memblockPtr == 0)
			return;
		std::vector<float>& heights = *phys->mem1;
		if ((size_t)iWidth * iWidth != heights.size())
			return Warn("Bullet: terrain size differs from the terrain body");
		const float* src = (const float*)memblockPtr;
		for (int y = iZ1; y <= iZ2; y++)
			for (int x = iX1; x <= iX2; x++)
			{
				int t = y * iWidth + x;
				if (t >= 0 && t < (int)heights.size())
					heights[t] = *src / gSc;
				src++;
			}
		world->removeRigidBody(phys->body);
		btCollisionShape* oldShape = phys->body->getCollisionShape();
		btHeightfieldTerrainShape* newShape = MakeTerrainShape(iWidth, heights.data());
		phys->body->setCollisionShape(newShape);
		world->addRigidBody(phys->body, COL_TERRAIN, collidesWith);
		for (btCollisionShape*& s : shapes)
			if (s == oldShape)
			{
				s = newShape;
				break;
			}
		delete oldShape;
	}

	void CreateCapsule(int iObjectNumber, int isDynamic, float fScaleModifier, float fRaised)
	{
		if (NoWorld())
			return;
		DGKObject* object = FindObject(iObjectNumber);
		if (object == nullptr)
			return;
		Placement p = ObjectPlacement(*object);
		float fXSize = p.xSize / gSc, fYSize = p.ySize / gSc, fZSize = p.zSize / gSc;
		float fVolume = fXSize * fYSize * fZSize;
		float proportionalHeight = (fYSize * gSc) * 0.55f;
		if (fScaleModifier == 0.0f)
			fScaleModifier = 1.0f;
		float capsuleHeight = proportionalHeight / gSc * fScaleModifier;
		float proportionalRadius = (((fXSize + fZSize) / 2.0f / 2.0f) * gSc) * 0.967f;
		fRaised = fRaised + ((proportionalRadius * 2) + proportionalHeight) / 2.0f;
		btCollisionShape* shape = new btCapsuleShape(proportionalRadius / gSc, capsuleHeight);
		shapes.push_back(shape);
		if (isDynamic == 0)
			fVolume = 0;
		btDefaultMotionState* motionState = new btDefaultMotionState(StartTransform(p.xPos / gSc, p.yPos / gSc, p.zPos / gSc, p.xRot, p.yRot, p.zRot));
		btRigidBody* body = MakeBody(fVolume / gMs, motionState, shape, isDynamic == 1);
		body->setAngularFactor(0.0f);
		world->addRigidBody(body, COL_CAPSULECHAR, collidesWith);
		AddObject(iObjectNumber, body, isDynamic, motionState, true, false, fScaleModifier, fRaised,
		          { proportionalRadius * 2, capsuleHeight * gSc + proportionalRadius * 2, proportionalRadius * 2 });
	}

	// ---------------------------------------------------------------------------
	// update
	// ---------------------------------------------------------------------------
	void PushCollisionMessages()
	{
		auto fill = [](const btCollisionObject* o, int& id, float& contact, btVector3& lin, btVector3& ang) {
			id = o->getUserIndex() > 0 ? o->getUserIndex() : 0;
			const btRigidBody* body = btRigidBody::upcast(o);
			if (body && body->getInvMass() > 0)  // ODE reported bodies; static geometry has none
			{
				contact = 1.0f;
				lin = body->getLinearVelocity() * gSc;
				ang = body->getAngularVelocity();
			}
		};
		int count = dispatcher->getNumManifolds();
		for (int i = 0; i < count; i++)
		{
			const btPersistentManifold* manifold = dispatcher->getManifoldByIndexInternal(i);
			if (manifold->getNumContacts() == 0)
				continue;
			CollisionMessage m;
			fill(manifold->getBody0(), m.objectA, m.contactA, m.velocityA, m.angularA);
			fill(manifold->getBody1(), m.objectB, m.contactB, m.velocityB, m.angularB);
			collisionStack.push_back(m);
			if (collisionStack.size() > maxCollisionMessages)
				collisionStack.pop_front();
		}
	}

	void Update(float fTimeStep)
	{
		if (NoWorld())
			return;
		world->stepSimulation(fTimeStep, 7, 1.0f / 120.0f);
		PushCollisionMessages();
		UpdateRagdolls();

		if (characterControlObject > 0 && character != nullptr)
		{
			DGKObject* p1 = FindObject(characterControlObject);
			if (p1 != nullptr)
			{
				btTransform characterWorldTrans = ghostObject->getWorldTransform();
				float horizontalSmoothing = 0.35f;
				float verticalSmoothing = 0.5f;
				float moveX = (p1->position.x - (float)(characterWorldTrans.getOrigin().getX() * gSc)) * horizontalSmoothing;
				float moveY = (p1->position.y - (float)(characterWorldTrans.getOrigin().getY() * gSc)) * verticalSmoothing;
				float moveZ = (p1->position.z - (float)(characterWorldTrans.getOrigin().getZ() * gSc)) * horizontalSmoothing;
				dbPositionObject(characterControlObject, p1->position.x - moveX, p1->position.y - moveY, p1->position.z - moveZ);
				dbRotateObject(characterControlObject, character->wasOnGround() ? 1.0f : 0.0f, 0.0f, 0.0f);
			}
		}

		for (int j = (int)objects.size() - 1; j >= 0; j--)
		{
			PhysObject& phys = objects[j];
			btRigidBody* body = phys.body;
			if (body == nullptr)
				continue;
			DGKObject* object = FindObject(phys.id);
			if (object == nullptr)
				continue;
			if (phys.responseMode == 2) // ODE_SetBodyResponse 2: the body does not move
				body->setLinearVelocity(btVector3(0, 0, 0));
			if (body->getMotionState() && phys.dynamicUpdate)
			{
				btTransform trans;
				body->getMotionState()->getWorldTransform(trans);
				float x = (float)trans.getOrigin().getX() * gSc, y = (float)trans.getOrigin().getY() * gSc, z = (float)trans.getOrigin().getZ() * gSc;
				if (phys.capsuleControl)
					dbPositionObject(phys.id, x, y - phys.raised, z);
				else
				{
					Matrix rotation = ToMatrix(body->getOrientation());
					if (object->applyPivot)
						rotation = MatMul(object->pivot, rotation);
					float fXSize = (object->boundMax.x - object->boundMin.x) * object->scale.x;
					float fYSize = (object->boundMax.y - object->boundMin.y) * object->scale.y;
					float fZSize = (object->boundMax.z - object->boundMin.z) * object->scale.z;
					Matrix centreColOffset = MatrixTranslate(-(object->boundMin.x * object->scale.x + fXSize / 2.0f),
					                                         -(object->boundMin.y * object->scale.y + fYSize / 2.0f),
					                                         -(object->boundMin.z * object->scale.z + fZSize / 2.0f));
					dbPositionObject(phys.id, x, y, z);
					Matrix matWorld = MatMul(MatMul(MatMul(MatrixScale(object->scale.x, object->scale.y, object->scale.z), centreColOffset), rotation),
					                         MatrixTranslate(x, y, z));
					object->customWorld = true;
					object->customWorldMatrix = matWorld;
					object->world = matWorld;
					object->position = { matWorld.m12, matWorld.m13, matWorld.m14 };
					Vector3 angles = { 0, 0, 0 };
					AnglesFromMatrix(rotation, angles); // DBPro reads them from matWorld (wrong when scaled)
					object->rotation = angles;
					if (object->freeFlight)
						object->freeFlightRotation = ToMatrix(body->getOrientation());
					RegenerateLookVectors(*object);
				}
			}
			if (phys.buoyant)
			{
				float fWaterLine = waterLineY - object->position.y;
				if (fWaterLine > 0.0f)
				{
					float fForce = fWaterLine / waterLineY;
					if (fForce > 0.03f)
						fForce = 0.03f;
					body->applyImpulse(btVector3(0.0f, fForce / gSc, 0.0f), btVector3(0, 0, 0));
					body->activate();
					btVector3 oldVel = body->getLinearVelocity();
					float fYVel = (float)oldVel.getY();
					if (fYVel > 2.0f)
						fYVel = 2.0f; // slow ascent
					if (std::fabs(fWaterLine) < 5)
						fYVel *= 0.975f;
					body->setLinearVelocity(btVector3(oldVel.getX() * 0.975f, fYVel * 0.995f, oldVel.getZ() * 0.975f));
					oldVel = body->getAngularVelocity();
					body->setAngularVelocity(btVector3(oldVel.getX() * 0.99f, fYVel * 0.99f, oldVel.getZ() * 0.99f));
					body->applyDamping(0.5f);
				}
			}
		}
	}

	// ray results (hit point in world units)
	int StoreRayHit(const btCollisionWorld::ClosestRayResultCallback& callback)
	{
		if (!callback.hasHit())
			return 0;
		hitObjectNumber = 0;
		hitPointWorld = callback.m_hitPointWorld * gSc;
		hitNormalWorld = callback.m_hitNormalWorld;
		return 1;
	}

	void ReplaceCharacterShape(float height)
	{
		btCollisionShape* oldShape = ghostObject->getCollisionShape();
		btConvexShape* capsule = new btCapsuleShape(15.0f / gSc, height / gSc);
		ghostObject->setCollisionShape(capsule);
		character->SetConvexShape(capsule);
		delete oldShape;
	}

	Matrix BodyRotationInverse(const btRigidBody* body)
	{
		// the inverse of the Direct3D rotation matrix is the transposed one
		return MatrixTranspose(ToMatrix(body->getOrientation()));
	}

	// ODE's CalculateShapeOfObjAfterRotation: the height of the rotated body and its margins
	void BodyShape(int id, float& height, Vector3& margin)
	{
		height = 0;
		margin = { 0, 0, 0 };
		PhysObject* phys = FindPhys(id);
		DGKObject* object = FindObject(id);
		if (phys == nullptr || phys->body == nullptr || object == nullptr)
			return;
		Matrix inv = BodyRotationInverse(phys->body);
		Vector3 dir = TransformNormal({ 0, -1, 0 }, inv);
		Vector3 orig = { (object->boundMax.x - object->boundMin.x) * object->scale.x, (object->boundMax.y - object->boundMin.y) * object->scale.y,
		                 (object->boundMax.z - object->boundMin.z) * object->scale.z };
		Vector3 m = Vector3Subtract(phys->size, orig);
		m.x = m.x < 0.0f ? 0.0f : m.x / 2.0f;
		m.y = m.y < 0.0f ? 0.0f : m.y / 2.0f;
		m.z = m.z < 0.0f ? 0.0f : m.z / 2.0f;
		margin = { m.x * dir.x, m.y * dir.y, m.z * dir.z };
		height = std::fabs(TransformCoord(phys->size, inv).y);
	}
}

// ---------------------------------------------------------------------------
// world
// ---------------------------------------------------------------------------
void ODE_Start(void)
{
	if (world != nullptr)
		ODE_End();
	DeleteAllRagdolls();
	objects.clear();
	collisionConfiguration = new btDefaultCollisionConfiguration();
	dispatcher = new btCollisionDispatcher(collisionConfiguration);
	sweepBP = new btAxisSweep3(btVector3(-500, -2500, -500), btVector3(1800, 4000, 1800));
	solver = new btSequentialImpulseConstraintSolver;
	world = new btDiscreteDynamicsWorld(dispatcher, sweepBP, solver, collisionConfiguration);
	world->getDispatchInfo().m_allowedCcdPenetration = 0.0001f;
	world->setGravity(btVector3(0, -10.0f, 0));
	collisionStack.clear();
	collisionMessage = CollisionMessage();
}

void ODE_End(void)
{
	DeleteAllRagdolls();
	if (world)
	{
		if (character)
		{
			world->removeAction(character);
			world->removeCollisionObject(ghostObject);
			delete ghostObject->getCollisionShape();
			delete ghostObject;
			ghostObject = nullptr;
			delete character;
			character = nullptr;
		}
		characterControlObject = 0;
		for (int i = world->getNumConstraints() - 1; i >= 0; i--)
		{
			btTypedConstraint* c = world->getConstraint(i);
			world->removeConstraint(c);
			delete c;
		}
		joints.clear();
		otherConstraints.clear();
		for (int j = (int)objects.size() - 1; j >= 0; j--)
			DestroyThisObject(objects[j]);
		for (int i = world->getNumCollisionObjects() - 1; i >= 0; i--)
		{
			btCollisionObject* obj = world->getCollisionObjectArray()[i];
			world->removeCollisionObject(obj);
			delete obj;
		}
		for (btCollisionShape*& s : shapes)
		{
			delete s;
			s = nullptr;
		}
		objects.clear();
		delete world;
		world = nullptr;
		for (btTriangleIndexVertexArray* a : indexArrays)
			delete a;
		indexArrays.clear();
		delete solver;
		delete sweepBP;
		delete dispatcher;
		delete collisionConfiguration;
		delete ghostPairCallback;
		solver = nullptr, sweepBP = nullptr, dispatcher = nullptr, collisionConfiguration = nullptr, ghostPairCallback = nullptr;
	}
	shapes.clear();
	delete importerCompoundShape;
	importerCompoundShape = nullptr;
}

void ODE_Update(void)
{
	Update(1.0f / 60.0f);
}

void ODE_Update(float fManualStep)
{
	Update(fManualStep);
}

void ODE_SetWorldGravity(float fX, float fY, float fZ)
{
	(void)fX, (void)fZ;
	// DBPro's Bullet module only scales the character controller's gravity and fall speed
	if (character == nullptr)
		return;
	float fRelative = std::fabs(fY / 20.0f);
	character->setGravity((characterGravity * fRelative) / gSc);
	character->setFallSpeed((characterFallSpeed * fRelative) / gSc);
}

void ODE_SetWorldERP(float fValue)
{
	if (!NoWorld())
		world->getSolverInfo().m_erp = fValue;
}

void ODE_SetWorldCFM(float fValue)
{
	if (!NoWorld())
		world->getSolverInfo().m_globalCfm = fValue;
}

void ODE_SetWorldStep(float fStep)
{
	worldStep = fStep; // ODE already ignored it: "use ODE Update <step value> instead"
}

void ODE_SetWorldQuickStepNumIterations(int iValue)
{
	if (!NoWorld() && iValue > 0)
		world->getSolverInfo().m_numIterations = iValue;
}

void ODE_SetStepMode(int iMode)
{
	stepMode = iMode; // ODE's quick step / exact step: Bullet has one solver
}

void ODE_SetWaterLine(float fWaterLineY)
{
	waterLineY = fWaterLineY;
	if (character)
		character->setWaterLineY(fWaterLineY);
}

void ODE_CreateStaticUniverse(void)
{
	Warn("Bullet: ODE_CreateStaticUniverse needs a BSP universe, which DarkGameKit does not have");
}

// ---------------------------------------------------------------------------
// static bodies
// ---------------------------------------------------------------------------
void ODE_CreateStaticSphere(int iObjectNumber) { CreateSphere(iObjectNumber, 0); }
void ODE_CreateStaticBox(int iObjectNumber) { CreateBox(iObjectNumber, 0, -1, 0, -1, -1, -1, false, 0, 0, 0, 0, 0, 0, 0, 0, 0); }
void ODE_CreateStaticBox(int iObjectNumber, int iLimbNumber) { CreateBox(iObjectNumber, 0, iLimbNumber, 0, -1, -1, -1, false, 0, 0, 0, 0, 0, 0, 0, 0, 0); }
void ODE_CreateStaticCylinder(int iObjectNumber) { CreateCylinder(iObjectNumber, 0); }
void ODE_CreateStaticCylinder(int iObjectNumber, float fXPos, float fYPos, float fZPos, float fXSize, float fYSize, float fZSize, float fXRot, float fYRot, float fZRot)
{
	CreateCylinder(iObjectNumber, 0, fXPos, fYPos, fZPos, fXSize, fYSize, fZSize, fXRot, fYRot, fZRot);
}
void ODE_CreateStaticCapsule(int iObjectNumber) { CreateCapsule(iObjectNumber, 0, 1.0f, 0.0f); }
void ODE_CreateStaticTriangleMesh(int iObjectNumber) { CreateMesh(iObjectNumber, 0, 0, 100); }
void ODE_CreateStaticTriangleMesh(int iObjectNumber, int iLimbNumber) { (void)iLimbNumber; CreateMesh(iObjectNumber, 0, 0, 100); }
void ODE_CreateStaticTriangleMesh(int iObjectNumber, int iLimbNumber, int iCollisionScaling) { (void)iLimbNumber; CreateMesh(iObjectNumber, 0, 0, iCollisionScaling); }
void ODE_CreateStaticTriangleMesh(int iObjectNumber, int iLimbNumber, int iCollisionScaling, int iHullReductionMode)
{
	(void)iLimbNumber, (void)iHullReductionMode; // DBPro ignores both
	CreateMesh(iObjectNumber, 0, 0, iCollisionScaling);
}
void ODE_CreateStaticTerrainMesh(int iObjectNumber) { CreateMesh(iObjectNumber, 0, 1, 100); }
void ODE_CreateStaticTerrain(int iObjectNumber, int iWidth, int iLength, uintptr_t dwMemBlockPtr)
{
	(void)iLength; // the height field is iWidth x iWidth
	CreateTerrain(iObjectNumber, 0, iWidth, dwMemBlockPtr);
}
void ODE_UpdateStaticTerrain(int iObjectNumber, int iWidth, int iLength, uintptr_t dwMemBlockPtr, int iX1, int iZ1, int iX2, int iZ2)
{
	(void)iLength;
	UpdateTerrain(iObjectNumber, iWidth, dwMemBlockPtr, iX1, iZ1, iX2, iZ2);
}
void ODE_CreateTreeCylinder(int iObjectNumber)
{
	CreateCylinder(iObjectNumber, 0); // not implemented by DBPro: a static cylinder around the object
}

void ODE_StartStaticObject(int iObjectNumber)
{
	(void)iObjectNumber;
	delete importerCompoundShape;
	importerCompoundShape = new btCompoundShape;
}

void ODE_AddStaticObjectBox(int iObjectNumber, int iStaticBoxObject)
{
	(void)iObjectNumber;
	DGKObject* object = FindObject(iStaticBoxObject);
	if (object == nullptr || importerCompoundShape == nullptr)
		return;
	Placement p = ObjectPlacement(*object);
	Vector3 offset = CentreOffset(*object, p);
	float fXPos = (p.xPos + offset.x) / gSc, fYPos = (p.yPos + offset.y) / gSc, fZPos = (p.zPos + offset.z) / gSc;
	float fXSize = std::max(p.xSize, 6.0f) / gSc, fYSize = std::max(p.ySize, 6.0f) / gSc, fZSize = std::max(p.zSize, 6.0f) / gSc;
	btCollisionShape* box = new btBoxShape(btVector3(fXSize / 2.0f, fYSize / 2.0f, fZSize / 2.0f));
	shapes.push_back(box);
	importerCompoundShape->addChildShape(StartTransform(fXPos, fYPos, fZPos, p.xRot, p.yRot, p.zRot), box);
}

void ODE_EndStaticObject(int iObjectNumber, int iTerrainMaterial)
{
	if (NoWorld())
		return;
	DGKObject* object = FindObject(iObjectNumber);
	if (object == nullptr || importerCompoundShape == nullptr)
		return;
	Placement p = ObjectPlacement(*object);
	shapes.push_back(importerCompoundShape);
	btDefaultMotionState* motionState = new btDefaultMotionState(StartTransform(p.xPos / gSc, p.yPos / gSc, p.zPos / gSc, p.xRot, p.yRot, p.zRot));
	btRigidBody* body = MakeBody(0, motionState, importerCompoundShape, false);
	importerCompoundShape = nullptr;
	world->addRigidBody(body, iTerrainMaterial == 1 ? COL_TERRAIN : COL_OBJECT, collidesWith);
	AddObject(iObjectNumber, body, 0, motionState, false, false, 1.0f, 1.0f, { p.xSize, p.ySize, p.zSize });
}

// ---------------------------------------------------------------------------
// dynamic bodies
// ---------------------------------------------------------------------------
void ODE_CreateDynamicSphere(int iObjectNumber) { CreateSphere(iObjectNumber, 1); }
void ODE_CreateDynamicBox(int iObjectNumber) { CreateBox(iObjectNumber, 1, -1, 0, -1, -1, -1, false, 0, 0, 0, 0, 0, 0, 0, 0, 0); }
void ODE_CreateDynamicBox(int iObjectNumber, float fXSize, float fYSize, float fZSize)
{
	// ODE's sized box: at the object's position and angles
	DGKObject* object = FindObject(iObjectNumber);
	if (object == nullptr)
		return;
	CreateBox(iObjectNumber, 1, -1, 0, -1, -1, -1, true, object->position.x, object->position.y, object->position.z, fXSize, fYSize, fZSize,
	          object->rotation.x, object->rotation.y, object->rotation.z);
}
void ODE_CreateDynamicBox(int iObjectNumber, int iLimbNumber, int iTipOverMode) { CreateBox(iObjectNumber, 1, iLimbNumber, iTipOverMode, -1, -1, -1, false, 0, 0, 0, 0, 0, 0, 0, 0, 0); }
void ODE_CreateDynamicBox(int iObjectNumber, int iLimbNumber, int iTipOverMode, float fWeight, float fFriction, float fRestitution)
{
	CreateBox(iObjectNumber, 1, iLimbNumber, iTipOverMode, fWeight, fFriction, fRestitution, false, 0, 0, 0, 0, 0, 0, 0, 0, 0);
}
void ODE_CreateDynamicBoxManual(int iObjectNumber, float fX, float fY, float fZ, float fXSize, float fYSize, float fZSize, float fXAng, float fYAng, float fZAng)
{
	CreateBox(iObjectNumber, 1, -1, 0, -1, -1, -1, true, fX, fY, fZ, fXSize, fYSize, fZSize, fXAng, fYAng, fZAng);
}
void ODE_CreateDynamicCylinder(int iObjectNumber) { CreateCylinder(iObjectNumber, 1); }
void ODE_CreateDynamicCapsule(int iObjectNumber, float fScaleModifier, float fRaised) { CreateCapsule(iObjectNumber, 1, fScaleModifier, fRaised); }
void ODE_CreateDynamicTriangleMesh(int iObjectNumber) { CreateMesh(iObjectNumber, 1, 0, 100); }

void ODE_DestroyObject(int iObjectNumber)
{
	if (world == nullptr)
		return;
	for (size_t i = 0; i < objects.size(); i++)
		if (objects[i].id == iObjectNumber)
		{
			DestroyThisObject(objects[i]);
			objects.erase(objects.begin() + i);
			break;
		}
	if (iObjectNumber == characterControlObject)
		characterControlObject = 0;
}

// ---------------------------------------------------------------------------
// body state
// ---------------------------------------------------------------------------
void ODE_SetLinearVelocity(int iObject, float fX, float fY, float fZ)
{
	PhysObject* phys = FindPhys(iObject);
	if (phys == nullptr || phys->body == nullptr)
		return;
	phys->body->activate();
	phys->body->setLinearVelocity(btVector3(fX / gSc, fY / gSc, fZ / gSc));
}

void ODE_SetAngularVelocity(int iObject, float fX, float fY, float fZ)
{
	PhysObject* phys = FindPhys(iObject);
	if (phys == nullptr || phys->body == nullptr)
		return;
	phys->body->activate();
	phys->body->setAngularVelocity(btVector3(fX / gSc, fY / gSc, fZ / gSc));
}

void ODE_AddBodyForce(int iObject, float fX, float fY, float fZ, float fPX, float fPY, float fPZ)
{
	PhysObject* phys = FindPhys(iObject);
	if (phys == nullptr || phys->body == nullptr)
		return;
	phys->body->activate();
	phys->body->applyForce(btVector3(fX / gSc, fY / gSc, fZ / gSc), btVector3(fPX / gSc, fPY / gSc, fPZ / gSc));
}

void ODE_SetBodyPosition(int iObjectNumber, float fX, float fY, float fZ)
{
	PhysObject* phys = FindPhys(iObjectNumber);
	if (phys == nullptr)
		return;
	if (phys->body)
	{
		// DBPro leaves the rotation of the new transform uninitialised; the body keeps its own
		btTransform worldTrans = phys->body->getWorldTransform();
		worldTrans.setOrigin(btVector3(fX / gSc, fY / gSc, fZ / gSc));
		phys->body->setWorldTransform(worldTrans);
		if (phys->motionState)
			phys->motionState->setWorldTransform(worldTrans);
	}
	else if (character)
		character->warp(btVector3(fX / gSc, fY / gSc, fZ / gSc));
}

void ODE_SetBodyRotation(int iObjectNumber, float fX, float fY, float fZ)
{
	// ODE's carry/grab rotation: turns the body about Y from the rotation it had when grabbed;
	// -1, -1, -1 releases it
	PhysObject* phys = FindPhys(iObjectNumber);
	if (phys == nullptr || phys->body == nullptr)
		return;
	if (fX == -1.0f && fY == -1.0f && fZ == -1.0f)
	{
		phys->grab = false;
		return;
	}
	if (!phys->grab)
	{
		phys->grab = true;
		phys->grabBasis = phys->body->getWorldTransform().getBasis();
	}
	btMatrix3x3 turn;
	turn.setEulerYPR(0, btRadians(fY), 0);
	btTransform t = phys->body->getWorldTransform();
	t.setBasis(phys->grabBasis * turn);
	phys->body->setWorldTransform(t);
	if (phys->motionState)
		phys->motionState->setWorldTransform(t);
	phys->body->activate();
}

void ODE_SetBodyMass(int iObject, float fPercentage)
{
	(void)iObject, (void)fPercentage; // DBPro computes the new mass but never applies it
}

void ODE_SetBodyFriction(int iObject, float fFriction)
{
	if (Ragdoll* ragdoll = FindRagdoll(iObject))
		ragdoll->SetFriction(fFriction);
	// DBPro does nothing for other bodies
}

void ODE_SetBodyResponse(int iObject, int iResponseMode)
{
	if (Ragdoll* ragdoll = FindRagdoll(iObject))
		ragdoll->responseMode = iResponseMode;
	if (PhysObject* phys = FindPhys(iObject))
		phys->responseMode = iResponseMode;
}

void ODE_SetNoGravity(int iObjectNumber, int iGravity)
{
	(void)iObjectNumber, (void)iGravity; // commented out in DBPro
}

void ODE_SetGravity(int iObject, int iMode)
{
	auto apply = [&](btRigidBody* body) {
		if (iMode == 0)
		{
			body->setFlags(body->getFlags() | BT_DISABLE_WORLD_GRAVITY);
			body->setGravity(btVector3(0, 0, 0));
		}
		else
		{
			body->setFlags(body->getFlags() & ~BT_DISABLE_WORLD_GRAVITY);
			body->setGravity(world->getGravity());
		}
		body->activate();
	};
	if (world == nullptr)
		return;
	if (Ragdoll* ragdoll = FindRagdoll(iObject))
		for (auto& bone : ragdoll->bones)
			apply(bone->body.get());
	if (PhysObject* phys = FindPhys(iObject))
		if (phys->body)
			apply(phys->body);
}

void ODE_SetActive(int iObjectNumber, int iMode)
{
	(void)iObjectNumber, (void)iMode; // a no-op in DBPro's Bullet module
}

void ODE_SetEnabled(int iObject, int iEnabled)
{
	PhysObject* phys = FindPhys(iObject);
	if (phys == nullptr || phys->body == nullptr)
		return;
	if (iEnabled == 0)
		phys->body->forceActivationState(DISABLE_SIMULATION);
	else
	{
		phys->body->forceActivationState(ACTIVE_TAG);
		phys->body->activate();
	}
}

static float LinearVelocity(int id, int axis)
{
	PhysObject* phys = FindPhys(id);
	if (phys == nullptr || phys->body == nullptr)
		return 0.0f;
	return (float)phys->body->getLinearVelocity()[axis] * gSc;
}

float ODE_GetBodyLinearVelocityX(int iObjectNumber) { return LinearVelocity(iObjectNumber, 0); }
float ODE_GetBodyLinearVelocityY(int iObjectNumber) { return LinearVelocity(iObjectNumber, 1); }
float ODE_GetBodyLinearVelocityZ(int iObjectNumber) { return LinearVelocity(iObjectNumber, 2); }

float ODE_GetBodyHeight(int iObject)
{
	float height;
	Vector3 margin;
	BodyShape(iObject, height, margin);
	return height;
}

float ODE_GetBodyAdjustmentX(int iObject)
{
	float height;
	Vector3 margin;
	BodyShape(iObject, height, margin);
	return margin.x;
}

float ODE_GetBodyAdjustmentY(int iObject)
{
	float height;
	Vector3 margin;
	BodyShape(iObject, height, margin);
	return margin.y;
}

float ODE_GetBodyAdjustmentZ(int iObject)
{
	float height;
	Vector3 margin;
	BodyShape(iObject, height, margin);
	return margin.z;
}

static float Travel(int id, int axis)
{
	Ragdoll* ragdoll = id > 0 ? FindRagdoll(id) : nullptr; // ragdolls only, as in ODE
	return ragdoll ? (float)ragdoll->travel[axis] : 0.0f;
}

float ODE_GetBodyTravelDistanceX(int iObject) { return Travel(iObject, 0); }
float ODE_GetBodyTravelDistanceY(int iObject) { return Travel(iObject, 1); }
float ODE_GetBodyTravelDistanceZ(int iObject) { return Travel(iObject, 2); }

// ---------------------------------------------------------------------------
// contact surfaces: ODE's mu becomes the friction, its bounce the restitution (when the
// bounce surface mode is on); the other ODE contact parameters have no Bullet counterpart
// ---------------------------------------------------------------------------
void ODE_SetSurfaceMode(int iObject, int iMode, int iState)
{
	static const unsigned int modeBits[] = { SURF_MU2, SURF_FDIR1, SURF_BOUNCE, SURF_SOFTERP, SURF_SOFTCFM, 32, 64, 128, 256, 512, 1024, 2048, 4096 };
	PhysObject* phys = FindPhys(iObject);
	if (phys == nullptr || iMode < 0 || iMode > 12)
		return;
	if (iState)
		phys->surfaceMode |= modeBits[iMode];
	else
		phys->surfaceMode &= ~modeBits[iMode];
	ApplySurface(*phys);
}

void ODE_SetSurfaceModeContactMu2(int iObject, int iState) { ODE_SetSurfaceMode(iObject, 0, iState); }
void ODE_SetSurfaceModeContactFDir1(int iObject, int iState) { ODE_SetSurfaceMode(iObject, 1, iState); }
void ODE_SetSurfaceModeContactBounce(int iObject, int iState) { ODE_SetSurfaceMode(iObject, 2, iState); }
void ODE_SetSurfaceModeContactSoftERP(int iObject, int iState) { ODE_SetSurfaceMode(iObject, 3, iState); }
void ODE_SetSurfaceModeContactSoftCFM(int iObject, int iState) { ODE_SetSurfaceMode(iObject, 4, iState); }
void ODE_SetSurfaceModeContactMotion1(int iObject, int iState) { ODE_SetSurfaceMode(iObject, 5, iState); }
void ODE_SetSurfaceModeContactMotion2(int iObject, int iState) { ODE_SetSurfaceMode(iObject, 6, iState); }
void ODE_SetSurfaceModeContactSlip1(int iObject, int iState) { ODE_SetSurfaceMode(iObject, 7, iState); }
void ODE_SetSurfaceModeContactSlip2(int iObject, int iState) { ODE_SetSurfaceMode(iObject, 8, iState); }
void ODE_SetSurfaceModeContactApprox0(int iObject, int iState) { ODE_SetSurfaceMode(iObject, 9, iState); }
void ODE_SetSurfaceModeContactApprox11(int iObject, int iState) { ODE_SetSurfaceMode(iObject, 10, iState); }
void ODE_SetSurfaceModeContactApprox12(int iObject, int iState) { ODE_SetSurfaceMode(iObject, 11, iState); }
void ODE_SetSurfaceModeContactApprox1(int iObject, int iState) { ODE_SetSurfaceMode(iObject, 12, iState); }

void ODE_SetContact(int iObject, int iMode, float fValue)
{
	PhysObject* phys = FindPhys(iObject);
	if (phys == nullptr || iMode < 0 || iMode > 9)
		return;
	if (iMode == 9)
		iMode = 8; // ODE stores slip2 in slip1
	phys->contact[iMode] = fValue;
	phys->contactSet[iMode] = true;
	ApplySurface(*phys);
}

void ODE_SetContactFDir1(int iObject, float fValue) { ODE_SetContact(iObject, 0, fValue); } // ODE: sets mu
void ODE_SetContactMu2(int iObject, float fValue) { ODE_SetContact(iObject, 1, fValue); }
void ODE_SetContactBounce(int iObject, float fValue) { ODE_SetContact(iObject, 2, fValue); }
void ODE_SetContactBounceVelocity(int iObject, float fValue) { ODE_SetContact(iObject, 3, fValue); }
void ODE_SetContactVelocity(int iObject, float fValue) { ODE_SetContact(iObject, 3, fValue); }
void ODE_SetContactSoftERP(int iObject, float fValue) { ODE_SetContact(iObject, 4, fValue); }
void ODE_SetContactSoftCFM(int iObject, float fValue) { ODE_SetContact(iObject, 5, fValue); }
void ODE_SetContactMotion1(int iObject, float fValue) { ODE_SetContact(iObject, 6, fValue); }
void ODE_SetContactMotion2(int iObject, float fValue) { ODE_SetContact(iObject, 7, fValue); }
void ODE_SetContactSlip1(int iObject, float fValue) { ODE_SetContact(iObject, 8, fValue); }
void ODE_SetContactSlip2(int iObject, float fValue) { ODE_SetContact(iObject, 9, fValue); }

// ---------------------------------------------------------------------------
// collision messages (ODE: a stack filled by each update, newest first)
// ---------------------------------------------------------------------------
int ODE_CollisionMessageExists(void)
{
	collisionMessage = CollisionMessage();
	return collisionStack.empty() ? 0 : 1;
}

void ODE_CollisionGetMessage(void)
{
	if (collisionStack.empty())
		return;
	collisionMessage = collisionStack.back();
	collisionStack.pop_back();
}

int ODE_GetObjectA(void) { return collisionMessage.objectA; }
int ODE_GetObjectB(void) { return collisionMessage.objectB; }
float ODE_GetObjectAContact(void) { return collisionMessage.contactA; }
float ODE_GetObjectBContact(void) { return collisionMessage.contactB; }
float ODE_GetObjectAVelocityX(void) { return (float)collisionMessage.velocityA.x(); }
float ODE_GetObjectAVelocityY(void) { return (float)collisionMessage.velocityA.y(); }
float ODE_GetObjectAVelocityZ(void) { return (float)collisionMessage.velocityA.z(); }
float ODE_GetObjectBVelocityX(void) { return (float)collisionMessage.velocityB.x(); }
float ODE_GetObjectBVelocityY(void) { return (float)collisionMessage.velocityB.y(); }
float ODE_GetObjectBVelocityZ(void) { return (float)collisionMessage.velocityB.z(); }
float ODE_GetObjectAAngularVelocityX(void) { return (float)collisionMessage.angularA.x(); }
float ODE_GetObjectAAngularVelocityY(void) { return (float)collisionMessage.angularA.y(); }
float ODE_GetObjectAAngularVelocityZ(void) { return (float)collisionMessage.angularA.z(); }
float ODE_GetObjectBAngularVelocityX(void) { return (float)collisionMessage.angularB.x(); }
float ODE_GetObjectBAngularVelocityY(void) { return (float)collisionMessage.angularB.y(); }
float ODE_GetObjectBAngularVelocityZ(void) { return (float)collisionMessage.angularB.z(); }

// ---------------------------------------------------------------------------
// joints
// ---------------------------------------------------------------------------
static bool JointBodies(const char* kind, int iJoint, int iObject1, int iObject2, btRigidBody*& a, btRigidBody*& b)
{
	if (NoWorld())
		return false;
	PhysObject* p1 = FindPhys(iObject1);
	PhysObject* p2 = FindPhys(iObject2);
	char text[160];
	if (p1 == nullptr || p1->body == nullptr || p2 == nullptr || p2->body == nullptr)
	{
		snprintf(text, sizeof(text), "Bullet: cannot create %s - object %d has not been created in ODE", kind, p1 == nullptr || p1->body == nullptr ? iObject1 : iObject2);
		Warn(text);
		return false;
	}
	if (joints.count(iJoint))
	{
		snprintf(text, sizeof(text), "Bullet: cannot create %s - joint id %d already exists", kind, iJoint);
		Warn(text);
		return false;
	}
	a = p1->body;
	b = p2->body;
	return true;
}

void ODE_CreateHingeJoint(int iJoint, int iObject1, int iObject2, float fAxisX, float fAxisY, float fAxisZ, float fPosX, float fPosY, float fPosZ)
{
	btRigidBody *a, *b;
	if (!JointBodies("hinge", iJoint, iObject1, iObject2, a, b))
		return;
	btVector3 pivot(fPosX / gSc, fPosY / gSc, fPosZ / gSc);
	btVector3 axis = btVector3(fAxisX, fAxisY, fAxisZ);
	if (axis.length2() > 0)
		axis.normalize();
	btVector3 pivotA = a->getWorldTransform().inverse() * pivot, pivotB = b->getWorldTransform().inverse() * pivot;
	btVector3 axisA = a->getWorldTransform().getBasis().transpose() * axis, axisB = b->getWorldTransform().getBasis().transpose() * axis;
	auto* hinge = new btHingeConstraint(*a, *b, pivotA, pivotB, axisA, axisB);
	world->addConstraint(hinge, true);
	joints[iJoint] = hinge;
	a->activate();
	b->activate();
}

void ODE_CreateBallJoint(int iJoint, int iObject1, int iObject2, float fPosX, float fPosY, float fPosZ)
{
	btRigidBody *a, *b;
	if (!JointBodies("ball joint", iJoint, iObject1, iObject2, a, b))
		return;
	btVector3 pivot(fPosX / gSc, fPosY / gSc, fPosZ / gSc);
	auto* ball = new btPoint2PointConstraint(*a, *b, a->getWorldTransform().inverse() * pivot, b->getWorldTransform().inverse() * pivot);
	world->addConstraint(ball, true);
	joints[iJoint] = ball;
	a->activate();
	b->activate();
}

void ODE_SetHingeJointLimit(int iJoint, float fLow, float fHigh)
{
	auto it = joints.find(iJoint);
	if (it == joints.end() || it->second->getConstraintType() != HINGE_CONSTRAINT_TYPE)
	{
		char text[120];
		snprintf(text, sizeof(text), "Bullet: cannot set hinge limit - hinge id %d does not exist", iJoint);
		return Warn(text);
	}
	((btHingeConstraint*)it->second)->setLimit(fLow, fHigh); // radians, as ODE's stops
}

int ODE_CreateSwingDoorHinge(int iObjectNumber, float fX, float fY, float fZ, float fAng)
{
	(void)fAng;
	PhysObject* phys = FindPhys(iObjectNumber);
	if (phys == nullptr || phys->body == nullptr || NoWorld())
		return 0;
	auto* hinge = new btHingeConstraint(*phys->body, btVector3(fX / gSc, fY / gSc, fZ / gSc), btVector3(0, 1, 0), true);
	world->addConstraint(hinge, true);
	otherConstraints.push_back(hinge);
	return 1;
}

// ---------------------------------------------------------------------------
// rays
// ---------------------------------------------------------------------------
int ODE_RayCast(int iObject, float fX, float fY, float fZ, float fToX, float fToY, float fToZ)
{
	// from the ODE module: against one object, or against everything when iObject is 0
	if (NoWorld())
		return 0;
	btVector3 start(fX / gSc, fY / gSc, fZ / gSc), end(fToX / gSc, fToY / gSc, fToZ / gSc);
	btCollisionWorld::ClosestRayResultCallback callback(start, end);
	if (iObject > 0)
	{
		PhysObject* phys = FindPhys(iObject);
		if (phys == nullptr || phys->body == nullptr)
			return 0;
		btTransform from, to;
		from.setIdentity();
		to.setIdentity();
		from.setOrigin(start);
		to.setOrigin(end);
		btCollisionWorld::rayTestSingle(from, to, phys->body, phys->body->getCollisionShape(), phys->body->getWorldTransform(), callback);
	}
	else
		world->rayTest(start, end, callback);
	return StoreRayHit(callback);
}

void ODE_SetRayCast(int iObject, int iMode)
{
	// ODE moved such bodies along their velocity with ray tests (fast projectiles); Bullet's
	// continuous collision detection does this for every dynamic body
	if (PhysObject* phys = FindPhys(iObject))
		phys->rayCast = iMode > 0;
}

int ODE_RayTerrainEx(float fX, float fY, float fZ, float fToX, float fToY, float fToZ, int iCollisionType)
{
	if (NoWorld())
		return 0;
	btVector3 start(fX / gSc, fY / gSc, fZ / gSc), end(fToX / gSc, fToY / gSc, fToZ / gSc);
	btCollisionWorld::ClosestRayResultCallback callback(start, end);
	callback.m_collisionFilterGroup = iCollisionType;
	callback.m_collisionFilterMask = iCollisionType;
	world->rayTest(start, end, callback);
	return StoreRayHit(callback);
}

int ODE_RayTerrain(float fX, float fY, float fZ, float fToX, float fToY, float fToZ)
{
	return ODE_RayTerrainEx(fX, fY, fZ, fToX, fToY, fToZ, COL_TERRAIN);
}

int ODE_RayForce(float fX, float fY, float fZ, float fToX, float fToY, float fToZ, float fForceValue)
{
	if (NoWorld())
		return 0;
	btVector3 start(fX / gSc, fY / gSc, fZ / gSc), end(fToX / gSc, fToY / gSc, fToZ / gSc);
	btCollisionWorld::ClosestRayResultCallback callback(start, end);
	world->rayTest(start, end, callback);
	if (!StoreRayHit(callback))
		return 0;
	end = callback.m_hitPointWorld;
	if (callback.m_collisionObject->getInternalType() == btCollisionObject::CO_RIGID_BODY)
	{
		callback.m_collisionObject->activate();
		btRigidBody* body = (btRigidBody*)btRigidBody::upcast(callback.m_collisionObject);
		btVector3 relPos = end - body->getWorldTransform().getOrigin();
		btVector3 force = end - start;
		force = force.fuzzyZero() ? btVector3(0, 0, 0) : force / force.length() / gSc;
		force = force * (fForceValue / gSc);
		body->applyForce(force, relPos);
		for (int j = (int)objects.size() - 1; j >= 0; j--)
			if (objects[j].body == body)
			{
				if (FindObject(objects[j].id))
					hitObjectNumber = objects[j].id;
				break;
			}
	}
	return 1;
}

float ODE_GetRayCollisionX(void) { return (float)hitPointWorld.getX(); }
float ODE_GetRayCollisionY(void) { return (float)hitPointWorld.getY(); }
float ODE_GetRayCollisionZ(void) { return (float)hitPointWorld.getZ(); }
float ODE_GetRayNormalX(void) { return (float)hitNormalWorld.getX(); }
float ODE_GetRayNormalY(void) { return (float)hitNormalWorld.getY(); }
float ODE_GetRayNormalZ(void) { return (float)hitNormalWorld.getZ(); }
int ODE_GetRayObjectHit(void) { return hitObjectNumber; }

// ---------------------------------------------------------------------------
// character controller
// ---------------------------------------------------------------------------
void ODE_CreateDynamicCharacterController(int iObjectNumber, float fGravity, float fFallSpeed, float fMaxSlope)
{
	characterGravity = fGravity;
	characterFallSpeed = fFallSpeed;
	characterMaxSlope = fMaxSlope;
	if (NoWorld())
		return;
	DGKObject* object = FindObject(iObjectNumber);
	if (object == nullptr)
		return;
	Placement p = ObjectPlacement(*object);
	float fXPos = p.xPos / gSc, fYPos = p.yPos / gSc, fZPos = p.zPos / gSc;
	btTransform startTransform = StartTransform(fXPos, fYPos, fZPos, p.xRot, p.yRot, p.zRot);
	if (ghostObject == nullptr)
	{
		ghostObject = new btPairCachingGhostObject();
		ghostObject->setWorldTransform(startTransform);
		if (ghostPairCallback == nullptr)
		{
			ghostPairCallback = new btGhostPairCallback();
			sweepBP->getOverlappingPairCache()->setInternalGhostPairCallback(ghostPairCallback);
		}
		btConvexShape* capsule = new btCapsuleShape(15.0f / gSc, 40.0f / gSc);
		ghostObject->setCollisionShape(capsule);
		ghostObject->setCollisionFlags(btCollisionObject::CF_CHARACTER_OBJECT);
		ghostObject->setUserIndex(iObjectNumber);
		character = new DGKCharacterController(ghostObject, capsule, btScalar(10.35 / gSc), gSc);
		world->addCollisionObject(ghostObject, COL_OBJECT, COL_OBJECT | COL_TERRAIN);
		world->addAction(character);
	}
	else
	{
		ghostObject->setWorldTransform(startTransform);
		ghostObject->setUserIndex(iObjectNumber);
	}
	world->getBroadphase()->getOverlappingPairCache()->cleanProxyFromPairs(ghostObject->getBroadphaseHandle(), world->getDispatcher());
	character->reset();
	character->resetFallStuff();
	character->setGravity(characterGravity / gSc);
	character->setFallSpeed(characterFallSpeed / gSc);
	character->setMaxSlope(characterMaxSlope * DEG2RAD);
	character->warp(btVector3(fXPos, fYPos, fZPos));
	character->m_bCurrentlyDucked = false;
	AddObject(iObjectNumber, nullptr, 1, nullptr, false, false);
}

void ODE_SetDynamicCharacterController(int iObjectNumber, float fWaterLineY, float fRes1, float fRes2, float fRes3, float fRes4, float fRes5, float fRes6)
{
	(void)fRes1, (void)fRes2, (void)fRes3, (void)fRes4, (void)fRes5, (void)fRes6;
	if (FindObject(iObjectNumber) == nullptr || character == nullptr)
		return;
	character->setWaterLineY(fWaterLineY);
}

void ODE_ControlDynamicCharacterController(int iObjectNumber, float fAngleY, float fAngleX, float fSpeed, float fJump, float fDucking, float fPushAngle, float fPushForce, float fThrustUpwards)
{
	DGKObject* object = FindObject(iObjectNumber);
	if (object == nullptr || character == nullptr || world == nullptr)
		return;
	Matrix rot = MatMul(MatRotX(fAngleX), MatRotY(fAngleY));
	Vector3 forward = TransformCoord({ 0, 0, 1 }, rot);
	if (fAngleX < 0)
		forward.y *= -1;
	btVector3 walkDirection(forward.x, forward.y, forward.z);
	if (character->canJump() && fJump > 0.0f)
	{
		character->setJumpSpeed(fJump / gSc);
		character->jump();
	}
	if (fPushForce > 0.0f)
	{
		float pushAngle = fPushAngle * DEG2RAD;
		btVector3 push(std::sin(pushAngle), 0.0, std::cos(pushAngle));
		character->setWalkDirection((push * fPushForce) / gSc);
	}
	else
		character->setWalkDirection((walkDirection * fSpeed) / gSc);
	character->m_fThrustUpwards = fThrustUpwards;

	float fXPos = object->position.x, fYPos = object->position.y + 1, fZPos = object->position.z;
	if (fDucking == 1.0f)
	{
		if (!character->m_bCurrentlyDucked)
		{
			ReplaceCharacterShape(22.0f);
			character->m_bCurrentlyDucked = true;
			character->warp(btVector3(fXPos / gSc, fYPos / gSc, fZPos / gSc));
		}
	}
	else if (character->m_bCurrentlyDucked)
	{
		// stand up only when nothing is above the corners and the centre
		static const float corners[5][2] = { { 0, 0 }, { -15, -15 }, { 15, -15 }, { -15, 15 }, { 15, 15 } };
		bool hitSomething = false;
		for (const auto& c : corners)
		{
			btVector3 start((fXPos + c[0]) / gSc, fYPos / gSc, (fZPos + c[1]) / gSc);
			btVector3 end((fXPos + c[0]) / gSc, (fYPos + 40) / gSc, (fZPos + c[1]) / gSc);
			btCollisionWorld::ClosestRayResultCallback callback(start, end);
			world->rayTest(start, end, callback);
			if (callback.hasHit())
				hitSomething = true;
		}
		if (!hitSomething)
		{
			ReplaceCharacterShape(40.0f);
			character->m_bCurrentlyDucked = false;
		}
	}
	characterControlObject = iObjectNumber;
}

float ODE_GetCharacterControllerDucking(int iObjectNumber)
{
	(void)iObjectNumber;
	// DBPro returns the integer 1 or 0 as the bits of its float result
	return character && character->m_bCurrentlyDucked ? 1.0f : 0.0f;
}

int ODE_GetCharacterHitFloor(void)
{
	if (character == nullptr)
		return 0;
	int material = character->iHitFloor;
	character->iHitFloor = 0;
	return material;
}

float ODE_GetCharacterFallDistance(void)
{
	if (character == nullptr)
		return 0.0f;
	float value = character->fFallDistance * gSc / 2.0f; // DBPro: "seems too sensitive"
	character->fFallDistance = 0.0f;
	return value;
}

// ---------------------------------------------------------------------------
// ragdolls
// ---------------------------------------------------------------------------
void ODE_CreateRagdollFromBoneModel(int iObjectNumber, float fScale)
{
	ODE_CreateRagdollFromBoneModel(iObjectNumber, fScale, 0);
}

void ODE_CreateRagdollFromBoneModel(int iObjectNumber, float fScale, int iDebugObject)
{
	// ODE built a ragdoll from the model's bone hierarchy. Here the same is done with the BPhys
	// ragdoll: a capsule from every bone frame to each of its child frames, joined by twist
	// joints at the parent limb.
	(void)iDebugObject;
	if (NoWorld())
		return;
	DGKObject* object = FindObject(iObjectNumber);
	if (object == nullptr)
		return;
	if (FindRagdoll(iObjectNumber))
		ODE_DestroyRagdoll(iObjectNumber);
	CalculateObjectWorld(*object);
	if (object->poseDirty)
		UpdateObjectPose(*object);
	std::vector<bool> isBone(object->frames.size(), false);
	bool anyBones = false;
	for (const DGKFrame& frame : object->frames)
		if (frame.mesh)
			for (const DGKBone& bone : frame.mesh->bones)
				if (bone.frame >= 0 && bone.frame < (int)isBone.size())
					isBone[bone.frame] = anyBones = true;
	if (!anyBones)
		std::fill(isBone.begin(), isBone.end(), true);

	if (fScale <= 0.0f)
		fScale = 1.0f;
	BPhys_RagDollBegin(iObjectNumber, 100.0f * fScale);
	std::vector<int> boneOfFrame(object->frames.size(), -1);
	for (int f = 0; f < (int)object->frames.size(); f++)
	{
		int parent = object->frames[f].parent;
		if (parent < 0 || !isBone[f] || !isBone[parent])
			continue;
		btVector3 a(dbLimbPositionX(iObjectNumber, parent), dbLimbPositionY(iObjectNumber, parent), dbLimbPositionZ(iObjectNumber, parent));
		btVector3 b(dbLimbPositionX(iObjectNumber, f), dbLimbPositionY(iObjectNumber, f), dbLimbPositionZ(iObjectNumber, f));
		float length = (float)(a - b).length();
		if (length < 0.5f || boneOfFrame[parent] != -1)
			continue;
		float diameter = std::max(length * 0.35f, 1.0f);
		int bone = BPhys_RagDollAddBone2(parent, f, diameter, 0.8f, COL_OBJECT, COL_OBJECT | COL_TERRAIN);
		boneOfFrame[parent] = bone;
		BPhys_RagDollBoneAddLimbID(bone, parent);
	}
	Ragdoll* ragdoll = currentRagdoll;
	if (ragdoll == nullptr || ragdoll->bones.empty())
	{
		delete currentRagdoll;
		currentRagdoll = nullptr;
		return Warn("Bullet: the object has no bones for a ragdoll");
	}
	// limbs without a bone follow the bone of their nearest ancestor
	for (int f = 0; f < (int)object->frames.size(); f++)
	{
		if (boneOfFrame[f] != -1)
			continue;
		for (int a = object->frames[f].parent; a >= 0; a = object->frames[a].parent)
			if (boneOfFrame[a] != -1)
			{
				ragdoll->AssignLimbIDToBone(boneOfFrame[a], f);
				break;
			}
	}
	// joints between a bone and the bone of its parent frame's nearest boned ancestor
	for (int f = 0; f < (int)object->frames.size(); f++)
	{
		if (boneOfFrame[f] == -1)
			continue;
		for (int a = object->frames[f].parent; a >= 0; a = object->frames[a].parent)
			if (boneOfFrame[a] != -1)
			{
				ragdoll->AddTwistConstraint(boneOfFrame[a], boneOfFrame[f], f, btVector3(0, 0, 0), btVector3(20, 45, 45));
				break;
			}
	}
	BPhys_RagDollEnd();
}

void ODE_DestroyRagdoll(int iObjectNumber)
{
	if (FindRagdoll(iObjectNumber))
		BPhys_DeleteRagdoll(iObjectNumber);
}

void ODE_SetRagdollMode(int iOneIsOn)
{
	ragdollMode = iOneIsOn; // ODE's switch for its own ragdoll updates
}

void BPhys_RagDollBegin(int objectID, float objTotalWeight)
{
	if (NoWorld())
		return;
	if (FindObject(objectID) == nullptr)
		return Warn("Bullet: BPhys_RagDollBegin: the object does not exist");
	delete currentRagdoll;
	currentRagdoll = new Ragdoll(objectID);
	currentRagdoll->totalWeight = objTotalWeight;
}

int BPhys_RagDollGetIDFromBoneObject(int objectID)
{
	for (auto& [id, ragdoll] : ragdolls)
		if (ragdoll->IsBoneObject(objectID))
			return id;
	return -1;
}

int BPhys_RagDollAddBone(int startLimbID, int endLimbID, float diameter, int collisionGroup, int collisionMask)
{
	if (currentRagdoll == nullptr)
	{
		Warn("Bullet: You Must Call BPhys_RagDollBegin() before BPhys_RagDollAddBone");
		return -1;
	}
	return currentRagdoll->AddBone(startLimbID, endLimbID, diameter, 1.0f, collisionGroup, collisionMask);
}

int BPhys_RagDollAddBone2(int startLimbID, int endLimbID, float diameter, float lengthmod, int collisionGroup, int collisionMask)
{
	if (currentRagdoll == nullptr)
	{
		Warn("Bullet: You Must Call BPhys_RagDollBegin() before BPhys_RagDollAddBone");
		return -1;
	}
	return currentRagdoll->AddBone(startLimbID, endLimbID, diameter, lengthmod, collisionGroup, collisionMask);
}

void BPhys_RagDollBoneAddLimbID(int boneID, int limbID)
{
	if (currentRagdoll == nullptr)
		return Warn("Bullet: You Must Call BPhys_RagDollBegin() before BPhys_RagDollAddBone");
	currentRagdoll->AssignLimbIDToBone(boneID, limbID);
}

void BPhys_RagDollAddHingeJoint(int boneAID, int boneBID, int limbID, int jointRotationVec3, int limitsVec2)
{
	if (currentRagdoll == nullptr)
		return Warn("Bullet: Can not call BPhys_RagDollAddHingeJoint before BPhys_RagDollBegin");
	if (!dbVectorExist(jointRotationVec3) || !dbVectorExist(limitsVec2))
		return Warn("Bullet: Parameter Passed To BPhys_RagDollAddHingeJoint Invalid");
	btVector3 rotation(dbXVector3(jointRotationVec3), dbYVector3(jointRotationVec3), dbZVector3(jointRotationVec3));
	currentRagdoll->AddHingeJoint(boneAID, boneBID, limbID, rotation, dbXVector2(limitsVec2), dbYVector2(limitsVec2));
}

void BPhys_RagDollAddTwistJoint(int boneAID, int boneBID, int limbID, int jointRotationVec3, int limitsVec3)
{
	if (currentRagdoll == nullptr)
		return Warn("Bullet: Can not call BPhys_RagDollAddTwistJoint before BPhys_RagDollBegin");
	if (!dbVectorExist(jointRotationVec3) || !dbVectorExist(limitsVec3))
		return Warn("Bullet: Parameter Passed To BPhys_RagDollAddTwistJoint Invalid");
	btVector3 rotation(dbXVector3(jointRotationVec3), dbYVector3(jointRotationVec3), dbZVector3(jointRotationVec3));
	btVector3 limits(dbXVector3(limitsVec3), dbYVector3(limitsVec3), dbZVector3(limitsVec3));
	currentRagdoll->AddTwistConstraint(boneAID, boneBID, limbID, rotation, limits);
}

void BPhys_RagDollSetDamping(float linear, float angular)
{
	if (currentRagdoll)
		currentRagdoll->linearDamping = linear, currentRagdoll->angularDamping = angular;
}

void BPhys_RagDollSetSleepingThresholds(float linear, float angular)
{
	if (currentRagdoll)
		currentRagdoll->linearSleeping = linear, currentRagdoll->angularSleeping = angular;
}

void BPhys_RagDollSetDeactivationTime(float time)
{
	if (currentRagdoll)
		currentRagdoll->deactivationTime = time;
}

void BPhys_RagDollEnd(void)
{
	if (currentRagdoll == nullptr)
		return;
	int id = currentRagdoll->id;
	if (Ragdoll* old = FindRagdoll(id))
	{
		old->ResetForAnimation();
		ragdolls.erase(id);
	}
	ragdolls[id].reset(currentRagdoll);
	currentRagdoll->Finalize();
	currentRagdoll->Activate();
	currentRagdoll = nullptr;
}

void BPhys_RagDollApplyForce(int ragdollID, int iLimbNumber, float fFX, float fFY, float fFZ, float fTX, float fTY, float fTZ, float fForce)
{
	if (Ragdoll* ragdoll = FindRagdoll(ragdollID))
	{
		ragdoll->Activate();
		ragdoll->ApplyForce(iLimbNumber, btVector3(fFX, fFY, fFZ), btVector3(fTX, fTY, fTZ), fForce);
	}
}

int BPhys_RagdollGetBoneObjID(int ragdollID, int boneIndex)
{
	Ragdoll* ragdoll = FindRagdoll(ragdollID);
	if (ragdoll == nullptr || boneIndex < 0 || boneIndex >= (int)ragdoll->bones.size())
		return -1;
	return 0; // DBPro deletes the bone's helper object right after creating the bone
}

int BPhys_RagdollExist(int ragdollID)
{
	return FindRagdoll(ragdollID) ? 1 : 0;
}

int BPhys_DeleteRagdoll(int ragdollID)
{
	Ragdoll* ragdoll = FindRagdoll(ragdollID);
	if (ragdoll == nullptr)
	{
		char text[80];
		snprintf(text, sizeof(text), "Bullet: BPhys_DeleteRagdoll: Ragdoll %d does not exist", ragdollID);
		Warn(text);
		return 0;
	}
	ragdoll->ResetForAnimation();
	ragdolls.erase(ragdollID);
	return 1;
}

int BPhys_RagdollIsStatic(int ragdollID)
{
	Ragdoll* ragdoll = FindRagdoll(ragdollID);
	return ragdoll && ragdoll->isStatic ? 1 : 0;
}

int BPhys_RagdollSetStatic(int ragdollID, int isStatic)
{
	Ragdoll* ragdoll = FindRagdoll(ragdollID);
	if (ragdoll == nullptr)
		return 0;
	ragdoll->SetStatic(isStatic != 0);
	return 1;
}

int BPhys_RagDollHideBones(int ragdollID)
{
	return FindRagdoll(ragdollID) ? 1 : 0; // the bones have no objects to hide (see BPhys_RagdollGetBoneObjID)
}

int BPhys_RagDollShowBones(int ragdollID)
{
	return FindRagdoll(ragdollID) ? 1 : 0;
}

#else // DGK_BULLET

#include <iostream>

static void NoBullet()
{
	static bool reported = false;
	if (!reported)
	{
		reported = true;
		std::cerr << "DarkGameKit: the physics commands need DarkGameKit built with DGK_BULLET\n";
	}
}

// BEGIN GENERATED STUBS
// (generated from DGKBullet.h; parameters are unused)
void ODE_Start(void) { NoBullet(); }
void ODE_End(void) { NoBullet(); }
void ODE_Update(void) { NoBullet(); }
void ODE_Update(float fManualStep) { NoBullet(); }
void ODE_SetWorldGravity(float fX, float fY, float fZ) { NoBullet(); }
void ODE_SetWorldERP(float fValue) { NoBullet(); }
void ODE_SetWorldCFM(float fValue) { NoBullet(); }
void ODE_SetWorldStep(float fStep) { NoBullet(); }
void ODE_SetWorldQuickStepNumIterations(int iValue) { NoBullet(); }
void ODE_SetStepMode(int iMode) { NoBullet(); }
void ODE_SetWaterLine(float fWaterLineY) { NoBullet(); }
void ODE_CreateStaticUniverse(void) { NoBullet(); }
void ODE_CreateStaticSphere(int iObjectNumber) { NoBullet(); }
void ODE_CreateStaticBox(int iObjectNumber) { NoBullet(); }
void ODE_CreateStaticBox(int iObjectNumber, int iLimbNumber) { NoBullet(); }
void ODE_CreateStaticCylinder(int iObjectNumber) { NoBullet(); }
void ODE_CreateStaticCylinder(int iObjectNumber, float fXPos, float fYPos, float fZPos, float fXSize, float fYSize, float fZSize, float fXRot, float fYRot, float fZRot) { NoBullet(); }
void ODE_CreateStaticCapsule(int iObjectNumber) { NoBullet(); }
void ODE_CreateStaticTriangleMesh(int iObjectNumber) { NoBullet(); }
void ODE_CreateStaticTriangleMesh(int iObjectNumber, int iLimbNumber) { NoBullet(); }
void ODE_CreateStaticTriangleMesh(int iObjectNumber, int iLimbNumber, int iCollisionScaling) { NoBullet(); }
void ODE_CreateStaticTriangleMesh(int iObjectNumber, int iLimbNumber, int iCollisionScaling, int iHullReductionMode) { NoBullet(); }
void ODE_CreateStaticTerrainMesh(int iObjectNumber) { NoBullet(); }
void ODE_CreateStaticTerrain(int iObjectNumber, int iWidth, int iLength, uintptr_t dwMemBlockPtr) { NoBullet(); }
void ODE_UpdateStaticTerrain(int iObjectNumber, int iWidth, int iLength, uintptr_t dwMemBlockPtr, int iX1, int iZ1, int iX2, int iZ2) { NoBullet(); }
void ODE_CreateTreeCylinder(int iObjectNumber) { NoBullet(); }
void ODE_StartStaticObject(int iObjectNumber) { NoBullet(); }
void ODE_AddStaticObjectBox(int iObjectNumber, int iStaticBoxObject) { NoBullet(); }
void ODE_EndStaticObject(int iObjectNumber, int iTerrainMaterial) { NoBullet(); }
void ODE_CreateDynamicSphere(int iObjectNumber) { NoBullet(); }
void ODE_CreateDynamicBox(int iObjectNumber) { NoBullet(); }
void ODE_CreateDynamicBox(int iObjectNumber, float fXSize, float fYSize, float fZSize) { NoBullet(); }
void ODE_CreateDynamicBox(int iObjectNumber, int iLimbNumber, int iTipOverMode) { NoBullet(); }
void ODE_CreateDynamicBox(int iObjectNumber, int iLimbNumber, int iTipOverMode, float fWeight, float fFriction, float fRestitution) { NoBullet(); }
void ODE_CreateDynamicBoxManual(int iObjectNumber, float fX, float fY, float fZ, float fXSize, float fYSize, float fZSize, float fXAng, float fYAng, float fZAng) { NoBullet(); }
void ODE_CreateDynamicCylinder(int iObjectNumber) { NoBullet(); }
void ODE_CreateDynamicCapsule(int iObjectNumber, float fScaleModifier, float fRaised) { NoBullet(); }
void ODE_CreateDynamicTriangleMesh(int iObjectNumber) { NoBullet(); }
void ODE_DestroyObject(int iObjectNumber) { NoBullet(); }
void ODE_SetLinearVelocity(int iObject, float fX, float fY, float fZ) { NoBullet(); }
void ODE_SetAngularVelocity(int iObject, float fX, float fY, float fZ) { NoBullet(); }
void ODE_AddBodyForce(int iObject, float fX, float fY, float fZ, float fPX, float fPY, float fPZ) { NoBullet(); }
void ODE_SetBodyPosition(int iObjectNumber, float fX, float fY, float fZ) { NoBullet(); }
void ODE_SetBodyRotation(int iObjectNumber, float fX, float fY, float fZ) { NoBullet(); }
void ODE_SetBodyMass(int iObject, float fPercentage) { NoBullet(); }
void ODE_SetBodyFriction(int iObject, float fFriction) { NoBullet(); }
void ODE_SetBodyResponse(int iObject, int iResponseMode) { NoBullet(); }
void ODE_SetNoGravity(int iObjectNumber, int iGravity) { NoBullet(); }
void ODE_SetGravity(int iObject, int iMode) { NoBullet(); }
void ODE_SetActive(int iObjectNumber, int iMode) { NoBullet(); }
void ODE_SetEnabled(int iObject, int iEnabled) { NoBullet(); }
float ODE_GetBodyLinearVelocityX(int iObjectNumber) { NoBullet(); return 0; }
float ODE_GetBodyLinearVelocityY(int iObjectNumber) { NoBullet(); return 0; }
float ODE_GetBodyLinearVelocityZ(int iObjectNumber) { NoBullet(); return 0; }
float ODE_GetBodyHeight(int iObject) { NoBullet(); return 0; }
float ODE_GetBodyAdjustmentX(int iObject) { NoBullet(); return 0; }
float ODE_GetBodyAdjustmentY(int iObject) { NoBullet(); return 0; }
float ODE_GetBodyAdjustmentZ(int iObject) { NoBullet(); return 0; }
float ODE_GetBodyTravelDistanceX(int iObject) { NoBullet(); return 0; }
float ODE_GetBodyTravelDistanceY(int iObject) { NoBullet(); return 0; }
float ODE_GetBodyTravelDistanceZ(int iObject) { NoBullet(); return 0; }
void ODE_SetSurfaceMode(int iObject, int iMode, int iState) { NoBullet(); }
void ODE_SetSurfaceModeContactMu2(int iObject, int iState) { NoBullet(); }
void ODE_SetSurfaceModeContactFDir1(int iObject, int iState) { NoBullet(); }
void ODE_SetSurfaceModeContactBounce(int iObject, int iState) { NoBullet(); }
void ODE_SetSurfaceModeContactSoftERP(int iObject, int iState) { NoBullet(); }
void ODE_SetSurfaceModeContactSoftCFM(int iObject, int iState) { NoBullet(); }
void ODE_SetSurfaceModeContactMotion1(int iObject, int iState) { NoBullet(); }
void ODE_SetSurfaceModeContactMotion2(int iObject, int iState) { NoBullet(); }
void ODE_SetSurfaceModeContactSlip1(int iObject, int iState) { NoBullet(); }
void ODE_SetSurfaceModeContactSlip2(int iObject, int iState) { NoBullet(); }
void ODE_SetSurfaceModeContactApprox0(int iObject, int iState) { NoBullet(); }
void ODE_SetSurfaceModeContactApprox11(int iObject, int iState) { NoBullet(); }
void ODE_SetSurfaceModeContactApprox12(int iObject, int iState) { NoBullet(); }
void ODE_SetSurfaceModeContactApprox1(int iObject, int iState) { NoBullet(); }
void ODE_SetContact(int iObject, int iMode, float fValue) { NoBullet(); }
void ODE_SetContactMu2(int iObject, float fValue) { NoBullet(); }
void ODE_SetContactFDir1(int iObject, float fValue) { NoBullet(); }
void ODE_SetContactBounce(int iObject, float fValue) { NoBullet(); }
void ODE_SetContactVelocity(int iObject, float fValue) { NoBullet(); }
void ODE_SetContactBounceVelocity(int iObject, float fValue) { NoBullet(); }
void ODE_SetContactSoftERP(int iObject, float fValue) { NoBullet(); }
void ODE_SetContactSoftCFM(int iObject, float fValue) { NoBullet(); }
void ODE_SetContactMotion1(int iObject, float fValue) { NoBullet(); }
void ODE_SetContactMotion2(int iObject, float fValue) { NoBullet(); }
void ODE_SetContactSlip1(int iObject, float fValue) { NoBullet(); }
void ODE_SetContactSlip2(int iObject, float fValue) { NoBullet(); }
int ODE_CollisionMessageExists(void) { NoBullet(); return 0; }
void ODE_CollisionGetMessage(void) { NoBullet(); }
int ODE_GetObjectA(void) { NoBullet(); return 0; }
int ODE_GetObjectB(void) { NoBullet(); return 0; }
float ODE_GetObjectAContact(void) { NoBullet(); return 0; }
float ODE_GetObjectBContact(void) { NoBullet(); return 0; }
float ODE_GetObjectAVelocityX(void) { NoBullet(); return 0; }
float ODE_GetObjectAVelocityY(void) { NoBullet(); return 0; }
float ODE_GetObjectAVelocityZ(void) { NoBullet(); return 0; }
float ODE_GetObjectBVelocityX(void) { NoBullet(); return 0; }
float ODE_GetObjectBVelocityY(void) { NoBullet(); return 0; }
float ODE_GetObjectBVelocityZ(void) { NoBullet(); return 0; }
float ODE_GetObjectAAngularVelocityX(void) { NoBullet(); return 0; }
float ODE_GetObjectAAngularVelocityY(void) { NoBullet(); return 0; }
float ODE_GetObjectAAngularVelocityZ(void) { NoBullet(); return 0; }
float ODE_GetObjectBAngularVelocityX(void) { NoBullet(); return 0; }
float ODE_GetObjectBAngularVelocityY(void) { NoBullet(); return 0; }
float ODE_GetObjectBAngularVelocityZ(void) { NoBullet(); return 0; }
void ODE_CreateHingeJoint(int iJoint, int iObject1, int iObject2, float fAxisX, float fAxisY, float fAxisZ, float fPosX, float fPosY, float fPosZ) { NoBullet(); }
void ODE_CreateBallJoint(int iJoint, int iObject1, int iObject2, float fPosX, float fPosY, float fPosZ) { NoBullet(); }
void ODE_SetHingeJointLimit(int iJoint, float fLow, float fHigh) { NoBullet(); }
int ODE_CreateSwingDoorHinge(int iObjectNumber, float fX, float fY, float fZ, float fAng) { NoBullet(); return 0; }
int ODE_RayCast(int iObject, float fX, float fY, float fZ, float fToX, float fToY, float fToZ) { NoBullet(); return 0; }
void ODE_SetRayCast(int iObject, int iMode) { NoBullet(); }
int ODE_RayTerrain(float fX, float fY, float fZ, float fToX, float fToY, float fToZ) { NoBullet(); return 0; }
int ODE_RayTerrainEx(float fX, float fY, float fZ, float fToX, float fToY, float fToZ, int iCollisionType) { NoBullet(); return 0; }
int ODE_RayForce(float fX, float fY, float fZ, float fToX, float fToY, float fToZ, float fForceValue) { NoBullet(); return 0; }
float ODE_GetRayCollisionX(void) { NoBullet(); return 0; }
float ODE_GetRayCollisionY(void) { NoBullet(); return 0; }
float ODE_GetRayCollisionZ(void) { NoBullet(); return 0; }
float ODE_GetRayNormalX(void) { NoBullet(); return 0; }
float ODE_GetRayNormalY(void) { NoBullet(); return 0; }
float ODE_GetRayNormalZ(void) { NoBullet(); return 0; }
int ODE_GetRayObjectHit(void) { NoBullet(); return 0; }
void ODE_CreateDynamicCharacterController(int iObjectNumber, float fGravity, float fFallSpeed, float fMaxSlope) { NoBullet(); }
void ODE_SetDynamicCharacterController(int iObjectNumber, float fWaterLineY, float fRes1, float fRes2, float fRes3, float fRes4, float fRes5, float fRes6) { NoBullet(); }
void ODE_ControlDynamicCharacterController(int iObjectNumber, float fAngleY, float fAngleX, float fSpeed, float fJump, float fDucking, float fPushAngle, float fPushForce, float fThrustUpwards) { NoBullet(); }
float ODE_GetCharacterControllerDucking(int iObjectNumber) { NoBullet(); return 0; }
int ODE_GetCharacterHitFloor(void) { NoBullet(); return 0; }
float ODE_GetCharacterFallDistance(void) { NoBullet(); return 0; }
void ODE_CreateRagdollFromBoneModel(int iObjectNumber, float fScale) { NoBullet(); }
void ODE_CreateRagdollFromBoneModel(int iObjectNumber, float fScale, int iDebugObject) { NoBullet(); }
void ODE_DestroyRagdoll(int iObjectNumber) { NoBullet(); }
void ODE_SetRagdollMode(int iOneIsOn) { NoBullet(); }
void BPhys_RagDollBegin(int objectID, float objTotalWeight) { NoBullet(); }
int BPhys_RagDollAddBone(int startLimbID, int endLimbID, float diameter, int collisionGroup, int collisionMask) { NoBullet(); return 0; }
int BPhys_RagDollAddBone2(int startLimbID, int endLimbID, float diameter, float lengthmod, int collisionGroup, int collisionMask) { NoBullet(); return 0; }
void BPhys_RagDollBoneAddLimbID(int boneID, int limbID) { NoBullet(); }
void BPhys_RagDollAddHingeJoint(int boneAID, int boneBID, int limbID, int jointRotationVec3, int limitsVec2) { NoBullet(); }
void BPhys_RagDollAddTwistJoint(int boneAID, int boneBID, int limbID, int jointRotationVec3, int limitsVec3) { NoBullet(); }
void BPhys_RagDollSetDamping(float linear, float angular) { NoBullet(); }
void BPhys_RagDollSetSleepingThresholds(float linear, float angular) { NoBullet(); }
void BPhys_RagDollSetDeactivationTime(float time) { NoBullet(); }
void BPhys_RagDollEnd(void) { NoBullet(); }
void BPhys_RagDollApplyForce(int ragdollID, int iLimbNumber, float fFX, float fFY, float fFZ, float fTX, float fTY, float fTZ, float fForce) { NoBullet(); }
int BPhys_RagDollGetIDFromBoneObject(int objectID) { NoBullet(); return 0; }
int BPhys_RagdollGetBoneObjID(int ragdollID, int boneIndex) { NoBullet(); return 0; }
int BPhys_RagdollExist(int ragdollID) { NoBullet(); return 0; }
int BPhys_DeleteRagdoll(int ragdollID) { NoBullet(); return 0; }
int BPhys_RagdollIsStatic(int ragdollID) { NoBullet(); return 0; }
int BPhys_RagdollSetStatic(int ragdollID, int isStatic) { NoBullet(); return 0; }
int BPhys_RagDollHideBones(int ragdollID) { NoBullet(); return 0; }
int BPhys_RagDollShowBones(int ragdollID) { NoBullet(); return 0; }
// END GENERATED STUBS

#endif // DGK_BULLET
