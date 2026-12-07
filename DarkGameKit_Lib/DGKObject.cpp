// 3D objects: storage, creation and loading, positioning, animation and the frame (limb)
// hierarchy. Follows DarkBASIC Pro's Basic3D module (CObjectsC.cpp, CPositionC.cpp,
// DBOFormat.cpp).
#include "DGKBasic3D.h"
#include "DGK3D.h"
#include "DGKBase.h"

#include <rlgl.h>

#include <cmath>
#include <filesystem>
#include <iostream>
#include <set>

std::map<int, std::unique_ptr<DGKObject>> objectRef;
std::map<int, DGKMeshPtr> meshRef;

// ---------------------------------------------------------------------------
// storage
// ---------------------------------------------------------------------------
DGKObject* FindObject(int iID)
{
	auto it = objectRef.find(iID);
	return it != objectRef.end() ? it->second.get() : nullptr;
}

DGKObject* ObjectOrError(int iID)
{
	DGKObject* object = FindObject(iID);
	if (object == nullptr)
	{
		static std::set<int> reported;
		if (reported.insert(iID).second)
			std::cerr << "DarkGameKit: object " << iID << " does not exist\n";
	}
	return object;
}

const DGKObject* DGKObject::Source() const
{
	if (instanceOf != 0)
		if (const DGKObject* source = FindObject(instanceOf))
			if (source != this)
				return source;
	return this;
}

DGKObject* CreateObjectSlot(int iID, const char* kind)
{
	(void)kind;
	if (iID < 1)
	{
		std::cerr << "DarkGameKit: object number " << iID << " is illegal\n";
		return nullptr;
	}
	DeleteObjectSlot(iID);
	auto object = std::make_unique<DGKObject>();
	object->id = iID;
	DGKFrame root;
	root.name = "root";
	object->frames.push_back(root);
	DGKObject* raw = object.get();
	objectRef[iID] = std::move(object);
	return raw;
}

void DeleteObjectSlot(int iID)
{
	auto it = objectRef.find(iID);
	if (it == objectRef.end())
		return;
	EndDraw();
	objectRef.erase(it);
	for (auto& [id, object] : objectRef)
	{
		if (object->gluedTo == iID)
			object->gluedTo = 0;
		if (object->instanceOf == iID)
			object->instanceOf = 0, object->visible = false;
	}
	UpdateStencilMode(); // its reflection or shadow goes with it
}

void FinishNewObject(DGKObject& object, float autoCamRadius)
{
	ResolveBonesAndAnimations(object);
	UpdateObjectPose(object);
	CalculateObjectBounds(object);
	RegenerateLookVectors(object);
	CalculateObjectWorld(object);
	object.lastPosition = object.position;
	NewObjectAutoCam(Vector3Add(object.position, object.center), autoCamRadius > 0.0f ? autoCamRadius : object.radius);
}

// ---------------------------------------------------------------------------
// transforms
// ---------------------------------------------------------------------------
static Matrix ObjectRotation(const DGKObject& object)
{
	return object.freeFlight ? object.freeFlightRotation : EulerRotation(object.rotation, object.rotationOrder);
}

void RegenerateLookVectors(DGKObject& object)
{
	Matrix rot = ObjectRotation(object);
	object.look = TransformCoord({ 0, 0, 1 }, rot);
	object.up = TransformCoord({ 0, 1, 0 }, rot);
	object.right = TransformCoord({ 1, 0, 0 }, rot);
}

void CheckRotationConversion(DGKObject& object, bool freeFlight)
{
	if (freeFlight != object.freeFlight && freeFlight)
		object.freeFlightRotation = EulerRotation(object.rotation, object.rotationOrder);
	if (freeFlight)
		AnglesFromMatrix(object.freeFlightRotation, object.rotation);
	object.freeFlight = freeFlight;
}

void CalculateObjectWorld(DGKObject& object)
{
	if (object.customWorld)
	{
		object.world = object.customWorldMatrix;
		return;
	}
	Matrix rot = ObjectRotation(object);
	if (object.applyPivot)
		rot = MatMul(object.pivot, rot);
	object.world = MatMul(MatMul(MatrixScale(object.scale.x, object.scale.y, object.scale.z), rot),
	                      MatrixTranslate(object.position.x, object.position.y, object.position.z));

	if (object.gluedTo != 0)
	{
		DGKObject* target = FindObject(object.gluedTo);
		if (target != nullptr && target != &object)
		{
			if (target->gluedTo != object.id)
				CalculateObjectWorld(*target);
			const DGKObject* source = target->Source();
			int limb = std::clamp(object.gluedLimb, 0, (int)source->frames.size() - 1);
			Matrix limbWorld = MatMul(source->frames[limb].combined, target->world);
			if (object.glueMode == 1)
				limbWorld = MatrixTranslate(limbWorld.m12, limbWorld.m13, limbWorld.m14);
			object.world = MatMul(object.world, limbWorld);
		}
	}
}

Matrix FrameWorld(const DGKObject& object, int frame)
{
	const DGKObject* source = object.Source();
	if (frame < 0 || frame >= (int)source->frames.size())
		return object.world;
	return MatMul(source->frames[frame].combined, object.world);
}

void DGKFrame::UpdateUserMatrix()
{
	user = MatMul(MatMul(MatMul(MatMul(MatrixScale(scale.x, scale.y, scale.z), MatRotX(rotation.x)), MatRotY(rotation.y)), MatRotZ(rotation.z)),
	              MatrixTranslate(offset.x, offset.y, offset.z));
}

// ---------------------------------------------------------------------------
// animation
// ---------------------------------------------------------------------------
template <typename Key>
static int FindKey(const std::vector<Key>& keys, float time, float& t)
{
	// returns the key at or before time, t is the blend towards the next key
	if (keys.size() == 1 || time <= keys.front().time)
	{
		t = 0.0f;
		return 0;
	}
	if (time >= keys.back().time)
	{
		t = 0.0f;
		return (int)keys.size() - 1;
	}
	size_t lo = 0, hi = keys.size() - 1;
	while (hi - lo > 1)
	{
		size_t mid = (lo + hi) / 2;
		if (keys[mid].time <= time)
			lo = mid;
		else
			hi = mid;
	}
	float span = keys[hi].time - keys[lo].time;
	t = span > 0.0f ? (time - keys[lo].time) / span : 0.0f;
	return (int)lo;
}

static Matrix MatrixScaleValues(const Matrix& m, float s)
{
	float f[16];
	MatrixToD3D(m, f);
	for (float& v : f)
		v *= s;
	return MatrixFromD3D(f);
}

static Matrix AnimatedLocal(const DGKAnimation& anim, const Matrix& original, float time)
{
	if (!anim.matrixKeys.empty())
	{
		float t;
		int k = FindKey(anim.matrixKeys, time, t);
		const Matrix& a = anim.matrixKeys[k].value;
		if (t <= 0.0f || k + 1 >= (int)anim.matrixKeys.size())
			return a;
		const Matrix& b = anim.matrixKeys[k + 1].value;
		return MatrixAdd(MatrixScaleValues(a, 1.0f - t), MatrixScaleValues(b, t));
	}

	Matrix s = MatrixIdentity();
	if (!anim.scaleKeys.empty())
	{
		float t;
		int k = FindKey(anim.scaleKeys, time, t);
		Vector3 v = anim.scaleKeys[k].value;
		if (t > 0.0f && k + 1 < (int)anim.scaleKeys.size())
			v = Vector3Lerp(v, anim.scaleKeys[k + 1].value, t);
		s = MatrixScale(v.x, v.y, v.z);
	}

	Matrix r = original;
	r.m12 = r.m13 = r.m14 = 0.0f;
	if (!anim.rotationKeys.empty())
	{
		float t;
		int k = FindKey(anim.rotationKeys, time, t);
		Quaternion q = anim.rotationKeys[k].value;
		if (t > 0.0f && k + 1 < (int)anim.rotationKeys.size())
			q = QuaternionSlerp(q, anim.rotationKeys[k + 1].value, t);
		r = QuaternionToMatrix(q);
		if (!anim.scaleKeys.empty())
			r = MatMul(s, r);
	}

	Matrix p = MatrixTranslate(original.m12, original.m13, original.m14);
	if (!anim.positionKeys.empty())
	{
		float t;
		int k = FindKey(anim.positionKeys, time, t);
		Vector3 v = anim.positionKeys[k].value;
		if (t > 0.0f && k + 1 < (int)anim.positionKeys.size())
			v = Vector3Lerp(v, anim.positionKeys[k + 1].value, t);
		p = MatrixTranslate(v.x, v.y, v.z);
	}
	return MatMul(r, p);
}

static float PoseTime(const DGKObject& object)
{
	if (object.slerping)
		return object.slerpStart + (object.slerpEnd - object.slerpStart) * std::clamp(object.slerpTime, 0.0f, 1.0f);
	return object.frame;
}

void UpdateObjectPose(DGKObject& object)
{
	if (object.instanceOf != 0 && object.Source() != &object)
		return; // instances share their source's pose

	float time = PoseTime(object);
	for (size_t i = 0; i < object.frames.size() && !object.customBones; i++)
	{
		DGKFrame& frame = object.frames[i];
		bool animated = frame.animation >= 0 && frame.animation < (int)object.animations.size() && frame.limbFrame != -2.0f;
		if (animated)
		{
			const DGKAnimation& anim = object.animations[frame.animation];
			float t = frame.limbFrame >= 0.0f ? frame.limbFrame : time;
			Matrix local = AnimatedLocal(anim, frame.original, t);
			frame.transformed = anim.matrixKeys.empty() ? MatMul(frame.user, local) : MatMul(local, frame.user);
		}
		else
			frame.transformed = MatMul(frame.user, frame.original);
		frame.combined = frame.parent >= 0 ? MatMul(frame.transformed, object.frames[frame.parent].combined) : frame.transformed;
	}

	// skinning on the CPU: v = sum(w * base * offset * boneCombined)
	for (DGKFrame& frame : object.frames)
	{
		DGKMesh* mesh = frame.mesh.get();
		if (mesh == nullptr || mesh->bones.empty())
			continue;
		if (mesh->basePos.empty())
		{
			mesh->basePos = mesh->pos;
			mesh->baseNormal = mesh->normal;
		}
		std::vector<Vector3> pos(mesh->basePos.size(), { 0, 0, 0 });
		std::vector<Vector3> nrm(mesh->baseNormal.size(), { 0, 0, 0 });
		std::vector<float> total(mesh->basePos.size(), 0.0f);
		for (const DGKBone& bone : mesh->bones)
		{
			if (bone.frame < 0 || bone.frame >= (int)object.frames.size())
				continue;
			Matrix m = MatMul(bone.offset, object.frames[bone.frame].combined);
			for (size_t k = 0; k < bone.vertices.size() && k < bone.weights.size(); k++)
			{
				unsigned int v = bone.vertices[k];
				if (v >= pos.size())
					continue;
				float w = bone.weights[k];
				pos[v] = Vector3Add(pos[v], Vector3Scale(TransformCoord(mesh->basePos[v], m), w));
				if (v < nrm.size())
					nrm[v] = Vector3Add(nrm[v], Vector3Scale(TransformNormal(mesh->baseNormal[v], m), w));
				total[v] += w;
			}
		}
		for (size_t v = 0; v < pos.size(); v++)
		{
			if (total[v] <= 0.0f)
			{
				pos[v] = mesh->basePos[v];
				if (v < nrm.size())
					nrm[v] = mesh->baseNormal[v];
			}
			else if (v < nrm.size())
				nrm[v] = Vector3Normalize(nrm[v]);
		}
		mesh->pos = std::move(pos);
		mesh->normal = std::move(nrm);
		mesh->gpuDirty = true;
	}
	object.poseDirty = false;
}

void ResolveBonesAndAnimations(DGKObject& object)
{
	auto frameByName = [&](const std::string& name) {
		for (size_t i = 0; i < object.frames.size(); i++)
			if (object.frames[i].name == name)
				return (int)i;
		return -1;
	};
	for (DGKFrame& frame : object.frames)
		frame.animation = -1;
	float length = 0.0f;
	for (size_t a = 0; a < object.animations.size(); a++)
	{
		DGKAnimation& anim = object.animations[a];
		if (anim.frame < 0)
			anim.frame = frameByName(anim.frameName);
		if (anim.frame >= 0)
			object.frames[anim.frame].animation = (int)a;
		for (auto& k : anim.positionKeys) length = std::max(length, k.time);
		for (auto& k : anim.rotationKeys) length = std::max(length, k.time);
		for (auto& k : anim.scaleKeys) length = std::max(length, k.time);
		for (auto& k : anim.matrixKeys) length = std::max(length, k.time);
	}
	object.animationLength = length;
	object.totalFrames = length;
	object.frameEnd = length;
	for (DGKFrame& frame : object.frames)
		if (frame.mesh)
			for (DGKBone& bone : frame.mesh->bones)
				if (bone.frame < 0)
					bone.frame = frameByName(bone.name);
	object.poseDirty = true;
}

void UpdateAnimationCycle()
{
	for (auto& [id, ptr] : objectRef)
	{
		DGKObject& object = *ptr;
		if (object.playing)
		{
			object.frame += object.speed;
			if (object.frame >= object.frameEnd)
			{
				if (!object.looping)
				{
					object.frame = object.frameEnd;
					object.playing = false;
				}
				else
					object.frame = object.loopStart;
			}
			if (object.speed < 0.0f && object.frame < object.loopStart)
			{
				if (!object.looping)
					object.playing = false;
				else
					object.frame = object.frameEnd;
			}
			object.poseDirty = true;
		}
		else if (object.slerping)
		{
			object.slerpTime += object.interpolation;
			if (object.slerpTime >= 1.0f)
			{
				object.slerping = false;
				object.frame = object.slerpEnd;
			}
			object.poseDirty = true;
		}
	}
}

// ---------------------------------------------------------------------------
// bounds
// ---------------------------------------------------------------------------
void CalculateObjectBounds(DGKObject& object)
{
	bool any = false;
	Vector3 mn = { 0, 0, 0 }, mx = { 0, 0, 0 };
	std::vector<Vector3> points;
	for (const DGKFrame& frame : object.frames)
	{
		if (!frame.mesh || frame.mesh->pos.empty())
			continue;
		bool skinned = !frame.mesh->bones.empty();
		for (const Vector3& p : frame.mesh->pos)
		{
			Vector3 q = skinned ? p : TransformCoord(p, frame.combined);
			points.push_back(q);
			if (!any)
				mn = mx = q, any = true;
			mn = Vector3Min(mn, q);
			mx = Vector3Max(mx, q);
		}
	}
	object.boundMin = mn;
	object.boundMax = mx;
	object.center = Vector3Scale(Vector3Add(mn, mx), 0.5f);
	float r2 = 0.0f;
	for (const Vector3& p : points)
		r2 = std::max(r2, Vector3DistanceSqr(p, object.center));
	object.radius = std::sqrt(r2);
}

// ---------------------------------------------------------------------------
// creation
// ---------------------------------------------------------------------------
static DGKObject* MakeFromMesh(int iID, DGKMeshPtr mesh)
{
	DGKObject* object = CreateObjectSlot(iID, "make");
	if (object == nullptr)
		return nullptr;
	object->frames[0].mesh = std::move(mesh);
	FinishNewObject(*object, 0.0f);
	return object;
}

void dbMakeObjectBox(int iID, float fWidth, float fHeight, float fDepth) { MakeFromMesh(iID, MakeMeshBox(fWidth, fHeight, fDepth)); }
void dbMakeObjectCube(int iID, float iSize) { MakeFromMesh(iID, MakeMeshBox(iSize, iSize, iSize)); }
void dbMakeObjectSphere(int iID, float fRadius) { MakeFromMesh(iID, MakeMeshSphere(fRadius / 2.0f, 12, 12)); }
void dbMakeObjectSphere(int iID, float fRadius, int iRings, int iSegments) { MakeFromMesh(iID, MakeMeshSphere(fRadius / 2.0f, iRings, iSegments)); }
void dbMakeObjectCylinder(int iID, float fSize) { MakeFromMesh(iID, MakeMeshCylinder(fSize)); }
void dbMakeObjectCone(int iID, float fSize) { MakeFromMesh(iID, MakeMeshCone(fSize)); }

void dbMakeObjectPlain(int iID, float fWidth, float fHeight)
{
	MakeFromMesh(iID, MakeMeshPlain(fWidth, fHeight, false));
}

void dbMakeObjectPlane(int iID, float fWidth, float fHeight)
{
	MakeFromMesh(iID, MakeMeshPlain(fWidth, fHeight, false));
}

void dbMakeObjectTriangle(int iID, float x1, float y1, float z1, float x2, float y2, float z2, float x3, float y3, float z3)
{
	MakeFromMesh(iID, MakeMeshTriangle({ x1, y1, z1 }, { x2, y2, z2 }, { x3, y3, z3 }));
}

void dbMakeObject(int iID, int iMeshID, int iTextureID)
{
	auto it = meshRef.find(iMeshID);
	if (it == meshRef.end())
	{
		std::cerr << "DarkGameKit: dbMakeObject: mesh " << iMeshID << " does not exist\n";
		return;
	}
	DGKObject* object = MakeFromMesh(iID, CloneMesh(*it->second));
	if (object && iTextureID > 0)
		dbTextureObject(iID, iTextureID);
}

void dbMakeEmitter(int iID, int iSize)
{
	MakeFromMesh(iID, MakeMeshPlain((float)iSize, (float)iSize, false));
}

static bool LoadInto(const char* szFilename, DGKObject& object)
{
	std::string file = szFilename ? szFilename : "";
	std::replace(file.begin(), file.end(), '\\', '/');
	if (!LoadModelFile(file, object))
	{
		std::cerr << "DarkGameKit: could not load object '" << (szFilename ? szFilename : "") << "'\n";
		return false;
	}
	object.fileName = file;
	return true;
}

// DBPro's LoadInternalTextures: how the materials of a loaded model treat its textures.
// 0 (the default) and 1 show textures at full brightness (white diffuse), 2 and 3 keep the
// materials, 4 blends texture and material, 5 keeps the multi-material settings.
static void ApplyLoadMode(DGKObject& object, int mode)
{
	for (DGKFrame& frame : object.frames)
	{
		DGKMesh* mesh = frame.mesh.get();
		if (mesh == nullptr)
			continue;
		if (!mesh->subsets.empty())
		{
			for (DGKSubset& subset : mesh->subsets)
			{
				if (subset.texture.HasTexture() && mode == 0)
					subset.material.diffuse = { 1, 1, 1, 1 };
				if (mode != 2 && mode != 3 && mode != 5)
					subset.material.ambient = subset.material.diffuse;
			}
			if (mode == 5)
				mesh->usesMaterial = true;
			continue;
		}
		bool anyStage = false;
		for (int s = 0; s < DGK_MAX_STAGES; s++)
		{
			DGKTextureStage& stage = mesh->stages[s];
			if (stage.name.empty() && !stage.HasTexture())
				continue;
			anyStage = true;
			if (!stage.HasTexture())
				continue;
			if (mode == 4)
			{
				if (s == 0)
					stage.blend = STAGE_MODULATE;
			}
			else
			{
				if (mode != 2 && mode != 3)
				{
					stage.blend = STAGE_MODULATE;
					mesh->material.diffuse = { 1, 1, 1, 1 };
				}
			}
		}
		if (anyStage && mode != 2 && mode != 3 && mode != 4)
			mesh->material.ambient = mesh->material.diffuse;
	}
}

void dbLoadObject(const char* szFilename, int iID, int iDBProMode, int iDivideTextureSize)
{
	(void)iDivideTextureSize;
	DGKObject* object = CreateObjectSlot(iID, "load");
	if (object == nullptr)
		return;
	if (!LoadInto(szFilename, *object))
	{
		DeleteObjectSlot(iID);
		return;
	}
	ApplyLoadMode(*object, iDBProMode);
	FinishNewObject(*object, 0.0f);
}

void dbLoadObject(const char* szFilename, int iID) { dbLoadObject(szFilename, iID, 0, 0); }
void dbLoadObject(const char* szFilename, int iID, int iDBProMode) { dbLoadObject(szFilename, iID, iDBProMode, 0); }

static void CopyObject(DGKObject& dest, const DGKObject& source)
{
	int id = dest.id;
	dest.frames = source.frames;
	for (DGKFrame& frame : dest.frames)
		if (frame.mesh)
			frame.mesh = CloneMesh(*frame.mesh);
	dest.animations = source.animations;
	dest.animationLength = source.animationLength;
	dest.totalFrames = source.totalFrames;
	dest.frameEnd = source.frameEnd;
	dest.fileName = source.fileName;
	dest.scale = source.scale;
	dest.id = id;
}

void dbCloneObject(int iDestinationID, int iSourceID)
{
	DGKObject* source = ObjectOrError(iSourceID);
	if (source == nullptr || iDestinationID == iSourceID)
		return;
	const DGKObject* real = source->Source();
	DGKObject* dest = CreateObjectSlot(iDestinationID, "clone");
	if (dest == nullptr)
		return;
	CopyObject(*dest, *real);
	FinishNewObject(*dest, 0.0f);
}

void dbInstanceObject(int iDestinationID, int iSourceID)
{
	DGKObject* source = ObjectOrError(iSourceID);
	if (source == nullptr || iDestinationID == iSourceID)
		return;
	int realSource = source->Source()->id;
	DGKObject* dest = CreateObjectSlot(iDestinationID, "instance");
	if (dest == nullptr)
		return;
	dest->instanceOf = realSource;
	const DGKObject* real = dest->Source();
	dest->boundMin = real->boundMin;
	dest->boundMax = real->boundMax;
	dest->center = real->center;
	dest->radius = real->radius;
	RegenerateLookVectors(*dest);
	CalculateObjectWorld(*dest);
}

void dbDeleteObject(int iID) { DeleteObjectSlot(iID); }

void dbDeleteObjects(int iFrom, int iTo)
{
	for (int id = iFrom; id <= iTo; id++)
		DeleteObjectSlot(id);
}

int dbObjectExist(int iID) { return FindObject(iID) != nullptr ? 1 : 0; }

// ---------------------------------------------------------------------------
// meshes
// ---------------------------------------------------------------------------
static DGKMeshPtr MergeObjectMeshes(const DGKObject& object, bool applyFrames)
{
	auto merged = std::make_shared<DGKMesh>();
	bool first = true;
	for (const DGKFrame& frame : object.frames)
	{
		if (!frame.mesh)
			continue;
		const DGKMesh& mesh = *frame.mesh;
		if (first)
		{
			merged->material = mesh.material;
			merged->usesMaterial = mesh.usesMaterial;
			merged->stages = mesh.stages;
			first = false;
		}
		unsigned int base = (unsigned int)merged->pos.size();
		bool skinned = !mesh.bones.empty();
		for (size_t i = 0; i < mesh.pos.size(); i++)
		{
			merged->pos.push_back(applyFrames && !skinned ? TransformCoord(mesh.pos[i], frame.combined) : mesh.pos[i]);
			Vector3 n = i < mesh.normal.size() ? mesh.normal[i] : Vector3{ 0, 1, 0 };
			merged->normal.push_back(applyFrames && !skinned ? Vector3Normalize(TransformNormal(n, frame.combined)) : n);
			merged->uv.push_back(i < mesh.uv.size() ? mesh.uv[i] : Vector2{ 0, 0 });
			merged->uv2.push_back(i < mesh.uv2.size() ? mesh.uv2[i] : Vector2{ 0, 0 });
			merged->color.push_back(mesh.hasColor && i < mesh.color.size() ? mesh.color[i] : WHITE);
		}
		merged->hasColor = merged->hasColor || mesh.hasColor;
		merged->hasUV2 = merged->hasUV2 || mesh.hasUV2;
		for (unsigned int index : mesh.indices)
			merged->indices.push_back(base + index);
	}
	merged->CalculateBounds();
	return merged;
}

void dbLoadMesh(const char* pFilename, int iID)
{
	DGKObject temp;
	temp.frames.push_back(DGKFrame());
	if (!LoadInto(pFilename, temp))
		return;
	ResolveBonesAndAnimations(temp);
	UpdateObjectPose(temp);
	for (DGKFrame& frame : temp.frames)
		if (frame.mesh)
			frame.mesh->bones.clear();
	meshRef[iID] = MergeObjectMeshes(temp, true);
}

void dbDeleteMesh(int iID) { EndDraw(); meshRef.erase(iID); }
int dbMeshExist(int iID) { return meshRef.count(iID) ? 1 : 0; }

void dbMakeMeshFromObject(int iID, int iObjectID)
{
	DGKObject* object = ObjectOrError(iObjectID);
	if (object)
		meshRef[iID] = MergeObjectMeshes(*object->Source(), true);
}

void dbMakeMeshFromLimb(int iID, int iObjectID, int iLimbID)
{
	DGKObject* object = ObjectOrError(iObjectID);
	if (!object)
		return;
	const DGKObject* source = object->Source();
	if (iLimbID < 0 || iLimbID >= (int)source->frames.size() || !source->frames[iLimbID].mesh)
		return;
	meshRef[iID] = CloneMesh(*source->frames[iLimbID].mesh);
}

void dbMakeObjectFromLimb(int iID, int iSrcObj, int iLimbID)
{
	DGKObject* object = ObjectOrError(iSrcObj);
	if (!object)
		return;
	const DGKObject* source = object->Source();
	if (iLimbID < 0 || iLimbID >= (int)source->frames.size() || !source->frames[iLimbID].mesh)
		return;
	MakeFromMesh(iID, CloneMesh(*source->frames[iLimbID].mesh));
}

void dbMakeObjectFromLimb(int iID, int iSrcObj, int iLimbID, int iCopyAllFrames)
{
	(void)iCopyAllFrames;
	dbMakeObjectFromLimb(iID, iSrcObj, iLimbID);
}

void dbSaveMesh(const char* pFilename, int iMeshID)
{
	auto it = meshRef.find(iMeshID);
	if (it == meshRef.end())
		return;
	DGKObject temp;
	DGKFrame root;
	root.name = "root";
	root.mesh = it->second;
	temp.frames.push_back(root);
	SaveDBOFile(pFilename ? pFilename : "", temp);
}

void dbSaveObject(const char* szFilename, int iID)
{
	if (DGKObject* object = ObjectOrError(iID))
		SaveDBOFile(szFilename ? szFilename : "", *object->Source());
}

void dbAppendObject(const char* pString, int iID, int iFrame)
{
	// adds the animation of another model file, starting at iFrame
	DGKObject* object = ObjectOrError(iID);
	if (object == nullptr)
		return;
	DGKObject temp;
	temp.frames.push_back(DGKFrame());
	if (!LoadInto(pString, temp))
		return;
	for (DGKAnimation anim : temp.animations)
	{
		for (auto& k : anim.positionKeys) k.time += (float)iFrame;
		for (auto& k : anim.rotationKeys) k.time += (float)iFrame;
		for (auto& k : anim.scaleKeys) k.time += (float)iFrame;
		for (auto& k : anim.matrixKeys) k.time += (float)iFrame;
		anim.frame = -1;
		bool merged = false;
		for (DGKAnimation& existing : object->animations)
			if (existing.frameName == anim.frameName)
			{
				existing.positionKeys.insert(existing.positionKeys.end(), anim.positionKeys.begin(), anim.positionKeys.end());
				existing.rotationKeys.insert(existing.rotationKeys.end(), anim.rotationKeys.begin(), anim.rotationKeys.end());
				existing.scaleKeys.insert(existing.scaleKeys.end(), anim.scaleKeys.begin(), anim.scaleKeys.end());
				existing.matrixKeys.insert(existing.matrixKeys.end(), anim.matrixKeys.begin(), anim.matrixKeys.end());
				merged = true;
				break;
			}
		if (!merged)
			object->animations.push_back(anim);
	}
	ResolveBonesAndAnimations(*object);
}

void dbAppendObjectAnimation(int iID, const char* pFilename)
{
	DGKObject* object = ObjectOrError(iID);
	if (object)
		dbAppendObject(pFilename, iID, (int)object->animationLength + 1);
}

// ---------------------------------------------------------------------------
// position and rotation
// ---------------------------------------------------------------------------
static void Moved(DGKObject& object)
{
	CalculateObjectWorld(object);
}

void dbPositionObject(int iID, float fX, float fY, float fZ)
{
	if (DGKObject* o = ObjectOrError(iID))
	{
		o->lastPosition = o->position;
		o->position = { fX, fY, fZ };
		Moved(*o);
	}
}

void dbScaleObject(int iID, float fX, float fY, float fZ)
{
	if (DGKObject* o = ObjectOrError(iID))
	{
		o->scale = { fX / 100.0f, fY / 100.0f, fZ / 100.0f };
		Moved(*o);
	}
}

void dbRotateObject(int iID, float fX, float fY, float fZ)
{
	if (DGKObject* o = ObjectOrError(iID))
	{
		CheckRotationConversion(*o, false);
		o->rotation = { fX, fY, fZ };
		RegenerateLookVectors(*o);
		Moved(*o);
	}
}

static void RotateAxis(int iID, int axis, float value)
{
	if (DGKObject* o = ObjectOrError(iID))
	{
		CheckRotationConversion(*o, false);
		if (axis == 0) o->rotation.x = value;
		else if (axis == 1) o->rotation.y = value;
		else o->rotation.z = value;
		RegenerateLookVectors(*o);
		Moved(*o);
	}
}
void dbXRotateObject(int iID, float fX) { RotateAxis(iID, 0, fX); }
void dbYRotateObject(int iID, float fY) { RotateAxis(iID, 1, fY); }
void dbZRotateObject(int iID, float fZ) { RotateAxis(iID, 2, fZ); }

void dbPointObject(int iID, float fX, float fY, float fZ)
{
	if (DGKObject* o = ObjectOrError(iID))
	{
		CheckRotationConversion(*o, false);
		AngleFromPoint(o->position, { fX, fY, fZ }, o->rotation);
		RegenerateLookVectors(*o);
		Moved(*o);
	}
}

static void MoveAlong(int iID, Vector3 DGKObject::*axis, float step)
{
	if (DGKObject* o = ObjectOrError(iID))
	{
		o->lastPosition = o->position;
		o->position = Vector3Add(o->position, Vector3Scale(o->*axis, step));
		Moved(*o);
	}
}
void dbMoveObject(int iID, float fStep) { MoveAlong(iID, &DGKObject::look, fStep); }
void dbMoveObjectUp(int iID, float fStep) { MoveAlong(iID, &DGKObject::up, fStep); }
void dbMoveObjectDown(int iID, float fStep) { MoveAlong(iID, &DGKObject::up, -fStep); }
void dbMoveObjectLeft(int iID, float fStep) { MoveAlong(iID, &DGKObject::right, -fStep); }
void dbMoveObjectRight(int iID, float fStep) { MoveAlong(iID, &DGKObject::right, fStep); }

static void FreeFlightTurn(int iID, const Matrix& rotation)
{
	if (DGKObject* o = ObjectOrError(iID))
	{
		CheckRotationConversion(*o, true);
		o->freeFlightRotation = MatMul(rotation, o->freeFlightRotation);
		AnglesFromMatrix(o->freeFlightRotation, o->rotation);
		RegenerateLookVectors(*o);
		Moved(*o);
	}
}
void dbTurnObjectLeft(int iID, float fAngle) { FreeFlightTurn(iID, MatRotY(-fAngle)); }
void dbTurnObjectRight(int iID, float fAngle) { FreeFlightTurn(iID, MatRotY(fAngle)); }
void dbPitchObjectUp(int iID, float fAngle) { FreeFlightTurn(iID, MatRotX(-fAngle)); }
void dbPitchObjectDown(int iID, float fAngle) { FreeFlightTurn(iID, MatRotX(fAngle)); }
void dbRollObjectLeft(int iID, float fAngle) { FreeFlightTurn(iID, MatRotZ(fAngle)); }
void dbRollObjectRight(int iID, float fAngle) { FreeFlightTurn(iID, MatRotZ(-fAngle)); }

static void SetRotationOrder(int iID, int order)
{
	if (DGKObject* o = ObjectOrError(iID))
	{
		o->rotationOrder = order;
		RegenerateLookVectors(*o);
		Moved(*o);
	}
}
void dbSetObjectRotationXYZ(int iID) { SetRotationOrder(iID, 0); }
void dbSetObjectRotationZYX(int iID) { SetRotationOrder(iID, 1); }
void dbSetObjectRotationZXY(int iID) { SetRotationOrder(iID, 2); }

void dbFixObjectPivot(int iID)
{
	DGKObject* o = ObjectOrError(iID);
	if (o == nullptr)
		return;
	// the current rotation becomes part of the model
	Matrix rot = ObjectRotation(*o);
	o->pivot = o->applyPivot ? MatMul(o->pivot, rot) : rot;
	o->applyPivot = true;
	o->rotation = { 0, 0, 0 };
	o->freeFlight = false;
	o->freeFlightRotation = MatrixIdentity();
	RegenerateLookVectors(*o);
	Moved(*o);
}

void dbResetObjectPivot(int iID)
{
	if (DGKObject* o = ObjectOrError(iID))
	{
		o->applyPivot = false;
		o->pivot = MatrixIdentity();
		Moved(*o);
	}
}

void dbSetObjectToObjectOrientation(int iID, int iWhichID)
{
	DGKObject* o = ObjectOrError(iID);
	DGKObject* other = ObjectOrError(iWhichID);
	if (!o || !other)
		return;
	o->rotation = other->rotation;
	o->freeFlight = other->freeFlight;
	o->freeFlightRotation = other->freeFlightRotation;
	o->rotationOrder = other->rotationOrder;
	RegenerateLookVectors(*o);
	Moved(*o);
}

void dbSetObjectToObjectOrientation(int iID, int iWhichID, int iWhichLimbID)
{
	DGKObject* o = ObjectOrError(iID);
	DGKObject* other = ObjectOrError(iWhichID);
	if (!o || !other)
		return;
	Matrix world = FrameWorld(*other, iWhichLimbID);
	world.m12 = world.m13 = world.m14 = 0.0f;
	// remove the scale so only the orientation is copied
	Vector3 x = Vector3Normalize({ world.m0, world.m1, world.m2 });
	Vector3 y = Vector3Normalize({ world.m4, world.m5, world.m6 });
	Vector3 z = Vector3Normalize({ world.m8, world.m9, world.m10 });
	float f[16] = { x.x, x.y, x.z, 0, y.x, y.y, y.z, 0, z.x, z.y, z.z, 0, 0, 0, 0, 1 };
	o->freeFlight = true;
	o->freeFlightRotation = MatrixFromD3D(f);
	AnglesFromMatrix(o->freeFlightRotation, o->rotation);
	RegenerateLookVectors(*o);
	Moved(*o);
}

void dbSetObjectToCameraOrientation(int iID)
{
	DGKObject* o = ObjectOrError(iID);
	if (!o)
		return;
	DGKCamera& camera = CurrentCamera();
	o->rotation = camera.angle;
	o->rotationOrder = camera.rotateXYZ ? 0 : 1;
	o->freeFlight = camera.freeFlight;
	o->freeFlightRotation = MatrixInvert(camera.freeFlightRotation);
	RegenerateLookVectors(*o);
	Moved(*o);
}

void dbGlueObjectToLimb(int iSource, int iTarget, int iLimb, int iMode)
{
	DGKObject* o = ObjectOrError(iSource);
	if (!o || !ObjectOrError(iTarget) || iSource == iTarget)
		return;
	o->gluedTo = iTarget;
	o->gluedLimb = iLimb;
	o->glueMode = iMode;
	Moved(*o);
}
void dbGlueObjectToLimb(int iSource, int iTarget, int iLimb) { dbGlueObjectToLimb(iSource, iTarget, iLimb, 0); }

void dbUnGlueObject(int iID)
{
	if (DGKObject* o = ObjectOrError(iID))
	{
		o->gluedTo = 0;
		Moved(*o);
	}
}

void dbLockObjectOn(int iID) { if (DGKObject* o = ObjectOrError(iID)) o->locked = true; }
void dbLockObjectOff(int iID) { if (DGKObject* o = ObjectOrError(iID)) o->locked = false; }

// ---------------------------------------------------------------------------
// expressions
// ---------------------------------------------------------------------------
float dbObjectPositionX(int iID) { DGKObject* o = ObjectOrError(iID); return o ? o->position.x : 0.0f; }
float dbObjectPositionY(int iID) { DGKObject* o = ObjectOrError(iID); return o ? o->position.y : 0.0f; }
float dbObjectPositionZ(int iID) { DGKObject* o = ObjectOrError(iID); return o ? o->position.z : 0.0f; }
float dbObjectAngleX(int iID) { DGKObject* o = ObjectOrError(iID); return o ? o->rotation.x : 0.0f; }
float dbObjectAngleY(int iID) { DGKObject* o = ObjectOrError(iID); return o ? o->rotation.y : 0.0f; }
float dbObjectAngleZ(int iID) { DGKObject* o = ObjectOrError(iID); return o ? o->rotation.z : 0.0f; }
float dbObjectScaleX(int iID) { DGKObject* o = ObjectOrError(iID); return o ? o->scale.x * 100.0f : 0.0f; }
float dbObjectScaleY(int iID) { DGKObject* o = ObjectOrError(iID); return o ? o->scale.y * 100.0f : 0.0f; }
float dbObjectScaleZ(int iID) { DGKObject* o = ObjectOrError(iID); return o ? o->scale.z * 100.0f : 0.0f; }

float dbObjectSize(int iID, int iUseScaling)
{
	DGKObject* o = ObjectOrError(iID);
	if (!o)
		return 0.0f;
	const DGKObject* s = o->Source();
	float value = s->collisionRadius > 0.0f ? s->collisionRadius : s->radius;
	if (value == 0.0f)
	{
		Vector3 d = Vector3Subtract(s->boundMax, s->boundMin);
		value = std::max(std::fabs(d.x), std::max(std::fabs(d.y), std::fabs(d.z)));
	}
	if (iUseScaling == 1)
		value *= (o->scale.x + o->scale.y + o->scale.z) / 3.0f;
	return value;
}
float dbObjectSize(int iID) { return dbObjectSize(iID, 0); }

static float AxisSize(int iID, int iUseScaling, int axis)
{
	DGKObject* o = ObjectOrError(iID);
	if (!o)
		return 0.0f;
	const DGKObject* s = o->Source();
	float mn = axis == 0 ? s->boundMin.x : axis == 1 ? s->boundMin.y : s->boundMin.z;
	float mx = axis == 0 ? s->boundMax.x : axis == 1 ? s->boundMax.y : s->boundMax.z;
	float value = mx - mn;
	if (iUseScaling == 1)
		value *= axis == 0 ? o->scale.x : axis == 1 ? o->scale.y : o->scale.z;
	return value;
}
float dbObjectSizeX(int iID, int iUseScaling) { return AxisSize(iID, iUseScaling, 0); }
float dbObjectSizeY(int iID, int iUseScaling) { return AxisSize(iID, iUseScaling, 1); }
float dbObjectSizeZ(int iID, int iUseScaling) { return AxisSize(iID, iUseScaling, 2); }
float dbObjectSizeX(int iID) { return AxisSize(iID, 0, 0); }
float dbObjectSizeY(int iID) { return AxisSize(iID, 0, 1); }
float dbObjectSizeZ(int iID) { return AxisSize(iID, 0, 2); }

int dbObjectVisible(int iID) { DGKObject* o = ObjectOrError(iID); return o && o->visible ? 1 : 0; }

int dbObjectScreenX(int iID)
{
	DGKObject* o = ObjectOrError(iID);
	float sx = 0, sy = 0;
	if (o)
		ProjectToScreen(CurrentCamera(), o->position, sx, sy);
	return (int)sx;
}

int dbObjectScreenY(int iID)
{
	DGKObject* o = ObjectOrError(iID);
	float sx = 0, sy = 0;
	if (o)
		ProjectToScreen(CurrentCamera(), o->position, sx, sy);
	return (int)sy;
}

int dbObjectInScreen(int iID)
{
	DGKObject* o = ObjectOrError(iID);
	if (!o)
		return 0;
	float sx, sy;
	if (!ProjectToScreen(CurrentCamera(), o->position, sx, sy))
		return 0;
	int vx, vy, vw, vh;
	CameraViewport(CurrentCamera(), vx, vy, vw, vh);
	return sx >= vx && sx < vx + vw && sy >= vy && sy < vy + vh ? 1 : 0;
}

// ---------------------------------------------------------------------------
// animation commands
// ---------------------------------------------------------------------------
void dbPlayObject(int iID)
{
	if (DGKObject* o = ObjectOrError(iID))
	{
		o->playing = true;
		o->looping = false;
		o->frame = 0.0f;
		o->poseDirty = true;
	}
}

void dbPlayObject(int iID, int iStart)
{
	if (DGKObject* o = ObjectOrError(iID))
	{
		o->playing = true;
		o->looping = false;
		o->frame = (float)iStart;
		if (o->frame > o->frameEnd)
			o->frameEnd = o->totalFrames;
		o->poseDirty = true;
	}
}

void dbPlayObject(int iID, int iStart, int iEnd)
{
	if (DGKObject* o = ObjectOrError(iID))
	{
		o->playing = true;
		o->looping = false;
		o->frame = (float)iStart;
		o->frameEnd = (float)iEnd;
		o->poseDirty = true;
	}
}

void dbLoopObject(int iID)
{
	if (DGKObject* o = ObjectOrError(iID))
	{
		o->playing = true;
		o->looping = true;
		o->frame = 0.0f;
		o->poseDirty = true;
	}
}

void dbLoopObject(int iID, int iStart)
{
	if (DGKObject* o = ObjectOrError(iID))
	{
		o->playing = true;
		o->looping = true;
		o->loopStart = (float)iStart;
		if (o->frame < o->loopStart)
			o->frame = o->loopStart;
		o->poseDirty = true;
	}
}

void dbLoopObject(int iID, int iStart, int iEnd)
{
	if (DGKObject* o = ObjectOrError(iID))
	{
		o->playing = true;
		o->looping = true;
		o->loopStart = (float)iStart;
		o->frameEnd = (float)iEnd;
		if (o->frame < o->loopStart)
			o->frame = o->loopStart;
		if (o->frame > o->frameEnd)
			o->frame = o->loopStart;
		o->poseDirty = true;
	}
}

void dbStopObject(int iID)
{
	if (DGKObject* o = ObjectOrError(iID))
	{
		o->playing = false;
		o->looping = false;
	}
}

void dbSetObjectFrame(int iID, float fFrame, int iRecalculateBounds)
{
	DGKObject* o = ObjectOrError(iID);
	if (!o)
		return;
	if (o->interpolation >= 1.0f || o->playing)
		o->frame = fFrame;
	else
	{
		o->slerping = true;
		o->slerpStart = o->frame;
		o->slerpEnd = fFrame;
		o->slerpTime = 0.0f;
	}
	o->poseDirty = true;
	if (iRecalculateBounds != 0)
	{
		UpdateObjectPose(*o);
		CalculateObjectBounds(*o);
	}
}
void dbSetObjectFrame(int iID, int iFrame) { dbSetObjectFrame(iID, (float)iFrame, 0); }

void dbSetObjectFrame(int iID, int iLimbID, float fFrame, int iEnableOverride)
{
	DGKObject* o = ObjectOrError(iID);
	if (!o || iLimbID < 0 || iLimbID >= (int)o->frames.size())
		return;
	DGKFrame& frame = o->frames[iLimbID];
	frame.limbFrame = iEnableOverride == 1 ? fFrame : iEnableOverride == 2 ? -2.0f : -1.0f;
	o->poseDirty = true;
}

void dbSetObjectSpeed(int iID, int iSpeed) { if (DGKObject* o = ObjectOrError(iID)) o->speed = (float)iSpeed / 100.0f; }

void dbSetObjectInterpolation(int iID, int iJump)
{
	if (DGKObject* o = ObjectOrError(iID))
	{
		o->interpolation = (float)iJump / 100.0f;
		if (iJump == 100)
			o->slerping = false;
	}
}

int dbTotalObjectFrames(int iID) { DGKObject* o = ObjectOrError(iID); return o ? (int)o->Source()->totalFrames : 0; }
float dbObjectFrame(int iID) { DGKObject* o = ObjectOrError(iID); return o ? o->frame : 0.0f; }
float dbObjectFrame(int iID, int iLimbID)
{
	DGKObject* o = ObjectOrError(iID);
	if (!o || iLimbID < 0 || iLimbID >= (int)o->frames.size())
		return 0.0f;
	return o->frames[iLimbID].limbFrame >= 0.0f ? o->frames[iLimbID].limbFrame : o->frame;
}
float dbObjectSpeed(int iID) { DGKObject* o = ObjectOrError(iID); return o ? o->speed * 100.0f : 0.0f; }
float dbObjectInterpolation(int iID) { DGKObject* o = ObjectOrError(iID); return o ? o->interpolation * 100.0f : 0.0f; }
int dbObjectPlaying(int iID) { DGKObject* o = ObjectOrError(iID); return o && o->playing ? 1 : 0; }
int dbObjectLooping(int iID) { DGKObject* o = ObjectOrError(iID); return o && o->looping ? 1 : 0; }

// keyframe editing: stores the current frame matrices as matrix keys
void dbSetObjectKeyFrame(int iID, int iFrame)
{
	DGKObject* o = ObjectOrError(iID);
	if (!o)
		return;
	UpdateObjectPose(*o);
	for (size_t i = 0; i < o->frames.size(); i++)
	{
		DGKFrame& frame = o->frames[i];
		if (frame.animation < 0)
		{
			DGKAnimation anim;
			anim.frameName = frame.name;
			anim.frame = (int)i;
			o->animations.push_back(anim);
			frame.animation = (int)o->animations.size() - 1;
		}
		DGKAnimation& anim = o->animations[frame.animation];
		auto& keys = anim.matrixKeys;
		keys.erase(std::remove_if(keys.begin(), keys.end(), [&](const DGKMatrixKey& k) { return k.time == (float)iFrame; }), keys.end());
		keys.push_back({ (float)iFrame, MatMul(frame.user, frame.original) });
		std::sort(keys.begin(), keys.end(), [](const DGKMatrixKey& a, const DGKMatrixKey& b) { return a.time < b.time; });
		frame.user = MatrixIdentity();
		frame.offset = { 0, 0, 0 };
		frame.rotation = { 0, 0, 0 };
		frame.scale = { 1, 1, 1 };
	}
	ResolveBonesAndAnimations(*o);
}

void dbClearObjectKeyFrame(int iID, int iFrame)
{
	DGKObject* o = ObjectOrError(iID);
	if (!o)
		return;
	for (DGKAnimation& anim : o->animations)
	{
		auto& keys = anim.matrixKeys;
		keys.erase(std::remove_if(keys.begin(), keys.end(), [&](const DGKMatrixKey& k) { return k.time == (float)iFrame; }), keys.end());
	}
	ResolveBonesAndAnimations(*o);
}

void dbClearAllObjectKeyFrames(int iID)
{
	DGKObject* o = ObjectOrError(iID);
	if (!o)
		return;
	o->animations.clear();
	ResolveBonesAndAnimations(*o);
}

void dbSaveObjectAnimation(int iID, const char* pFilename)
{
	(void)iID; (void)pFilename;
	DGK_NOT_IMPLEMENTED();
}

// ---------------------------------------------------------------------------
// model files
// ---------------------------------------------------------------------------
static std::string Extension(const std::string& file)
{
	std::string ext = std::filesystem::path(file).extension().string();
	for (char& c : ext)
		c = (char)std::tolower((unsigned char)c);
	return ext;
}

// raylib's loaders (OBJ, glTF, IQM, M3D) are right-handed: z is mirrored and the winding flipped
static bool LoadRaylibModel(const std::string& fileName, DGKObject& object)
{
	Model model = LoadModel(fileName.c_str());
	if (model.meshCount == 0)
	{
		UnloadModel(model);
		return false;
	}
	std::string dir = std::filesystem::path(fileName).parent_path().string();
	for (int m = 0; m < model.meshCount; m++)
	{
		const Mesh& src = model.meshes[m];
		auto mesh = std::make_shared<DGKMesh>();
		for (int v = 0; v < src.vertexCount; v++)
		{
			mesh->pos.push_back({ src.vertices[v * 3], src.vertices[v * 3 + 1], -src.vertices[v * 3 + 2] });
			if (src.normals)
				mesh->normal.push_back({ src.normals[v * 3], src.normals[v * 3 + 1], -src.normals[v * 3 + 2] });
			mesh->uv.push_back(src.texcoords ? Vector2{ src.texcoords[v * 2], src.texcoords[v * 2 + 1] } : Vector2{ 0, 0 });
			if (src.colors)
				mesh->color.push_back({ src.colors[v * 4], src.colors[v * 4 + 1], src.colors[v * 4 + 2], src.colors[v * 4 + 3] });
		}
		mesh->hasColor = src.colors != nullptr;
		if (src.texcoords2)
		{
			mesh->hasUV2 = true;
			for (int v = 0; v < src.vertexCount; v++)
				mesh->uv2.push_back({ src.texcoords2[v * 2], src.texcoords2[v * 2 + 1] });
		}
		int triangles = src.triangleCount;
		for (int t = 0; t < triangles; t++)
		{
			unsigned int a, b, c;
			if (src.indices)
				a = src.indices[t * 3], b = src.indices[t * 3 + 1], c = src.indices[t * 3 + 2];
			else
				a = t * 3, b = t * 3 + 1, c = t * 3 + 2;
			mesh->indices.insert(mesh->indices.end(), { a, c, b });
		}
		if (mesh->normal.size() != mesh->pos.size())
			mesh->GenerateNormals();
		int materialIndex = model.meshMaterial ? model.meshMaterial[m] : 0;
		if (materialIndex >= 0 && materialIndex < model.materialCount)
		{
			const Material& material = model.materials[materialIndex];
			Color diffuse = material.maps[MATERIAL_MAP_DIFFUSE].color;
			mesh->material.diffuse = { diffuse.r / 255.0f, diffuse.g / 255.0f, diffuse.b / 255.0f, diffuse.a / 255.0f };
			mesh->material.ambient = mesh->material.diffuse;
			mesh->usesMaterial = true;
			Texture2D texture = material.maps[MATERIAL_MAP_DIFFUSE].texture;
			if (texture.id != 0 && texture.id != rlGetTextureIdDefault())
			{
				Image image = LoadImageFromTexture(texture);
				mesh->stages[0].modelTexture = StoreModelTexture(fileName + "#" + std::to_string(materialIndex), image);
				mesh->stages[0].modelWidth = image.width;
				mesh->stages[0].modelHeight = image.height;
				UnloadImage(image);
			}
		}
		mesh->CalculateBounds();
		if (m == 0)
			object.frames[0].mesh = mesh;
		else
		{
			DGKFrame frame;
			frame.name = "mesh" + std::to_string(m);
			frame.parent = 0;
			frame.mesh = mesh;
			object.frames[0].children.push_back((int)object.frames.size());
			object.frames.push_back(frame);
		}
	}
	UnloadModel(model);
	return true;
}

bool LoadModelFile(const std::string& fileName, DGKObject& object)
{
	if (!std::filesystem::exists(fileName))
		return false;
	std::string ext = Extension(fileName);
	if (ext == ".x")
		return LoadXFile(fileName, object);
	if (ext == ".3ds")
		return Load3DSFile(fileName, object);
	if (ext == ".dbo")
		return LoadDBOFile(fileName, object);
	return LoadRaylibModel(fileName, object);
}
