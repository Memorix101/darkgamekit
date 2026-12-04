#include "DGKVector.h"
#include "DGK3D.h"

#include <cmath>

namespace
{
	enum MathsType { TYPE_VECTOR2 = 2, TYPE_VECTOR3 = 3, TYPE_VECTOR4 = 4, TYPE_MATRIX4 = 16 };

	struct MathsValue
	{
		int type = 0;
		float v[4] = { 0, 0, 0, 0 };
		Matrix m = MatrixIdentity();
	};

	std::map<int, MathsValue> mathsRef;

	MathsValue* Find(int iID, int type)
	{
		auto it = mathsRef.find(iID);
		if (it == mathsRef.end() || it->second.type != type)
			return nullptr;
		return &it->second;
	}

	bool Make(int iID, int type)
	{
		if (iID < 1)
			return false;
		MathsValue value;
		value.type = type;
		mathsRef[iID] = value;
		return true;
	}

	bool Delete(int iID, int type)
	{
		if (Find(iID, type) == nullptr)
			return false;
		mathsRef.erase(iID);
		return true;
	}

	// generic n-component helpers
	void Set(int iID, int type, float x, float y, float z, float w)
	{
		MathsValue* value = Find(iID, type);
		if (value == nullptr)
			return;
		value->v[0] = x; value->v[1] = y; value->v[2] = z; value->v[3] = w;
	}

	float Get(int iID, int type, int index)
	{
		MathsValue* value = Find(iID, type);
		return value ? value->v[index] : 0.0f;
	}

	template <typename Op>
	void Binary(int iResult, int iA, int iB, int type, Op op)
	{
		MathsValue* r = Find(iResult, type);
		MathsValue* a = Find(iA, type);
		MathsValue* b = Find(iB, type);
		if (!r || !a || !b)
			return;
		float out[4];
		for (int i = 0; i < 4; i++)
			out[i] = op(a->v[i], b->v[i]);
		for (int i = 0; i < 4; i++)
			r->v[i] = out[i];
	}

	void Scale(int iResult, int iSource, int type, float s)
	{
		MathsValue* r = Find(iResult, type);
		MathsValue* a = Find(iSource, type);
		if (!r || !a)
			return;
		for (int i = 0; i < 4; i++)
			r->v[i] = a->v[i] * s;
	}

	float Dot(const MathsValue& a, const MathsValue& b, int n)
	{
		float sum = 0.0f;
		for (int i = 0; i < n; i++)
			sum += a.v[i] * b.v[i];
		return sum;
	}

	float LengthSq(int iID, int type)
	{
		MathsValue* a = Find(iID, type);
		return a ? Dot(*a, *a, type) : 0.0f;
	}

	void Normalize(int iResult, int iSource, int type)
	{
		MathsValue* r = Find(iResult, type);
		MathsValue* a = Find(iSource, type);
		if (!r || !a)
			return;
		float len = std::sqrt(Dot(*a, *a, type));
		for (int i = 0; i < 4; i++)
			r->v[i] = len > 0.0f ? a->v[i] / len : 0.0f;
	}

	bool Equal(int iA, int iB, int type)
	{
		MathsValue* a = Find(iA, type);
		MathsValue* b = Find(iB, type);
		if (!a || !b)
			return false;
		for (int i = 0; i < type && i < 4; i++)
			if (a->v[i] != b->v[i])
				return false;
		return true;
	}

	void Lerp(int iResult, int iA, int iB, int type, float s)
	{
		Binary(iResult, iA, iB, type, [s](float a, float b) { return a + s * (b - a); });
	}

	void BCC(int iResult, int iA, int iB, int iC, int type, float f, float g)
	{
		MathsValue* r = Find(iResult, type);
		MathsValue* a = Find(iA, type);
		MathsValue* b = Find(iB, type);
		MathsValue* c = Find(iC, type);
		if (!r || !a || !b || !c)
			return;
		for (int i = 0; i < 4; i++)
			r->v[i] = a->v[i] + f * (b->v[i] - a->v[i]) + g * (c->v[i] - a->v[i]);
	}

	void CatmullRom(int iResult, int i0, int i1, int i2, int i3, int type, float s)
	{
		MathsValue* r = Find(iResult, type);
		MathsValue* p0 = Find(i0, type);
		MathsValue* p1 = Find(i1, type);
		MathsValue* p2 = Find(i2, type);
		MathsValue* p3 = Find(i3, type);
		if (!r || !p0 || !p1 || !p2 || !p3)
			return;
		float s2 = s * s, s3 = s2 * s;
		for (int i = 0; i < 4; i++)
			r->v[i] = 0.5f * ((2.0f * p1->v[i]) + (-p0->v[i] + p2->v[i]) * s +
			                  (2.0f * p0->v[i] - 5.0f * p1->v[i] + 4.0f * p2->v[i] - p3->v[i]) * s2 +
			                  (-p0->v[i] + 3.0f * p1->v[i] - 3.0f * p2->v[i] + p3->v[i]) * s3);
	}

	// D3DXVecHermite(v1, t1, v2, t2, s)
	void Hermite(int iResult, int iV1, int iT1, int iV2, int iT2, int type, float s)
	{
		MathsValue* r = Find(iResult, type);
		MathsValue* v1 = Find(iV1, type);
		MathsValue* t1 = Find(iT1, type);
		MathsValue* v2 = Find(iV2, type);
		MathsValue* t2 = Find(iT2, type);
		if (!r || !v1 || !t1 || !v2 || !t2)
			return;
		float s2 = s * s, s3 = s2 * s;
		float h1 = 2 * s3 - 3 * s2 + 1, h2 = -2 * s3 + 3 * s2, h3 = s3 - 2 * s2 + s, h4 = s3 - s2;
		for (int i = 0; i < 4; i++)
			r->v[i] = h1 * v1->v[i] + h2 * v2->v[i] + h3 * t1->v[i] + h4 * t2->v[i];
	}

	MathsValue* Mat(int iID) { return Find(iID, TYPE_MATRIX4); }

	void SetMatrix(int iID, const Matrix& m)
	{
		if (MathsValue* value = Mat(iID))
			value->m = m;
	}

	Vector3 V3(int iID)
	{
		MathsValue* v = Find(iID, TYPE_VECTOR3);
		return v ? Vector3{ v->v[0], v->v[1], v->v[2] } : Vector3{ 0, 0, 0 };
	}

	Matrix LookAtLH(Vector3 eye, Vector3 at, Vector3 up)
	{
		Vector3 z = Vector3Normalize(Vector3Subtract(at, eye));
		Vector3 x = Vector3Normalize(Vector3CrossProduct(up, z));
		Vector3 y = Vector3CrossProduct(z, x);
		float f[16] = { x.x, y.x, z.x, 0,
		                x.y, y.y, z.y, 0,
		                x.z, y.z, z.z, 0,
		                -Vector3DotProduct(x, eye), -Vector3DotProduct(y, eye), -Vector3DotProduct(z, eye), 1 };
		return MatrixFromD3D(f);
	}

	Matrix LookAtRH(Vector3 eye, Vector3 at, Vector3 up)
	{
		Vector3 z = Vector3Normalize(Vector3Subtract(eye, at));
		Vector3 x = Vector3Normalize(Vector3CrossProduct(up, z));
		Vector3 y = Vector3CrossProduct(z, x);
		float f[16] = { x.x, y.x, z.x, 0,
		                x.y, y.y, z.y, 0,
		                x.z, y.z, z.z, 0,
		                -Vector3DotProduct(x, eye), -Vector3DotProduct(y, eye), -Vector3DotProduct(z, eye), 1 };
		return MatrixFromD3D(f);
	}

	Matrix Perspective(float w, float h, float zn, float zf, bool lh)
	{
		float q = zf / (zf - zn);
		float f[16] = { 2 * zn / w, 0, 0, 0,
		                0, 2 * zn / h, 0, 0,
		                0, 0, lh ? q : -q, lh ? 1.0f : -1.0f,
		                0, 0, lh ? -zn * q : zn * zf / (zn - zf), 0 };
		return MatrixFromD3D(f);
	}

	Matrix Ortho(float w, float h, float zn, float zf, bool lh)
	{
		float f[16] = { 2 / w, 0, 0, 0,
		                0, 2 / h, 0, 0,
		                0, 0, lh ? 1 / (zf - zn) : 1 / (zn - zf), 0,
		                0, 0, lh ? zn / (zn - zf) : zn / (zn - zf), 1 };
		return MatrixFromD3D(f);
	}
}

// ---------------------------------------------------------------------------
// access for other modules
// ---------------------------------------------------------------------------
bool Vector3Exists(int iVector) { return Find(iVector, TYPE_VECTOR3) != nullptr; }
Vector3 GetVector3(int iVector) { return V3(iVector); }
void SetVector3(int iVector, Vector3 value) { Set(iVector, TYPE_VECTOR3, value.x, value.y, value.z, 0.0f); }
bool Vector4Exists(int iVector) { return Find(iVector, TYPE_VECTOR4) != nullptr; }
Vector4 GetVector4(int iVector)
{
	MathsValue* v = Find(iVector, TYPE_VECTOR4);
	return v ? Vector4{ v->v[0], v->v[1], v->v[2], v->v[3] } : Vector4{ 0, 0, 0, 0 };
}
bool Matrix4Exists(int iMatrix) { return Mat(iMatrix) != nullptr; }
Matrix GetMatrix4(int iMatrix)
{
	MathsValue* m = Mat(iMatrix);
	return m ? m->m : MatrixIdentity();
}

// ---------------------------------------------------------------------------
// make / delete / set / get
// ---------------------------------------------------------------------------
bool dbMakeVector2(int iID) { return Make(iID, TYPE_VECTOR2); }
bool dbMakeVector3(int iID) { return Make(iID, TYPE_VECTOR3); }
bool dbMakeVector4(int iID) { return Make(iID, TYPE_VECTOR4); }
bool dbMakeMatrix4(int iID) { return Make(iID, TYPE_MATRIX4); }
bool dbDeleteVector2(int iID) { return Delete(iID, TYPE_VECTOR2); }
bool dbDeleteVector3(int iID) { return Delete(iID, TYPE_VECTOR3); }
bool dbDeleteVector4(int iID) { return Delete(iID, TYPE_VECTOR4); }
bool dbDeleteMatrix4(int iID) { return Delete(iID, TYPE_MATRIX4); }

void dbSetVector2(int iID, float fX, float fY) { Set(iID, TYPE_VECTOR2, fX, fY, 0, 0); }
void dbSetVector3(int iID, float fX, float fY, float fZ) { Set(iID, TYPE_VECTOR3, fX, fY, fZ, 0); }
void dbSetVector4(int iID, float fX, float fY, float fZ, float fW) { Set(iID, TYPE_VECTOR4, fX, fY, fZ, fW); }

static void CopyValue(int iSource, int iDestination, int type)
{
	MathsValue* a = Find(iSource, type);
	MathsValue* b = Find(iDestination, type);
	if (a && b)
		*b = *a;
}
void dbCopyVector2(int iSource, int iDestination) { CopyValue(iSource, iDestination, TYPE_VECTOR2); }
void dbCopyVector3(int iSource, int iDestination) { CopyValue(iSource, iDestination, TYPE_VECTOR3); }
void dbCopyVector4(int iSource, int iDestination) { CopyValue(iSource, iDestination, TYPE_VECTOR4); }
void dbCopyMatrix4(int iSource, int iDestination) { CopyValue(iSource, iDestination, TYPE_MATRIX4); }

float dbXVector2(int iID) { return Get(iID, TYPE_VECTOR2, 0); }
float dbYVector2(int iID) { return Get(iID, TYPE_VECTOR2, 1); }
float dbXVector3(int iID) { return Get(iID, TYPE_VECTOR3, 0); }
float dbYVector3(int iID) { return Get(iID, TYPE_VECTOR3, 1); }
float dbZVector3(int iID) { return Get(iID, TYPE_VECTOR3, 2); }
float dbXVector4(int iID) { return Get(iID, TYPE_VECTOR4, 0); }
float dbYVector4(int iID) { return Get(iID, TYPE_VECTOR4, 1); }
float dbZVector4(int iID) { return Get(iID, TYPE_VECTOR4, 2); }
float dbWVector4(int iID) { return Get(iID, TYPE_VECTOR4, 3); }

// ---------------------------------------------------------------------------
// arithmetic
// ---------------------------------------------------------------------------
static float AddOp(float a, float b) { return a + b; }
static float SubOp(float a, float b) { return a - b; }
static float MaxOp(float a, float b) { return a > b ? a : b; }
static float MinOp(float a, float b) { return a < b ? a : b; }

void dbAddVector2(int iResult, int iA, int iB) { Binary(iResult, iA, iB, TYPE_VECTOR2, AddOp); }
void dbAddVector3(int iResult, int iA, int iB) { Binary(iResult, iA, iB, TYPE_VECTOR3, AddOp); }
void dbAddVector4(int iResult, int iA, int iB) { Binary(iResult, iA, iB, TYPE_VECTOR4, AddOp); }
void dbSubtractVector2(int iResult, int iA, int iB) { Binary(iResult, iA, iB, TYPE_VECTOR2, SubOp); }
void dbSubtractVector3(int iResult, int iA, int iB) { Binary(iResult, iA, iB, TYPE_VECTOR3, SubOp); }
void dbSubtractVector4(int iResult, int iA, int iB) { Binary(iResult, iA, iB, TYPE_VECTOR4, SubOp); }
void dbMultiplyVector2(int iID, float fValue) { Scale(iID, iID, TYPE_VECTOR2, fValue); }
void dbMultiplyVector3(int iID, float fValue) { Scale(iID, iID, TYPE_VECTOR3, fValue); }
void dbMultiplyVector4(int iID, float fValue) { Scale(iID, iID, TYPE_VECTOR4, fValue); }
void dbDivideVector2(int iID, float fValue) { if (fValue != 0.0f) Scale(iID, iID, TYPE_VECTOR2, 1.0f / fValue); }
void dbDivideVector3(int iID, float fValue) { if (fValue != 0.0f) Scale(iID, iID, TYPE_VECTOR3, 1.0f / fValue); }
void dbDivideVector4(int iID, float fValue) { if (fValue != 0.0f) Scale(iID, iID, TYPE_VECTOR4, 1.0f / fValue); }
void dbScaleVector2(int iResult, int iSource, float s) { Scale(iResult, iSource, TYPE_VECTOR2, s); }
void dbScaleVector3(int iResult, int iSource, float s) { Scale(iResult, iSource, TYPE_VECTOR3, s); }
void dbScaleVector4(int iResult, int iSource, float s) { Scale(iResult, iSource, TYPE_VECTOR4, s); }
bool dbIsEqualVector2(int iA, int iB) { return Equal(iA, iB, TYPE_VECTOR2); }
bool dbIsEqualVector3(int iA, int iB) { return Equal(iA, iB, TYPE_VECTOR3); }
bool dbIsEqualVector4(int iA, int iB) { return Equal(iA, iB, TYPE_VECTOR4); }

float dbLengthVector2(int iID) { return std::sqrt(LengthSq(iID, TYPE_VECTOR2)); }
float dbLengthVector3(int iID) { return std::sqrt(LengthSq(iID, TYPE_VECTOR3)); }
float dbLengthVector4(int iID) { return std::sqrt(LengthSq(iID, TYPE_VECTOR4)); }
float dbSquaredLengthVector2(int iID) { return LengthSq(iID, TYPE_VECTOR2); }
float dbSquaredLengthVector3(int iID) { return LengthSq(iID, TYPE_VECTOR3); }
float dbSquaredLengthVector4(int iID) { return LengthSq(iID, TYPE_VECTOR4); }
void dbNormalizeVector2(int iResult, int iSource) { Normalize(iResult, iSource, TYPE_VECTOR2); }
void dbNormalizeVector3(int iResult, int iSource) { Normalize(iResult, iSource, TYPE_VECTOR3); }
void dbNormalizeVector4(int iResult, int iSource) { Normalize(iResult, iSource, TYPE_VECTOR4); }

float dbDotProductVector2(int iA, int iB)
{
	MathsValue* a = Find(iA, TYPE_VECTOR2);
	MathsValue* b = Find(iB, TYPE_VECTOR2);
	return (a && b) ? Dot(*a, *b, 2) : 0.0f;
}

float dbDotProductVector3(int iA, int iB)
{
	MathsValue* a = Find(iA, TYPE_VECTOR3);
	MathsValue* b = Find(iB, TYPE_VECTOR3);
	return (a && b) ? Dot(*a, *b, 3) : 0.0f;
}

void dbCrossProductVector3(int iResult, int iA, int iB)
{
	if (!Find(iResult, TYPE_VECTOR3) || !Find(iA, TYPE_VECTOR3) || !Find(iB, TYPE_VECTOR3))
		return;
	SetVector3(iResult, Vector3CrossProduct(V3(iA), V3(iB)));
}

float dbCCWVector2(int iA, int iB)
{
	MathsValue* a = Find(iA, TYPE_VECTOR2);
	MathsValue* b = Find(iB, TYPE_VECTOR2);
	return (a && b) ? a->v[0] * b->v[1] - a->v[1] * b->v[0] : 0.0f;
}

void dbMaximizeVector2(int iResult, int iA, int iB) { Binary(iResult, iA, iB, TYPE_VECTOR2, MaxOp); }
void dbMaximizeVector3(int iResult, int iA, int iB) { Binary(iResult, iA, iB, TYPE_VECTOR3, MaxOp); }
void dbMaximizeVector4(int iResult, int iA, int iB) { Binary(iResult, iA, iB, TYPE_VECTOR4, MaxOp); }
void dbMinimizeVector2(int iResult, int iA, int iB) { Binary(iResult, iA, iB, TYPE_VECTOR2, MinOp); }
void dbMinimizeVector3(int iResult, int iA, int iB) { Binary(iResult, iA, iB, TYPE_VECTOR3, MinOp); }
void dbMinimizeVector4(int iResult, int iA, int iB) { Binary(iResult, iA, iB, TYPE_VECTOR4, MinOp); }
void dbLinearInterpolateVector2(int iResult, int iA, int iB, float s) { Lerp(iResult, iA, iB, TYPE_VECTOR2, s); }
void dbLinearInterpolateVector3(int iResult, int iA, int iB, float s) { Lerp(iResult, iA, iB, TYPE_VECTOR3, s); }
void dbLinearInterpolateVector4(int iResult, int iA, int iB, float s) { Lerp(iResult, iA, iB, TYPE_VECTOR4, s); }
void dbBCCVector2(int iResult, int iA, int iB, int iC, float f, float g) { BCC(iResult, iA, iB, iC, TYPE_VECTOR2, f, g); }
void dbBCCVector3(int iResult, int iA, int iB, int iC, float f, float g) { BCC(iResult, iA, iB, iC, TYPE_VECTOR3, f, g); }
void dbBCCVector4(int iResult, int iA, int iB, int iC, float f, float g) { BCC(iResult, iA, iB, iC, TYPE_VECTOR4, f, g); }
void dbCatmullRomVector2(int iResult, int iA, int iB, int iC, int iD, float s) { CatmullRom(iResult, iA, iB, iC, iD, TYPE_VECTOR2, s); }
void dbCatmullRomVector3(int iResult, int iA, int iB, int iC, int iD, float s) { CatmullRom(iResult, iA, iB, iC, iD, TYPE_VECTOR3, s); }
void dbCatmullRomVector4(int iResult, int iA, int iB, int iC, int iD, float s) { CatmullRom(iResult, iA, iB, iC, iD, TYPE_VECTOR4, s); }
void dbHermiteVector2(int iResult, int iA, int iB, int iC, int iD, float s) { Hermite(iResult, iA, iB, iC, iD, TYPE_VECTOR2, s); }
void dbHermiteVector3(int iResult, int iA, int iB, int iC, int iD, float s) { Hermite(iResult, iA, iB, iC, iD, TYPE_VECTOR3, s); }
void dbHermiteVector4(int iResult, int iA, int iB, int iC, int iD, float s) { Hermite(iResult, iA, iB, iC, iD, TYPE_VECTOR4, s); }

// ---------------------------------------------------------------------------
// transforms
// ---------------------------------------------------------------------------
void dbTransformCoordsVector2(int iResult, int iSource, int iMatrix)
{
	MathsValue* r = Find(iResult, TYPE_VECTOR2);
	MathsValue* a = Find(iSource, TYPE_VECTOR2);
	MathsValue* m = Mat(iMatrix);
	if (!r || !a || !m)
		return;
	Vector3 out = TransformCoord({ a->v[0], a->v[1], 0.0f }, m->m);
	r->v[0] = out.x;
	r->v[1] = out.y;
}

void dbTransformCoordsVector3(int iResult, int iSource, int iMatrix)
{
	if (!Find(iResult, TYPE_VECTOR3) || !Find(iSource, TYPE_VECTOR3) || !Mat(iMatrix))
		return;
	SetVector3(iResult, TransformCoord(V3(iSource), Mat(iMatrix)->m));
}

void dbTransformNormalsVector3(int iResult, int iSource, int iMatrix)
{
	if (!Find(iResult, TYPE_VECTOR3) || !Find(iSource, TYPE_VECTOR3) || !Mat(iMatrix))
		return;
	SetVector3(iResult, TransformNormal(V3(iSource), Mat(iMatrix)->m));
}

void dbTransformVector4(int iResult, int iSource, int iMatrix)
{
	MathsValue* r = Find(iResult, TYPE_VECTOR4);
	MathsValue* a = Find(iSource, TYPE_VECTOR4);
	MathsValue* mv = Mat(iMatrix);
	if (!r || !a || !mv)
		return;
	const Matrix& m = mv->m;
	float x = a->v[0], y = a->v[1], z = a->v[2], w = a->v[3];
	r->v[0] = x * m.m0 + y * m.m4 + z * m.m8 + w * m.m12;
	r->v[1] = x * m.m1 + y * m.m5 + z * m.m9 + w * m.m13;
	r->v[2] = x * m.m2 + y * m.m6 + z * m.m10 + w * m.m14;
	r->v[3] = x * m.m3 + y * m.m7 + z * m.m11 + w * m.m15;
}

void dbProjectVector3(int iResult, int iSource, int iProjectionMatrix, int iViewMatrix, int iWorldMatrix)
{
	if (!Find(iResult, TYPE_VECTOR3) || !Find(iSource, TYPE_VECTOR3))
		return;
	Matrix m = MatMul(MatMul(GetMatrix4(iWorldMatrix), GetMatrix4(iViewMatrix)), GetMatrix4(iProjectionMatrix));
	Vector3 clip = TransformCoord(V3(iSource), m);
	DGKCamera& camera = Camera0();
	float vx = (float)camera.viewLeft, vy = (float)camera.viewTop;
	float vw = (float)(camera.viewRight - camera.viewLeft), vh = (float)(camera.viewBottom - camera.viewTop);
	SetVector3(iResult, { vx + (clip.x + 1.0f) * 0.5f * vw, vy + (1.0f - clip.y) * 0.5f * vh, clip.z });
}

// ---------------------------------------------------------------------------
// matrix4
// ---------------------------------------------------------------------------
void dbSetIdentityMatrix4(int iID) { SetMatrix(iID, MatrixIdentity()); }

bool dbIsIdentityMatrix4(int iID)
{
	MathsValue* m = Mat(iID);
	if (!m)
		return false;
	float a[16], b[16];
	MatrixToD3D(m->m, a);
	MatrixToD3D(MatrixIdentity(), b);
	for (int i = 0; i < 16; i++)
		if (a[i] != b[i])
			return false;
	return true;
}

bool dbIsEqualMatrix4(int iA, int iB)
{
	MathsValue* a = Mat(iA);
	MathsValue* b = Mat(iB);
	if (!a || !b)
		return false;
	float fa[16], fb[16];
	MatrixToD3D(a->m, fa);
	MatrixToD3D(b->m, fb);
	for (int i = 0; i < 16; i++)
		if (fa[i] != fb[i])
			return false;
	return true;
}

void dbAddMatrix4(int iResult, int iA, int iB)
{
	if (Mat(iResult) && Mat(iA) && Mat(iB))
		SetMatrix(iResult, MatrixAdd(Mat(iA)->m, Mat(iB)->m));
}

void dbSubtractMatrix4(int iResult, int iA, int iB)
{
	if (Mat(iResult) && Mat(iA) && Mat(iB))
		SetMatrix(iResult, MatrixSubtract(Mat(iA)->m, Mat(iB)->m));
}

void dbMultiplyMatrix4(int iResult, int iA, int iB)
{
	if (Mat(iResult) && Mat(iA) && Mat(iB))
		SetMatrix(iResult, MatMul(Mat(iA)->m, Mat(iB)->m));
}

static void ScaleMatrixValues(int iID, float s)
{
	MathsValue* m = Mat(iID);
	if (!m)
		return;
	float f[16];
	MatrixToD3D(m->m, f);
	for (float& value : f)
		value *= s;
	m->m = MatrixFromD3D(f);
}

void dbMultiplyMatrix4(int iID, float fValue) { ScaleMatrixValues(iID, fValue); }
void dbDivideMatrix4(int iID, float fValue) { if (fValue != 0.0f) ScaleMatrixValues(iID, 1.0f / fValue); }

void dbTransposeMatrix4(int iResult, int iSource)
{
	if (Mat(iResult) && Mat(iSource))
		SetMatrix(iResult, MatrixTranspose(Mat(iSource)->m));
}

float dbInverseMatrix4(int iResult, int iSource)
{
	if (!Mat(iResult) || !Mat(iSource))
		return 0.0f;
	float det = MatrixDeterminant(Mat(iSource)->m);
	if (det != 0.0f)
		SetMatrix(iResult, MatrixInvert(Mat(iSource)->m));
	return det;
}

void dbTranslateMatrix4(int iID, float fX, float fY, float fZ) { SetMatrix(iID, MatrixTranslate(fX, fY, fZ)); }
void dbScaleMatrix4(int iID, float fX, float fY, float fZ) { SetMatrix(iID, MatrixScale(fX, fY, fZ)); }
void dbRotateXMatrix4(int iID, float fAngle) { SetMatrix(iID, MatrixRotateX(fAngle)); }
void dbRotateYMatrix4(int iID, float fAngle) { SetMatrix(iID, MatrixRotateY(fAngle)); }
void dbRotateZMatrix4(int iID, float fAngle) { SetMatrix(iID, MatrixRotateZ(fAngle)); }

void dbRotateYPRMatrix4(int iID, float fYaw, float fPitch, float fRoll)
{
	// D3DXMatrixRotationYawPitchRoll: roll (z), then pitch (x), then yaw (y)
	SetMatrix(iID, MatMul(MatMul(MatrixRotateZ(fRoll), MatrixRotateX(fPitch)), MatrixRotateY(fYaw)));
}

void dbBuildRotationAxisMatrix4(int iResult, int iVectorAxis, float fAngle)
{
	if (!Mat(iResult) || !Vector3Exists(iVectorAxis))
		return;
	// raymath's axis-angle matrix is the column-vector form; D3DX uses the opposite sense
	SetMatrix(iResult, MatrixRotate(Vector3Normalize(V3(iVectorAxis)), -fAngle));
}

void dbBuildLookAtLHMatrix4(int iResult, int iVectorEye, int iVectorAt, int iVectorUp)
{
	SetMatrix(iResult, LookAtLH(V3(iVectorEye), V3(iVectorAt), V3(iVectorUp)));
}

void dbBuildLookAtRHMatrix4(int iResult, int iVectorEye, int iVectorAt, int iVectorUp)
{
	SetMatrix(iResult, LookAtRH(V3(iVectorEye), V3(iVectorAt), V3(iVectorUp)));
}

void dbBuildFovLHMatrix4(int iResult, float fFOV, float fAspect, float fZNear, float fZFar)
{
	SetMatrix(iResult, PerspectiveFovLH(fFOV, fAspect, fZNear, fZFar));
}

void dbBuildFovRHMatrix4(int iResult, float fFOV, float fAspect, float fZNear, float fZFar)
{
	Matrix m = PerspectiveFovLH(fFOV, fAspect, fZNear, fZFar);
	m.m10 = -m.m10;  // _33
	m.m11 = -1.0f;   // _34
	SetMatrix(iResult, m);
}

void dbBuildPerspectiveLHMatrix4(int iResult, float fWidth, float fHeight, float fZNear, float fZFar)
{
	SetMatrix(iResult, Perspective(fWidth, fHeight, fZNear, fZFar, true));
}

void dbBuildPerspectiveRHMatrix4(int iResult, float fWidth, float fHeight, float fZNear, float fZFar)
{
	SetMatrix(iResult, Perspective(fWidth, fHeight, fZNear, fZFar, false));
}

void dbBuildOrthoLHMatrix4(int iResult, float fWidth, float fHeight, float fZNear, float fZFar)
{
	SetMatrix(iResult, Ortho(fWidth, fHeight, fZNear, fZFar, true));
}

void dbBuildOrthoRHMatrix4(int iResult, float fWidth, float fHeight, float fZNear, float fZFar)
{
	SetMatrix(iResult, Ortho(fWidth, fHeight, fZNear, fZFar, false));
}

void dbBuildReflectionMatrix4(int iResult, float a, float b, float c, float d)
{
	// D3DXMatrixReflect with a normalised plane
	float len = std::sqrt(a * a + b * b + c * c);
	if (len > 0.0f)
	{
		a /= len; b /= len; c /= len; d /= len;
	}
	float f[16] = { -2 * a * a + 1, -2 * b * a, -2 * c * a, 0,
	                -2 * a * b, -2 * b * b + 1, -2 * c * b, 0,
	                -2 * a * c, -2 * b * c, -2 * c * c + 1, 0,
	                -2 * a * d, -2 * b * d, -2 * c * d, 1 };
	SetMatrix(iResult, MatrixFromD3D(f));
}

void dbProjectionMatrix4(int iID)
{
	DGKCamera* camera = FindCamera(currentCamera);
	SetMatrix(iID, CameraProjectionMatrix(camera ? *camera : Camera0()));
}

void dbViewMatrix4(int iID)
{
	DGKCamera* camera = FindCamera(currentCamera);
	SetMatrix(iID, CameraView(camera ? *camera : Camera0()));
}

void dbWorldMatrix4(int iID) { SetMatrix(iID, MatrixIdentity()); }

float dbGetMatrix4Element(int iID, int iElement)
{
	MathsValue* m = Mat(iID);
	if (!m || iElement < 0 || iElement > 15)
		return 0.0f;
	float f[16];
	MatrixToD3D(m->m, f);
	return f[iElement];
}

void dbSetMatrix4Element(int iID, int iElement, float fValue)
{
	MathsValue* m = Mat(iID);
	if (!m || iElement < 0 || iElement > 15)
		return;
	float f[16];
	MatrixToD3D(m->m, f);
	f[iElement] = fValue;
	m->m = MatrixFromD3D(f);
}

int dbMatrix4Exist(int iID) { return Mat(iID) ? 1 : 0; }
int dbVectorExist(int iID) { return mathsRef.count(iID) ? 1 : 0; }

// Internal: the components of a vector (count 2, 3, 4) or matrix (count 16, Direct3D row
// order) for the effect constants. Returns the count, 0 if the id does not exist.
int GetMathsValue(int iID, float* out)
{
	auto it = mathsRef.find(iID);
	if (it == mathsRef.end())
		return 0;
	const MathsValue& value = it->second;
	if (value.type == TYPE_MATRIX4)
	{
		MatrixToD3D(value.m, out);
		return 16;
	}
	for (int i = 0; i < value.type; i++)
		out[i] = value.v[i];
	return value.type;
}
