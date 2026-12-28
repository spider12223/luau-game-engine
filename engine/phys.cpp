#include "core.h"
#include <cstdarg>
#include <mutex>

int gErrors = 0, gWarnings = 0;
static FILE* logFile = nullptr;
static std::mutex logLock;
static std::string logPath;
static std::unordered_map<std::string, int> seen;

double now() {
	static LARGE_INTEGER f, s;
	if (!f.QuadPart) { QueryPerformanceFrequency(&f); QueryPerformanceCounter(&s); }
	LARGE_INTEGER t; QueryPerformanceCounter(&t);
	return (double)(t.QuadPart - s.QuadPart) / f.QuadPart;
}
void logOpen(const char* dir, bool test) {
	CreateDirectoryA(dir, nullptr);
	const std::string root = std::string(dir) + "/", kind = test ? "test_" : "play_";
	WIN32_FIND_DATAA fd; std::vector<std::string> old; HANDLE h = FindFirstFileA((root + kind + "*.log").c_str(), &fd);
	if (h != INVALID_HANDLE_VALUE) { do old.push_back(fd.cFileName); while (FindNextFileA(h, &fd)); FindClose(h); }
	std::sort(old.begin(), old.end());
	for (size_t i = 0; i + 19 < old.size(); i++) DeleteFileA((root + old[i]).c_str());
	SYSTEMTIME t; GetLocalTime(&t); char name[80];
	snprintf(name, sizeof name, "%s%04d-%02d-%02d_%02d-%02d-%02d_%lu.log", kind.c_str(), t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond, GetCurrentProcessId());
	logFile = fopen((root + name).c_str(), "w");
	char full[MAX_PATH]; if (!test && GetFullPathNameA((root + name).c_str(), MAX_PATH, full, nullptr)) logPath = full;
}
void logCrash() { if (logPath.empty()) return; if (FILE* f = fopen("logs/crash.txt", "w")) { fputs(logPath.c_str(), f); fclose(f); } }
void logf(const char* level, const char* cat, const char* fmt, ...) {
	char m[4096]; va_list a; va_start(a, fmt); vsnprintf(m, sizeof m, fmt, a); va_end(a);
	std::lock_guard<std::mutex> g(logLock);
	bool bad = level[0] == 'E' || level[0] == 'W';
	if (level[0] == 'E') gErrors++; else if (level[0] == 'W') gWarnings++;
	if (bad) { int n = ++seen[std::string(m, strnlen(m, 160))]; if (n > 5 && n % 500) return; if (n > 5) { size_t l = strlen(m); snprintf(m + l, sizeof m - l, " (seen %d times)", n); } }
	char line[4300]; snprintf(line, sizeof line, "%9.3f %-5s %-8s %s\n", now(), level, cat, m);
	tapeLine(std::string(line + 10, strcspn(line + 10, "\n")).c_str());
	if (logFile) { fputs(line, logFile); if (bad || !strcmp(cat, "perf")) fflush(logFile); }
	fputs(line, stdout);
}
void logClose() { if (logFile) fclose(logFile); logFile = nullptr; }

static const float CELL = 16;
static std::unordered_map<int64_t, std::vector<int>> grid;
static u32 stampNo = 0;
static int64_t key2(int x, int z) { return ((int64_t)x << 32) ^ (u32)z; }

static void unlink(int id) {
	Inst& q = gInst[id];
	for (int x = q.cx0; x <= q.cx1; x++) for (int z = q.cz0; z <= q.cz1; z++) {
		auto it = grid.find(key2(x, z)); if (it == grid.end()) continue;
		auto& v = it->second; for (size_t i = 0; i < v.size(); i++) if (v[i] == id) { v[i] = v.back(); v.pop_back(); break; }
	}
	q.cx0 = q.cz0 = 0; q.cx1 = q.cz1 = -1;
}
static V3 halfOf(const Inst& q) { const MeshInfo& m = gMesh[q.mesh]; return (m.hi - m.lo) * .5f * q.scale; }
static V3 midOf(const Inst& q) { const MeshInfo& m = gMesh[q.mesh]; return q.cf.point((m.hi + m.lo) * .5f * q.scale); }
void worldUpdate(int id) {
	Inst& q = gInst[id]; V3 h = halfOf(q); q.center = midOf(q); q.radius = len(h) + (q.sway > 0 ? 1.5f : 0);
	if (!(q.flags & (F_COLLIDE | F_QUERY | F_HULL))) return;
	float ex = fabsf(q.cf.x.x) * h.x + fabsf(q.cf.y.x) * h.y + fabsf(q.cf.z.x) * h.z, ez = fabsf(q.cf.x.z) * h.x + fabsf(q.cf.y.z) * h.y + fabsf(q.cf.z.z) * h.z;
	int x0 = (int)floorf((q.center.x - ex) / CELL), x1 = (int)floorf((q.center.x + ex) / CELL), z0 = (int)floorf((q.center.z - ez) / CELL), z1 = (int)floorf((q.center.z + ez) / CELL);
	if (x0 == q.cx0 && x1 == q.cx1 && z0 == q.cz0 && z1 == q.cz1) return;
	unlink(id); q.cx0 = x0; q.cx1 = x1; q.cz0 = z0; q.cz1 = z1;
	for (int x = x0; x <= x1; x++) for (int z = z0; z <= z1; z++) grid[key2(x, z)].push_back(id);
}
void worldRemove(int id) { if (gInst[id].flags & (F_COLLIDE | F_QUERY | F_HULL)) unlink(id); }

struct TChunk { float x0, z0, res; int n; std::vector<float> h; };
static std::unordered_map<int64_t, TChunk> ter; static std::unordered_map<int64_t, int64_t> terAt; static float terSize = 0;
void terrainStore(int64_t key, float x0, float z0, float res, int n, const float* h) {
	TChunk& c = ter[key]; c.x0 = x0; c.z0 = z0; c.res = res; c.n = n; c.h.assign(h, h + (n + 3) * (n + 3)); terSize = n * res;
	terAt[key2((int)floorf(x0 / terSize + .5f), (int)floorf(z0 / terSize + .5f))] = key;
}
void terrainDrop(int64_t key) { auto it = ter.find(key); if (it == ter.end()) return; terAt.erase(key2((int)floorf(it->second.x0 / terSize + .5f), (int)floorf(it->second.z0 / terSize + .5f))); ter.erase(it); }
bool terrainHeight(float x, float z, float& h, V3* nrm) {
	if (terSize <= 0) return false;
	auto it = terAt.find(key2((int)floorf(x / terSize), (int)floorf(z / terSize))); if (it == terAt.end()) return false;
	const TChunk& c = ter[it->second]; float fx = (x - c.x0) / c.res, fz = (z - c.z0) / c.res;
	int i = std::min((int)fx, c.n - 1), j = std::min((int)fz, c.n - 1); fx -= i; fz -= j; int g = c.n + 3; const float* p = &c.h[(i + 1) * g + j + 1];
	float a = p[0], b = p[1], d = p[g], e = p[g + 1], dx, dz;
	if (fx + fz <= 1) { h = a + (d - a) * fx + (b - a) * fz; dx = d - a; dz = b - a; } else { h = e + (b - e) * (1 - fx) + (d - e) * (1 - fz); dx = e - b; dz = e - d; }
	if (nrm) *nrm = norm({ -dx, c.res, -dz });
	return true;
}

static bool rayBox(const Inst& q, V3 o, V3 d, float& t, V3& n) {
	V3 h = halfOf(q), lo = q.cf.idir(o - q.center), ld = q.cf.idir(d); float a = 0, b = t; int ax = -1; float sg = 0;
	for (int i = 0; i < 3; i++) {
		if (fabsf(ld[i]) < 1e-8f) { if (fabsf(lo[i]) > h[i]) return false; continue; }
		float inv = 1 / ld[i], t0 = (-h[i] - lo[i]) * inv, t1 = (h[i] - lo[i]) * inv, s = -1; if (t0 > t1) { std::swap(t0, t1); s = 1; }
		if (t0 > a) { a = t0; ax = i; sg = s; } b = std::min(b, t1); if (a > b) return false;
	}
	if (ax < 0) return false;
	t = a; n = (ax == 0 ? q.cf.x : ax == 1 ? q.cf.y : q.cf.z) * sg; return true;
}
Hit worldRay(V3 o, V3 d, float maxT, u32 mask) {
	Hit r; float best = maxT; stampNo++;
	int x = (int)floorf(o.x / CELL), z = (int)floorf(o.z / CELL), sx = d.x > 0 ? 1 : -1, sz = d.z > 0 ? 1 : -1;
	float dx = fabsf(d.x) > 1e-7f ? CELL / fabsf(d.x) : 1e9f, dz = fabsf(d.z) > 1e-7f ? CELL / fabsf(d.z) : 1e9f;
	float tx = fabsf(d.x) > 1e-7f ? ((x + (sx > 0)) * CELL - o.x) / d.x : 1e9f, tz = fabsf(d.z) > 1e-7f ? ((z + (sz > 0)) * CELL - o.z) / d.z : 1e9f, t = 0;
	for (int k = 0; k < 400 && t <= best; k++) {
		auto it = grid.find(key2(x, z));
		if (it != grid.end()) for (int id : it->second) { Inst& q = gInst[id]; if (q.stamp == stampNo) continue; q.stamp = stampNo; if (!(q.flags & mask)) continue; V3 n; float s = best; if (rayBox(q, o, d, s, n) && s < best) { best = s; r.ok = true; r.id = id; r.n = n; } }
		if (tx < tz) { t = tx; tx += dx; x += sx; } else { t = tz; tz += dz; z += sz; }
	}
	float h, step = 2, pt = 0; bool prev = terrainHeight(o.x, o.z, h, nullptr) && o.y >= h;
	for (float s = std::min(step, best); prev; s = std::min(s + step, best)) {
		V3 p = o + d * s; if (!terrainHeight(p.x, p.z, h, nullptr)) break;
		if (p.y < h) { float a = pt, b = s; for (int i = 0; i < 12; i++) { float m = (a + b) * .5f; V3 q = o + d * m; if (terrainHeight(q.x, q.z, h, nullptr) && q.y < h) b = m; else a = m; } best = a; r.ok = true; r.id = -1; V3 q = o + d * a; terrainHeight(q.x, q.z, h, &r.n); break; }
		pt = s; if (s >= best) break; step = std::max(1.5f, (p.y - h) * .5f);
	}
	r.t = best; r.p = o + d * best; return r;
}

void bodyMove(Body& b, float dt, float step) {
	int subs = std::max(1, std::min(8, (int)ceilf(len(b.v) * dt / (b.r * .5f)))); float h = dt / subs; bool was = b.grounded;
	for (int s = 0; s < subs; s++) {
		b.p += b.v * h;
		for (int it = 0; it < 3; it++) {
			bool any = false; stampNo++; V3 lo = b.p + V3(0, step + b.r, 0), hi = b.p + V3(0, b.height - b.r, 0);
			for (int x = (int)floorf((b.p.x - b.r) / CELL); x <= (int)floorf((b.p.x + b.r) / CELL); x++) for (int z = (int)floorf((b.p.z - b.r) / CELL); z <= (int)floorf((b.p.z + b.r) / CELL); z++) {
				auto g = grid.find(key2(x, z)); if (g == grid.end()) continue;
				for (int id : g->second) {
					Inst& q = gInst[id]; if (q.stamp == stampNo || !(q.flags & F_COLLIDE)) continue; q.stamp = stampNo;
					V3 hf = halfOf(q), a = q.cf.idir(lo - q.center), c = q.cf.idir(hi - q.center), ab = c - a, p = (a + c) * .5f, k; float L = dot(ab, ab);
					for (int i = 0; i < 5; i++) { k = vmax(hf * -1, vmin(hf, p)); p = L > 1e-6f ? a + ab * clampf(dot(k - a, ab) / L, 0, 1) : a; }
					k = vmax(hf * -1, vmin(hf, p)); V3 d = p - k; float l = len(d);
					if (l >= b.r) continue; V3 n; float push;
					if (l > 1e-4f) { n = d * (1 / l); push = b.r - l; } else { int m = 0; float bd = 1e9f; for (int i = 0; i < 3; i++) { float e = hf[i] - fabsf(p[i]); if (e < bd) { bd = e; m = i; } } n = V3(); n[m] = p[m] < 0 ? -1.f : 1.f; push = bd + b.r; }
					V3 w = q.cf.dir(n); b.p += w * (push + .001f); float vn = dot(b.v, w); if (vn < 0) b.v = b.v - w * vn; any = true;
				}
			}
			if (!any) break;
		}
		float best = -1e9f; int gid = -1; V3 gn(0, 1, 0);
		static const float off[5][2] = { { 0, 0 }, { .6f, 0 }, { -.6f, 0 }, { 0, .6f }, { 0, -.6f } };
		float reach = step + b.r + (was && b.v.y <= .1f ? 1.4f : .05f) + std::max(-b.v.y * h, 0.f);
		for (auto& o : off) { Hit t = worldRay(b.p + V3(o[0] * b.r, step + b.r, o[1] * b.r), V3(0, -1, 0), reach, F_COLLIDE); if (t.ok && t.p.y > best && t.n.y > .55f) { best = t.p.y; gid = t.id; gn = t.n; } }
		float th; V3 tn; if (terrainHeight(b.p.x, b.p.z, th, &tn) && b.p.y < th) { if (th > best) { best = th; gid = -1; gn = tn; } }
		b.grounded = false;
		if (best > -1e8f && b.v.y <= .1f && b.p.y <= best + (was ? 1.4f : .05f)) { b.p.y = best; b.v.y = 0; b.grounded = true; b.ground = gid; was = true; } else was = false;
	}
}

static bool inBox(const Inst& q, V3 p, float pad) { V3 l = q.cf.idir(p - q.center), h = halfOf(q); return fabsf(l.x) < h.x + pad && fabsf(l.y) < h.y + pad && fabsf(l.z) < h.z + pad; }
int boxTouch(const CF& c, V3 h, int skip, Touch* out, int room) {
	int n = 0; static std::vector<int> around; around.clear(); stampNo++; const V3 a[3] = { c.x, c.y, c.z }; float reach = len(h), top = -1e9f, tall = fabsf(c.y.y) * h.y + fabsf(c.x.y) * h.x + fabsf(c.z.y) * h.z;
	for (int x = -1; x <= 1; x += 2) for (int z = -1; z <= 1; z += 2) { V3 p = c.p + c.x * (h.x * x) + c.z * (h.z * z); float g; if (terrainHeight(p.x, p.z, g, nullptr)) top = std::max(top, g); }
	{ float g; if (terrainHeight(c.p.x, c.p.z, g, nullptr)) top = std::max(top, g); }
	if (top > c.p.y - tall - 2) {
		int nz = h.z > 3 ? 4 : 2, nx = h.x > 3 ? 3 : 2;
		for (int y = -1; y <= 1; y += 2) for (int i = 0; i < nx; i++) for (int j = 0; j < nz; j++) {
			V3 p = c.point({ h.x * (2.f * i / (nx - 1) - 1), h.y * y, h.z * (2.f * j / (nz - 1) - 1) }), m; float g;
			if (n < room && terrainHeight(p.x, p.z, g, &m) && p.y < g) out[n++] = { p, m, std::min((g - p.y) * m.y, 4.f), -1 };
		}
	}
	float ex = fabsf(c.x.x) * h.x + fabsf(c.y.x) * h.y + fabsf(c.z.x) * h.z, ez = fabsf(c.x.z) * h.x + fabsf(c.y.z) * h.y + fabsf(c.z.z) * h.z;
	for (int x = (int)floorf((c.p.x - ex) / CELL); x <= (int)floorf((c.p.x + ex) / CELL); x++) for (int z = (int)floorf((c.p.z - ez) / CELL); z <= (int)floorf((c.p.z + ez) / CELL); z++) {
		auto g = grid.find(key2(x, z)); if (g == grid.end()) continue;
		for (int id : g->second) { Inst& q = gInst[id]; if (q.stamp == stampNo || id == skip || (q.flags & (F_COLLIDE | F_QUERY)) != (F_COLLIDE | F_QUERY) && !(q.flags & F_HULL)) continue; q.stamp = stampNo; V3 d = q.center - c.p; float r = reach + len(halfOf(q)); if (dot(d, d) < r * r) around.push_back(id); }
	}
	for (int id : around) {
		const Inst& q = gInst[id]; const V3 k = halfOf(q), d = c.p - q.center, b[3] = { q.cf.x, q.cf.y, q.cf.z }; bool apart = false;
		auto over = [&](V3 e) { return fabsf(dot(e, a[0])) * h.x + fabsf(dot(e, a[1])) * h.y + fabsf(dot(e, a[2])) * h.z + fabsf(dot(e, b[0])) * k.x + fabsf(dot(e, b[1])) * k.y + fabsf(dot(e, b[2])) * k.z - fabsf(dot(e, d)); };
		V3 way[6]; float deep[6], score[6];
		for (int i = 0; i < 6 && !apart; i++) { V3 e = i < 3 ? b[i] : a[i - 3]; deep[i] = over(e); apart = deep[i] <= 0; way[i] = dot(e, d) < 0 ? -e : e; score[i] = i < 3 ? deep[i] * (way[i].y > .7f ? .4f : 1) : deep[i] * 1.15f + .03f; }
		for (int i = 0; i < 9 && !apart; i++) { V3 e = cross(a[i / 3], b[i % 3]); float l = len(e); if (l > .05f) apart = over(e * (1 / l)) <= 0; }
		if (apart) continue;
		int w = -1; V3 at;
		for (int t = 0; t < 6; t++) {
			w = 0; for (int i = 1; i < 6; i++) if (score[i] < score[w]) w = i;
			if (score[w] > 1e8f) { w = -1; break; }
			V3 m = way[w]; at = c.p; for (int i = 0; i < 3; i++) { float s = dot(m, a[i]); if (fabsf(s) > .02f) at = at - a[i] * (h[i] * (s > 0 ? 1.f : -1.f)); }
			V3 l = vmax(k * -1, vmin(k, q.cf.idir(at - q.center))); at = q.center + q.cf.dir(l); bool inner = false;
			if (deep[w] < 1.2f) for (int o : around) if (o != id && inBox(gInst[o], at + m * .3f, -.02f)) { inner = true; break; }
			if (!inner) break; score[w] = 1e9f;
		}
		if (w < 0) continue;
		V3 m = way[w]; int had = n; float face = dot(m, q.center) + fabsf(dot(m, b[0])) * k.x + fabsf(dot(m, b[1])) * k.y + fabsf(dot(m, b[2])) * k.z;
		for (int i = 0; i < 8 && n < room; i++) { V3 p = c.point({ i & 1 ? h.x : -h.x, i & 2 ? h.y : -h.y, i & 4 ? h.z : -h.z }); if (inBox(q, p, .02f)) { float e = w < 3 ? face - dot(m, p) : deep[w]; if (e > 0) out[n++] = { p, m, std::min(e, deep[w]), id }; } }
		for (int i = 0; i < 8 && n < room; i++) { V3 p = q.center + q.cf.dir({ i & 1 ? k.x : -k.x, i & 2 ? k.y : -k.y, i & 4 ? k.z : -k.z }), l = c.idir(p - c.p); if (fabsf(l.x) < h.x && fabsf(l.y) < h.y && fabsf(l.z) < h.z) out[n++] = { p, m, deep[w], id }; }
		if (n == had && n < room) out[n++] = { at, m, deep[w], id };
	}
	return n;
}
CF spun(CF q, V3 rate, float dt) {
	float w = len(rate) * dt; if (w < 1e-5f) return q; V3 a = norm(rate), p = q.p; CF r; float cs = cosf(w), s = sinf(w), k = 1 - cs;
	r.x = { a.x * a.x * k + cs, a.x * a.y * k + a.z * s, a.x * a.z * k - a.y * s }; r.y = { a.x * a.y * k - a.z * s, a.y * a.y * k + cs, a.y * a.z * k + a.x * s }; r.z = { a.x * a.z * k + a.y * s, a.y * a.z * k - a.x * s, a.z * a.z * k + cs };
	q.p = V3(); q = r * q; q.x = norm(q.x); q.y = norm(q.y - q.x * dot(q.x, q.y)); q.z = cross(q.x, q.y); q.p = p; return q;
}
bool stillThere(int id, float y) { return id < 0 || gInst[id].alive && (gInst[id].flags & F_COLLIDE) && fabsf(gInst[id].center.y - y) < .2f; }
void rigidStep(Rigid& b, float h, float gravity) {
	b.v.y -= gravity * h; b.v = b.v * std::max(0.f, 1 - .12f * h); b.w = b.w * std::max(0.f, 1 - .3f * h);
	float small = std::min({ b.half.x, b.half.y, b.half.z }), sp = len(b.v), go = sp * h;
	if (go > small) { V3 d = b.v * (1 / sp); Hit t = worldRay(b.p, d, go + small, F_COLLIDE); if (t.ok) go = std::max(0.f, t.t - small * .8f); b.p += d * go; } else b.p += b.v * h;
	b.r = spun(b.r, b.w, h); CF c = b.r; c.p = b.p; Touch t[12]; int n = boxTouch(c, b.half, -1, t, 12); if (!n) { b.calm = 0; return; }
	V3 s = vmax(b.half, V3(.12f, .12f, .12f)); V3 inv(3 / (s.y * s.y + s.z * s.z), 3 / (s.x * s.x + s.z * s.z), 3 / (s.x * s.x + s.y * s.y)); float push[12] = {}, back[12];
	auto turn = [&](V3 j) { V3 l = b.r.idir(j); return b.r.dir({ l.x * inv.x, l.y * inv.y, l.z * inv.z }); };
	for (int i = 0; i < n; i++) { float vn = dot(b.v + cross(b.w, t[i].p - b.p), t[i].n); back[i] = vn < -12 ? -vn * .3f : 0; }
	for (int k = 0; k < 5; k++) for (int i = 0; i < n; i++) {
		V3 r = t[i].p - b.p, m = t[i].n, v = b.v + cross(b.w, r); float vn = dot(v, m), j = (back[i] - vn) / (1 + dot(cross(turn(cross(r, m)), r), m)), was = push[i]; push[i] = std::max(0.f, was + j); j = push[i] - was;
		b.v += m * j; b.w += turn(cross(r, m * j)); v = b.v + cross(b.w, r); V3 along = v - m * dot(v, m); float l = len(along); if (l < 1e-3f) continue;
		along = along * (1 / l); float f = std::min(l / (1 + dot(cross(turn(cross(r, along)), r), along)), push[i] * .55f + gravity * h * .05f); b.v = b.v - along * f; b.w = b.w - turn(cross(r, along * f));
	}
	V3 fix; for (int i = 0; i < n; i++) { float need = t[i].depth - .02f - dot(fix, t[i].n); if (need > 0) fix += t[i].n * need; } b.p += fix * .5f;
	b.w = b.w * std::max(0.f, 1 - 1.6f * h); float lw = len(b.w); if (lw > 24) b.w = b.w * (24 / lw);
	b.calm = len(b.v) < 2.6f && lw * len(b.half) < 2.2f ? b.calm + h : 0; if (b.calm > .22f) { b.rest = true; b.on = t[0].id; b.onY = t[0].id >= 0 ? gInst[t[0].id].center.y : 0; b.v = b.w = V3(); }
}
