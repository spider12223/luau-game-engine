#include "core.h"
#include "lua.h"
#include "lualib.h"
#include "luacode.h"
#include "luacodegen.h"
#pragma comment(lib, "winmm.lib")

static lua_State* G = nullptr; static std::string rootDir; static std::vector<std::string> argv_; static int frameRef = LUA_NOREF; static double clock_ = 0;
enum { T_CF = 1, T_COL = 2, T_V2 = 3, T_RNG = 4 };
struct Col { float r, g, b; }; struct V2 { float x, y; }; struct Rng { uint64_t s, inc; };
static std::vector<int> freeInst; static std::vector<Body> bodies; static int cubeMesh = -1;

static V3 v3(lua_State* L, int i) { const float* f = luaL_checkvector(L, i); return { f[0], f[1], f[2] }; }
static V3 v3o(lua_State* L, int i, V3 d) { return lua_isvector(L, i) ? v3(L, i) : d; }
static void pushv(lua_State* L, V3 v) { lua_pushvector(L, v.x, v.y, v.z); }
template <class T> static T* ud(lua_State* L, int i, int tag, const char* n) { T* p = (T*)lua_touserdatatagged(L, i, tag); if (!p) luaL_typeerrorL(L, i, n); return p; }
template <class T> static void pushud(lua_State* L, const T& v, int tag) { *(T*)lua_newuserdatataggedwithmetatable(L, sizeof(T), tag) = v; }
static CF& cf(lua_State* L, int i) { return *ud<CF>(L, i, T_CF, "CFrame"); }
static Col& col(lua_State* L, int i) { return *ud<Col>(L, i, T_COL, "Color3"); }
static float num(lua_State* L, int i) { return (float)luaL_checknumber(L, i); }
static float numo(lua_State* L, int i, float d) { return (float)luaL_optnumber(L, i, d); }
static bool eq(const char* a, const char* b) { return !strcmp(a, b); }

static int vecIndex(lua_State* L) {
	V3 v = v3(L, 1); const char* k = luaL_checkstring(L, 2);
	if (eq(k, "Magnitude")) lua_pushnumber(L, len(v)); else if (eq(k, "Unit")) pushv(L, norm(v)); else if (eq(k, "X")) lua_pushnumber(L, v.x); else if (eq(k, "Y")) lua_pushnumber(L, v.y); else if (eq(k, "Z")) lua_pushnumber(L, v.z);
	else luaL_error(L, "%s is not a member of Vector3", k);
	return 1;
}
static int vecCall(lua_State* L) {
	const char* k = lua_namecallatom(L, nullptr); V3 a = v3(L, 1);
	if (eq(k, "Dot")) lua_pushnumber(L, dot(a, v3(L, 2))); else if (eq(k, "Cross")) pushv(L, cross(a, v3(L, 2))); else if (eq(k, "Lerp")) { V3 b = v3(L, 2); float t = num(L, 3); pushv(L, a + (b - a) * t); }
	else if (eq(k, "Min")) pushv(L, vmin(a, v3(L, 2))); else if (eq(k, "Max")) pushv(L, vmax(a, v3(L, 2)));
	else luaL_error(L, "%s is not a method of Vector3", k);
	return 1;
}
static int vecNew(lua_State* L) { lua_pushvector(L, numo(L, 1, 0), numo(L, 2, 0), numo(L, 3, 0)); return 1; }

static CF angles(float x, float y, float z) {
	float a = cosf(x), b = sinf(x), c = cosf(y), d = sinf(y), e = cosf(z), f = sinf(z); CF r;
	r.x = { c * e, a * f + b * d * e, b * f - a * d * e }; r.y = { -c * f, a * e - b * d * f, b * e + a * d * f }; r.z = { d, -b * c, a * c }; return r;
}
static CF lookAt(V3 p, V3 t, V3 up) { CF r; r.p = p; V3 f = norm(t - p); if (len(f) < .5f) return r; r.z = -f; V3 x = cross(f, up); if (len(x) < 1e-4f) x = cross(f, fabsf(f.x) < .9f ? V3(1, 0, 0) : V3(0, 0, 1)); r.x = norm(x); r.y = cross(r.z, r.x); return r; }
static int cfNew(lua_State* L) {
	CF r; int n = lua_gettop(L);
	if (n == 1) r.p = v3(L, 1); else if (n == 2) r = lookAt(v3(L, 1), v3(L, 2), { 0, 1, 0 }); else if (n >= 3) r.p = { num(L, 1), num(L, 2), num(L, 3) };
	if (n == 12) { r.x = { num(L, 4), num(L, 7), num(L, 10) }; r.y = { num(L, 5), num(L, 8), num(L, 11) }; r.z = { num(L, 6), num(L, 9), num(L, 12) }; }
	pushud(L, r, T_CF); return 1;
}
static int cfAngles(lua_State* L) { pushud(L, angles(num(L, 1), num(L, 2), num(L, 3)), T_CF); return 1; }
static int cfYXZ(lua_State* L) { pushud(L, angles(0, num(L, 2), 0) * angles(num(L, 1), 0, 0) * angles(0, 0, num(L, 3)), T_CF); return 1; }
static int cfLook(lua_State* L) { pushud(L, lookAt(v3(L, 1), v3(L, 2), v3o(L, 3, { 0, 1, 0 })), T_CF); return 1; }
static int cfAlong(lua_State* L) { V3 p = v3(L, 1); pushud(L, lookAt(p, p + v3(L, 2), v3o(L, 3, { 0, 1, 0 })), T_CF); return 1; }
static int cfMatrix(lua_State* L) { CF r; r.p = v3(L, 1); r.x = v3(L, 2); r.y = v3(L, 3); r.z = lua_isvector(L, 4) ? v3(L, 4) : cross(r.x, r.y); pushud(L, r, T_CF); return 1; }
static int cfAxis(lua_State* L) { V3 a = norm(v3(L, 1)); float t = num(L, 2), c = cosf(t), s = sinf(t), k = 1 - c; CF r; r.x = { a.x * a.x * k + c, a.x * a.y * k + a.z * s, a.x * a.z * k - a.y * s }; r.y = { a.x * a.y * k - a.z * s, a.y * a.y * k + c, a.y * a.z * k + a.x * s }; r.z = { a.x * a.z * k + a.y * s, a.y * a.z * k - a.x * s, a.z * a.z * k + c }; pushud(L, r, T_CF); return 1; }
static int cfIndex(lua_State* L) {
	CF& c = cf(L, 1); const char* k = luaL_checkstring(L, 2);
	if (eq(k, "Position") || eq(k, "p")) pushv(L, c.p); else if (eq(k, "LookVector")) pushv(L, -c.z); else if (eq(k, "RightVector") || eq(k, "XVector")) pushv(L, c.x); else if (eq(k, "UpVector") || eq(k, "YVector")) pushv(L, c.y); else if (eq(k, "ZVector")) pushv(L, c.z);
	else if (eq(k, "X")) lua_pushnumber(L, c.p.x); else if (eq(k, "Y")) lua_pushnumber(L, c.p.y); else if (eq(k, "Z")) lua_pushnumber(L, c.p.z); else if (eq(k, "Rotation")) { CF r = c; r.p = V3(); pushud(L, r, T_CF); }
	else luaL_error(L, "%s is not a member of CFrame", k);
	return 1;
}
static int cfMul(lua_State* L) { CF& a = cf(L, 1); if (lua_isvector(L, 2)) pushv(L, a.point(v3(L, 2))); else pushud(L, a * cf(L, 2), T_CF); return 1; }
static int cfAdd(lua_State* L) { CF r = cf(L, 1); r.p += v3(L, 2); pushud(L, r, T_CF); return 1; }
static int cfSub(lua_State* L) { CF r = cf(L, 1); r.p = r.p - v3(L, 2); pushud(L, r, T_CF); return 1; }
static CF slerp(const CF& a, const CF& b, float t) {
	CF d = a.inverse() * b; float c = clampf((d.x.x + d.y.y + d.z.z - 1) * .5f, -1, 1), th = acosf(c); CF r; r.p = a.p + (b.p - a.p) * t; CF ra = a; ra.p = V3();
	if (th < 1e-4f) { r.x = a.x; r.y = a.y; r.z = a.z; return r; }
	V3 ax = { d.y.z - d.z.y, d.z.x - d.x.z, d.x.y - d.y.x }; ax = norm(ax); if (len(ax) < .5f) ax = { 0, 1, 0 };
	float q = th * t, cs = cosf(q), s = sinf(q), k = 1 - cs; CF m; m.x = { ax.x * ax.x * k + cs, ax.x * ax.y * k + ax.z * s, ax.x * ax.z * k - ax.y * s }; m.y = { ax.x * ax.y * k - ax.z * s, ax.y * ax.y * k + cs, ax.y * ax.z * k + ax.x * s }; m.z = { ax.x * ax.z * k + ax.y * s, ax.y * ax.z * k - ax.x * s, ax.z * ax.z * k + cs };
	CF o = ra * m; r.x = norm(o.x); r.y = norm(o.y); r.z = norm(o.z); return r;
}
static int cfCall(lua_State* L) {
	const char* k = lua_namecallatom(L, nullptr); CF& c = cf(L, 1);
	if (eq(k, "Inverse")) pushud(L, c.inverse(), T_CF); else if (eq(k, "VectorToWorldSpace")) pushv(L, c.dir(v3(L, 2))); else if (eq(k, "PointToWorldSpace")) pushv(L, c.point(v3(L, 2))); else if (eq(k, "PointToObjectSpace")) pushv(L, c.ipoint(v3(L, 2))); else if (eq(k, "VectorToObjectSpace")) pushv(L, c.idir(v3(L, 2)));
	else if (eq(k, "ToObjectSpace")) pushud(L, c.inverse() * cf(L, 2), T_CF); else if (eq(k, "ToWorldSpace")) pushud(L, c * cf(L, 2), T_CF); else if (eq(k, "Lerp")) pushud(L, slerp(c, cf(L, 2), num(L, 3)), T_CF);
	else luaL_error(L, "%s is not a method of CFrame", k);
	return 1;
}
static int colNew(lua_State* L) { pushud(L, Col{ numo(L, 1, 0), numo(L, 2, 0), numo(L, 3, 0) }, T_COL); return 1; }
static int colRGB(lua_State* L) { pushud(L, Col{ num(L, 1) / 255, num(L, 2) / 255, num(L, 3) / 255 }, T_COL); return 1; }
static int colHSV(lua_State* L) { float h = num(L, 1) * 6, s = num(L, 2), v = num(L, 3); auto f = [&](float n) { float k = fmodf(n + h, 6); return v - v * s * std::max(0.f, std::min({ k, 4 - k, 1.f })); }; pushud(L, Col{ f(5), f(3), f(1) }, T_COL); return 1; }
static int colIndex(lua_State* L) { Col& c = col(L, 1); const char* k = luaL_checkstring(L, 2); lua_pushnumber(L, *k == 'R' ? c.r : *k == 'G' ? c.g : c.b); return 1; }
static int colCall(lua_State* L) { const char* k = lua_namecallatom(L, nullptr); if (!eq(k, "Lerp")) luaL_error(L, "%s is not a method of Color3", k); Col a = col(L, 1), b = col(L, 2); float t = num(L, 3); pushud(L, Col{ a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t }, T_COL); return 1; }
static int v2New(lua_State* L) { pushud(L, V2{ numo(L, 1, 0), numo(L, 2, 0) }, T_V2); return 1; }
static int v2Index(lua_State* L) { V2& v = *ud<V2>(L, 1, T_V2, "Vector2"); const char* k = luaL_checkstring(L, 2); lua_pushnumber(L, *k == 'X' ? v.x : *k == 'Y' ? v.y : sqrtf(v.x * v.x + v.y * v.y)); return 1; }
static u32 pcg(Rng& r) { uint64_t o = r.s; r.s = o * 6364136223846793005ull + (r.inc | 1); u32 x = (u32)(((o >> 18) ^ o) >> 27), q = (u32)(o >> 59); return (x >> q) | (x << ((32 - q) & 31)); }
static int rngNew(lua_State* L) { Rng r{ 0, 105 }; pcg(r); r.s += (uint64_t)(int64_t)luaL_optnumber(L, 1, now() * 1e6); pcg(r); pushud(L, r, T_RNG); return 1; }
static int rngCall(lua_State* L) {
	const char* k = lua_namecallatom(L, nullptr); Rng& r = *ud<Rng>(L, 1, T_RNG, "Random");
	if (eq(k, "NextNumber")) { double u = (((uint64_t)pcg(r) << 21) ^ (pcg(r) >> 11)) / 9007199254740992.0, a = luaL_optnumber(L, 2, 0), b = luaL_optnumber(L, 3, 1); lua_pushnumber(L, a + (b - a) * u); }
	else if (eq(k, "NextInteger")) { int a = luaL_checkinteger(L, 2), b = luaL_checkinteger(L, 3); lua_pushinteger(L, a + (int)(((uint64_t)pcg(r) * (uint64_t)(b - a + 1)) >> 32)); }
	else if (eq(k, "NextUnitVector")) { float z = pcg(r) / 2147483648.f - 1, t = pcg(r) / 4294967296.f * 6.2831853f, q = sqrtf(std::max(0.f, 1 - z * z)); pushv(L, { q * cosf(t), z, q * sinf(t) }); }
	else luaL_error(L, "%s is not a method of Random", k);
	return 1;
}

static int hLog(lua_State* L) { logf(luaL_checkstring(L, 1), luaL_checkstring(L, 2), "%s", luaL_checkstring(L, 3)); return 0; }
static int hPrint(lua_State* L) { std::string s; for (int i = 1; i <= lua_gettop(L); i++) { size_t n; const char* t = luaL_tolstring(L, i, &n); if (i > 1) s += " "; s.append(t, n); lua_pop(L, 1); } logf("INFO", "script", "%s", s.c_str()); return 0; }
static int hWarn(lua_State* L) { std::string s; for (int i = 1; i <= lua_gettop(L); i++) { size_t n; const char* t = luaL_tolstring(L, i, &n); if (i > 1) s += " "; s.append(t, n); lua_pop(L, 1); } logf("WARN", "script", "%s", s.c_str()); return 0; }
static int hMesh(lua_State* L) {
	int nv = lua_objlen(L, 1), nt = lua_objlen(L, 4); std::vector<Vtx> v(nv); std::vector<u32> ix; ix.reserve(nt * 3);
	for (int i = 0; i < nv; i++) {
		lua_rawgeti(L, 1, i + 1); v[i].p = v3(L, -1); lua_rawgeti(L, 2, i + 1); v[i].n = v3(L, -1); lua_rawgeti(L, 3, i + 1); Col& c = col(L, -1); lua_pop(L, 3);
		v[i].c = (u32)(clampf(c.r, 0, 1) * 255) | (u32)(clampf(c.g, 0, 1) * 255) << 8 | (u32)(clampf(c.b, 0, 1) * 255) << 16 | 0xff000000;
		if (lua_istable(L, 6)) { lua_rawgeti(L, 6, i + 1); if (lua_isnumber(L, -1)) v[i].c = (v[i].c & 0xffffff) | (u32)lua_tointeger(L, -1) << 24; lua_pop(L, 1); }
	}
	for (int i = 0; i < nt; i++) { lua_rawgeti(L, 4, i + 1); for (int k = 1; k <= 3; k++) { lua_rawgeti(L, -1, k); ix.push_back((u32)lua_tointeger(L, -1) - 1); lua_pop(L, 1); } lua_pop(L, 1); }
	for (u32 i : ix) if (i >= (u32)nv) luaL_error(L, "triangle points at a missing corner");
	if (ix.empty()) luaL_error(L, "empty mesh");
	int id = gfx.mesh(v, ix, lua_toboolean(L, 5)); lua_pushinteger(L, id); pushv(L, gMesh[id].lo); pushv(L, gMesh[id].hi); return 3;
}
static int hSkinPack(lua_State* L) { size_t n; const u8* b[3]; for (int i = 0; i < 3; i++) { b[i] = (const u8*)luaL_checkbuffer(L, 1 + i, &n); if (n != 512 * 512 * 4) luaL_error(L, "skin image has the wrong size"); } gfx.skinPack(b[0], b[1], b[2], (u8*)lua_newbuffer(L, gfx.skinBytes())); return 1; }
static int hSkin(lua_State* L) { size_t n; const u8* b = (const u8*)luaL_checkbuffer(L, 2, &n); size_t at = luaL_checkinteger(L, 3); if (at + gfx.skinBytes() > n) luaL_error(L, "skin data too small"); lua_pushinteger(L, gfx.skin(luaL_checkstring(L, 1), b + at) + 1); return 1; }
static int hWall(lua_State* L) { gfx.wall(luaL_checkinteger(L, 1)); return 0; }
static std::unordered_map<int, std::pair<std::vector<Vtx>, std::vector<u32>>> kept;
static Inst& inst(lua_State* L, int i) { int id = luaL_checkinteger(L, i); if (id < 1 || id > (int)gInst.size() || !gInst[id - 1].alive) luaL_error(L, "object %d does not exist", id); return gInst[id - 1]; }
static void look(lua_State* L, Inst& q, int at) { Col& c = col(L, at); q.color[0] = c.r * c.r; q.color[1] = c.g * c.g; q.color[2] = c.b * c.b; }
static int hSpawn(lua_State* L) {
	int m = luaL_checkinteger(L, 1); if (m < 0 || m >= (int)gMesh.size()) luaL_error(L, "mesh %d does not exist", m);
	Inst q; q.mesh = m; q.cf = cf(L, 2); q.scale = v3o(L, 3, { 1, 1, 1 }); if (!lua_isnoneornil(L, 4)) look(L, q, 4); q.skin = numo(L, 5, 0); q.flags = (u32)luaL_optinteger(L, 6, F_SHADOW); q.emissive = numo(L, 7, 0); q.coat = numo(L, 8, 0); q.sway = numo(L, 9, 0); q.color[3] = numo(L, 10, 1); q.visible = !lua_toboolean(L, 11); q.alive = true;
	int id; if (freeInst.empty()) { id = (int)gInst.size(); gInst.push_back(q); } else { id = freeInst.back(); freeInst.pop_back(); q.stamp = 0; gInst[id] = q; }
	worldUpdate(id); lua_pushinteger(L, id + 1); return 1;
}
static int hRemove(lua_State* L) { Inst& q = inst(L, 1); int id = (int)(&q - gInst.data()); worldRemove(id); q.alive = false; freeInst.push_back(id); return 0; }
static int hMove(lua_State* L) { Inst& q = inst(L, 1); q.cf = cf(L, 2); if (lua_isvector(L, 3)) q.scale = v3(L, 3); worldUpdate((int)(&q - gInst.data())); return 0; }
static int hLook(lua_State* L) { Inst& q = inst(L, 1); if (!lua_isnoneornil(L, 2)) look(L, q, 2); if (!lua_isnoneornil(L, 3)) q.emissive = num(L, 3); if (!lua_isnoneornil(L, 4)) q.color[3] = num(L, 4); if (!lua_isnoneornil(L, 5)) q.skin = num(L, 5); if (!lua_isnoneornil(L, 6)) q.coat = num(L, 6); return 0; }
static int hShow(lua_State* L) { inst(L, 1).visible = lua_toboolean(L, 2); return 0; }
static int hFlags(lua_State* L) { Inst& q = inst(L, 1); int id = (int)(&q - gInst.data()); worldRemove(id); q.flags = (u32)luaL_checkinteger(L, 2); q.cx0 = 0; q.cx1 = -1; q.cz0 = 0; q.cz1 = -1; worldUpdate(id); return 0; }
static int hRay(lua_State* L) {
	V3 o = v3(L, 1), d = v3(L, 2); float l = len(d); if (l < 1e-5f) return 0; Hit h = worldRay(o, d * (1 / l), l, (u32)luaL_optinteger(L, 3, F_QUERY)); if (!h.ok) return 0;
	pushv(L, h.p); pushv(L, h.n); lua_pushinteger(L, h.id + 1); lua_pushnumber(L, h.t); return 4;
}
static V3 halfOf(const Inst& q) { const MeshInfo& m = gMesh[q.mesh]; return (m.hi - m.lo) * .5f * q.scale; }
static int hWhat(lua_State* L) {
	float far_ = numo(L, 1, 600); std::string s; char b[400];
	for (u32 mask : { F_QUERY, F_COLLIDE }) {
		const char* who = mask == F_QUERY ? "a shot" : "a person"; Hit h = worldRay(gfx.cam.p, -gfx.cam.z, far_, mask); if (!h.ok) { snprintf(b, sizeof b, "%s hits nothing within %.0f\n", who, far_); s += b; continue; }
		snprintf(b, sizeof b, "%s hits %s at %.1f %.1f %.1f, %.1f away", who, h.id < 0 ? "the ground" : ("object " + std::to_string(h.id + 1)).c_str(), h.p.x, h.p.y, h.p.z, h.t); s += b;
		if (h.id >= 0) { const Inst& q = gInst[h.id]; V3 k = halfOf(q) * 2; snprintf(b, sizeof b, ", its box is %.1f x %.1f x %.1f around %.1f %.1f %.1f, mesh %d, flags %u%s", k.x, k.y, k.z, q.center.x, q.center.y, q.center.z, q.mesh, q.flags, !q.visible ? ", hidden" : q.color[3] <= 0 ? ", alpha 0" : ""); s += b; }
		s += "\n";
	}
	s.pop_back(); lua_pushlstring(L, s.data(), s.size()); return 1;
}
static int hServe(lua_State* L) { lua_pushboolean(L, netServe(luaL_checkinteger(L, 1))); return 1; }
static int hJoin(lua_State* L) { lua_pushboolean(L, netJoin(luaL_checkinteger(L, 1))); return 1; }
static int hPost(lua_State* L) { size_t n; const char* p = (const char*)luaL_checkbuffer(L, 2, &n); size_t k = (size_t)luaL_optinteger(L, 3, (int)n); netPost(luaL_checkinteger(L, 1), p, k < n ? k : n); return 0; }
static int hHost(lua_State* L) { if (lua_isnoneornil(L, 1)) { netShut(); return 0; } lua_pushboolean(L, netHost(luaL_checkstring(L, 1), (u32)luaL_checkinteger(L, 2))); return 1; }
static int hRough(lua_State* L) { netRough(num(L, 1), luaL_checkinteger(L, 2), luaL_optinteger(L, 3, 0)); return 0; }
static int hCode(lua_State* L) { std::string c = netCode(); lua_pushlstring(L, c.data(), c.size()); return 1; }
static int hMeet(lua_State* L) { lua_pushboolean(L, netMeet(luaL_checkstring(L, 1), (u32)luaL_checkinteger(L, 2), numo(L, 3, 26))); return 1; }
static int hOnline(lua_State* L) { netPump(); std::string w; lua_pushstring(L, netState(w)); lua_pushlstring(L, w.data(), w.size()); return 2; }
static int hPing(lua_State* L) { double p, s; size_t n; if (!netTell(luaL_checkinteger(L, 1), p, n, s)) return 0; lua_pushnumber(L, p); lua_pushnumber(L, (double)n); lua_pushnumber(L, s); return 3; }
static int hTyped(lua_State* L) { lua_pushlstring(L, gIn.typed.data(), gIn.typed.size()); return 1; }
static int hClip(lua_State* L) {
	if (!OpenClipboard(nullptr)) return 0;
	if (lua_isstring(L, 1)) { size_t n; const char* s = luaL_checklstring(L, 1, &n); EmptyClipboard(); HGLOBAL h = GlobalAlloc(GMEM_MOVEABLE, n + 1); memcpy(GlobalLock(h), s, n + 1); GlobalUnlock(h); if (!SetClipboardData(CF_TEXT, h)) GlobalFree(h); CloseClipboard(); return 0; }
	HANDLE h = GetClipboardData(CF_TEXT); const char* s = h ? (const char*)GlobalLock(h) : nullptr; if (s) { lua_pushlstring(L, s, strnlen(s, std::min<size_t>(GlobalSize(h), 200))); GlobalUnlock(h); } CloseClipboard(); return s ? 1 : 0;
}
static int hMail(lua_State* L) {
	std::vector<Mail> got; netMail(got); lua_createtable(L, (int)got.size() * 3, 0); int k = 0;
	for (Mail& m : got) { lua_pushinteger(L, m.id); lua_rawseti(L, -2, ++k); lua_pushinteger(L, m.kind); lua_rawseti(L, -2, ++k); void* b = lua_newbuffer(L, m.data.size()); if (m.data.size()) memcpy(b, m.data.data(), m.data.size()); lua_rawseti(L, -2, ++k); }
	return 1;
}
static int hTerrain(lua_State* L) {
	int64_t k = (int64_t)luaL_checknumber(L, 1); int n = luaL_checkinteger(L, 5); size_t a, b; float* h = (float*)luaL_checkbuffer(L, 6, &a); u8* m = (u8*)luaL_checkbuffer(L, 7, &b);
	if (a < (size_t)(n + 3) * (n + 3) * 4 || b < (size_t)(n + 1) * (n + 1) * 8) luaL_error(L, "terrain buffers too small");
	int f = (int)numo(L, 8, 0); gfx.terrain(k, num(L, 2), num(L, 3), num(L, 4), n, h, m, f); if (!f) terrainStore(k, num(L, 2), num(L, 3), num(L, 4), n, h); return 0;
}
static int hTerrainFree(lua_State* L) { int64_t k = (int64_t)luaL_checknumber(L, 1); gfx.terrainFree(k); terrainDrop(k); return 0; }
static int hHeight(lua_State* L) { float h; V3 n; if (!terrainHeight(num(L, 1), num(L, 2), h, &n)) return 0; lua_pushnumber(L, h); pushv(L, n); return 2; }
static int hBody(lua_State* L) { Body b; b.p = v3(L, 1); b.r = numo(L, 2, 1); b.height = numo(L, 3, 5); bodies.push_back(b); lua_pushinteger(L, (int)bodies.size()); return 1; }
static int hStep(lua_State* L) {
	int i = luaL_checkinteger(L, 1); if (i < 1 || i > (int)bodies.size()) luaL_error(L, "body %d does not exist", i); Body& b = bodies[i - 1]; b.v = v3(L, 2); if (lua_isvector(L, 4)) { b.p = v3(L, 4); b.grounded = false; } if (lua_isnumber(L, 5)) b.height = num(L, 5);
	bodyMove(b, num(L, 3), 2); pushv(L, b.p); pushv(L, b.v); lua_pushboolean(L, b.grounded); lua_pushinteger(L, b.ground + 1); return 4;
}
static float field(lua_State* L, int t, const char* k, float d) { lua_getfield(L, t, k); float v = lua_isnumber(L, -1) ? (float)lua_tonumber(L, -1) : d; lua_pop(L, 1); return v; }
static V3 fieldc(lua_State* L, int t, const char* k, V3 d) { lua_getfield(L, t, k); if (Col* c = (Col*)lua_touserdatatagged(L, -1, T_COL)) d = { c->r, c->g, c->b }; else if (lua_isvector(L, -1)) d = v3(L, -1); lua_pop(L, 1); return d; }
struct Kind { float size0, size1, life0, life1, spd0, spd1, spread, drag, grav, alpha, spin, stretch, sprite, additive, lit, soft, area, sky; V3 c0, c1; };
static std::vector<Kind> kinds; static Rng prng{ 1, 7 }; static float r01() { return pcg(prng) / 4294967296.f; }
static int hKind(lua_State* L) {
	static const char* names[] = { "size0", "size1", "life0", "life1", "speed0", "speed1", "spread", "drag", "gravity", "alpha", "spin", "stretch", "sprite", "additive", "lit", "soft", "area", "sky", "color0", "color1" };
	luaL_checktype(L, 1, LUA_TTABLE); lua_pushnil(L); while (lua_next(L, 1)) { lua_pop(L, 1); bool ok = false; for (const char* n : names) ok = ok || lua_type(L, -1) == LUA_TSTRING && eq(lua_tostring(L, -1), n); if (!ok) luaL_error(L, "kind has no field %s", luaL_tolstring(L, -1, nullptr)); }
	Kind k; auto f = [&](const char* n, float d) { return field(L, 1, n, d); };
	k.size0 = f("size0", 1); k.size1 = f("size1", k.size0); k.life0 = f("life0", 1); k.life1 = f("life1", k.life0); k.spd0 = f("speed0", 0); k.spd1 = f("speed1", k.spd0); k.spread = f("spread", 0); k.drag = f("drag", 0); k.grav = f("gravity", 0); k.alpha = f("alpha", 1); k.spin = f("spin", 0); k.stretch = f("stretch", 0); k.sprite = f("sprite", 0); k.additive = f("additive", 0); k.lit = f("lit", 0); k.soft = f("soft", 1); k.area = f("area", 0); k.sky = f("sky", 0);
	k.c0 = fieldc(L, 1, "color0", { 1, 1, 1 }); k.c1 = fieldc(L, 1, "color1", k.c0); kinds.push_back(k); lua_pushinteger(L, (int)kinds.size()); return 1;
}
static void emitKind(int i, V3 p, V3 d, float cnt, float sc, V3 inh) {
	const Kind& k = kinds[i - 1]; int n = (int)cnt + (r01() < cnt - (int)cnt ? 1 : 0);
	for (int q = 0; q < n && gfx.parts.size() < 11000; q++) {
		Part a; V3 rnd = norm({ r01() * 2 - 1, r01() * 2 - 1, r01() * 2 - 1 }); a.p = p + rnd * (k.area * sc * cbrtf(r01())); float sp = (k.spd0 + (k.spd1 - k.spd0) * r01()) * sc; a.v = norm(d + rnd * k.spread) * sp + inh; a.ax = V3(); float s = sc * (.75f + r01() * .5f);
		a.size0 = k.size0 * s; a.size1 = k.size1 * s; a.life = k.life0 + (k.life1 - k.life0) * r01(); a.age = 0; a.rot = r01() * 6.283f; a.spin = (r01() * 2 - 1) * k.spin; a.drag = k.drag; a.grav = k.grav; a.alpha = k.alpha; a.stretch = k.stretch; a.sprite = k.sprite; a.additive = k.additive; a.lit = k.lit; a.soft = k.soft; a.c0 = k.c0; a.c1 = k.c1; a.seed = r01();
		if (k.sky) { if (worldRay(a.p, { 0, 1, 0 }, 90, F_QUERY).ok) continue; float go = len(a.v); Hit h = worldRay(a.p, a.v * (1 / go), go * a.life, F_QUERY); if (h.ok) a.life = fmaxf(h.t / go, .05f); }
		gfx.parts.push_back(a);
	}
}
static int hEmit(lua_State* L) { int i = luaL_checkinteger(L, 1); if (i < 1 || i > (int)kinds.size()) luaL_error(L, "particle kind %d does not exist", i); emitKind(i, v3(L, 2), norm(v3o(L, 3, { 0, 1, 0 })), numo(L, 4, 1), numo(L, 5, 1), v3o(L, 6, {})); return 0; }
static int hBeam(lua_State* L) { V3 a = v3(L, 1), b = v3(L, 2); Part p = {}; p.p = (a + b) * .5f; p.ax = b - a; p.size0 = p.size1 = num(L, 3); Col& c = col(L, 4); float k = numo(L, 6, 1); p.c0 = p.c1 = V3(c.r, c.g, c.b) * k; p.life = numo(L, 5, .05f); p.alpha = 1; p.sprite = 2; p.additive = 1; if (gfx.parts.size() < 11500) gfx.parts.push_back(p); return 0; }
struct Chip { int id; Rigid b; V3 p0; CF r0; V3 mid; float life, age; V3 scale; int trail; }; static std::vector<Chip> chips;
static int fresh(const Inst& q) { int id; if (freeInst.empty()) { id = (int)gInst.size(); gInst.push_back(q); } else { id = freeInst.back(); freeInst.pop_back(); gInst[id] = q; } worldUpdate(id); return id; }
static void drop(int id) { worldRemove(id); gInst[id].alive = false; freeInst.push_back(id); }
static int hDebris(lua_State* L) {
	if (chips.size() > 640) { size_t k = chips.size(); for (size_t i = 0; i < chips.size(); i++) if (chips[i].b.rest && (k == chips.size() || chips[i].age > chips[k].age)) k = i; if (k == chips.size()) return 0; drop(chips[k].id); chips[k] = chips.back(); chips.pop_back(); }
	Inst q; q.mesh = luaL_checkinteger(L, 1); q.cf = cf(L, 2); q.scale = v3(L, 3); look(L, q, 4); q.skin = numo(L, 5, 0); q.coat = numo(L, 10, 0); q.flags = F_SHADOW; q.alive = true;
	Chip c; c.id = fresh(q); const MeshInfo& m = gMesh[q.mesh]; c.mid = (m.hi + m.lo) * .5f * q.scale; c.b.half = vmax(halfOf(q), V3(.05f, .05f, .05f)) * (lua_isnumber(L, 11) ? num(L, 11) : 1); c.b.r = q.cf; c.b.r.p = V3(); c.b.p = c.p0 = q.cf.point(c.mid); c.r0 = c.b.r; c.b.v = v3(L, 6); c.b.w = v3(L, 7);
	c.life = num(L, 8); c.age = 0; c.scale = q.scale; c.trail = (int)numo(L, 9, 0); chips.push_back(c); return 0;
}
struct Vox { int id; V3 v, w; float wait, age, life, floor, heap; V3 scale, half; int64_t cell, at; bool rest; int on; float onY; }; static std::vector<Vox> voxels; static std::unordered_map<int64_t, float> heaps;
static int hVoxel(lua_State* L) {
	if (voxels.size() >= 3200) return 0; Inst q; q.mesh = luaL_checkinteger(L, 1); q.cf = cf(L, 2); q.scale = v3(L, 3); look(L, q, 4); q.skin = numo(L, 5, 0); q.flags = F_SHADOW; q.alive = true;
	V3 h = halfOf(q); voxels.push_back({ fresh(q), v3(L, 6), v3(L, 7), num(L, 9), 0, num(L, 8), num(L, 10), h.x * h.y * h.z * 8 / 11, q.scale, h, 0, INT64_MIN, false, -1, 0 }); return 0;
}
static int hBlast(lua_State* L) {
	V3 p = v3(L, 1), way = v3o(L, 4, {}); float r = num(L, 2), power = num(L, 3); 
	auto kick = [&](V3 at, float size) { V3 d = at - p; float l = len(d); if (l > r) return V3(); return (d * (power / std::max(l, .5f)) + V3(0, power * .55f, 0) + way) * ((1 - l / r) / std::max(.5f, sqrtf(size))); };
	for (Chip& c : chips) { V3 k = kick(c.b.p, len(c.b.half)); if (dot(k, k) < 4) continue; c.b.v += k; c.b.w += cross(norm(c.b.p - p + V3(0, 1, 0)), k) * (.5f / std::max(.4f, len(c.b.half))); c.b.rest = false; c.b.calm = 0; }
	for (Vox& c : voxels) { if (c.wait > 0) continue; V3 k = kick(gInst[c.id].cf.p, len(c.half)); if (dot(k, k) < 9) continue; if (c.rest) { c.rest = false; auto it = heaps.find(c.cell); if (it != heaps.end() && (it->second -= c.heap) < .02f) heaps.erase(it); } c.v += k; c.w = cross(V3(0, 1, 0), k) * .25f; }
	return 0;
}
static int hRubble(lua_State* L) {
	int still = 0, calm = 0; float worst = 0; Touch t[24]; for (Chip& c : chips) if (c.b.rest) { still++; CF q = c.b.r; q.p = c.b.p; int n = boxTouch(q, c.b.half, -1, t, 24); for (int i = 0; i < n; i++) worst = std::max(worst, t[i].depth); }
	for (Vox& c : voxels) calm += c.rest; lua_pushinteger(L, (int)chips.size()); lua_pushinteger(L, still); lua_pushnumber(L, worst); lua_pushinteger(L, (int)voxels.size()); lua_pushinteger(L, calm); return 5;
}
struct Rise { int id; V3 to; float depth, wait, t, time; }; static std::vector<Rise> rises;
static int hRise(lua_State* L) { int id = luaL_checkinteger(L, 1) - 1; if (id < 0 || id >= (int)gInst.size() || !gInst[id].alive) return 0; Inst& q = gInst[id]; Rise r = { id, q.cf.p, num(L, 2), num(L, 3), 0, num(L, 4) }; q.cf.p.y -= r.depth; worldUpdate(id); rises.push_back(r); return 0; }
static void stepVoxels(float dt) {
	for (size_t i = 0; i < rises.size();) {
		Rise& r = rises[i]; Inst& q = gInst[r.id]; if (!q.alive || q.cf.p.x != r.to.x || q.cf.p.z != r.to.z) { r = rises.back(); rises.pop_back(); continue; }
		if (r.wait > 0) { r.wait -= dt; i++; continue; } r.t = std::min(r.t + dt / r.time, 1.f); float k = 1 - r.t; q.cf.p.y = r.to.y - r.depth * k * k; worldUpdate(r.id);
		if (r.t >= 1) { r = rises.back(); rises.pop_back(); continue; } i++;
	}
	for (size_t i = 0; i < voxels.size();) {
		Vox& c = voxels[i]; Inst& q = gInst[c.id]; if (c.wait > 0) { c.wait -= dt; i++; continue; }
		auto lift = [&] { auto it = heaps.find(c.cell); if (it != heaps.end() && (it->second -= c.heap) < .02f) heaps.erase(it); };
		c.age += dt; if (c.age > c.life) { if (c.rest) lift(); drop(c.id); c = voxels.back(); voxels.pop_back(); continue; }
		float left = c.life - c.age; bool shrink = left < .8f;
		if (c.rest && !stillThere(c.on, c.onY)) { lift(); c.rest = false; c.at = INT64_MIN; c.on = -1; }
		if (!c.rest) {
			c.v.y -= 95 * dt; c.v = c.v * std::max(0.f, 1 - .3f * dt); q.cf.p += c.v * dt; q.cf = spun(q.cf, c.w, dt);
			int64_t key = ((int64_t)(int)floorf(q.cf.p.x / 3.3f) << 32) ^ (uint32_t)(int)floorf(q.cf.p.z / 3.3f); float h = c.floor, g;
			if (key != c.at && c.v.y < 0) { c.at = key; c.on = -1; Hit t = worldRay(q.cf.p + V3(0, 1.5f, 0), V3(0, -1, 0), 40, F_COLLIDE); if (t.ok && t.id >= 0 && t.n.y > .5f) { c.on = t.id; c.onY = gInst[t.id].center.y; c.floor = std::max(c.floor, -1e4f); c.cell = (int64_t)(t.p.y * 64); } }
			if (c.on >= 0) { if (stillThere(c.on, c.onY)) h = std::max(h, c.cell / 64.f); else { c.on = -1; c.at = INT64_MIN; } }
			if (q.cf.p.y < c.floor + 30 && terrainHeight(q.cf.p.x, q.cf.p.z, g, nullptr)) h = std::max(h, g);
			auto it = heaps.find(key); if (it != heaps.end() && c.on < 0) h += std::min(it->second, 7.f); h += fabsf(q.cf.x.y) * c.half.x + fabsf(q.cf.y.y) * c.half.y + fabsf(q.cf.z.y) * c.half.z;
			if (q.cf.p.y < h) {
				if (q.cf.p.y < h - 2.5f && c.v.y > -30) h = q.cf.p.y + 2.5f; q.cf.p.y = h;
				if (c.v.y < -13) { c.v.y *= -.26f; c.v.x *= .62f; c.v.z *= .62f; c.w = c.w * .5f + V3(c.v.z, 0, -c.v.x) * (.5f / std::max(.3f, len(c.half))); }
				else {
					V3 up = fabsf(q.cf.x.y) > fabsf(q.cf.y.y) && fabsf(q.cf.x.y) > fabsf(q.cf.z.y) ? q.cf.x : fabsf(q.cf.y.y) > fabsf(q.cf.z.y) ? q.cf.y : q.cf.z; if (up.y < 0) up = -up;
					V3 tip = cross(up, V3(0, 1, 0)); c.v.y = 0; float f = std::max(0.f, 1 - 8 * dt); c.v.x *= f; c.v.z *= f; c.w = tip * 11.f;
					if (fabsf(c.v.x) + fabsf(c.v.z) < 1.6f && len(tip) < .06f) { c.rest = true; c.cell = key; heaps[key] += c.heap; }
				}
			}
		} else if (!shrink) { i++; continue; }
		if (shrink) { float k = std::max(left / .8f, .01f); q.scale = c.scale * k; if (c.rest) q.cf.p.y -= c.half.y * dt * 1.2f; }
		worldUpdate(c.id); i++;
	}
}
static void stepWorld(float dt) {
	stepVoxels(dt);
	for (size_t i = 0; i < gfx.parts.size();) { Part& p = gfx.parts[i]; p.age += dt; if (p.age >= p.life) { p = gfx.parts.back(); gfx.parts.pop_back(); continue; } p.v = p.v * std::max(0.f, 1 - p.drag * dt); p.v.y -= p.grav * dt; p.v += gfx.env.wind * (p.lit > 0 ? dt * 1.4f : 0); p.p += p.v * dt; p.rot += p.spin * dt; i++; }
	static float owed = 0; const float H = 1 / 60.f; owed = std::min(owed + dt, .1f); int steps = (int)(owed / H); owed -= steps * H; float mix = owed / H;
	for (size_t i = 0; i < chips.size();) {
		Chip& c = chips[i]; Inst& q = gInst[c.id]; c.age += dt; if (c.age > c.life) { drop(c.id); c = chips.back(); chips.pop_back(); continue; }
		float left = c.life - c.age; if (c.b.rest && !stillThere(c.b.on, c.b.onY)) { c.b.rest = false; c.b.calm = 0; }
		if (c.b.rest && left > .6f && c.p0.x == c.b.p.x && c.p0.y == c.b.p.y && c.p0.z == c.b.p.z) { i++; continue; }
		V3 was = c.b.p; for (int k = 0; k < steps; k++) { c.p0 = c.b.p; c.r0 = c.b.r; if (!c.b.rest) rigidStep(c.b, H, 110); }
		float sp = len(c.b.v); if (c.trail && sp > 9) { float sc = clampf(std::min({ c.b.half.x, c.b.half.y, c.b.half.z }) * 1.6f, .7f, 1.5f) * (1 + sp * .004f), cnt = std::min(std::max(46 * dt, len(c.b.p - was) / (1.5f * sc)), 9.f); int m = (int)(cnt + r01()); for (int k = 0; k < m; k++) emitKind(c.trail, was + (c.b.p - was) * ((k + r01()) / m), c.b.v * -1, 1, sc, {}); }
		q.cf = slerp(c.r0, c.b.r, mix); V3 at = c.p0 + (c.b.p - c.p0) * mix; float s = clampf(left / .6f, .01f, 1); q.scale = c.scale * s; q.cf.p = at - q.cf.dir(c.mid * s) - V3(0, (1 - s) * c.b.half.y, 0); worldUpdate(c.id); i++;
	}
}
static int hTouch(lua_State* L) {
	size_t n; u8* b = (u8*)luaL_checkbuffer(L, 3, &n); Touch t[48]; CF c = cf(L, 1); int k = boxTouch(c, v3(L, 2) * .5f, luaL_optinteger(L, 4, 0) - 1, t, std::min((int)(n / 32), 48));
	for (int i = 0; i < k; i++, b += 32) { memcpy(b, &t[i].p, 24); memcpy(b + 24, &t[i].depth, 4); int id = t[i].id + 1; memcpy(b + 28, &id, 4); } lua_pushinteger(L, k); return 1;
}
static int hLight(lua_State* L) { Light l = {}; l.p = v3(L, 1); l.range = num(L, 2); Col& c = col(L, 3); float k = num(L, 4); l.color = V3(c.r, c.g, c.b) * k; if (lua_isvector(L, 5)) { l.spot = 1; l.dir = norm(v3(L, 5)); l.cosA = cosf(num(L, 6)); } if (gfx.lights.size() < 400) gfx.lights.push_back(l); return 0; }
static int hVolume(lua_State* L) { Col& c = col(L, 3); float k = num(L, 4); gfx.volumes.push_back({ v3(L, 1), num(L, 2), V3(c.r, c.g, c.b) * k, numo(L, 5, 0) }); return 0; }
static int hCamera(lua_State* L) { gfx.cam = cf(L, 1); gfx.fov = numo(L, 2, 70); gfx.viewFov = numo(L, 3, 60); return 0; }
static int hMirror(lua_State* L) { gfx.mirrorOn = lua_isnumber(L, 1); if (gfx.mirrorOn) gfx.mirrorY = num(L, 1); return 0; }
static int hEnv(lua_State* L) {
	Env& e = gfx.env; auto f = [&](const char* n, float& v) { v = field(L, 1, n, v); }; auto c = [&](const char* n, V3& v) { v = fieldc(L, 1, n, v); };
	c("sun", e.sun); f("sunPower", e.sunPower); c("sunColor", e.sunColor); c("top", e.top); c("horizon", e.hor); c("ground", e.ground); f("ambient", e.ambient); f("fog", e.fog); f("mist", e.mist); f("fogFall", e.fogFall); f("fogMax", e.fogMax); f("fogGlow", e.fogGlow); c("fogColor", e.fogColor); f("shafts", e.shafts); f("saturation", e.saturation); f("contrast", e.contrast); f("exposure", e.exposure); f("vignette", e.vignette); f("scale", e.scale); f("detail", e.detail); f("shade", e.shade); f("wet", e.wet); f("lamps", e.lamps); f("disc", e.disc); c("skyA", e.skyA); c("skyB", e.skyB); c("skyTurn", e.skyTurn); c("skyTint", e.skyTint); f("grain", e.grain); f("hurt", e.hurt); f("blur", e.blur); c("shadowTint", e.shadowTint); c("lightTint", e.lightTint); c("wind", e.wind); f("grassDist", e.grassDist); f("hide", e.hide); return 0;
}
static int hRect(lua_State* L) { UiQuad q = {}; q.rect[0] = num(L, 1); q.rect[1] = num(L, 2); q.rect[2] = num(L, 3); q.rect[3] = num(L, 4); Col& c = col(L, 5); q.color[0] = c.r; q.color[1] = c.g; q.color[2] = c.b; q.color[3] = numo(L, 6, 1); q.k[0] = std::min(numo(L, 7, 0), std::min(q.rect[2], q.rect[3]) * .5f); float b = numo(L, 8, 0); q.k[1] = b > 0 ? 2 + b : 0; q.k[3] = numo(L, 9, 0); q.uv[2] = q.uv[3] = 1; gfx.ui.push_back(q); return 0; }
static int hPicture(lua_State* L) { UiQuad q = {}; q.tex = luaL_checkinteger(L, 1); for (int i = 0; i < 4; i++) q.rect[i] = num(L, 2 + i); for (int i = 0; i < 4; i++) q.uv[i] = numo(L, 6 + i, i > 1 ? 1.f : 0.f); q.color[0] = q.color[1] = q.color[2] = 1; q.color[3] = numo(L, 10, 1); q.k[0] = numo(L, 11, 0); q.k[1] = 2; q.k[3] = numo(L, 12, 0); if (!lua_isnoneornil(L, 13)) { Col& c = col(L, 13); q.color[0] = c.r; q.color[1] = c.g; q.color[2] = c.b; } gfx.ui.push_back(q); return 0; }
static int hText(lua_State* L) { const char* s = luaL_checkstring(L, 1); float x = num(L, 2), y = num(L, 3), z = num(L, 4); Col& c = col(L, 5); float cc[4] = { c.r, c.g, c.b, numo(L, 6, 1) }; int f = std::max(0, std::min(7, (int)numo(L, 7, 0))); float al = numo(L, 8, 0); float w = gfx.textWidth(s, z, f); float ro = numo(L, 10, 0); gfx.text(s, x - w * al * cosf(ro), y - w * al * sinf(ro), z, cc, f, numo(L, 9, .5f), ro); lua_pushnumber(L, w); return 1; }
static int hTextWidth(lua_State* L) { lua_pushnumber(L, gfx.textWidth(luaL_checkstring(L, 1), num(L, 2), std::max(0, std::min(7, (int)numo(L, 3, 0))))); return 1; }
static int hPhoto(lua_State* L) { int w, h, id = gfx.photo(luaL_checkstring(L, 1), w, h); if (id < 0) return 0; lua_pushinteger(L, id); lua_pushinteger(L, w); lua_pushinteger(L, h); return 3; }
static int hSky(lua_State* L) {
	V3 sh[9]; luaL_checktype(L, 4, LUA_TTABLE); for (int i = 0; i < 9; i++) { lua_rawgeti(L, 4, i + 1); sh[i] = v3(L, -1); lua_pop(L, 1); }
	lua_pushboolean(L, gfx.sky(luaL_checkinteger(L, 1) - 1, luaL_checkstring(L, 2), num(L, 3), sh)); return 1;
}
static int hPerson(lua_State* L) { int id = gfx.person(luaL_checkstring(L, 1)); if (id < 0) return 0; lua_pushinteger(L, id); return 1; }
static int hMeshes(lua_State* L) {
	const char* p = luaL_checkstring(L, 1); FILE* f = fopen(p, "rb"); if (!f) return 0; u32 n = 0; fread(&n, 4, 1, f); lua_newtable(L);
	for (u32 i = 0; i < n; i++) {
		char name[25] = {}; u32 c[2]; if (fread(name, 1, 24, f) != 24 || fread(c, 4, 2, f) != 2 || c[0] > 1000000 || c[1] > 1000000) { fclose(f); luaL_error(L, "%s is damaged", p); }
		std::vector<float> d((size_t)c[0] * 9); std::vector<u32> ix((size_t)c[1] * 3); std::vector<Vtx> v(c[0]);
		if (fread(d.data(), 4, d.size(), f) != d.size() || fread(ix.data(), 4, ix.size(), f) != ix.size()) { fclose(f); luaL_error(L, "%s is damaged", p); }
		for (u32 k = 0; k < c[0]; k++) { float* q = &d[k * 9]; v[k].p = { q[0], q[1], q[2] }; v[k].n = { q[3], q[4], q[5] }; v[k].c = (u32)std::min(q[6] + .5f, 255.f) | (u32)std::min(q[7] + .5f, 255.f) << 8 | (u32)(clampf(q[8], 0, 1) * 255) << 16 | 0xff000000; }
		for (u32 k : ix) if (k >= c[0]) { fclose(f); luaL_error(L, "%s is damaged", p); }
		int id = gfx.mesh(v, ix, false); kept[id] = { v, ix }; lua_pushinteger(L, id); lua_setfield(L, -2, name);
	}
	fclose(f); return 1;
}
static int hBake(lua_State* L) {
	std::vector<Vtx> v; std::vector<u32> ix; int n = lua_objlen(L, 1);
	for (int i = 1; i + 1 <= n; i += 2) {
		lua_rawgeti(L, 1, i); int m = luaL_checkinteger(L, -1); lua_rawgeti(L, 1, i + 1); CF c = cf(L, -1); lua_pop(L, 2); auto it = kept.find(m); if (it == kept.end()) luaL_error(L, "mesh %d cannot be baked", m);
		u32 base = (u32)v.size(); for (Vtx q : it->second.first) { q.p = c.point(q.p); q.n = c.dir(q.n); v.push_back(q); } for (u32 k : it->second.second) ix.push_back(k + base);
	}
	if (ix.empty()) luaL_error(L, "nothing to bake"); lua_pushinteger(L, gfx.mesh(v, ix, false)); return 1;
}
static int hBoxes(lua_State* L) {
	size_t na, nb = 0; const u8* a = (const u8*)luaL_checkbuffer(L, 1, &na); int n = luaL_checkinteger(L, 2); const u8* b = lua_isnoneornil(L, 3) ? nullptr : (const u8*)luaL_checkbuffer(L, 3, &nb); int m = b ? luaL_checkinteger(L, 4) : 0;
	if (n < 0 || m < 0 || (size_t)n * 32 > na || (size_t)m * 56 > nb) luaL_error(L, "boxes: buffer too small");
	std::vector<Vtx> v; std::vector<u32> ix; v.reserve((size_t)n * 20 + m * 4); ix.reserve((size_t)n * 30 + m * 6);
	auto face = [&] { u32 k = (u32)v.size() - 4; for (u32 i : { 0u, 1u, 2u, 0u, 2u, 3u }) ix.push_back(k + i); };
	auto tone = [](u32 c, u32 skin, float k) { auto f = [&](int i) { return (u32)(((c >> i) & 255) * k) << i; }; return f(0) | f(8) | f(16) | (skin ? std::min(160 + skin, 254u) : 255u) << 24; };
	for (int i = 0; i < n; i++, a += 32) {
		float f[6]; u32 c[2]; memcpy(f, a, 24); memcpy(c, a + 24, 8); V3 o(f[0], f[1], f[2]), h(f[3], f[4], f[5]); u32 top = tone(c[0], c[1], 1), low = tone(c[0], c[1], h.y > 3 ? .6f : .9f);
		auto put = [&](V3 d, V3 q) { v.push_back({ o + V3(q.x * h.x, q.y * h.y, q.z * h.z), d, q.y > 0 ? top : low }); };
		for (int k = 0; k < 4; k++) { float x = k == 0 ? 1.f : k == 2 ? -1.f : 0, z = k == 1 ? 1.f : k == 3 ? -1.f : 0; V3 d(x, 0, z), t(-z, 0, x); V3 e = d * (1 + h.y * 2); put(e, d - t + V3(0, -1, 0)); put(d, d - t + V3(0, 1, 0)); put(d, d + t + V3(0, 1, 0)); put(e, d + t + V3(0, -1, 0)); face(); }
		V3 u(0, 1, 0); put(u, { -1, 1, -1 }); put(u, { -1, 1, 1 }); put(u, { 1, 1, 1 }); put(u, { 1, 1, -1 }); face();
	}
	for (int i = 0; i < m; i++, b += 56) {
		V3 q[4]; u32 c[2]; memcpy(q, b, 48); memcpy(c, b + 48, 8); V3 d = norm(cross(q[1] - q[0], q[2] - q[0])); u32 k = tone(c[0], c[1], 1); for (V3 p : q) v.push_back({ p, d, k }); face();
	}
	if (ix.empty()) luaL_error(L, "nothing to build"); lua_pushinteger(L, gfx.mesh(v, ix, false, true)); return 1;
}
static int hMeshFree(lua_State* L) { int m = luaL_checkinteger(L, 1); if (m < 0 || m >= (int)gMesh.size()) luaL_error(L, "mesh %d does not exist", m); for (auto& q : gInst) if (q.alive && q.mesh == m) luaL_error(L, "mesh %d is still in use", m); gfx.meshFree(m); return 0; }
static int hCrowd(lua_State* L) {
	size_t n; const u8* b = (const u8*)luaL_checkbuffer(L, 1, &n); int c = luaL_checkinteger(L, 2); if (c < 0 || (size_t)c * 28 > n) luaL_error(L, "crowd buffer too small");
	for (int i = 0; i < c; i++, b += 28) {
		int k[2]; float f[5]; memcpy(k, b, 8); memcpy(f, b + 8, 20); if (k[0] < 1 || k[0] > (int)gInst.size() || !gInst[k[0] - 1].alive) luaL_error(L, "crowd object %d does not exist", k[0]);
		Inst& q = gInst[k[0] - 1]; q.visible = k[1] >= 0; if (k[1] < 0) continue; if (k[1] >= (int)gMesh.size()) luaL_error(L, "mesh %d does not exist", k[1]);
		float cy = cosf(f[3]), sy = sinf(f[3]), ct = cosf(f[4]), st = sinf(f[4]); q.mesh = k[1]; q.cf.p = { f[0], f[1], f[2] }; q.cf.x = { cy, 0, -sy }; V3 z(sy, 0, cy); q.cf.y = V3(0, ct, 0) + z * st; q.cf.z = z * ct - V3(0, st, 0); worldUpdate(k[0] - 1);
	}
	return 0;
}
static int hImage(lua_State* L) { lua_pushinteger(L, gfx.image(luaL_checkinteger(L, 1), luaL_checkinteger(L, 2))); return 1; }
static int hImageSet(lua_State* L) {
	size_t n; int id = luaL_checkinteger(L, 1); u8* p = (u8*)luaL_checkbuffer(L, 2, &n); int x = luaL_optinteger(L, 3, 0), y = luaL_optinteger(L, 4, 0), w = luaL_optinteger(L, 5, 0), h = luaL_optinteger(L, 6, 0);
	int W = gfx.imageW(id), H = gfx.imageH(id); if (n < (size_t)W * H * 4 || x < 0 || y < 0 || w < 0 || h < 0 || x + w > W || y + h > H) luaL_error(L, "imageSet: bad size"); gfx.imageSet(id, p, x, y, w, h); return 0;
}
static int hScreen(lua_State* L) { lua_pushnumber(L, gfx.w); lua_pushnumber(L, gfx.h); return 2; }
static int keyCode(const char* s) {
	static const std::unordered_map<std::string, int> m = { { "MouseLeft", 1 }, { "MouseRight", 2 }, { "MouseMiddle", 4 }, { "Shift", VK_SHIFT }, { "Ctrl", VK_CONTROL }, { "Space", VK_SPACE }, { "Escape", VK_ESCAPE }, { "Tab", VK_TAB }, { "Return", VK_RETURN }, { "Backspace", VK_BACK }, { "Up", VK_UP }, { "Down", VK_DOWN }, { "Left", VK_LEFT }, { "Right", VK_RIGHT }, { "Alt", VK_MENU } };
	auto it = m.find(s); if (it != m.end()) return it->second; if (s[0] == 'F' && atoi(s + 1) > 0 && atoi(s + 1) < 25) return VK_F1 + atoi(s + 1) - 1; return s[0] && !s[1] ? toupper((u8)s[0]) : -1;
}
static int keyArg(lua_State* L) { const char* s = luaL_checkstring(L, 1); int k = keyCode(s); if (k < 0) luaL_error(L, "there is no key %s", s); return k; }
static int hKey(lua_State* L) { int k = keyArg(L); lua_pushboolean(L, gIn.down[k]); lua_pushboolean(L, gIn.pressed[k]); lua_pushboolean(L, gIn.released[k]); return 3; }
static int hMouse(lua_State* L) { lua_pushnumber(L, gIn.mx); lua_pushnumber(L, gIn.my); lua_pushnumber(L, gIn.dx); lua_pushnumber(L, gIn.dy); lua_pushnumber(L, gIn.wheel); return 5; }
static int hLock(lua_State* L) { gIn.locked = lua_toboolean(L, 1); return 0; }
static int hFake(lua_State* L) { const char* s = luaL_checkstring(L, 1); if (eq(s, "Mouse")) { gIn.mx = num(L, 2); gIn.my = num(L, 3); } else if (eq(s, "Turn")) { gIn.dx += num(L, 2); gIn.dy += num(L, 3); } else if (eq(s, "Wheel")) gIn.wheel += num(L, 2); else if (eq(s, "Type")) gIn.typed += luaL_checkstring(L, 2); else { int k = keyArg(L); bool d = lua_toboolean(L, 2); if (d && !gIn.down[k]) gIn.pressed[k] = true; if (!d && gIn.down[k]) gIn.released[k] = true; gIn.down[k] = d; } return 0; }
static int hPlay(lua_State* L) { V3 p; bool w = lua_isvector(L, 2); if (w) p = v3(L, 2); lua_pushinteger(L, audioPlay(luaL_checkstring(L, 1), w ? &p : nullptr, numo(L, 3, 1), numo(L, 4, 1), lua_toboolean(L, 5), numo(L, 6, 0), numo(L, 7, 260))); return 1; }
static int hSound(lua_State* L) { V3 p; bool w = lua_isvector(L, 4); if (w) p = v3(L, 4); audioSet(luaL_checkinteger(L, 1), num(L, 2), numo(L, 3, 1), w ? &p : nullptr); return 0; }
static int hStop(lua_State* L) { audioStop(luaL_checkinteger(L, 1), numo(L, 2, .15f)); return 0; }
static int hLength(lua_State* L) { lua_pushnumber(L, audioLength(luaL_checkstring(L, 1))); return 1; }
static float muffle = 0, volume = 1; static int hMix(lua_State* L) { muffle = numo(L, 1, 0); volume = numo(L, 2, 1); return 0; }
static std::vector<std::string> shots; static int hShot(lua_State* L) { shots.push_back(luaL_checkstring(L, 1)); return 0; }
static int hSnap(lua_State* L) { lua_pushboolean(L, gfx.shot(luaL_checkstring(L, 1))); return 1; }
static int hReplay(lua_State* L) { lua_pushstring(L, tapeSave(luaL_optstring(L, 1, "game"), lua_toboolean(L, 2)).c_str()); return 1; }
static int hQuit(lua_State*) { gQuit = true; return 0; }
static int hRestart(lua_State* L) { std::string x; for (int i = 1; i <= lua_gettop(L); i++) { const char* a = luaL_checkstring(L, i); if (strspn(a, "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-=") != strlen(a)) luaL_error(L, "restart: bad argument"); x += " "; x += a; } for (auto& a : argv_) if (a == "--windowed" || !a.compare(0, 7, "--size=")) x += " " + a; for (auto& a : argv_) if (a == "--hidden") x += " --hidden --real=1 --size=640x360 --quality=1 --frames=1500"; wchar_t p[1024]; GetModuleFileNameW(nullptr, p, 1024); std::wstring line = L"\"" + std::wstring(p) + L"\"" + std::wstring(x.begin(), x.end()); STARTUPINFOW si = { sizeof si }; PROCESS_INFORMATION pi; if (CreateProcessW(p, &line[0], nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi)) { CloseHandle(pi.hThread); CloseHandle(pi.hProcess); } gQuit = true; return 0; }
static double gBase = 0, gReal = now();
static int hWork(lua_State* L) {
	static double rate = [] { LARGE_INTEGER f, a, b; QueryPerformanceFrequency(&f); QueryPerformanceCounter(&a); unsigned long long c = __rdtsc(); do QueryPerformanceCounter(&b); while (b.QuadPart - a.QuadPart < f.QuadPart / 500); return (__rdtsc() - c) * (double)f.QuadPart / (b.QuadPart - a.QuadPart); }();
	ULONG64 c = 0; QueryThreadCycleTime(GetCurrentThread(), &c); lua_pushnumber(L, c / rate); return 1;
}
static int hNow(lua_State* L) { lua_pushnumber(L, gBase + now() - gReal); return 1; }
static int hArg(lua_State* L) { std::string k = std::string("--") + luaL_checkstring(L, 1); for (auto& a : argv_) { if (a == k) { lua_pushliteral(L, "1"); return 1; } if (a.compare(0, k.size() + 1, k + "=") == 0) { lua_pushstring(L, a.c_str() + k.size() + 1); return 1; } } return 0; }
static bool safePath(const char* s) { return !strstr(s, "..") && !strchr(s, ':') && s[0] != '/' && s[0] != '\\'; }
static int hRead(lua_State* L) { const char* p = luaL_checkstring(L, 1); if (!safePath(p)) luaL_error(L, "path not allowed"); FILE* f = fopen(p, "rb"); if (!f) { lua_pushnil(L); return 1; } fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET); void* b = lua_newbuffer(L, n); fread(b, 1, n, f); fclose(f); return 1; }
static int hWrite(lua_State* L) { const char* p = luaL_checkstring(L, 1); if (!safePath(p)) luaL_error(L, "path not allowed"); size_t n; const char* s; if (lua_isbuffer(L, 2)) s = (const char*)luaL_checkbuffer(L, 2, &n); else s = luaL_checklstring(L, 2, &n); for (const char* c = p; *c; c++) if (*c == '/' && c > p) CreateDirectoryA(std::string(p, c).c_str(), nullptr); FILE* f = fopen(p, "wb"); lua_pushboolean(L, f != nullptr); if (f) { fwrite(s, 1, n, f); fclose(f); } return 1; }
static int hStats(lua_State* L) { double g = 0; for (double m : gfx.gpuMs) g += m; lua_pushnumber(L, g); lua_pushinteger(L, gfx.draws); lua_pushinteger(L, gfx.tris); lua_pushinteger(L, gfx.drawn); lua_pushinteger(L, (int)(gInst.size() - freeInst.size())); return 5; }

static int trace(lua_State* L) { std::string s = lua_tostring(L, 1) ? lua_tostring(L, 1) : "unknown error"; s += "\n"; s += lua_debugtrace(L); lua_pushlstring(L, s.data(), s.size()); return 1; }
static bool loadFile(lua_State* L, const std::string& name) {
	std::string path = rootDir + "/" + name + ".luau"; FILE* f = fopen(path.c_str(), "rb"); if (!f) { lua_pushfstring(L, "module %s not found", path.c_str()); return false; }
	fseek(f, 0, SEEK_END); std::string s(ftell(f), 0); fseek(f, 0, SEEK_SET); fread(&s[0], 1, s.size(), f); fclose(f);
	lua_CompileOptions o = {}; o.optimizationLevel = 2; o.debugLevel = 1; o.typeInfoLevel = 1; o.vectorLib = "Vector3"; o.vectorCtor = "new"; o.vectorType = "Vector3";
	size_t n; char* bc = luau_compile(s.data(), s.size(), &o, &n); int r = luau_load(L, ("=" + name).c_str(), bc, n, 0); free(bc); if (r) return false;
	static const bool plain = std::any_of(argv_.begin(), argv_.end(), [](const std::string& a) { return a.rfind("--interpret", 0) == 0; });
	if (!plain && luau_codegen_supported() && s.compare(0, 10, "--!native\n") == 0) luau_codegen_compile(L, -1);
	return true;
}
static bool remote = false; void scriptRemote() { remote = true; }
static int hCompile(lua_State* L) {
	if (!remote) return 0; size_t k, n; const char* s = luaL_checklstring(L, 1, &k); lua_CompileOptions o = {}; o.optimizationLevel = 1; o.debugLevel = 1; o.vectorLib = "Vector3"; o.vectorCtor = "new"; o.vectorType = "Vector3";
	char* bc = luau_compile(s, k, &o, &n); int r = luau_load(L, "=Order", bc, n, 0); free(bc); if (!r) return 1; lua_pushnil(L); lua_insert(L, -2); return 2;
}
static int hRequire(lua_State* L) {
	std::string n = luaL_checkstring(L, 1); if (n.compare(0, 2, "./") == 0) n = n.substr(2); lua_getfield(L, LUA_REGISTRYINDEX, "modules"); lua_getfield(L, -1, n.c_str()); if (!lua_isnil(L, -1)) return 1; lua_pop(L, 1);
	double t = now(); lua_State* R = lua_mainthread(L); lua_State* M = lua_newthread(R); if (R != L) lua_xmove(R, L, 1); luaL_sandboxthread(M); if (!loadFile(M, n)) { std::string e = lua_tostring(M, -1); luaL_error(L, "%s", e.c_str()); }
	int r = lua_resume(M, L, 0); if (r != 0) { std::string e = r == LUA_YIELD ? "module waited while loading" : lua_tostring(M, -1) ? lua_tostring(M, -1) : "?"; e += "\n"; e += lua_debugtrace(M); luaL_error(L, "%s", e.c_str()); }
	if (lua_gettop(M) < 1) luaL_error(L, "module %s returned nothing", n.c_str());
	lua_xmove(M, L, 1); lua_remove(L, -2); lua_pushvalue(L, -1); lua_setfield(L, -3, n.c_str()); double ms = (now() - t) * 1000; if (ms > 30) logf("INFO", "script", "module %s took %.0f ms", n.c_str(), ms); return 1;
}
static void meta(int tag, lua_CFunction index, lua_CFunction call, const char* type) { lua_newtable(G); if (index) { lua_pushcfunction(G, index, "index"); lua_setfield(G, -2, "__index"); } if (call) { lua_pushcfunction(G, call, "namecall"); lua_setfield(G, -2, "__namecall"); } lua_pushstring(G, type); lua_setfield(G, -2, "__type"); if (tag == T_CF) { lua_pushcfunction(G, cfMul, "mul"); lua_setfield(G, -2, "__mul"); lua_pushcfunction(G, cfAdd, "add"); lua_setfield(G, -2, "__add"); lua_pushcfunction(G, cfSub, "sub"); lua_setfield(G, -2, "__sub"); } lua_setuserdatametatable(G, tag); }
static void lib(const char* name, const luaL_Reg* r) { lua_newtable(G); for (; r->name; r++) { lua_pushcfunction(G, r->func, r->name); lua_setfield(G, -2, r->name); } lua_setglobal(G, name); }

static const char* prelude = R"LUA(
local function v(n, x, y, z) Vector3[n] = Vector3.new(x, y, z) end
v("zero", 0, 0, 0) v("one", 1, 1, 1) v("xAxis", 1, 0, 0) v("yAxis", 0, 1, 0) v("zAxis", 0, 0, 1)
CFrame.identity = CFrame.new()
local waiting, clock = {}, 0
local log = Host.log
local function run(co, ...)
	local ok, err = coroutine.resume(co, ...)
	if not ok then log("ERROR", "script", tostring(err) .. "\n" .. debug.traceback(co)) end
end
task = {
	spawn = function(f, ...) local co = type(f) == "thread" and f or coroutine.create(f) run(co, ...) return co end,
	delay = function(t, f, ...) local co = coroutine.create(f) table.insert(waiting, { clock + t, co, clock, ... }) return co end,
	wait = function(t) table.insert(waiting, { clock + (t or 0), coroutine.running(), clock }) return coroutine.yield() end,
	cancel = function(co) for i, w in waiting do if w[2] == co then table.remove(waiting, i) break end end if coroutine.status(co) == "suspended" then coroutine.close(co) end end,
}
task.defer = function(f, ...) return task.delay(0, f, ...) end
function Host.tick(dt)
	clock += dt
	local due = waiting
	waiting = {}
	for _, w in due do
		if w[1] <= clock then
			if #w > 3 then run(w[2], unpack(w, 4)) else run(w[2], clock - w[3]) end
		else table.insert(waiting, w) end
	end
end
local describer, extra, good, bad = nil, {}, 0, 0
function Host.describe(f, commands) describer, extra = f, commands or {} end
function Host.expect(what, ok, more)
	if ok then good += 1 log("INFO", "test", "ok   " .. what) else bad += 1 log("ERROR", "test", "FAILED " .. what .. (more ~= nil and " (" .. tostring(more) .. ")" or "")) end
	return ok
end
function Host.verdict() return good, bad end
local function show(v, deep)
	local k = typeof(v)
	if k == "string" then return deep > 0 and string.format("%q", v) or v end
	if k == "number" then return v % 1 == 0 and tostring(v) or string.format("%.3g", v) end
	if k == "Vector3" then return string.format("(%.1f, %.1f, %.1f)", v.X, v.Y, v.Z) end
	if k == "CFrame" then return "at " .. show(v.Position, 1) .. " facing " .. show(v.LookVector, 1) end
	if k ~= "table" then return tostring(v) end
	if deep > 2 then return "{..}" end
	local out, n = {}, 0
	for a, b in v do n += 1 if n > 40 then table.insert(out, "..") break end table.insert(out, type(a) == "number" and show(b, deep + 1) or tostring(a) .. " = " .. show(b, deep + 1)) end
	return "{ " .. table.concat(out, ", ") .. " }"
end
function Host.state()
	if not describer then return "" end
	local ok, s = pcall(describer)
	if not ok then return "the game could not describe itself: " .. tostring(s) end
	if type(s) ~= "table" then return tostring(s) end
	local out = {}
	for k, v in s do table.insert(out, tostring(k) .. " = " .. show(v, 1)) end
	table.sort(out)
	return table.concat(out, " | ")
end
function Host.path(from, to, most)
	local STEP, up = 3, Vector3.yAxis
	local function floor(p) return (Host.ray(p + up * 3, up * -9, 4)) end
	local function open(a, b)
		local d = b - a
		local side = Vector3.new(-d.Z, 0, d.X).Unit * 0.9
		return not Host.ray(a + up * 3.8, d, 4) and not Host.ray(a + up * 1.4 + side, d, 4) and not Host.ray(a + up * 1.4 - side, d, 4)
	end
	local start = floor(from) or from
	local function key(x, z) return x * 65536 + z end
	local nodes, heap, done = {}, {}, 0
	local function left(p) return math.sqrt((p.X - to.X) ^ 2 + (p.Z - to.Z) ^ 2) end
	local function push(n)
		local i = #heap + 1 heap[i] = n
		while i > 1 do local j = i // 2 if heap[j].f <= n.f then break end heap[i], heap[j] = heap[j], n i = j end
	end
	local function pop()
		local top, n = heap[1], table.remove(heap)
		local k, i = #heap, 1
		if k > 0 then
			heap[1] = n
			while true do local j = i * 2 if j > k then break end if j < k and heap[j + 1].f < heap[j].f then j += 1 end if n.f <= heap[j].f then break end heap[i], heap[j] = heap[j], n i = j end
		end
		return top
	end
	local best = { x = 0, z = 0, p = start, g = 0, f = left(start) }
	nodes[0] = best push(best)
	while #heap > 0 and done < (most or 4000) do
		local n = pop()
		if n.shut then continue end
		n.shut = true done += 1
		if left(n.p) < left(best.p) then best = n end
		if left(n.p) < STEP then break end
		for x = -1, 1 do for z = -1, 1 do
			if x == 0 and z == 0 then continue end
			local at = key(n.x + x, n.z + z)
			local m, g = nodes[at], n.g + math.sqrt(x * x + z * z) * STEP
			if m and (m.shut or m.g <= g) then continue end
			local q = n.p + Vector3.new(x * STEP, 0, z * STEP)
			if not open(n.p, q) then continue end
			q = floor(q)
			if not q then continue end
			m = { x = n.x + x, z = n.z + z, p = q, g = g, f = g + left(q) * 1.4, from = n }
			nodes[at] = m push(m)
		end end
	end
	local list, n = {}, best
	while n do table.insert(list, 1, n.p) n = n.from end
	local i = 1
	while i < #list - 1 do if (list[i] - list[i + 2]).Magnitude < 40 and math.abs(list[i].Y - list[i + 2].Y) < 0.5 and open(list[i], list[i + 2]) then table.remove(list, i + 1) else i += 1 end end
	return list, left(best.p) < STEP * 2
end
local out, pilot, mem, at = {}, nil, {}, nil
local function say(...) local t = table.pack(...) for i = 1, t.n do t[i] = show(t[i], 0) end table.insert(out, table.concat(t, " ")) end
local function pass(s, f) local e = clock + s repeat if f then f() end coroutine.yield() until clock >= e end
local function code(s)
	local f, why = Host.compile("local mem, wait, say = ... local print = say return " .. s)
	if not f then f, why = Host.compile("local mem, wait, say = ... local print = say " .. s) end
	if not f then error(why or "code only runs when the game was started with --remote", 0) end
	return f(mem, pass, say)
end
local function hold(names, s) for n in string.gmatch(names, "[^,+]+") do Host.fake(n, true) end pass(s) for n in string.gmatch(names, "[^,+]+") do Host.fake(n, false) end pass(0.03) end
local acts = {}
function acts.key(a) local names, s = string.match(a, "^(%S+)%s*(%S*)") if not names then error("key NAME [seconds]", 0) end hold(names, tonumber(s) or 0.06) end
function acts.turn(a)
	local x, y, s = string.match(a, "^(%S+)%s*(%S*)%s*(%S*)") x, y = tonumber(x) or 0, tonumber(y) or 0
	local n = math.max(math.ceil(math.max(math.abs(x), math.abs(y)) / 60), math.floor((tonumber(s) or 0) * 60), 1)
	for _ = 1, n do Host.fake("Turn", x / n, y / n) coroutine.yield() end
end
function acts.mouse(a) local x, y = string.match(a, "^(%S+)%s+(%S+)") Host.fake("Mouse", tonumber(x), tonumber(y)) pass(0.05) end
function acts.click(a)
	local x, y, k = string.match(a, "^([%d%.]+)%s+([%d%.]+)%s*(%a*)")
	if x then acts.mouse(x .. " " .. y) else k = string.match(a, "%a*") end
	hold(k ~= "" and k or "MouseLeft", 0.06)
end
function acts.drag(a)
	local q = string.split(a, " ") local x0, y0, x1, y1 = tonumber(q[1]), tonumber(q[2]), tonumber(q[3]), tonumber(q[4])
	Host.fake("Mouse", x0, y0) pass(0.05) Host.fake("MouseLeft", true)
	for i = 1, 20 do Host.fake("Mouse", x0 + (x1 - x0) * i / 20, y0 + (y1 - y0) * i / 20) coroutine.yield() end
	Host.fake("MouseLeft", false) pass(0.05)
end
function acts.wheel(a) Host.fake("Wheel", tonumber(a) or 1) pass(0.05) end
acts["type"] = function(a) Host.fake("Type", a) pass(0.05) end
function acts.wait(a) pass(tonumber(a) or 1) end
function acts.shot(a) local p = "logs/shots/" .. (a ~= "" and a or "look") .. ".png" say(Host.snap(p) and p or "the picture could not be saved") end
function acts.lua(a) local r = table.pack(code(a)) if r.n > 0 then say(unpack(r, 1, r.n)) end end
function acts.what(a) return Host.what(tonumber(a)) end
acts["until"] = function(a)
	local s, x = string.match(a, "^(%S+)%s+(.+)") local e = clock + (tonumber(s) or 10)
	local f, why = Host.compile("local mem = ... return " .. x) if not f then error(why, 0) end
	while not f(mem) do if clock > e then say("still not true after " .. s .. " seconds: " .. x) return end coroutine.yield() end
	say("true: " .. x)
end
function acts.state() say(Host.state()) end
function acts.replay(a) local f = Host.replay(a ~= "" and a or "remote", true) return f ~= "" and f or "no replay, start the game with --tape=1" end
function acts.quit() Host.quit() end
function acts.help()
	local list = {} for k in acts do table.insert(list, k) end for k in extra do table.insert(list, k) end
	table.sort(list) say(table.concat(list, " "))
end
function Host.act(name, rest) return (extra[name] or acts[name])(tostring(rest or "")) end
function Host.order(text)
	out = {}
	pilot = coroutine.create(function()
		for _, line in string.split(text, "\n") do
			local name, rest = string.match(line, "^%s*(%S+)%s*(.-)%s*$")
			if not name then continue end
			local f = extra[name] or acts[name]
			at = line
			if not f then acts.help() error("there is no command " .. name, 0) end
			local r = f(rest)
			if r ~= nil then say(r) end
		end
		at = nil
	end)
end
function Host.said() return #out > 0 and table.concat(out, "\n") .. "\n" or "" end
function Host.pilot()
	local ok, why = coroutine.resume(pilot)
	if ok and coroutine.status(pilot) ~= "dead" then return nil end
	if not ok then table.insert(out, `stopped at "{at}", nothing after it ran: {why}`) end
	return Host.said()
end
Host.roblox = false
setmetatable(Host, { __index = function(_, k) error(`Host.{k} does not exist`, 2) end })
)LUA";

static void gcCount(lua_State*, int) {}
bool scriptInit(const char* root, const std::vector<std::string>& args) {
	rootDir = root; argv_ = args; G = luaL_newstate(); luaL_openlibs(G); if (luau_codegen_supported()) luau_codegen_create(G); else logf("WARN", "script", "native code is not available");
	lua_newtable(G); lua_setfield(G, LUA_REGISTRYINDEX, "modules");
	static const luaL_Reg v[] = { { "new", vecNew }, { 0, 0 } }, c[] = { { "new", cfNew }, { "Angles", cfAngles }, { "fromEulerAnglesYXZ", cfYXZ }, { "lookAt", cfLook }, { "lookAlong", cfAlong }, { "fromMatrix", cfMatrix }, { "fromAxisAngle", cfAxis }, { 0, 0 } }, k[] = { { "new", colNew }, { "fromRGB", colRGB }, { "fromHSV", colHSV }, { 0, 0 } }, w[] = { { "new", v2New }, { 0, 0 } }, r[] = { { "new", rngNew }, { 0, 0 } };
	lib("Vector3", v); lib("CFrame", c); lib("Color3", k); lib("Vector2", w); lib("Random", r);
	static const luaL_Reg h[] = { { "log", hLog }, { "serve", hServe }, { "join", hJoin }, { "post", hPost }, { "mail", hMail }, { "host", hHost }, { "meet", hMeet }, { "code", hCode }, { "rough", hRough }, { "online", hOnline }, { "ping", hPing }, { "typed", hTyped }, { "clip", hClip }, { "mesh", hMesh }, { "skin", hSkin }, { "skinPack", hSkinPack }, { "wall", hWall }, { "spawn", hSpawn }, { "remove", hRemove }, { "move", hMove }, { "look", hLook }, { "show", hShow }, { "flags", hFlags }, { "ray", hRay }, { "what", hWhat }, { "terrain", hTerrain }, { "terrainFree", hTerrainFree }, { "height", hHeight }, { "body", hBody }, { "step", hStep }, { "kind", hKind }, { "emit", hEmit }, { "beam", hBeam }, { "debris", hDebris }, { "voxel", hVoxel }, { "rise", hRise }, { "bake", hBake }, { "crowd", hCrowd }, { "boxes", hBoxes }, { "meshFree", hMeshFree }, { "light", hLight }, { "volume", hVolume }, { "camera", hCamera }, { "mirror", hMirror }, { "env", hEnv },
		{ "touch", hTouch }, { "blast", hBlast }, { "rubble", hRubble }, { "rect", hRect }, { "picture", hPicture }, { "text", hText }, { "textWidth", hTextWidth }, { "meshes", hMeshes }, { "photo", hPhoto }, { "sky", hSky }, { "person", hPerson }, { "image", hImage }, { "imageSet", hImageSet }, { "screen", hScreen }, { "key", hKey }, { "mouse", hMouse }, { "lock", hLock }, { "fake", hFake }, { "play", hPlay }, { "sound", hSound }, { "stop", hStop }, { "length", hLength }, { "mix", hMix }, { "shot", hShot }, { "quit", hQuit }, { "snap", hSnap }, { "replay", hReplay }, { "compile", hCompile }, { "restart", hRestart }, { "now", hNow }, { "work", hWork }, { "arg", hArg }, { "read", hRead }, { "write", hWrite }, { "stats", hStats }, { 0, 0 } };
	lib("Host", h); lua_pushcfunction(G, hPrint, "print"); lua_setglobal(G, "print"); lua_pushcfunction(G, hWarn, "warn"); lua_setglobal(G, "warn"); lua_pushcfunction(G, hRequire, "require"); lua_setglobal(G, "require");
	meta(T_CF, cfIndex, cfCall, "CFrame"); meta(T_COL, colIndex, colCall, "Color3"); meta(T_V2, v2Index, nullptr, "Vector2"); meta(T_RNG, nullptr, rngCall, "Random");
	lua_pushvector(G, 0, 0, 0); lua_newtable(G); lua_pushcfunction(G, vecIndex, "index"); lua_setfield(G, -2, "__index"); lua_pushcfunction(G, vecCall, "namecall"); lua_setfield(G, -2, "__namecall"); lua_pushliteral(G, "Vector3"); lua_setfield(G, -2, "__type"); lua_setmetatable(G, -2); lua_pop(G, 1);
	size_t n; lua_CompileOptions o = {}; o.optimizationLevel = 1; o.debugLevel = 1; char* bc = luau_compile(prelude, strlen(prelude), &o, &n); int e = luau_load(G, "=prelude", bc, n, 0); free(bc);
	if (e || lua_pcall(G, 0, 0, 0)) { logf("ERROR", "script", "prelude: %s", lua_tostring(G, -1)); return false; }
	luaL_sandbox(G); lua_gc(G, LUA_GCSETGOAL, 160); lua_gc(G, LUA_GCSETSTEPMUL, 300);
	lua_pushcfunction(G, trace, "trace"); lua_pushcfunction(G, hRequire, "require"); lua_pushliteral(G, "Main");
	if (lua_pcall(G, 1, 1, -3)) { logf("ERROR", "script", "%s", lua_tostring(G, -1)); return false; }
	if (!lua_isfunction(G, -1)) { logf("ERROR", "script", "Main must return the frame function"); return false; }
	frameRef = lua_ref(G, -1); lua_settop(G, 0); return true;
}
bool scriptFrame(double dt) { gBase += dt; gReal = now();
	for (auto& s : shots) gfx.shot(s.c_str()); shots.clear();
	clock_ += dt; gfx.lights.clear(); gfx.volumes.clear(); gfx.ui.clear();
	lua_pushcfunction(G, trace, "trace"); lua_getglobal(G, "Host"); lua_getfield(G, -1, "tick"); lua_remove(G, -2); lua_pushnumber(G, dt); if (lua_pcall(G, 1, 0, 1)) { logf("ERROR", "script", "%s", lua_tostring(G, -1)); lua_pop(G, 1); }
	lua_getref(G, frameRef); lua_pushnumber(G, dt); if (lua_pcall(G, 1, 0, 1)) { logf("ERROR", "script", "%s", lua_tostring(G, -1)); lua_pop(G, 1); } lua_settop(G, 0);
	stepWorld((float)dt); audioFrame(gfx.cam, (float)dt, muffle, volume); return !gQuit;
}
static bool ask(const char* name, const std::string* in, std::string* out) {
	if (!G) return false; int top = lua_gettop(G); lua_pushcfunction(G, trace, "trace"); lua_getglobal(G, "Host"); lua_getfield(G, -1, name); lua_remove(G, -2); if (in) lua_pushlstring(G, in->data(), in->size());
	bool ok = lua_pcall(G, in ? 1 : 0, 1, top + 1) == 0, some = false; if (!ok) logf("ERROR", "script", "%s", lua_tostring(G, -1)); else if (out && lua_isstring(G, -1)) { size_t n; const char* s = lua_tolstring(G, -1, &n); out->assign(s, n); some = true; }
	lua_settop(G, top); return some || !ok;
}
void scriptOrder(const std::string& text) { gReal = now(); ask("order", &text, nullptr); }
bool scriptPilot(std::string& answer) { gReal = now(); return ask("pilot", nullptr, &answer); }
std::string scriptSaid() { std::string s; ask("said", nullptr, &s); return s; }
std::string scriptDescribe() { std::string s; ask("state", nullptr, &s); return s; }
static void verdict() { if (!G) return; lua_getglobal(G, "Host"); lua_getfield(G, -1, "verdict"); if (!lua_pcall(G, 0, 2, 0)) { int a = lua_tointeger(G, -2), b = lua_tointeger(G, -1); if (a + b) logf("INFO", "test", "verdict: %d passed, %d failed", a, b); } lua_settop(G, 0); }
void scriptClose() { verdict(); for (auto& s : shots) gfx.shot(s.c_str()); shots.clear(); if (G) lua_close(G); G = nullptr; }
size_t scriptMemory() { return G ? (size_t)lua_gc(G, LUA_GCCOUNT, 0) << 10 : 0; }
