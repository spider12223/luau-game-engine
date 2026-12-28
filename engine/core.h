#pragma once
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>
#include <unordered_map>
#include <unordered_set>
#include <algorithm>

typedef uint32_t u32;
typedef uint8_t u8;

struct V3 {
	float x = 0, y = 0, z = 0;
	V3() {}
	V3(float a, float b, float c) : x(a), y(b), z(c) {}
	V3 operator+(V3 b) const { return { x + b.x, y + b.y, z + b.z }; }
	V3 operator-(V3 b) const { return { x - b.x, y - b.y, z - b.z }; }
	V3 operator*(float s) const { return { x * s, y * s, z * s }; }
	V3 operator*(V3 b) const { return { x * b.x, y * b.y, z * b.z }; }
	V3 operator-() const { return { -x, -y, -z }; }
	V3& operator+=(V3 b) { x += b.x; y += b.y; z += b.z; return *this; }
	float& operator[](int i) { return (&x)[i]; }
	float operator[](int i) const { return (&x)[i]; }
};
inline float dot(V3 a, V3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline V3 cross(V3 a, V3 b) { return { a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x }; }
inline float len(V3 a) { return sqrtf(dot(a, a)); }
inline V3 norm(V3 a) { float l = len(a); return l > 1e-9f ? a * (1 / l) : V3(0, 0, 0); }
inline V3 vmin(V3 a, V3 b) { return { std::min(a.x, b.x), std::min(a.y, b.y), std::min(a.z, b.z) }; }
inline V3 vmax(V3 a, V3 b) { return { std::max(a.x, b.x), std::max(a.y, b.y), std::max(a.z, b.z) }; }
inline float clampf(float v, float a, float b) { return v < a ? a : v > b ? b : v; }

struct CF {
	V3 p, x{ 1, 0, 0 }, y{ 0, 1, 0 }, z{ 0, 0, 1 };
	V3 dir(V3 v) const { return x * v.x + y * v.y + z * v.z; }
	V3 point(V3 v) const { return p + dir(v); }
	V3 idir(V3 v) const { return { dot(x, v), dot(y, v), dot(z, v) }; }
	V3 ipoint(V3 v) const { return idir(v - p); }
	CF operator*(const CF& b) const { CF r; r.p = point(b.p); r.x = dir(b.x); r.y = dir(b.y); r.z = dir(b.z); return r; }
	CF inverse() const { CF r; r.x = { x.x, y.x, z.x }; r.y = { x.y, y.y, z.y }; r.z = { x.z, y.z, z.z }; r.p = -idir(p); return r; }
};

struct M4 {
	float m[16] = { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1 };
	M4 operator*(const M4& b) const {
		M4 r;
		for (int i = 0; i < 4; i++) for (int j = 0; j < 4; j++) { float s = 0; for (int k = 0; k < 4; k++) s += m[i * 4 + k] * b.m[k * 4 + j]; r.m[i * 4 + j] = s; }
		return r;
	}
};
M4 invert(const M4& a);

double now();
void logf(const char* level, const char* cat, const char* fmt, ...);
void logOpen(const char* dir, bool test);
void logClose();
void logCrash();
extern int gErrors, gWarnings;

enum { F_SHADOW = 1, F_COLLIDE = 2, F_QUERY = 4, F_VIEW = 8, F_MIRROR = 16, F_GLASS = 32, F_DOUBLE = 64, F_NOREFLECT = 128, F_DYNAMIC = 256, F_HULL = 512 };

struct Vtx { V3 p, n; u32 c; };
struct Inst {
	int mesh = -1;
	CF cf;
	V3 scale{ 1, 1, 1 };
	float color[4] = { 1, 1, 1, 1 };
	float skin = 0, emissive = 0, coat = 0, sway = 0;
	u32 flags = F_SHADOW;
	V3 center;
	float radius = 0;
	bool alive = false, visible = true;
	int cx0 = 0, cx1 = -1, cz0 = 0, cz1 = -1;
	u32 stamp = 0;
};
struct MeshInfo { V3 lo, hi; int tris = 0; bool dbl = false; };
extern std::vector<Inst> gInst;
extern std::vector<MeshInfo> gMesh;

struct Light { V3 p; float range; V3 color; float spot; V3 dir; float cosA; };
struct Volume { V3 p; float r; V3 color; float density; };
struct Env {
	V3 sun{ 0.4f, 0.5f, 0.6f }; float sunPower = 5;
	V3 sunColor{ 1, 0.9f, 0.75f };
	V3 top{ 0.2f, 0.4f, 0.8f }, hor{ 0.6f, 0.7f, 0.8f }, ground{ 0.2f, 0.18f, 0.14f };
	float ambient = 0.8f;
	float mist = 0.0012f, fog = 0.0012f, fogFall = 0.012f, fogMax = 0.96f, fogGlow = 0.35f;
	V3 fogColor{ 0.55f, 0.66f, 0.78f };
	float shafts = 1;
	float saturation = 1.05f, contrast = 0.2f, exposure = 1, vignette = 0.35f, grain = 0.012f, hurt = 0, blur = 0;
	V3 shadowTint{ 0.94f, 0.98f, 1.06f }, lightTint{ 1.04f, 1.01f, 0.95f };
	V3 wind{ 1, 0, 0.4f };
	float grassDist = 150, hide = 0, scale = 1, detail = 1, shade = 3, wet = 0, lamps = 0, disc = 1;
	V3 skyA{ 0, 0, 0 }, skyB{ 0, 0, 1 }, skyTurn{ 1, 0, 0 }, skyTint{ 1, 1, 1 };
};
struct Part { V3 p, v, ax; float size0, size1, life, age, rot, spin, drag, grav, alpha, stretch, sprite, additive, lit, soft; V3 c0, c1; float seed; };
struct UiQuad { float rect[4], uv[4], color[4], k[4]; int tex; };

struct Gfx {
	int w = 1600, h = 900, rw = 0, rh = 0; float scaled = 1;
	bool vsync = false;
	Env env;
	CF cam; float fov = 70, viewFov = 60;
	bool mirrorOn = false; float mirrorY = 0;
	std::vector<Light> lights;
	std::vector<Volume> volumes;
	std::vector<Part> parts;
	std::vector<UiQuad> ui;
	int draws = 0, tris = 0, drawn = 0, blades = 0;
	double gpuMs[12] = {}, cpuMs = 0; int shown = 0;
	bool init(HWND hwnd, int w, int h);
	void resize(int w, int h);
	int mesh(const std::vector<Vtx>& v, const std::vector<u32>& i, bool dbl, bool plain = false);
	void meshFree(int k);
	int skinBytes();
	void skinPack(const u8* albedo, const u8* normal, const u8* rm, u8* out);
	int skin(const char* name, const u8* packed);
	void wall(int image);
	void terrain(int64_t key, float x0, float z0, float res, int n, const float* h, const u8* mats, int level);
	void terrainFree(int64_t key);
	int image(int w, int h);
	int photo(const char* path, int& w, int& h);
	int person(const char* path);
	bool sky(int k, const char* path, float peak, const V3* sh);
	void imageSet(int id, const u8* px, int x = 0, int y = 0, int bw = 0, int bh = 0); int imageW(int id); int imageH(int id);
	void frame(double time);
	bool shot(const char* path);
	float textWidth(const char* s, float size, int font);
	void text(const char* s, float x, float y, float size, const float* color, int font, float outline, float rot = 0);
};
extern Gfx gfx;
extern const char* gPassNames[12];

void worldUpdate(int id);
void worldRemove(int id);
struct Hit { bool ok = false; float t = 0; V3 p, n; int id = -1; };
Hit worldRay(V3 o, V3 d, float maxT, u32 mask);
bool terrainHeight(float x, float z, float& h, V3* n);
void terrainStore(int64_t key, float x0, float z0, float res, int n, const float* h);
void terrainDrop(int64_t key);
struct Body { V3 p, v; bool grounded = false; float r = 1, height = 5; int ground = -1; };
void bodyMove(Body& b, float dt, float step);
struct Touch { V3 p, n; float depth; int id; };
int boxTouch(const CF& c, V3 h, int skip, Touch* out, int room);
CF spun(CF q, V3 rate, float dt);
struct Rigid { V3 p, v, w, half; CF r; float calm = 0; bool rest = false; int on = -1; float onY = 0; };
void rigidStep(Rigid& b, float h, float gravity);
bool stillThere(int id, float y);

bool audioInit(const char* dir);
int audioPlay(const char* name, const V3* pos, float vol, float pitch, bool loop, float nearD, float farD);
void audioSet(int h, float vol, float pitch, const V3* pos);
void audioStop(int h, float fade);
void audioFrame(const CF& cam, float dt, float muffle, float master);
float audioLength(const char* name);
void audioClose();
void audioMute(bool keep = false);

struct Input { bool down[256] = {}, pressed[256] = {}, released[256] = {}; float mx = 0, my = 0, dx = 0, dy = 0, wheel = 0; bool locked = false, focused = true; std::string typed; };
extern Input gIn;

bool scriptInit(const char* root, const std::vector<std::string>& args);
bool scriptFrame(double dt);
void scriptClose();
size_t scriptMemory();
extern bool gQuit;
struct Mail { int id, kind; std::string data; };
void scriptOrder(const std::string& text);
bool scriptPilot(std::string& answer);
std::string scriptDescribe(); std::string scriptSaid();
void scriptRemote();
std::string gameInfo(const char* key, const char* other);
void tapeStart(); void tapeStop(); void tapeFrame(double dt, double real); double tapeTime(); void tapeOverlay(); std::string tapeSave(const char* why, bool wait = false); void tapeCrash(); void tapeLine(const char* s);
bool tapeWants(); void tapePicture(double t, int w, int h, const u8* rgba, int pitch);
void remoteOpen(const std::string& name, bool live); bool remoteTurn(); void remoteClose();
bool netServe(int port);
bool netHost(const std::string& code, u32 build);
bool netMeet(const std::string& code, u32 build, double patience);
void netShut();
std::string netCode();
void netPump();
void netRough(double lag, int loss, int quiet);
void netClose();
const char* netState(std::string& why);
int netTell(int id, double& ping, size_t& waiting, double& silent);
bool netJoin(int port);
void netPost(int id, const char* p, size_t n);
void netMail(std::vector<Mail>& got);
