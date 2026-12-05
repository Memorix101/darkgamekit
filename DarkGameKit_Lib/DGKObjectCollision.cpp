// 3D objects: collision (spheres and boxes; polygon collision is checked as boxes),
// ray intersection and picking.
#include "DGKBasic3D.h"
#include "DGK3D.h"

#include <cfloat>
#include <cmath>
#include <map>
#include <tuple>
#include <set>

static bool globalCollision = true;
static Vector3 collisionResponse = { 0, 0, 0 };
static std::set<std::pair<int, int>> touching;   // pairs colliding at the last check (for dbObjectHit)
static Vector3 pickVector = { 0, 0, 0 };
static float pickDistance = 0.0f;

void dbSetObjectCollisionOn(int iID) { if (DGKObject* o = ObjectOrError(iID)) o->collisionOn = true; }
void dbSetObjectCollisionOff(int iID) { if (DGKObject* o = ObjectOrError(iID)) o->collisionOn = false; }
void dbSetObjectCollisionToSpheres(int iID) { if (DGKObject* o = ObjectOrError(iID)) o->collisionType = 0; }
void dbSetObjectCollisionToBoxes(int iID) { if (DGKObject* o = ObjectOrError(iID)) o->collisionType = 1; }
void dbSetObjectCollisionToPolygons(int iID) { if (DGKObject* o = ObjectOrError(iID)) o->collisionType = 2; }
void dbSetGlobalCollisionOn(void) { globalCollision = true; }
void dbSetGlobalCollisionOff(void) { globalCollision = false; }

void dbSetObjectRadius(int iID, float fRadius) { if (DGKObject* o = ObjectOrError(iID)) o->collisionRadius = fRadius; }

void dbMakeObjectCollisionBox(int iID, float iX1, float iY1, float iZ1, float iX2, float iY2, float iZ2, int iRotatedBoxFlag)
{
	if (DGKObject* o = ObjectOrError(iID))
	{
		o->fixedBox = true;
		o->boxMin = { std::min(iX1, iX2), std::min(iY1, iY2), std::min(iZ1, iZ2) };
		o->boxMax = { std::max(iX1, iX2), std::max(iY1, iY2), std::max(iZ1, iZ2) };
		o->rotatedBox = iRotatedBoxFlag != 0;
		o->collisionType = 1;
	}
}

void dbDeleteObjectCollisionBox(int iID)
{
	if (DGKObject* o = ObjectOrError(iID))
	{
		o->fixedBox = false;
		o->collisionType = 0;
	}
}

// ---------------------------------------------------------------------------
// shapes in world space
// ---------------------------------------------------------------------------
static float MaxScale(const DGKObject& o) { return std::max(o.scale.x, std::max(o.scale.y, o.scale.z)); }

static Vector3 WorldCenter(const DGKObject& o)
{
	return TransformCoord(o.Source()->center, o.world);
}

static float WorldRadius(const DGKObject& o)
{
	const DGKObject* s = o.Source();
	float r = o.collisionRadius >= 0.0f ? o.collisionRadius : s->radius;
	return r * MaxScale(o);
}

static BoundingBox WorldBox(const DGKObject& o)
{
	const DGKObject* s = o.Source();
	Vector3 mn = o.fixedBox ? o.boxMin : s->boundMin;
	Vector3 mx = o.fixedBox ? o.boxMax : s->boundMax;
	if (o.fixedBox && !o.rotatedBox)
	{
		// DBPro's fixed boxes stay axis aligned and only follow the position
		return { Vector3Add(mn, o.position), Vector3Add(mx, o.position) };
	}
	BoundingBox box = { { FLT_MAX, FLT_MAX, FLT_MAX }, { -FLT_MAX, -FLT_MAX, -FLT_MAX } };
	for (int i = 0; i < 8; i++)
	{
		Vector3 corner = { (i & 1) ? mx.x : mn.x, (i & 2) ? mx.y : mn.y, (i & 4) ? mx.z : mn.z };
		Vector3 w = TransformCoord(corner, o.world);
		box.min = Vector3Min(box.min, w);
		box.max = Vector3Max(box.max, w);
	}
	return box;
}

static bool IsFixedBox(const DGKObject& o) { return o.fixedBox && !o.rotatedBox; }

// DBPro's CheckUnRotatedBoxes (cBoxCol.cpp), for two objects with fixed boxes: the boxes follow
// position and scale. The side is the one the old positions were nearest, and the response is
// how far a's new box reaches into b through that side (GET OBJECT COLLISION X/Y/Z; the program
// subtracts it from a's position).
static bool CollidesFixedBoxes(const DGKObject& a, const DGKObject& b)
{
	auto box = [](const DGKObject& o, const Vector3& at, float* mn, float* mx) {
		const float s[3] = { o.scale.x, o.scale.y, o.scale.z };
		const float p[3] = { at.x, at.y, at.z };
		const float bmn[3] = { o.boxMin.x, o.boxMin.y, o.boxMin.z };
		const float bmx[3] = { o.boxMax.x, o.boxMax.y, o.boxMax.z };
		for (int i = 0; i < 3; i++)
		{
			mn[i] = p[i] + bmn[i] * s[i];
			mx[i] = p[i] + bmx[i] * s[i];
		}
	};
	float oA1[3], oA2[3], oB1[3], oB2[3], A1[3], A2[3], B1[3], B2[3];
	box(a, a.lastPosition, oA1, oA2);
	box(b, b.lastPosition, oB1, oB2);
	box(a, a.position, A1, A2);
	box(b, b.position, B1, B2);
	for (int i = 0; i < 3; i++)
		if (!(A1[i] < B2[i] && A2[i] > B1[i]))
			return false;
	const float dist[6] = { std::fabs(oA2[0] - oB1[0]), std::fabs(oB2[0] - oA1[0]),
	                        std::fabs(oA2[1] - oB1[1]), std::fabs(oB2[1] - oA1[1]),
	                        std::fabs(oA2[2] - oB1[2]), std::fabs(oB2[2] - oA1[2]) };
	int side = 0;
	for (int i = 1; i < 6; i++)
		if (dist[i] < dist[side])
			side = i;
	int axis = side / 2;
	float value = side % 2 == 0 ? A2[axis] - B1[axis] : A1[axis] - B2[axis];
	(&collisionResponse.x)[axis] = value;
	return true;
}

// The response follows DBPro: the overlap to take away from a's position
static bool Collides(DGKObject& a, DGKObject& b)
{
	if (&a == &b || !a.collisionOn || !b.collisionOn || a.excluded || b.excluded)
		return false;
	CalculateObjectWorld(a);
	CalculateObjectWorld(b);
	collisionResponse = { 0, 0, 0 };
	if (IsFixedBox(a) && IsFixedBox(b))
		return CollidesFixedBoxes(a, b);
	bool boxes = a.collisionType != 0 || b.collisionType != 0;
	if (!boxes)
		return Vector3Distance(WorldCenter(a), WorldCenter(b)) < WorldRadius(a) + WorldRadius(b);

	BoundingBox ba = WorldBox(a), bb = WorldBox(b);
	if (!CheckCollisionBoxes(ba, bb))
		return false;
	// the smallest push that moves a out of b, taken away rather than added
	float pushes[6] = { bb.max.x - ba.min.x, -(ba.max.x - bb.min.x), bb.max.y - ba.min.y,
	                    -(ba.max.y - bb.min.y), bb.max.z - ba.min.z, -(ba.max.z - bb.min.z) };
	int best = 0;
	for (int i = 1; i < 6; i++)
		if (std::fabs(pushes[i]) < std::fabs(pushes[best]))
			best = i;
	if (best < 2) collisionResponse.x = -pushes[best];
	else if (best < 4) collisionResponse.y = -pushes[best];
	else collisionResponse.z = -pushes[best];
	return true;
}

// Against object 0 every object is checked, as in DBPro: an object with a collision box gets
// the last object it overlaps, and the response keeps the largest overlap on each axis.
int dbObjectCollision(int iObjectA, int iObjectB)
{
	if (!globalCollision)
		return 0;
	DGKObject* a = ObjectOrError(iObjectA);
	if (!a)
		return 0;
	collisionResponse = { 0, 0, 0 };
	if (iObjectB == 0)
	{
		int hit = 0;
		Vector3 most = { 0, 0, 0 };
		for (auto& [id, other] : objectRef)
		{
			if (id == iObjectA || !Collides(*a, *other))
				continue;
			if (std::fabs(collisionResponse.x) > std::fabs(most.x)) most.x = collisionResponse.x;
			if (std::fabs(collisionResponse.y) > std::fabs(most.y)) most.y = collisionResponse.y;
			if (std::fabs(collisionResponse.z) > std::fabs(most.z)) most.z = collisionResponse.z;
			if (hit == 0 || a->fixedBox)
				hit = id;
		}
		collisionResponse = most;
		return hit;
	}
	DGKObject* b = ObjectOrError(iObjectB);
	return b && Collides(*a, *b) ? 1 : 0;
}

int dbObjectHit(int iObjectA, int iObjectB)
{
	int result = 0;
	auto check = [&](int other, bool hit) {
		std::pair<int, int> key = { iObjectA, other };
		bool was = touching.count(key) != 0;
		if (hit)
			touching.insert(key);
		else
			touching.erase(key);
		return hit && !was;
	};
	DGKObject* a = ObjectOrError(iObjectA);
	if (!a || !globalCollision)
		return 0;
	if (iObjectB == 0)
	{
		for (auto& [id, other] : objectRef)
			if (id != iObjectA && check(id, Collides(*a, *other)) && result == 0)
				result = id;
		return result;
	}
	DGKObject* b = ObjectOrError(iObjectB);
	return b && check(iObjectB, Collides(*a, *b)) ? 1 : 0;
}

float dbGetObjectCollisionX(void) { return collisionResponse.x; }
float dbGetObjectCollisionY(void) { return collisionResponse.y; }
float dbGetObjectCollisionZ(void) { return collisionResponse.z; }

float dbObjectCollisionRadius(int iID) { DGKObject* o = ObjectOrError(iID); return o ? WorldRadius(*o) : 0.0f; }
float dbObjectCollisionCenterX(int iID) { DGKObject* o = ObjectOrError(iID); return o ? o->Source()->center.x : 0.0f; }
float dbObjectCollisionCenterY(int iID) { DGKObject* o = ObjectOrError(iID); return o ? o->Source()->center.y : 0.0f; }
float dbObjectCollisionCenterZ(int iID) { DGKObject* o = ObjectOrError(iID); return o ? o->Source()->center.z : 0.0f; }

static bool LimbSphere(int iObject, int iLimb, Vector3& center, float& radius)
{
	DGKObject* o = ObjectOrError(iObject);
	if (!o)
		return false;
	const DGKObject* s = o->Source();
	if (iLimb < 0 || iLimb >= (int)s->frames.size() || !s->frames[iLimb].mesh)
		return false;
	const DGKMesh& mesh = *s->frames[iLimb].mesh;
	CalculateObjectWorld(*o);
	Matrix world = mesh.bones.empty() ? FrameWorld(*o, iLimb) : o->world;
	center = TransformCoord(mesh.center, world);
	radius = mesh.radius * MaxScale(*o);
	return true;
}

int dbLimbCollision(int iObjectA, int iLimbA, int iObjectB, int iLimbB)
{
	Vector3 ca, cb;
	float ra, rb;
	if (!LimbSphere(iObjectA, iLimbA, ca, ra) || !LimbSphere(iObjectB, iLimbB, cb, rb))
		return 0;
	return Vector3Distance(ca, cb) < ra + rb ? 1 : 0;
}

int dbLimbHit(int iObjectA, int iLimbA, int iObjectB, int iLimbB)
{
	static std::set<std::tuple<int, int, int, int>> limbTouching;
	auto key = std::make_tuple(iObjectA, iLimbA, iObjectB, iLimbB);
	bool hit = dbLimbCollision(iObjectA, iLimbA, iObjectB, iLimbB) != 0;
	bool was = limbTouching.count(key) != 0;
	if (hit)
		limbTouching.insert(key);
	else
		limbTouching.erase(key);
	return hit && !was ? 1 : 0;
}

// ---------------------------------------------------------------------------
// ray tests
// ---------------------------------------------------------------------------
static bool RayObject(DGKObject& o, Ray ray, float& distance)
{
	CalculateObjectWorld(o);
	if (o.poseDirty)
		UpdateObjectPose(o);
	BoundingBox box = WorldBox(o);
	if (!GetRayCollisionBox(ray, box).hit)
		return false;
	bool hit = false;
	distance = FLT_MAX;
	const DGKObject* s = o.Source();
	for (size_t f = 0; f < s->frames.size(); f++)
	{
		const DGKFrame& frame = s->frames[f];
		if (!frame.mesh || frame.excluded)
			continue;
		const DGKMesh& mesh = *frame.mesh;
		Matrix world = mesh.bones.empty() ? MatMul(frame.combined, o.world) : o.world;
		for (size_t i = 0; i + 2 < mesh.indices.size(); i += 3)
		{
			unsigned int ia = mesh.indices[i], ib = mesh.indices[i + 1], ic = mesh.indices[i + 2];
			if (ia >= mesh.pos.size() || ib >= mesh.pos.size() || ic >= mesh.pos.size())
				continue;
			Vector3 a = TransformCoord(mesh.pos[ia], world);
			Vector3 b = TransformCoord(mesh.pos[ib], world);
			Vector3 c = TransformCoord(mesh.pos[ic], world);
			RayCollision rc = GetRayCollisionTriangle(ray, a, b, c);
			if (!rc.hit)
				rc = GetRayCollisionTriangle(ray, a, c, b); // both sides
			if (rc.hit && rc.distance < distance)
			{
				distance = rc.distance;
				hit = true;
			}
		}
	}
	return hit;
}

float dbIntersectObject(int iObjectID, float fX, float fY, float fZ, float fNewX, float fNewY, float fNewZ)
{
	DGKObject* o = ObjectOrError(iObjectID);
	if (!o)
		return 0.0f;
	Vector3 from = { fX, fY, fZ }, to = { fNewX, fNewY, fNewZ };
	float length = Vector3Distance(from, to);
	if (length <= 0.0f)
		return 0.0f;
	Ray ray = { from, Vector3Scale(Vector3Subtract(to, from), 1.0f / length) };
	float distance;
	if (RayObject(*o, ray, distance) && distance <= length)
		return distance;
	return 0.0f;
}

int dbPickObject(int iX, int iY, int iObjectStart, int iObjectEnd)
{
	DGKCamera& camera = CurrentCamera();
	Ray ray = ScreenRay(camera, (float)iX, (float)iY);
	int best = 0;
	float bestDistance = FLT_MAX;
	for (auto& [id, object] : objectRef)
	{
		if (id < iObjectStart || id > iObjectEnd || !object->visible || object->excluded)
			continue;
		float distance;
		if (RayObject(*object, ray, distance) && distance < bestDistance)
		{
			bestDistance = distance;
			best = id;
		}
	}
	if (best != 0)
	{
		pickDistance = Vector3Distance(camera.position, Vector3Add(ray.position, Vector3Scale(ray.direction, bestDistance)));
		pickVector = Vector3Scale(ray.direction, pickDistance);
	}
	else
	{
		pickDistance = 0.0f;
		pickVector = { 0, 0, 0 };
	}
	return best;
}

void dbPickScreen(int iX, int iY, float fDistance)
{
	Ray ray = ScreenRay(CurrentCamera(), (float)iX, (float)iY);
	pickDistance = fDistance;
	pickVector = Vector3Scale(ray.direction, fDistance);
}

float dbGetPickVectorX(void) { return pickVector.x; }
float dbGetPickVectorY(void) { return pickVector.y; }
float dbGetPickVectorZ(void) { return pickVector.z; }
float dbGetPickDistance(void) { return pickDistance; }

// ---------------------------------------------------------------------------
// automatic collision: objects (and cameras) with a radius slide off other objects' boxes
// ---------------------------------------------------------------------------
static std::map<int, std::pair<float, int>> cameraCollision;

void dbAutomaticObjectCollision(int iObjectID, float fRadius, int iResponse)
{
	if (DGKObject* o = ObjectOrError(iObjectID))
	{
		o->autoCollisionRadius = fRadius;
		o->autoCollisionResponse = iResponse;
	}
}

void dbAutomaticCameraCollision(int iCameraID, float fRadius, int iResponse)
{
	if (fRadius <= 0.0f)
		cameraCollision.erase(iCameraID);
	else
		cameraCollision[iCameraID] = { fRadius, iResponse };
}

static bool PushOut(Vector3& position, Vector3 previous, float radius, int response, int ignoreID)
{
	bool moved = false;
	for (auto& [id, other] : objectRef)
	{
		if (id == ignoreID || !other->collisionOn || other->excluded || !other->visible)
			continue;
		CalculateObjectWorld(*other);
		BoundingBox box = WorldBox(*other);
		if (!CheckCollisionBoxSphere(box, position, radius))
			continue;
		if (response == 0)
		{
			position = previous;
			return true;
		}
		// slide: push along the axis of least penetration
		Vector3 closest = Vector3Clamp(position, box.min, box.max);
		Vector3 away = Vector3Subtract(position, closest);
		float len = Vector3Length(away);
		if (len > 0.0001f)
			position = Vector3Add(closest, Vector3Scale(away, radius / len));
		else
			position = previous;
		moved = true;
	}
	return moved;
}

void dbCalculateAutomaticCollision(void)
{
	for (auto& [id, object] : objectRef)
	{
		if (object->autoCollisionRadius > 0.0f
			&& PushOut(object->position, object->lastPosition, object->autoCollisionRadius, object->autoCollisionResponse, id))
			CalculateObjectWorld(*object);
		// Every object starts the next cycle where it is now (DBPro does this for automatic
		// collision objects only). A box that was placed once and never moved again then
		// stands still for the side test of fixed collision boxes, instead of seeming to come
		// from where it was made (RoomDemo's sliding blocks).
		object->lastPosition = object->position;
	}
	static std::map<int, Vector3> lastCameraPosition;
	for (auto& [id, settings] : cameraCollision)
	{
		DGKCamera* camera = FindCamera(id);
		if (!camera)
			continue;
		Vector3 previous = lastCameraPosition.count(id) ? lastCameraPosition[id] : camera->position;
		if (PushOut(camera->position, previous, settings.first, settings.second, 0))
			camera->Update();
		lastCameraPosition[id] = camera->position;
	}
}
