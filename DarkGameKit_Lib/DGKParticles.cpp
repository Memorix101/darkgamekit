// Particles, following DarkBASIC Pro's particle module (Shared/SpecialEffects: CParticleC.cpp,
// CParticleManagerC.cpp for emitters, CSnowC.cpp for snow and fire). See DGKParticles.h.
#include "DGKParticles.h"
#include "DGK3D.h"

#include <cmath>
#include <cstdlib>
#include <iostream>
#include <map>
#include <memory>
#include <set>

namespace
{
	struct Particle
	{
		bool spark = false;
		Vector3 pos = { 0, 0, 0 }, vel = { 0, 0, 0 };
		Vector3 pos0 = { 0, 0, 0 }, vel0 = { 0, 0, 0 };
		float time0 = 0.0f;
		Vector4 diffuse = { 1, 1, 1, 1 }, fadeColor = { 1, 1, 1, 1 };
		float fade = 1.0f;
	};

	struct Flake { Vector3 pos, velocity; float size; };

	// DBPro's snowstorm values (CSnowC.h)
	const Vector3 SNOW_VELOCITY = { 0.0f, -3.0f, 0.0f };
	const Vector3 SNOW_VARIATION = { 1.2f, 1.5f, 1.2f };
	const float SNOW_SIZE = 0.08f;
	const int SNOW_PER_SECOND = 4000;
	const int PARTICLE_LIMIT = 2048;

	float FRand() { return ((float)std::rand() - (float)std::rand()) / RAND_MAX; } // -1..1
	float URand() { return (float)std::rand() / RAND_MAX; }                         // 0..1

	struct ParticleSystem
	{
		int id = 0;
		int image = 0;
		float radius = 0.0f;
		Vector3 position = { 0, 0, 0 };
		Vector3 rotation = { 0, 0, 0 };
		Vector3 scale = { 1, 1, 1 };
		bool visible = true;

		// emitter
		std::vector<Particle> particles;
		int count = 0;                 // particles that are not sparks
		float secsPerFrame = 0.005f;
		int emissions = 4;
		float emitVelocity = 4.0f;
		Vector3 emitPosition = { 0, 0, 0 };
		Vector4 emitColor = { 1, 1, 1, 1 };
		float time = 0.0f;
		float gravity = 5.0f;
		int life = 100;
		bool floor = true;
		float chaos = 0.0f;
		bool ghost = true;
		int ghostMode = -1;
		float ghostPercentage = -1.0f;

		// snow and fire
		bool effect = false;
		bool reverse = false;          // fire rises
		int maxFlakes = 0;
		float height = 0, width = 0, depth = 0;
		std::vector<Flake> flakes;
		float accumulatedTime = 0.0f;

		DGKMesh mesh;

		Matrix World() const
		{
			Matrix s = MatrixScale(scale.x, scale.y, scale.z);
			Matrix r = EulerRotation(rotation, 0);
			return MatMul(MatMul(s, r), MatrixTranslate(position.x, position.y, position.z));
		}
	};

	std::map<int, std::unique_ptr<ParticleSystem>> particleRef;
	bool hooksRegistered = false;

	ParticleSystem* FindSystem(int iID)
	{
		auto it = particleRef.find(iID);
		return it != particleRef.end() ? it->second.get() : nullptr;
	}

	ParticleSystem* SystemOrError(int iID)
	{
		ParticleSystem* p = FindSystem(iID);
		if (p == nullptr)
		{
			static std::set<int> reported;
			if (reported.insert(iID).second)
				std::cerr << "DarkGameKit: particles " << iID << " do not exist\n";
		}
		return p;
	}

	// -----------------------------------------------------------------------
	// simulation (CParticleManager::UpdateInner and CSnowstorm::Update)
	// -----------------------------------------------------------------------
	void EmitFlake(ParticleSystem& p)
	{
		Flake f;
		f.pos.y = p.reverse ? -p.height : p.height;
		f.pos.x = FRand() * p.width;
		f.pos.z = FRand() * p.depth;
		f.size = SNOW_SIZE;
		f.velocity = { SNOW_VELOCITY.x + FRand() * SNOW_VARIATION.x,
		               SNOW_VELOCITY.y + FRand() * SNOW_VARIATION.y,
		               SNOW_VELOCITY.z + FRand() * SNOW_VARIATION.z };
		if (p.reverse)
			f.velocity.y *= -1.0f;
		p.flakes.push_back(f);
	}

	void UpdateSnow(ParticleSystem& p, float elapsed, int emissions)
	{
		for (size_t i = 0; i < p.flakes.size();)
		{
			Flake& f = p.flakes[i];
			f.pos = Vector3Add(f.pos, Vector3Scale(f.velocity, elapsed));
			bool kill = p.reverse ? f.pos.y >= p.height : f.pos.y <= -5.0f;
			if (kill)
			{
				f = p.flakes.back();
				p.flakes.pop_back();
			}
			else
				i++;
		}
		p.accumulatedTime += elapsed;
		int fresh = (int)((float)emissions * p.accumulatedTime);
		if (emissions > 0)
			p.accumulatedTime -= 1.0f / (float)emissions * fresh;
		else
			p.accumulatedTime = 0.0f;
		while (fresh-- > 0 && (int)p.flakes.size() < p.maxFlakes)
			EmitFlake(p);
	}

	Vector4 Lerp(const Vector4& a, const Vector4& b, float t)
	{
		return { a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t, a.w + (b.w - a.w) * t };
	}

	void UpdateEmitter(ParticleSystem& p)
	{
		p.time += 0.00003f;
		p.time += p.secsPerFrame;
		std::vector<Particle> sparks;
		for (size_t i = 0; i < p.particles.size();)
		{
			Particle& q = p.particles[i];
			float t = p.time - q.time0;
			float gravity;
			if (q.spark)
			{
				gravity = -p.gravity;
				q.fade -= p.secsPerFrame * 2.25f;
			}
			else
			{
				gravity = -(p.gravity * 2.0f);
				q.fade -= p.secsPerFrame * 0.25f;
			}
			q.pos = Vector3Add(Vector3Scale(q.vel0, t), q.pos0);
			q.pos.y += (0.5f * gravity) * (t * t);
			q.vel.y = q.vel0.y + gravity * t;
			if (p.chaos != 0.0f)
			{
				q.pos.x += (float)(((std::rand() % 2) * 2) - 1) * p.chaos;
				q.pos.y += (float)(((std::rand() % 2) * 2) - 1) * p.chaos;
				q.pos.z += (float)(((std::rand() % 2) * 2) - 1) * p.chaos;
			}
			if (q.fade < 0.0f)
				q.fade = 0.0f;
			bool kill = p.floor ? (q.pos.y < 0.0f || q.fade <= 0.0f) : q.fade <= 0.0f;
			if (!kill)
			{
				i++;
				continue;
			}
			if (!q.spark && p.floor && q.pos.y < 0.0f)
			{
				for (int s = 0; s < 4; s++) // burst into sparks
				{
					Particle spark;
					spark.spark = true;
					spark.pos0 = q.pos;
					spark.pos0.y = 0.0f;
					float r1 = URand() * PI * 2.0f;
					float r2 = URand() * PI * 0.25f;
					spark.vel0.x = q.vel.x * 0.25f + std::cos(r1) * std::sin(r2);
					spark.vel0.z = q.vel.z * 0.25f + std::sin(r1) * std::sin(r2);
					spark.vel0.y = std::cos(r2) * URand() * 1.5f;
					spark.pos = spark.pos0;
					spark.vel = spark.vel0;
					spark.diffuse = Lerp(q.fadeColor, q.diffuse, q.fade);
					spark.fadeColor = p.emitColor;
					spark.fade = p.life / 100.0f;
					spark.time0 = p.time;
					sparks.push_back(spark);
				}
			}
			if (!q.spark)
				p.count--;
			q = p.particles.back();
			p.particles.pop_back();
		}
		for (Particle& s : sparks)
		{
			s.fade -= p.secsPerFrame * 2.25f; // their first step happens in this frame too
			if (s.fade > 0.0f)
				p.particles.push_back(s);
		}

		int target = p.count + p.emissions;
		while (p.count < PARTICLE_LIMIT && p.count < target)
		{
			Particle q;
			float r1 = URand() * PI * 2.0f;
			float r2 = URand() * PI * 0.25f;
			q.pos0 = p.emitPosition;
			q.vel0.x = std::cos(r1) * std::sin(r2) * 2.5f;
			q.vel0.z = std::sin(r1) * std::sin(r2) * 2.5f;
			q.vel0.y = std::cos(r2) * URand() * p.emitVelocity;
			q.pos = q.pos0;
			q.vel = q.vel0;
			q.diffuse = p.emitColor;
			q.fadeColor = p.emitColor;
			q.fade = p.life / 100.0f;
			q.time0 = p.time;
			p.particles.push_back(q);
			p.count++;
		}
	}

	void UpdateAll()
	{
		for (auto& [id, ptr] : particleRef)
		{
			ParticleSystem& p = *ptr;
			if (!p.visible)
				continue;
			if (p.effect)
				UpdateSnow(p, 0.005f, p.emissions);
			else
				UpdateEmitter(p);
		}
	}

	// -----------------------------------------------------------------------
	// drawing
	// -----------------------------------------------------------------------
	unsigned char Channel(float v) { return (unsigned char)(v <= 0.0f ? 0 : (v >= 1.0f ? 255 : v * 255.0f + 0.5f)); }

	void AddQuad(DGKMesh& mesh, const Vector3 corners[4], const Vector2 uvs[4], Color color)
	{
		unsigned int base = (unsigned int)mesh.pos.size();
		for (int c = 0; c < 4; c++)
		{
			mesh.pos.push_back(corners[c]);
			mesh.uv.push_back(uvs[c]);
			mesh.color.push_back(color);
			mesh.normal.push_back({ 0, 1, 0 });
		}
		mesh.indices.insert(mesh.indices.end(), { base, base + 1, base + 2, base, base + 2, base + 3 });
	}

	void ResetMesh(DGKMesh& mesh)
	{
		mesh.pos.clear();
		mesh.uv.clear();
		mesh.color.clear();
		mesh.normal.clear();
		mesh.indices.clear();
		mesh.hasColor = true;
		mesh.usesMaterial = false;
		mesh.light = false;
		mesh.cull = false;
		mesh.zwrite = false;
		mesh.fog = false;
		mesh.stages[0].filter = 0; // DBPro samples particles with point filtering
		mesh.stages[0].mipmaps = false;
		mesh.gpuDirty = true;
	}

	// Direct3D point sprite size with POINTSCALE A=0 B=0 C=1: viewport height * size / distance
	void BuildEmitterMesh(ParticleSystem& p, const DGKCamera& camera)
	{
		DGKMesh& mesh = p.mesh;
		ResetMesh(mesh);
		mesh.stages[0].image = p.image;
		mesh.zread = true;
		mesh.ghost = false;
		mesh.transparency = false;
		float alpha = 1.0f;
		if (p.ghost)
		{
			if (p.ghostPercentage >= 0.0f)
			{
				mesh.transparency = true;
				alpha = p.ghostPercentage / 100.0f;
			}
			else if (p.ghostMode == 5)
				mesh.transparency = true;
			else
			{
				// DBPro's particle ghost modes in terms of the renderer's ghost modes
				static const int toMesh[5] = { 0, 5, 2, 3, 4 };
				mesh.ghost = true;
				mesh.ghostMode = p.ghostMode >= 0 && p.ghostMode <= 4 ? toMesh[p.ghostMode] : 0;
			}
		}

		Matrix world = p.World();
		Matrix view = CameraView(camera);
		Vector3 right = { view.m0, view.m4, view.m8 };
		Vector3 up = { view.m1, view.m5, view.m9 };
		Vector3 look = { view.m2, view.m6, view.m10 };
		int vx, vy, vw, vh;
		CameraViewport(camera, vx, vy, vw, vh);
		float p11 = 1.0f / std::tan(camera.fov * DEG2RAD * 0.5f);
		float pointSize = p.radius / 10.0f, pointMax = p.radius;
		const Vector2 uvs[4] = { { 0, 0 }, { 1, 0 }, { 1, 1 }, { 0, 1 } };

		for (const Particle& q : p.particles)
		{
			Vector3 pos = q.pos;
			Vector3 vel = q.vel;
			float lengthSq = Vector3LengthSqr(vel);
			int steps;
			if (lengthSq < 1.0f) steps = 2;
			else if (lengthSq < 4.0f) steps = 3;
			else if (lengthSq < 9.0f) steps = 4;
			else if (lengthSq < 12.25f) steps = 5;
			else if (lengthSq < 16.0f) steps = 6;
			else if (lengthSq < 20.25f) steps = 7;
			else steps = 8;
			vel = Vector3Scale(vel, -0.04f / (float)steps);
			Vector4 c = Lerp(q.fadeColor, q.diffuse, q.fade);
			Color color = { Channel(c.x), Channel(c.y), Channel(c.z), Channel(c.w * alpha) };
			for (int s = 0; s < steps; s++)
			{
				Vector3 center = TransformCoord(pos, world);
				float distance = Vector3DotProduct(Vector3Subtract(center, camera.position), look);
				if (distance > 0.0001f)
				{
					float pixels = std::fmin(vh * pointSize / distance, pointMax);
					float half = pixels * distance / (vh * p11); // half of the world size
					Vector3 r = Vector3Scale(right, half), u = Vector3Scale(up, half);
					Vector3 corners[4] = {
						Vector3Add(Vector3Subtract(center, r), u),
						Vector3Add(Vector3Add(center, r), u),
						Vector3Subtract(Vector3Add(center, r), u),
						Vector3Subtract(Vector3Subtract(center, r), u),
					};
					AddQuad(mesh, corners, uvs, color);
				}
				pos = Vector3Add(pos, vel);
			}
		}
		mesh.CalculateBounds();
	}

	void BuildSnowMesh(ParticleSystem& p)
	{
		DGKMesh& mesh = p.mesh;
		ResetMesh(mesh);
		mesh.stages[0].image = p.image;
		mesh.zread = false;            // DBPro draws snow without depth testing
		mesh.ghost = false;
		mesh.transparency = true;      // alpha blended whatever the ghost mode
		// CSnowstorm::Render's quad and its (rotated) texture coordinates
		const Vector2 uvs[4] = { { 0, 1 }, { 0, 0 }, { 1, 0 }, { 1, 1 } };
		for (const Flake& f : p.flakes)
		{
			Vector3 a = f.pos;
			Vector3 corners[4] = {
				a,
				{ a.x + f.size, a.y, a.z },
				{ a.x + f.size, a.y - f.size, a.z },
				{ a.x, a.y - f.size, a.z },
			};
			AddQuad(mesh, corners, uvs, WHITE);
		}
		mesh.CalculateBounds();
	}

	void CollectParticles(const DGKCamera& camera, std::vector<DGKDrawItem>& items)
	{
		for (auto& [id, ptr] : particleRef)
		{
			ParticleSystem& p = *ptr;
			if (!p.visible)
				continue;
			DGKDrawItem item;
			if (p.effect)
			{
				BuildSnowMesh(p);
				item.world = p.World();
				item.noZ = true;
			}
			else
			{
				BuildEmitterMesh(p, camera); // already in world space
				item.world = MatrixIdentity();
			}
			if (p.mesh.pos.empty())
				continue;
			item.mesh = &p.mesh;
			item.transparent = true;
			item.distance = Vector3Distance(TransformCoord(p.mesh.center, item.world), camera.position);
			items.push_back(item);
		}
	}

	ParticleSystem* CreateSystem(int iID)
	{
		if (FindSystem(iID) != nullptr)
		{
			std::cerr << "DarkGameKit: particles " << iID << " already exist\n";
			return nullptr;
		}
		if (!hooksRegistered)
		{
			Register3DRenderHook(CollectParticles);
			Register3DFrameHook(UpdateAll);
			Register3DShutdownHook([] { particleRef.clear(); hooksRegistered = false; });
			hooksRegistered = true;
		}
		auto p = std::make_unique<ParticleSystem>();
		p->id = iID;
		ParticleSystem* raw = p.get();
		particleRef[iID] = std::move(p);
		return raw;
	}

	void MakeDriftFall(int iID, int iImage, int maxParticles, float fX, float fY, float fZ, float fWidth, float fHeight, float fDepth, bool reverse)
	{
		ParticleSystem* p = CreateSystem(iID);
		if (!p)
			return;
		fWidth /= 2;
		fHeight /= 2;
		fDepth /= 2;
		fY -= fHeight / 2;
		p->image = iImage;
		p->effect = true;
		p->reverse = reverse;
		p->maxFlakes = std::max(0, maxParticles);
		p->width = fWidth;
		p->height = fHeight;
		p->depth = fDepth;
		p->emissions = SNOW_PER_SECOND;
		p->position = { fX, fY, fZ };
		for (int i = 0; i < maxParticles; i++) // DBPro fills the box before the first frame
			UpdateSnow(*p, 0.1f, p->emissions);
	}
}

// ---------------------------------------------------------------------------
// creation
// ---------------------------------------------------------------------------
void dbMakeParticles(int iID, int iImageIndex, int maxParticles, float fRadius)
{
	(void)maxParticles; // DBPro's vertex buffer size; the particle count is limited to 2048
	ParticleSystem* p = CreateSystem(iID);
	if (!p)
		return;
	p->image = iImageIndex;
	p->radius = fRadius;
	p->scale = { fRadius, fRadius, fRadius };
}

void dbMakeSnowParticles(int iID, int iImageIndex, int maxParticles, float fX, float fY, float fZ, float fWidth, float fHeight, float fDepth)
{
	MakeDriftFall(iID, iImageIndex, maxParticles, fX, fY, fZ, fWidth, fHeight, fDepth, false);
}

void dbMakeFireParticles(int iID, int iImageIndex, int maxParticles, float fX, float fY, float fZ, float fWidth, float fHeight, float fDepth)
{
	MakeDriftFall(iID, iImageIndex, maxParticles, fX, fY, fZ, fWidth, fHeight, fDepth, true);
}

void dbDeleteParticles(int iID)
{
	if (SystemOrError(iID))
		particleRef.erase(iID);
}

// ---------------------------------------------------------------------------
// placement
// ---------------------------------------------------------------------------
void dbPositionParticles(int iID, float fX, float fY, float fZ)
{
	if (ParticleSystem* p = SystemOrError(iID))
		p->position = { fX, fY, fZ };
}

void dbPositionParticles(int iID, int iVector)
{
	if (Vector3Exists(iVector))
	{
		Vector3 v = GetVector3(iVector);
		dbPositionParticles(iID, v.x, v.y, v.z);
	}
}

void dbRotateParticles(int iID, float fX, float fY, float fZ)
{
	if (ParticleSystem* p = SystemOrError(iID))
		p->rotation = { fX, fY, fZ };
}

void dbRotateParticles(int iID, int iVector)
{
	if (Vector3Exists(iVector))
	{
		Vector3 v = GetVector3(iVector);
		dbRotateParticles(iID, v.x, v.y, v.z);
	}
}

void dbPositionParticleEmissions(int iID, float fX, float fY, float fZ)
{
	ParticleSystem* p = SystemOrError(iID);
	if (!p || p->radius == 0.0f)
		return;
	// in the particle system's space, which is scaled by its radius
	p->emitPosition = { fX / p->radius, fY / p->radius, fZ / p->radius };
}

void dbSetVector3ToParticlesPosition(int iVector, int iID)
{
	if (ParticleSystem* p = SystemOrError(iID))
		if (Vector3Exists(iVector))
			SetVector3(iVector, p->position);
}

void dbSetVector3ToParticlesRotation(int iVector, int iID)
{
	if (ParticleSystem* p = SystemOrError(iID))
		if (Vector3Exists(iVector))
			SetVector3(iVector, p->rotation);
}

// ---------------------------------------------------------------------------
// behaviour
// ---------------------------------------------------------------------------
void dbColorParticles(int iID, int iRed, int iGreen, int iBlue)
{
	if (ParticleSystem* p = SystemOrError(iID))
		p->emitColor = { iRed / 255.0f, iGreen / 255.0f, iBlue / 255.0f, 1.0f };
}

void dbSetParticleEmissions(int iID, int iNumber)
{
	if (ParticleSystem* p = SystemOrError(iID))
		p->emissions = iNumber;
}

void dbSetParticleSpeed(int iID, float fTime)
{
	if (ParticleSystem* p = SystemOrError(iID))
		p->secsPerFrame = fTime;
}

void dbSetParticleVelocity(int iID, float fVelocity)
{
	if (ParticleSystem* p = SystemOrError(iID))
		p->emitVelocity = fVelocity;
}

void dbSetParticleGravity(int iID, float fGravity)
{
	if (ParticleSystem* p = SystemOrError(iID))
		p->gravity = fGravity;
}

void dbSetParticleChaos(int iID, float fChaos)
{
	if (ParticleSystem* p = SystemOrError(iID))
		p->chaos = fChaos / 1000.0f;
}

void dbSetParticleLife(int iID, int iLifeValue)
{
	if (ParticleSystem* p = SystemOrError(iID))
		p->life = iLifeValue;
}

void dbSetParticleFloor(int iID, int iFlag)
{
	if (ParticleSystem* p = SystemOrError(iID))
		p->floor = iFlag != 0;
}

void dbGhostParticlesOn(int iID, int iMode)
{
	if (ParticleSystem* p = SystemOrError(iID))
	{
		p->ghost = true;
		p->ghostMode = iMode;
	}
}

void dbGhostParticlesOn(int iID, int iMode, float fPercentage)
{
	ParticleSystem* p = SystemOrError(iID);
	if (p && fPercentage >= 0.0f && fPercentage <= 100.0f)
	{
		p->ghost = true;
		p->ghostMode = iMode;
		p->ghostPercentage = fPercentage;
	}
}

void dbGhostParticlesOff(int iID)
{
	if (ParticleSystem* p = SystemOrError(iID))
	{
		p->ghost = false;
		p->ghostMode = -1;
		p->ghostPercentage = -1.0f;
	}
}

void dbHideParticles(int iID)
{
	if (ParticleSystem* p = SystemOrError(iID))
		p->visible = false;
}

void dbShowParticles(int iID)
{
	if (ParticleSystem* p = SystemOrError(iID))
		p->visible = true;
}

// ---------------------------------------------------------------------------
// queries
// ---------------------------------------------------------------------------
bool dbParticlesExist(int iID)
{
	return FindSystem(iID) != nullptr;
}

float dbParticlesPositionX(int iID)
{
	ParticleSystem* p = SystemOrError(iID);
	return p ? p->position.x : 0.0f;
}

float dbParticlesPositionY(int iID)
{
	ParticleSystem* p = SystemOrError(iID);
	return p ? p->position.y : 0.0f;
}

float dbParticlesPositionZ(int iID)
{
	ParticleSystem* p = SystemOrError(iID);
	return p ? p->position.z : 0.0f;
}
