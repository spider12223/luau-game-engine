#include <filesystem>
#include "core.h"
#include <d3d11_1.h>
#include <dxgi1_6.h>
#include <d3dcompiler.h>
#include <wincodec.h>
#include <wrl/client.h>
#include <random>
#include <thread>
#pragma comment(lib, "d3d11.lib")
#pragma comment(lib, "dxgi.lib")
#pragma comment(lib, "d3dcompiler.lib")
#pragma comment(lib, "windowscodecs.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "gdi32.lib")
#pragma comment(lib, "user32.lib")
using Microsoft::WRL::ComPtr;

Gfx gfx;
std::vector<Inst> gInst;
std::vector<MeshInfo> gMesh;
const char* gPassNames[12] = { "skies", "shadow", "reflect", "depth", "ao", "main", "sky+water", "particles", "volume", "bloom", "tone+ui", "" };

static ComPtr<ID3D11Device> dev;
static ComPtr<ID3D11DeviceContext> ctx;
static ComPtr<IDXGISwapChain1> swap;

struct Tex { ComPtr<ID3D11Texture2D> t; ComPtr<ID3D11ShaderResourceView> srv; ComPtr<ID3D11RenderTargetView> rtv; ComPtr<ID3D11DepthStencilView> dsv; int w = 0, h = 0; };
static Tex back, colorMS, depthMS, hdr, depthLin, ao, aoTmp, vol, volTmp, refl, reflD, bloom[6];
static ComPtr<ID3D11Texture2D> shadowT; static ComPtr<ID3D11ShaderResourceView> shadowSrv; static ComPtr<ID3D11DepthStencilView> shadowDsv[3];
static ComPtr<ID3D11Buffer> cb, instBuf, partBuf, uiBuf;
static UINT instCap = 0;
static ComPtr<ID3D11SamplerState> sWrap, sEdge, sCmp;
static ComPtr<ID3D11RasterizerState> rBack, rNone, rFront, rShadow, rUi;
static ComPtr<ID3D11DepthStencilState> dWrite, dEqual, dRead, dNone, dShadow;
static ComPtr<ID3D11BlendState> bOff, bPre, bAdd;

struct Shader { ComPtr<ID3D11VertexShader> vs; ComPtr<ID3D11PixelShader> ps; ComPtr<ID3D11InputLayout> il; };
static Shader shMain, shGlass, shMirror, shShadow, shTerrain, shTerrainShadow, shGrass, shSky, shWater, shPart, shAO, shAOBlur, shVol, shVolUp, shBright, shBloomUp, shTone, shUI, shCopyDepth, shResolve, shSkyNow;

constexpr int LODS = 3; static const float lodCell[LODS] = { 0, 1.f / 24, 1.f / 8 };
struct GpuMesh { ComPtr<ID3D11Buffer> vb, ib; UINT first[LODS] = {}, count[LODS] = {}; };
static std::vector<GpuMesh> meshes;
struct Chunk { ComPtr<ID3D11Buffer> vb, grass, ib; UINT blades = 0, count = 0; V3 lo, hi; bool dirty = true; int level = 0; float res = 0; int n = 0; };
static std::unordered_map<int64_t, Chunk> chunks;
static ComPtr<ID3D11Buffer> terrainIb; static int terrainN = 0; static UINT terrainCount = 0;
static std::unordered_set<int64_t> have[2]; static float span[2] = {};
static int64_t haveKey(int l, float x, float z) { return ((int64_t)(int)floorf(x / span[l]) << 32) ^ (u32)(int)floorf(z / span[l]); }
static void farDirty(int level, V3 lo, V3 hi) { for (auto& kv : chunks) { Chunk& c = kv.second; if (c.level > level && c.lo.x <= hi.x + c.res && c.hi.x >= lo.x - c.res && c.lo.z <= hi.z + c.res && c.hi.z >= lo.z - c.res) c.dirty = true; } }

static const int SKIN = 512, SKINS = 48;
static const int FACE = 512, PEOPLE = 176; static ComPtr<ID3D11Texture2D> peopleT; static ComPtr<ID3D11ShaderResourceView> peopleSrv; static int peopleCount = 0;
static int wallImage = -1;
static ComPtr<ID3D11Texture2D> skinT[3]; static ComPtr<ID3D11ShaderResourceView> skinSrv[3];
static int skinCount = 0, groundBase = 0;
static std::vector<Tex> images;
static const int SKYW = 4096, SKYH = 1024, SKIES = 5; static ComPtr<ID3D11Texture2D> skyT; static ComPtr<ID3D11ShaderResourceView> skySrv; static Tex skyNow; static float skyPeak[SKIES]; static V3 skySh[SKIES][9];
static Tex sprites;

struct Glyph { float u0, v0, u1, v1, w, h, ox, oy, adv; };
struct Font { Tex tex; Glyph g[2][256]; float size[2]; };
static Font fonts[8];

struct GpuInst { float r[12]; float c[4]; float p[4]; float s[4]; };

#pragma pack(push, 4)
struct FrameCB {
	M4 VP, InvVP, ShadowVP[3], ViewVP;
	float Cam[4], Sun[4], SunCol[4], SkyTop[4], SkyHor[4], Ground[4], Fog[4], FogCol[4], Screen[4], Cascade[4], Clip[4], Grade0[4], Grade1[4], Grade2[4], Wind[4], Vol[4], Cloud[4], SkyA[4], SkyB[4], SkyR[4], SkyT[4], SkyK[4], SkySh[9][4];
	float Lights[24][12];
	float VolA[16][4], VolB[16][4];
};
#pragma pack(pop)
static FrameCB fc;

static bool ok(HRESULT hr, const char* what) {
	if (FAILED(hr)) { logf("ERROR", "gfx", "%s failed 0x%08x", what, (unsigned)hr); return false; }
	return true;
}

M4 invert(const M4& a) {
	const float* m = a.m; float inv[16];
	inv[0] = m[5] * m[10] * m[15] - m[5] * m[11] * m[14] - m[9] * m[6] * m[15] + m[9] * m[7] * m[14] + m[13] * m[6] * m[11] - m[13] * m[7] * m[10];
	inv[4] = -m[4] * m[10] * m[15] + m[4] * m[11] * m[14] + m[8] * m[6] * m[15] - m[8] * m[7] * m[14] - m[12] * m[6] * m[11] + m[12] * m[7] * m[10];
	inv[8] = m[4] * m[9] * m[15] - m[4] * m[11] * m[13] - m[8] * m[5] * m[15] + m[8] * m[7] * m[13] + m[12] * m[5] * m[11] - m[12] * m[7] * m[9];
	inv[12] = -m[4] * m[9] * m[14] + m[4] * m[10] * m[13] + m[8] * m[5] * m[14] - m[8] * m[6] * m[13] - m[12] * m[5] * m[10] + m[12] * m[6] * m[9];
	inv[1] = -m[1] * m[10] * m[15] + m[1] * m[11] * m[14] + m[9] * m[2] * m[15] - m[9] * m[3] * m[14] - m[13] * m[2] * m[11] + m[13] * m[3] * m[10];
	inv[5] = m[0] * m[10] * m[15] - m[0] * m[11] * m[14] - m[8] * m[2] * m[15] + m[8] * m[3] * m[14] + m[12] * m[2] * m[11] - m[12] * m[3] * m[10];
	inv[9] = -m[0] * m[9] * m[15] + m[0] * m[11] * m[13] + m[8] * m[1] * m[15] - m[8] * m[3] * m[13] - m[12] * m[1] * m[11] + m[12] * m[3] * m[9];
	inv[13] = m[0] * m[9] * m[14] - m[0] * m[10] * m[13] - m[8] * m[1] * m[14] + m[8] * m[2] * m[13] + m[12] * m[1] * m[10] - m[12] * m[2] * m[9];
	inv[2] = m[1] * m[6] * m[15] - m[1] * m[7] * m[14] - m[5] * m[2] * m[15] + m[5] * m[3] * m[14] + m[13] * m[2] * m[7] - m[13] * m[3] * m[6];
	inv[6] = -m[0] * m[6] * m[15] + m[0] * m[7] * m[14] + m[4] * m[2] * m[15] - m[4] * m[3] * m[14] - m[12] * m[2] * m[7] + m[12] * m[3] * m[6];
	inv[10] = m[0] * m[5] * m[15] - m[0] * m[7] * m[13] - m[4] * m[1] * m[15] + m[4] * m[3] * m[13] + m[12] * m[1] * m[7] - m[12] * m[3] * m[5];
	inv[14] = -m[0] * m[5] * m[14] + m[0] * m[6] * m[13] + m[4] * m[1] * m[14] - m[4] * m[2] * m[13] - m[12] * m[1] * m[6] + m[12] * m[2] * m[5];
	inv[3] = -m[1] * m[6] * m[11] + m[1] * m[7] * m[10] + m[5] * m[2] * m[11] - m[5] * m[3] * m[10] - m[9] * m[2] * m[7] + m[9] * m[3] * m[6];
	inv[7] = m[0] * m[6] * m[11] - m[0] * m[7] * m[10] - m[4] * m[2] * m[11] + m[4] * m[3] * m[10] + m[8] * m[2] * m[7] - m[8] * m[3] * m[6];
	inv[11] = -m[0] * m[5] * m[11] + m[0] * m[7] * m[9] + m[4] * m[1] * m[11] - m[4] * m[3] * m[9] - m[8] * m[1] * m[7] + m[8] * m[3] * m[5];
	inv[15] = m[0] * m[5] * m[10] - m[0] * m[6] * m[9] - m[4] * m[1] * m[10] + m[4] * m[2] * m[9] + m[8] * m[1] * m[6] - m[8] * m[2] * m[5];
	double d = (double)m[0] * inv[0] + (double)m[1] * inv[4] + (double)m[2] * inv[8] + (double)m[3] * inv[12];
	M4 r; for (int i = 0; i < 16; i++) r.m[i] = (float)(inv[i] / d);
	return r;
}
static M4 viewOf(const CF& c) {
	CF i = c.inverse(); M4 r;
	float m[16] = { i.x.x, i.y.x, i.z.x, i.p.x, i.x.y, i.y.y, i.z.y, i.p.y, i.x.z, i.y.z, i.z.z, i.p.z, 0, 0, 0, 1 };
	memcpy(r.m, m, 64); return r;
}
static M4 persp(float fovDeg, float aspect, float n) {
	float f = 1 / tanf(fovDeg * 0.00872665f); M4 r;
	float m[16] = { f / aspect, 0, 0, 0, 0, f, 0, 0, 0, 0, 0, n, 0, 0, -1, 0 };
	memcpy(r.m, m, 64); return r;
}
static M4 ortho(float r_, float n, float f) {
	M4 r; float m[16] = { 1 / r_, 0, 0, 0, 0, 1 / r_, 0, 0, 0, 0, -1 / (f - n), -n / (f - n), 0, 0, 0, 1 };
	memcpy(r.m, m, 64); return r;
}

static std::string source;
static ComPtr<ID3DBlob> compile(const char* entry, const char* target, const char* define = nullptr) {
	ComPtr<ID3DBlob> b, e;
	unsigned long long key = 14695981039346656037ull, has = 0;
	for (const std::string& t : { source, std::string(entry), std::string(target), std::string(define ? define : "") }) for (u8 c : t) key = (key ^ c) * 1099511628211ull;
	std::string path = std::string("cache/") + entry + ".cso", part = path + std::to_string(GetCurrentProcessId()) + "_" + std::to_string(GetCurrentThreadId());
	std::error_code ec; auto size = std::filesystem::file_size(path, ec);
	if (!ec && size > 8) if (FILE* f = fopen(path.c_str(), "rb")) {
		bool good = fread(&has, 8, 1, f) == 1 && has == key && SUCCEEDED(D3DCreateBlob((SIZE_T)size - 8, &b)) && fread(b->GetBufferPointer(), 1, (size_t)size - 8, f) == size - 8;
		fclose(f); if (good) return b; b.Reset();
	}
	D3D_SHADER_MACRO mac[2] = { { define, "1" }, { nullptr, nullptr } };
	HRESULT hr = D3DCompile(source.data(), source.size(), "shaders.hlsl", define ? mac : nullptr, nullptr, entry, target, D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &b, &e);
	if (FAILED(hr)) logf("ERROR", "shader", "%s: %s", entry, e ? (char*)e->GetBufferPointer() : "unknown");
	else if (std::filesystem::create_directories("cache", ec); FILE* f = fopen(part.c_str(), "wb")) {
		bool good = fwrite(&key, 8, 1, f) == 1 && fwrite(b->GetBufferPointer(), 1, b->GetBufferSize(), f) == b->GetBufferSize(); fclose(f);
		if (good) std::filesystem::rename(part, path, ec); if (!good || ec) std::filesystem::remove(part, ec);
	}
	return b;
}

static Tex target(int w, int h, DXGI_FORMAT f, UINT samples = 1, bool depth = false, DXGI_FORMAT srv = DXGI_FORMAT_UNKNOWN, DXGI_FORMAT dsv = DXGI_FORMAT_UNKNOWN) {
	Tex t; t.w = w; t.h = h;
	D3D11_TEXTURE2D_DESC d = { (UINT)w, (UINT)h, 1, 1, f, { samples, samples > 1 ? (UINT)D3D11_STANDARD_MULTISAMPLE_PATTERN : 0 }, D3D11_USAGE_DEFAULT, (UINT)(D3D11_BIND_SHADER_RESOURCE | (depth ? D3D11_BIND_DEPTH_STENCIL : D3D11_BIND_RENDER_TARGET)), 0, 0 };
	if (!ok(dev->CreateTexture2D(&d, nullptr, &t.t), "target")) return t;
	D3D11_SHADER_RESOURCE_VIEW_DESC s = {}; s.Format = depth ? srv : f;
	s.ViewDimension = samples > 1 ? D3D11_SRV_DIMENSION_TEXTURE2DMS : D3D11_SRV_DIMENSION_TEXTURE2D; s.Texture2D.MipLevels = 1;
	ok(dev->CreateShaderResourceView(t.t.Get(), &s, &t.srv), "srv");
	if (depth) {
		D3D11_DEPTH_STENCIL_VIEW_DESC v = {}; v.Format = dsv; v.ViewDimension = samples > 1 ? D3D11_DSV_DIMENSION_TEXTURE2DMS : D3D11_DSV_DIMENSION_TEXTURE2D;
		ok(dev->CreateDepthStencilView(t.t.Get(), &v, &t.dsv), "dsv");
	} else ok(dev->CreateRenderTargetView(t.t.Get(), nullptr, &t.rtv), "rtv");
	return t;
}
static Tex texture(int w, int h, DXGI_FORMAT f, const void* px, int stride, bool dynamic = false, bool mips = false) {
	Tex t; t.w = w; t.h = h;
	D3D11_TEXTURE2D_DESC d = { (UINT)w, (UINT)h, mips ? 0u : 1u, 1, f, { 1, 0 }, D3D11_USAGE_DEFAULT, (UINT)(D3D11_BIND_SHADER_RESOURCE | (mips ? D3D11_BIND_RENDER_TARGET : 0)), 0, (UINT)(mips ? D3D11_RESOURCE_MISC_GENERATE_MIPS : 0) };
	ok(dev->CreateTexture2D(&d, nullptr, &t.t), "texture");
	ok(dev->CreateShaderResourceView(t.t.Get(), nullptr, &t.srv), "texture srv");
	if (px) ctx->UpdateSubresource(t.t.Get(), 0, nullptr, px, stride, 0);
	if (mips) ctx->GenerateMips(t.srv.Get());
	return t;
}
static ComPtr<ID3D11Buffer> buffer(UINT bytes, UINT bind, const void* data, bool dyn = false) {
	ComPtr<ID3D11Buffer> b;
	D3D11_BUFFER_DESC d = { bytes, dyn ? D3D11_USAGE_DYNAMIC : D3D11_USAGE_IMMUTABLE, bind, dyn ? (UINT)D3D11_CPU_ACCESS_WRITE : 0u, 0, 0 };
	D3D11_SUBRESOURCE_DATA s = { data, 0, 0 };
	ok(dev->CreateBuffer(&d, data ? &s : nullptr, &b), "buffer");
	return b;
}

static float nh(int x, int y, int s) { u32 n = x * 374761393u + y * 668265263u + s * 982451653u; n = (n ^ (n >> 13)) * 1274126177u; return ((n ^ (n >> 16)) & 0xffff) / 65535.f; }
static float vn(float x, float y, int s) {
	int ix = (int)floorf(x), iy = (int)floorf(y); float fx = x - ix, fy = y - iy;
	fx = fx * fx * (3 - 2 * fx); fy = fy * fy * (3 - 2 * fy);
	float a = nh(ix, iy, s) * (1 - fx) + nh(ix + 1, iy, s) * fx, b = nh(ix, iy + 1, s) * (1 - fx) + nh(ix + 1, iy + 1, s) * fx;
	return a * (1 - fy) + b * fy;
}
static float fbm(float x, float y, int s) { return vn(x, y, s) * .5f + vn(x * 2, y * 2, s + 1) * .26f + vn(x * 4, y * 4, s + 2) * .14f + vn(x * 8, y * 8, s + 3) * .1f; }

static void makeSprites() {
	const int S = 256; std::vector<u8> px(S * 8 * S * 4);
	for (int k = 0; k < 8; k++) for (int y = 0; y < S; y++) for (int x = 0; x < S; x++) {
		float u = (x + .5f) / S * 2 - 1, v = (y + .5f) / S * 2 - 1, d = sqrtf(u * u + v * v), a = 0, l = 1;
		if (k == 0) { float n = fbm(u * 3 + 9, v * 3 + 4, 3), m = fbm(u * 6 + 2, v * 6 + 7, 11); a = clampf((1 - d) * 1.9f - (1 - n) * 1.15f + .28f, 0, 1); a *= a * (3 - 2 * a); l = .62f + m * .55f + (-v) * .14f; }
		if (k == 1) { float n = fbm(u * 2.6f + 5, v * 3.4f + 3, 23), r = fabsf(1 - 2 * fbm(u * 4 + 1, v * 4 + 8, 31)); a = clampf((1 - d) * 2.1f - n * 1.35f, 0, 1); a = powf(a, .8f); l = .55f + r * .9f; }
		if (k == 2) { a = powf(clampf(1 - d, 0, 1), 2.2f); }
		if (k == 3) { float n = fbm(u * 4 + 3, v * 4, 41); a = clampf((n - .34f) * 4, 0, 1) * clampf((1 - d) * 3, 0, 1); l = .7f + nh(x / 6, y / 6, 7) * .4f; }
		if (k == 4) {
			static const float A[7] = { .2f, 1.05f, 2.1f, 2.85f, 3.9f, 4.75f, 5.6f }, L[7] = { .96f, .6f, .9f, .52f, .98f, .66f, .84f }; float n = fbm(u * 5 + 3, v * 5 + 1, 61);
			for (int j = 0; j < 7; j++) { float c = cosf(A[j]), s = sinf(A[j]), al = u * c + v * s, pe = fabsf(v * c - u * s), h = al / L[j]; if (al > 0 && h < 1) a = std::max(a, clampf(1 - pe / (.045f + .13f * (1 - h) * (.5f + h)), 0, 1) * powf(1 - h, .7f)); }
			a = clampf(a * (.75f + n * .6f) + powf(clampf(1 - d * 1.9f, 0, 1), 1.4f) * 1.2f, 0, 1); l = .8f + a * .2f;
		}
		if (k == 5) { float h = (1 - v) * .5f, n = fbm(u * 5 + 2, v * 2.2f + 6, 73), w = .1f + .85f * powf(h, .55f) * powf(1 - h, .7f); a = clampf(1.25f - fabsf(u) / w - n * .55f * h, 0, 1) * powf(clampf(1 - h, 0, 1), .8f) * clampf(h * 14, 0, 1); l = .75f + n * .5f; }
		if (k == 6) { float n = fbm(u * 4 + 7, v * 4 + 2, 87); a = expf(-powf((d - .8f) / (.05f + .05f * n), 2)) * (.45f + n * .7f); }
		if (k == 7) { float h = (1 - v) * .5f, n = fbm(u * 5 + 1, v * 3 + 9, 97), m = nh(x / 5, y / 5, 5), w = .16f + .7f * powf(h, .8f); a = clampf((1 - fabsf(u) / w) * 2.2f - n * 1.5f * (.35f + h) + .25f, 0, 1) * clampf((1 - h) * 3.2f, 0, 1) * clampf(h * 30, 0, 1); if (m > .93f && fabsf(u) < w && h < .92f) a = std::max(a, .8f); l = .5f + n * .75f; }
		u8* o = &px[(y * S * 8 + k * S + x) * 4]; u8 c = (u8)clampf(l * 255, 0, 255);
		o[0] = o[1] = o[2] = c; o[3] = (u8)(clampf(a, 0, 1) * 255);
	}
	sprites = texture(S * 8, S, DXGI_FORMAT_R8G8B8A8_UNORM, px.data(), S * 32);
}

static void makeFont(int id, const wchar_t* face, int weight, double grow = 1) {
	const int W = 2048, H = 1024;
	BITMAPINFO bi = {}; bi.bmiHeader = { sizeof(BITMAPINFOHEADER), W, -H, 1, 32, BI_RGB };
	void* bits = nullptr; HDC dc = CreateCompatibleDC(nullptr); HBITMAP bm = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
	SelectObject(dc, bm); SetBkMode(dc, TRANSPARENT); SetTextColor(dc, RGB(255, 255, 255)); memset(bits, 0, W * H * 4);
	int x = 2, y = 2, row = 0;
	int sizes[2] = { 26, 72 };
	for (int s = 0; s < 2; s++) {
		HFONT f = CreateFontW(-(int)lround(sizes[s] * grow), 0, 0, 0, weight, 0, 0, 0, DEFAULT_CHARSET, 0, 0, ANTIALIASED_QUALITY, 0, face);
		SelectObject(dc, f); fonts[id].size[s] = (float)sizes[s]; TEXTMETRICW tm; GetTextMetricsW(dc, &tm);
		for (int c = 32; c < 127; c++) {
			wchar_t ch = (wchar_t)c; ABC abc; GetCharABCWidthsW(dc, c, c, &abc); int w = abc.abcB + 4, h = tm.tmHeight;
			if (x + w + 4 > W) { x = 2; y += row + 2; row = 0; }
			row = std::max(row, h); RECT r = { x - abc.abcA + 2, y, x + w, y + h }; ExtTextOutW(dc, r.left, r.top, 0, nullptr, &ch, 1, nullptr);
			fonts[id].g[s][c] = { (float)x / W, (float)y / H, (float)(x + w) / W, (float)(y + h) / H, (float)w, (float)h, (float)abc.abcA - 2, 0, (float)(abc.abcA + abc.abcB + abc.abcC) };
			x += w + 3;
		}
		DeleteObject(f);
	}
	GdiFlush(); std::vector<u8> a(W * H); for (int i = 0; i < W * H; i++) a[i] = ((u8*)bits)[i * 4 + 1];
	fonts[id].tex = texture(W, H, DXGI_FORMAT_R8_UNORM, a.data(), W);
	DeleteObject(bm); DeleteDC(dc);
}

struct Query { ComPtr<ID3D11Query> dis, t[12]; bool used = false; };
static Query queries[4]; static int qAt = 0;

bool Gfx::init(HWND hwnd, int w_, int h_) {
	w = w_; h = h_;
	CoInitializeEx(nullptr, COINIT_MULTITHREADED);
	ComPtr<IDXGIFactory6> fac; if (!ok(CreateDXGIFactory2(0, IID_PPV_ARGS(&fac)), "factory")) return false;
	ComPtr<IDXGIAdapter1> ad; fac->EnumAdapterByGpuPreference(0, DXGI_GPU_PREFERENCE_HIGH_PERFORMANCE, IID_PPV_ARGS(&ad));
	DXGI_ADAPTER_DESC1 desc = {}; if (ad) ad->GetDesc1(&desc);
	D3D_FEATURE_LEVEL want[] = { D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0 }, got;
	if (!ok(D3D11CreateDevice(ad.Get(), ad ? D3D_DRIVER_TYPE_UNKNOWN : D3D_DRIVER_TYPE_HARDWARE, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT, want, 2, D3D11_SDK_VERSION, &dev, &got, &ctx), "device")) return false;
	logf("INFO", "gfx", "GPU %ls, %llu MB, feature level %x", desc.Description, (unsigned long long)(desc.DedicatedVideoMemory >> 20), got);
	if (hwnd) {
		DXGI_SWAP_CHAIN_DESC1 sd = {}; sd.Width = w; sd.Height = h; sd.Format = DXGI_FORMAT_R8G8B8A8_UNORM; sd.SampleDesc.Count = 1; sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT; sd.BufferCount = 3; sd.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD; sd.Flags = DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING;
		if (!ok(fac->CreateSwapChainForHwnd(dev.Get(), hwnd, &sd, nullptr, nullptr, &swap), "swapchain")) return false;
		fac->MakeWindowAssociation(hwnd, DXGI_MWA_NO_ALT_ENTER);
	}
	FILE* f = fopen("engine/shaders.hlsl", "rb"); if (!f) { logf("ERROR", "gfx", "engine/shaders.hlsl is missing"); return false; }
	fseek(f, 0, SEEK_END); source.resize(ftell(f)); fseek(f, 0, SEEK_SET); fread(&source[0], 1, source.size(), f); fclose(f);
	source += "\nTexture2DMS<float> DepthMS : register(t10); Texture2DMS<float4> ColorMS : register(t11);\nfloat psCopyDepth(FS i) : SV_Target { return DepthMS.Load(int2(i.pos.xy), 0); }\nfloat4 psResolve(FS i) : SV_Target { float3 s = 0; float w = 0; [unroll] for (int k = 0; k < 4; k++) { float3 c = ColorMS.Load(int2(i.pos.xy), k).rgb; float a = 1 / (1 + max(c.r, max(c.g, c.b))); s += c * a; w += a; } return float4(s / w, 1); }\n";
	double t0 = now();
	D3D11_INPUT_ELEMENT_DESC inst[] = {
		{ "POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0 }, { "NORMAL", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 12, D3D11_INPUT_PER_VERTEX_DATA, 0 }, { "COLOR", 0, DXGI_FORMAT_R8G8B8A8_UNORM, 0, 24, D3D11_INPUT_PER_VERTEX_DATA, 0 },
		{ "I", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, 0, D3D11_INPUT_PER_INSTANCE_DATA, 1 }, { "I", 1, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, 16, D3D11_INPUT_PER_INSTANCE_DATA, 1 }, { "I", 2, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, 32, D3D11_INPUT_PER_INSTANCE_DATA, 1 },
		{ "I", 3, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, 48, D3D11_INPUT_PER_INSTANCE_DATA, 1 }, { "I", 4, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, 64, D3D11_INPUT_PER_INSTANCE_DATA, 1 }, { "I", 5, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, 80, D3D11_INPUT_PER_INSTANCE_DATA, 1 } };
	D3D11_INPUT_ELEMENT_DESC ter[] = { { "POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0 }, { "NORMAL", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 12, D3D11_INPUT_PER_VERTEX_DATA, 0 }, { "T", 0, DXGI_FORMAT_R8G8B8A8_UNORM, 0, 24, D3D11_INPUT_PER_VERTEX_DATA, 0 }, { "T", 1, DXGI_FORMAT_R8G8B8A8_UNORM, 0, 28, D3D11_INPUT_PER_VERTEX_DATA, 0 } };
	D3D11_INPUT_ELEMENT_DESC gra[] = { { "G", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 0, D3D11_INPUT_PER_INSTANCE_DATA, 1 }, { "G", 1, DXGI_FORMAT_R8G8B8A8_UNORM, 0, 16, D3D11_INPUT_PER_INSTANCE_DATA, 1 } };
	D3D11_INPUT_ELEMENT_DESC par[] = { { "P", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 0, D3D11_INPUT_PER_INSTANCE_DATA, 1 }, { "P", 1, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 16, D3D11_INPUT_PER_INSTANCE_DATA, 1 }, { "P", 2, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 32, D3D11_INPUT_PER_INSTANCE_DATA, 1 }, { "P", 3, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 48, D3D11_INPUT_PER_INSTANCE_DATA, 1 } };
	D3D11_INPUT_ELEMENT_DESC uis[] = { { "U", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 0, D3D11_INPUT_PER_INSTANCE_DATA, 1 }, { "U", 1, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 16, D3D11_INPUT_PER_INSTANCE_DATA, 1 }, { "U", 2, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 32, D3D11_INPUT_PER_INSTANCE_DATA, 1 }, { "U", 3, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 48, D3D11_INPUT_PER_INSTANCE_DATA, 1 } };
	struct Job { Shader* s; const char *vs, *ps; D3D11_INPUT_ELEMENT_DESC* il; UINT n; ComPtr<ID3DBlob> v, p; };
	std::vector<Job> jobs = {
		{ &shMain, "vsMain", "psMain", inst, 9 }, { &shGlass, "vsMain", "psGlass", inst, 9 }, { &shMirror, "vsMain", "psMirror", inst, 9 }, { &shShadow, "vsShadow", nullptr, inst, 9 },
		{ &shTerrain, "vsTerrain", "psTerrain", ter, 4 }, { &shTerrainShadow, "vsTerrainShadow", nullptr, ter, 4 }, { &shGrass, "vsGrass", "psGrass", gra, 2 },
		{ &shSky, "vsFull", "psSky" }, { &shSkyNow, "vsFull", "psSkyNow" }, { &shWater, "vsWater", "psWater" }, { &shPart, "vsPart", "psPart", par, 4 }, { &shAO, "vsFull", "psAO" }, { &shAOBlur, "vsFull", "psAOBlur" }, { &shVol, "vsFull", "psVolume" }, { &shVolUp, "vsFull", "psVolumeUp" },
		{ &shBright, "vsFull", "psBright" }, { &shBloomUp, "vsFull", "psBloomUp" }, { &shTone, "vsFull", "psTone" }, { &shUI, "vsUI", "psUI", uis, 4 }, { &shCopyDepth, "vsFull", "psCopyDepth" }, { &shResolve, "vsFull", "psResolve" } };
	std::vector<std::thread> th;
	for (auto& j : jobs) th.emplace_back([&j] { j.v = compile(j.vs, "vs_5_0"); if (j.ps) j.p = compile(j.ps, "ps_5_0"); });
	for (auto& t : th) t.join();
	for (auto& j : jobs) {
		if (!j.v || (j.ps && !j.p)) return false;
		ok(dev->CreateVertexShader(j.v->GetBufferPointer(), j.v->GetBufferSize(), nullptr, &j.s->vs), j.vs);
		if (j.ps) ok(dev->CreatePixelShader(j.p->GetBufferPointer(), j.p->GetBufferSize(), nullptr, &j.s->ps), j.ps);
		if (j.il) ok(dev->CreateInputLayout(j.il, j.n, j.v->GetBufferPointer(), j.v->GetBufferSize(), &j.s->il), "layout");
	}
	logf("INFO", "gfx", "%d shaders ready in %.0f ms", (int)jobs.size(), (now() - t0) * 1000);

	auto samp = [&](D3D11_FILTER f, D3D11_TEXTURE_ADDRESS_MODE m, D3D11_COMPARISON_FUNC c, ComPtr<ID3D11SamplerState>& o) { D3D11_SAMPLER_DESC d = {}; d.Filter = f; d.AddressU = d.AddressV = d.AddressW = m; d.MaxAnisotropy = 8; d.ComparisonFunc = c; d.MaxLOD = 99; d.BorderColor[0] = 1; ok(dev->CreateSamplerState(&d, &o), "sampler"); };
	samp(D3D11_FILTER_ANISOTROPIC, D3D11_TEXTURE_ADDRESS_WRAP, D3D11_COMPARISON_NEVER, sWrap); samp(D3D11_FILTER_MIN_MAG_MIP_LINEAR, D3D11_TEXTURE_ADDRESS_CLAMP, D3D11_COMPARISON_NEVER, sEdge); samp(D3D11_FILTER_COMPARISON_MIN_MAG_LINEAR_MIP_POINT, D3D11_TEXTURE_ADDRESS_BORDER, D3D11_COMPARISON_LESS_EQUAL, sCmp);
	auto ras = [&](D3D11_CULL_MODE c, bool ccw, int bias, float slope, bool clip, ComPtr<ID3D11RasterizerState>& o) { D3D11_RASTERIZER_DESC d = {}; d.FillMode = D3D11_FILL_SOLID; d.CullMode = c; d.FrontCounterClockwise = ccw; d.DepthBias = bias; d.SlopeScaledDepthBias = slope; d.DepthClipEnable = clip; d.MultisampleEnable = TRUE; ok(dev->CreateRasterizerState(&d, &o), "raster"); };
	ras(D3D11_CULL_BACK, true, 0, 0, true, rBack); ras(D3D11_CULL_NONE, true, 0, 0, true, rNone); ras(D3D11_CULL_BACK, false, 0, 0, true, rFront); ras(D3D11_CULL_NONE, true, 2, 1.6f, false, rShadow); ras(D3D11_CULL_NONE, true, 0, 0, false, rUi);
	auto dep = [&](bool on, bool write, D3D11_COMPARISON_FUNC f, ComPtr<ID3D11DepthStencilState>& o) { D3D11_DEPTH_STENCIL_DESC d = {}; d.DepthEnable = on; d.DepthWriteMask = write ? D3D11_DEPTH_WRITE_MASK_ALL : D3D11_DEPTH_WRITE_MASK_ZERO; d.DepthFunc = f; ok(dev->CreateDepthStencilState(&d, &o), "depth state"); };
	dep(true, true, D3D11_COMPARISON_GREATER, dWrite); dep(true, true, D3D11_COMPARISON_GREATER_EQUAL, dEqual); dep(true, false, D3D11_COMPARISON_GREATER_EQUAL, dRead); dep(false, false, D3D11_COMPARISON_ALWAYS, dNone); dep(true, true, D3D11_COMPARISON_LESS, dShadow);
	auto bl = [&](bool on, D3D11_BLEND s, D3D11_BLEND d_, ComPtr<ID3D11BlendState>& o) { D3D11_BLEND_DESC d = {}; auto& r = d.RenderTarget[0]; r.BlendEnable = on; r.SrcBlend = s; r.DestBlend = d_; r.SrcBlendAlpha = D3D11_BLEND_ONE; r.DestBlendAlpha = D3D11_BLEND_INV_SRC_ALPHA; r.BlendOp = r.BlendOpAlpha = D3D11_BLEND_OP_ADD; r.RenderTargetWriteMask = 15; ok(dev->CreateBlendState(&d, &o), "blend"); };
	bl(false, D3D11_BLEND_ONE, D3D11_BLEND_ZERO, bOff); bl(true, D3D11_BLEND_ONE, D3D11_BLEND_INV_SRC_ALPHA, bPre); bl(true, D3D11_BLEND_ONE, D3D11_BLEND_SRC_ALPHA, bAdd);

	cb = buffer((sizeof(FrameCB) + 15) & ~15, D3D11_BIND_CONSTANT_BUFFER, nullptr, true);
	partBuf = buffer(64 * 12000, D3D11_BIND_VERTEX_BUFFER, nullptr, true);
	uiBuf = buffer(64 * 8192, D3D11_BIND_VERTEX_BUFFER, nullptr, true);
	D3D11_TEXTURE2D_DESC sd = { 2048, 2048, 1, 3, DXGI_FORMAT_R32_TYPELESS, { 1, 0 }, D3D11_USAGE_DEFAULT, D3D11_BIND_DEPTH_STENCIL | D3D11_BIND_SHADER_RESOURCE, 0, 0 };
	ok(dev->CreateTexture2D(&sd, nullptr, &shadowT), "shadow");
	for (UINT i = 0; i < 3; i++) { D3D11_DEPTH_STENCIL_VIEW_DESC v = {}; v.Format = DXGI_FORMAT_D32_FLOAT; v.ViewDimension = D3D11_DSV_DIMENSION_TEXTURE2DARRAY; v.Texture2DArray = { 0, i, 1 }; ok(dev->CreateDepthStencilView(shadowT.Get(), &v, &shadowDsv[i]), "shadow dsv"); }
	D3D11_SHADER_RESOURCE_VIEW_DESC sv = {}; sv.Format = DXGI_FORMAT_R32_FLOAT; sv.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2DARRAY; sv.Texture2DArray = { 0, 1, 0, 3 }; ok(dev->CreateShaderResourceView(shadowT.Get(), &sv, &shadowSrv), "shadow srv");
	for (int k = 0; k < 3; k++) {
		D3D11_TEXTURE2D_DESC d = { SKIN, SKIN, 0, SKINS, k == 1 ? DXGI_FORMAT_BC5_UNORM : DXGI_FORMAT_BC3_UNORM, { 1, 0 }, D3D11_USAGE_DEFAULT, D3D11_BIND_SHADER_RESOURCE, 0, 0 };
		ok(dev->CreateTexture2D(&d, nullptr, &skinT[k]), "skins"); ok(dev->CreateShaderResourceView(skinT[k].Get(), nullptr, &skinSrv[k]), "skins srv");
	}
	{ D3D11_TEXTURE2D_DESC d = { FACE, FACE, 0, PEOPLE, DXGI_FORMAT_R8G8B8A8_UNORM, { 1, 0 }, D3D11_USAGE_DEFAULT, D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET, 0, D3D11_RESOURCE_MISC_GENERATE_MIPS }; ok(dev->CreateTexture2D(&d, nullptr, &peopleT), "people"); ok(dev->CreateShaderResourceView(peopleT.Get(), nullptr, &peopleSrv), "people srv"); }
	makeSprites();
	for (int i = 0; i < 8; i++) {
		std::string s = gameInfo(("font" + std::to_string(i)).c_str(), ", Segoe UI, 600"), part[4]; int n = 0;
		for (char c : s) { if (c == ',' && n < 3) n++; else if (c != ' ' || !part[n].empty()) part[n] += c; }
		if (!part[0].empty() && !AddFontResourceExA(("assets/fonts/" + part[0]).c_str(), FR_PRIVATE, 0)) logf("WARN", "gfx", "font %s is missing", part[0].c_str());
		if (i && s[0] == ',') { fonts[i] = fonts[0]; continue; }
		makeFont(i, std::wstring(part[1].begin(), part[1].end()).c_str(), atoi(part[2].c_str()), n > 2 ? atof(part[3].c_str()) : 1);
	}
	u8 white[4] = { 255, 255, 255, 255 }; images.push_back(texture(1, 1, DXGI_FORMAT_R8G8B8A8_UNORM, white, 4));
	for (auto& q : queries) { D3D11_QUERY_DESC d = { D3D11_QUERY_TIMESTAMP_DISJOINT, 0 }; dev->CreateQuery(&d, &q.dis); d.Query = D3D11_QUERY_TIMESTAMP; for (auto& t : q.t) dev->CreateQuery(&d, &t); }
	resize(w, h);
	return true;
}

void Gfx::resize(int w_, int h_) {
	w = std::max(w_, 64); h = std::max(h_, 64);
	ctx->OMSetRenderTargets(0, nullptr, nullptr); back = Tex();
	if (swap) {
		swap->ResizeBuffers(0, w, h, DXGI_FORMAT_UNKNOWN, DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING);
		swap->GetBuffer(0, IID_PPV_ARGS(&back.t)); dev->CreateRenderTargetView(back.t.Get(), nullptr, &back.rtv); back.w = w; back.h = h;
	} else back = target(w, h, DXGI_FORMAT_R8G8B8A8_UNORM);
	scaled = clampf(env.scale, .4f, 1); int w = rw = std::max((int)(this->w * scaled) & ~3, 64), h = rh = std::max((int)(this->h * scaled) & ~3, 64);
	colorMS = target(w, h, DXGI_FORMAT_R16G16B16A16_FLOAT, 4);
	depthMS = target(w, h, DXGI_FORMAT_R32_TYPELESS, 4, true, DXGI_FORMAT_R32_FLOAT, DXGI_FORMAT_D32_FLOAT);
	hdr = target(w, h, DXGI_FORMAT_R16G16B16A16_FLOAT); depthLin = target(w, h, DXGI_FORMAT_R32_FLOAT);
	ao = target(w / 2, h / 2, DXGI_FORMAT_R8_UNORM); aoTmp = target(w / 2, h / 2, DXGI_FORMAT_R8_UNORM);
	vol = target(w / 4, h / 4, DXGI_FORMAT_R16G16B16A16_FLOAT);
	refl = target(w / 2, h / 2, DXGI_FORMAT_R16G16B16A16_FLOAT); reflD = target(w / 2, h / 2, DXGI_FORMAT_R32_TYPELESS, 1, true, DXGI_FORMAT_R32_FLOAT, DXGI_FORMAT_D32_FLOAT);
	for (int i = 0; i < 6; i++) bloom[i] = target(std::max(w >> (i + 1), 2), std::max(h >> (i + 1), 2), DXGI_FORMAT_R11G11B10_FLOAT);
}

static std::vector<int> spare;
void Gfx::meshFree(int k) { meshes[k] = {}; gMesh[k] = {}; spare.push_back(k); }
static void thin(std::vector<Vtx>& v, std::vector<u32>& ix, size_t nv, size_t ni, V3 lo, V3 hi, float cell) {
	struct Key { int x, y, z; bool operator==(const Key& o) const { return x == o.x && y == o.y && z == o.z; } };
	struct Hash { size_t operator()(const Key& k) const { return (size_t)k.x * 73856093 ^ (size_t)k.y * 19349663 ^ (size_t)k.z * 83492791; } };
	std::unordered_map<Key, int, Hash> cells, corners; std::vector<V3> at; std::vector<int> home(nv), made(nv, -1); V3 mid = (lo + hi) * .5f; at.reserve(nv);
	auto far1 = [&](V3 p) { return fabsf(p.x - mid.x) + fabsf(p.y - mid.y) + fabsf(p.z - mid.z); };
	for (size_t k = 0; k < nv; k++) {
		V3 p = v[k].p, q = (p - mid) * (1 / cell); auto r = cells.try_emplace({ (int)floorf(q.x + .5f), (int)floorf(q.y + .5f), (int)floorf(q.z + .5f) }, (int)at.size());
		home[k] = r.first->second; if (r.second) at.push_back(p); else if (far1(p) > far1(at[home[k]])) at[home[k]] = p;
	}
	auto corner = [&](u32 k) {
		if (made[k] >= 0) return (u32)made[k];
		V3 n = v[k].n; int d = (int)(n.x * 2.4f + 3.5f) | (int)(n.y * 2.4f + 3.5f) << 3 | (int)(n.z * 2.4f + 3.5f) << 6; auto r = corners.try_emplace({ home[k], d, (int)v[k].c }, (int)v.size());
		if (r.second) { Vtx q = v[k]; q.p = at[home[k]]; v.push_back(q); }
		made[k] = r.first->second; return (u32)made[k];
	};
	for (size_t t = 0; t + 2 < ni; t += 3) { u32 a = ix[t], b = ix[t + 1], c = ix[t + 2]; if (home[a] == home[b] || home[b] == home[c] || home[a] == home[c]) continue; u32 q[3] = { corner(a), corner(b), corner(c) }; ix.insert(ix.end(), q, q + 3); }
}
int Gfx::mesh(const std::vector<Vtx>& v0, const std::vector<u32>& i0, bool dbl, bool plain) {
	std::vector<Vtx> v = v0; std::vector<u32> i = i0;
	GpuMesh m; MeshInfo f; f.lo = { 1e9f, 1e9f, 1e9f }; f.hi = f.lo * -1;
	for (auto& a : v) { f.lo = vmin(f.lo, a.p); f.hi = vmax(f.hi, a.p); }
	size_t nv = v.size(), ni = i.size(); m.count[0] = (UINT)ni;
	for (int k = 1; k < LODS; k++) {
		size_t kv = v.size(), ki = i.size(); m.first[k] = (UINT)ki; if (ni > 360 && !plain) thin(v, i, nv, ni, f.lo, f.hi, len(f.hi - f.lo) * .5f * lodCell[k]);
		m.count[k] = (UINT)(i.size() - ki); if (!m.count[k] || m.count[k] > m.count[k - 1] * 4 / 5) { v.resize(kv); i.resize(ki); m.first[k] = m.first[k - 1]; m.count[k] = m.count[k - 1]; }
	}
	m.vb = buffer((UINT)(v.size() * sizeof(Vtx)), D3D11_BIND_VERTEX_BUFFER, v.data()); m.ib = buffer((UINT)(i.size() * 4), D3D11_BIND_INDEX_BUFFER, i.data());
	f.tris = m.count[0] / 3; f.dbl = dbl;
	if (!spare.empty()) { int k = spare.back(); spare.pop_back(); meshes[k] = m; gMesh[k] = f; return k; }
	meshes.push_back(m); gMesh.push_back(f);
	return (int)meshes.size() - 1;
}
static void packAlpha(const u8* px, int step, u8* o) {
	int lo = 255, hi = 0; for (int i = 0; i < 16; i++) { lo = std::min(lo, (int)px[i * step]); hi = std::max(hi, (int)px[i * step]); }
	o[0] = (u8)hi; o[1] = (u8)lo; uint64_t bits = 0; if (hi > lo) for (int i = 0; i < 16; i++) { int k = ((hi - px[i * step]) * 14 + (hi - lo)) / ((hi - lo) * 2); bits |= (uint64_t)(k == 0 ? 0 : k == 7 ? 1 : k + 1) << (i * 3); }
	for (int i = 0; i < 6; i++) o[2 + i] = (u8)(bits >> (i * 8));
}
static void packColor(const u8* px, u8* o) {
	float m[3] = {}, c[6] = {}; for (int i = 0; i < 16; i++) for (int k = 0; k < 3; k++) m[k] += px[i * 4 + k] / 16.f;
	for (int i = 0; i < 16; i++) { float r = px[i * 4] - m[0], g = px[i * 4 + 1] - m[1], b = px[i * 4 + 2] - m[2]; c[0] += r * r; c[1] += r * g; c[2] += r * b; c[3] += g * g; c[4] += g * b; c[5] += b * b; }
	float a[3] = { 1, 1, 1 }; for (int i = 0; i < 6; i++) { float x = c[0] * a[0] + c[1] * a[1] + c[2] * a[2], y = c[1] * a[0] + c[3] * a[1] + c[4] * a[2], z = c[2] * a[0] + c[4] * a[1] + c[5] * a[2], q = std::max({ fabsf(x), fabsf(y), fabsf(z), 1e-6f }); a[0] = x / q; a[1] = y / q; a[2] = z / q; }
	float n = a[0] * a[0] + a[1] * a[1] + a[2] * a[2], t[16], lo = 0, hi = 0; if (n < 1e-6f) n = 1;
	for (int i = 0; i < 16; i++) { t[i] = ((px[i * 4] - m[0]) * a[0] + (px[i * 4 + 1] - m[1]) * a[1] + (px[i * 4 + 2] - m[2]) * a[2]) / n; lo = std::min(lo, t[i]); hi = std::max(hi, t[i]); }
	float in = (hi - lo) / 24; auto at = [&](float k) { auto q = [&](int i, int w) { return (int)(clampf(m[i] + a[i] * k, 0, 255) / 255 * w + .5f); }; return q(0, 31) << 11 | q(1, 63) << 5 | q(2, 31); };
	int e0 = at(hi - in), e1 = at(lo + in); u32 bits = 0; o[0] = (u8)e0; o[1] = (u8)(e0 >> 8); o[2] = (u8)e1; o[3] = (u8)(e1 >> 8);
	if (hi - lo > 1e-3f) for (int i = 0; i < 16; i++) { int k = (int)(clampf((hi - in - t[i]) / std::max(hi - lo - in * 2, 1e-3f), 0, 1) * 3 + .5f); bits |= (u32)(k == 0 ? 0 : k == 3 ? 1 : k + 1) << (i * 2); }
	memcpy(o + 4, &bits, 4);
}
int Gfx::skinBytes() { int n = 0; for (int s = SKIN; s; s /= 2) n += std::max(s / 4, 1) * std::max(s / 4, 1) * 16; return n * 3; }
void Gfx::skinPack(const u8* a, const u8* n, const u8* r, u8* out) {
	std::vector<u8> m[3]; const u8* src[3] = { a, n, r }; for (int k = 0; k < 3; k++) m[k].assign(src[k], src[k] + SKIN * SKIN * 4);
	u8* o[3] = { out, out + skinBytes() / 3, out + skinBytes() / 3 * 2 };
	for (int s = SKIN; s; s /= 2) {
		for (int by = 0; by < std::max(s / 4, 1); by++) for (int bx = 0; bx < std::max(s / 4, 1); bx++) for (int k = 0; k < 3; k++) {
			u8 px[64]; for (int i = 0; i < 16; i++) memcpy(px + i * 4, &m[k][((by * 4 + i / 4) % s * s + (bx * 4 + i % 4) % s) * 4], 4);
			if (k == 1) { packAlpha(px, 4, o[k]); packAlpha(px + 1, 4, o[k] + 8); } else { packAlpha(px + 3, 4, o[k]); packColor(px, o[k] + 8); }
			o[k] += 16;
		}
		if (s > 1) for (int y = 0; y < s / 2; y++) for (int x = 0; x < s / 2; x++) {
			int at = (y * (s / 2) + x) * 4, from[4] = { (y * 2 * s + x * 2) * 4, (y * 2 * s + x * 2 + 1) * 4, ((y * 2 + 1) * s + x * 2) * 4, ((y * 2 + 1) * s + x * 2 + 1) * 4 };
			float vary = 0; for (int c = 0; c < 2; c++) { float q = 0, e = 0; for (int f : from) { float v = m[1][f + c] / 127.5f - 1; q += v * v / 4; e += v / 4; } vary += q - e * e; }
			for (int k = 0; k < 3; k++) for (int c = 0; c < 4; c++) { int q = 2; for (int f : from) q += m[k][f + c]; m[k][at + c] = (u8)(q / 4); }
			float r = m[2][at] / 255.f; m[2][at] = (u8)(powf(std::min(r * r * r * r + vary, 1.f), .25f) * 255);
		}
	}
}
int Gfx::skin(const char* name, const u8* packed) {
	if (skinCount >= SKINS) { logf("ERROR", "gfx", "skin %s rejected, there are %d already", name, skinCount); return -1; }
	if (!strcmp(name, "ground_grass")) groundBase = skinCount;
	D3D11_TEXTURE2D_DESC d; skinT[0]->GetDesc(&d);
	for (int k = 0; k < 3; k++) for (UINT l = 0, s = SKIN; s; l++, s /= 2) { UINT b = std::max(s / 4, 1u); ctx->UpdateSubresource(skinT[k].Get(), D3D11CalcSubresource(l, skinCount, d.MipLevels), nullptr, packed, b * 16, 0); packed += b * b * 16; }
	return skinCount++;
}
void Gfx::wall(int id) { wallImage = id; }

struct TV { V3 p, n; u8 a[4], b[4]; };
void Gfx::terrain(int64_t key, float x0, float z0, float res, int n, const float* hs, const u8* mats, int level) {
	int s = n + 1, g = n + 3;
	auto H = [&](int i, int j) { return hs[(i + 1) * g + j + 1]; };
	std::vector<TV> v(s * s); Chunk c; c.lo = { x0, 1e9f, z0 }; c.hi = { x0 + n * res, -1e9f, z0 + n * res };
	for (int i = 0; i < s; i++) for (int j = 0; j < s; j++) {
		TV& t = v[i * s + j]; t.p = { x0 + i * res, H(i, j), z0 + j * res };
		t.n = norm({ H(i - 1, j) - H(i + 1, j), 2 * res, H(i, j - 1) - H(i, j + 1) });
		memcpy(t.a, mats + (i * s + j) * 8, 8); c.lo.y = std::min(c.lo.y, t.p.y); c.hi.y = std::max(c.hi.y, t.p.y);
	}
	if (!level && terrainN != n) {
		std::vector<u32> ix; for (u32 i = 0; i < (u32)n; i++) for (u32 j = 0; j < (u32)n; j++) { u32 a = i * s + j, b = a + s; for (u32 q : { a, a + 1, b, b, a + 1, b + 1 }) ix.push_back(q); }
		terrainIb = buffer((UINT)ix.size() * 4, D3D11_BIND_INDEX_BUFFER, ix.data()); terrainCount = (UINT)ix.size(); terrainN = n;
	}
	c.vb = buffer((UINT)(v.size() * sizeof(TV)), D3D11_BIND_VERTEX_BUFFER, v.data());
	struct GB { float p[4]; u8 k[4]; }; std::vector<GB> gb; u32 seed = (u32)key * 2654435761u + 77;
	auto rnd = [&] { seed ^= seed << 13; seed ^= seed >> 17; seed ^= seed << 5; return (seed & 0xffffff) / 16777216.f; };
	float per = res * res * 2.6f;
	if (!level) for (int i = 0; i < n; i++) for (int j = 0; j < n; j++) {
		TV& a = v[i * s + j]; TV& d = v[(i + 1) * s + j + 1];
		float gr = (a.a[0] + d.a[0]) / 510.f, jg = (a.a[2] + d.a[2]) / 510.f, ta = (a.b[0] + d.b[0]) / 510.f, sv = (a.b[1] + d.b[1]) / 510.f, bn = (a.b[3] + d.b[3]) / 510.f;
		float k = clampf(gr + jg * 1.1f + ta * .6f + sv * .85f - bn * 2, 0, 1); if (k < .16f || a.n.y < .8f) continue;
		int count = (int)(per * k + rnd());
		for (int q = 0; q < count; q++) {
			float u = rnd(), w_ = rnd(), h0 = H(i, j) * (1 - u) * (1 - w_) + H(i + 1, j) * u * (1 - w_) + H(i, j + 1) * (1 - u) * w_ + H(i + 1, j + 1) * u * w_;
			if (h0 < 1.6f) continue; float px = a.p.x + u * res, pz = a.p.z + w_ * res, m = vn(px * .09f, pz * .09f, 5), m2 = vn(px * .4f, pz * .4f, 8);
			float tall = (.55f + rnd() * .75f) * (.55f + m * 1.1f) * (jg > .3f ? 1.5f : 1) * (sv > .3f ? 1.75f : 1);
			float dry = clampf(sv * 1.2f + ta * .3f + (m2 - .55f) * .5f, 0, 1);
			gb.push_back({ { px, h0 - .04f, pz, tall }, { (u8)(rnd() * 255), (u8)(rnd() * 255), (u8)(dry * 255), (u8)((m * .6f + rnd() * .4f) * 255) } });
		}
	}
	if (!gb.empty()) { c.grass = buffer((UINT)(gb.size() * sizeof(GB)), D3D11_BIND_VERTEX_BUFFER, gb.data()); c.blades = (UINT)gb.size(); }
	c.level = level; c.res = res; c.n = n;
	if (level < 2) { span[level] = n * res; have[level].insert(haveKey(level, x0 + res, z0 + res)); }
	chunks[key] = c; farDirty(level, c.lo, c.hi);
}
void Gfx::terrainFree(int64_t key) {
	auto it = chunks.find(key); if (it == chunks.end()) return; Chunk c = it->second; chunks.erase(it);
	if (c.level < 2) have[c.level].erase(haveKey(c.level, c.lo.x + c.res, c.lo.z + c.res)); farDirty(c.level, c.lo, c.hi);
}
static void farIndex(Chunk& c) {
	c.dirty = false; std::vector<u32> ix; int s = c.n + 1;
	for (int i = 0; i < c.n; i++) for (int j = 0; j < c.n; j++) {
		float x = c.lo.x + i * c.res, z = c.lo.z + j * c.res; bool hid = false;
		for (int l = 0; l < c.level && !hid; l++) if (span[l] > 0) {
			hid = true; for (float px : { x - c.res + .5f, x + c.res * 2 - .5f, x + c.res * .5f }) for (float pz : { z - c.res + .5f, z + c.res * 2 - .5f, z + c.res * .5f }) hid = hid && have[l].count(haveKey(l, px, pz)) > 0;
		}
		if (hid) continue;
		u32 a = i * s + j, b = a + s; for (u32 q : { a, a + 1, b, b, a + 1, b + 1 }) ix.push_back(q);
	}
	c.count = (UINT)ix.size(); c.ib = ix.empty() ? nullptr : buffer((UINT)ix.size() * 4, D3D11_BIND_INDEX_BUFFER, ix.data());
}

int Gfx::image(int w_, int h_) { images.push_back(texture(w_, h_, DXGI_FORMAT_R8G8B8A8_UNORM, nullptr, 0, false, true)); return (int)images.size() - 1; }
int Gfx::imageW(int id) { return id >= 0 && id < (int)images.size() ? images[id].w : 0; }
int Gfx::imageH(int id) { return id >= 0 && id < (int)images.size() ? images[id].h : 0; }
void Gfx::imageSet(int id, const u8* px, int x, int y, int bw, int bh) {
	if (id < 0 || id >= (int)images.size()) return; int W = images[id].w; D3D11_BOX b{ (UINT)x, (UINT)y, 0, (UINT)(x + bw), (UINT)(y + bh), 1 };
	ctx->UpdateSubresource(images[id].t.Get(), 0, bw > 0 ? &b : nullptr, px + (bw > 0 ? ((size_t)y * W + x) * 4 : 0), W * 4, 0); ctx->GenerateMips(images[id].srv.Get()); }

static bool decode(const char* path, int& w, int& h, std::vector<u8>& px) {
	ComPtr<IWICImagingFactory> f; if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&f)))) return false;
	std::wstring wp(path, path + strlen(path)); ComPtr<IWICBitmapDecoder> d; if (FAILED(f->CreateDecoderFromFilename(wp.c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnDemand, &d))) return false;
	ComPtr<IWICBitmapFrameDecode> fr; ComPtr<IWICFormatConverter> c; UINT a, b;
	if (FAILED(d->GetFrame(0, &fr)) || FAILED(f->CreateFormatConverter(&c)) || FAILED(c->Initialize(fr.Get(), GUID_WICPixelFormat32bppRGBA, WICBitmapDitherTypeNone, nullptr, 0, WICBitmapPaletteTypeCustom)) || FAILED(c->GetSize(&a, &b))) return false;
	w = a; h = b; px.resize((size_t)a * b * 4); return SUCCEEDED(c->CopyPixels(nullptr, a * 4, (UINT)px.size(), px.data()));
}
int Gfx::photo(const char* path, int& w_, int& h_) { std::vector<u8> px; if (!decode(path, w_, h_, px)) return -1; int id = image(w_, h_); imageSet(id, px.data()); return id; }
int Gfx::person(const char* path) {
	int a, b; std::vector<u8> px; if (peopleCount >= PEOPLE || !decode(path, a, b, px) || a != FACE || b != FACE) return -1;
	D3D11_TEXTURE2D_DESC d; peopleT->GetDesc(&d); ctx->UpdateSubresource(peopleT.Get(), D3D11CalcSubresource(0, peopleCount, d.MipLevels), nullptr, px.data(), FACE * 4, 0); ctx->GenerateMips(peopleSrv.Get()); return peopleCount++;
}

float Gfx::textWidth(const char* s, float size, int font) {
	Font& f = fonts[font]; int k = size > 34 ? 1 : 0; float w_ = 0, sc = size / f.size[k];
	for (; *s; s++) w_ += f.g[k][(u8)*s].adv * sc;
	return w_;
}
void Gfx::text(const char* s, float x, float y, float size, const float* c, int font, float outline, float rot) {
	const float x0 = x, y0 = y, cr = cosf(rot), sr = sinf(rot);
	Font& f = fonts[font]; int k = size > 34 ? 1 : 0; float sc = size / f.size[k]; x = floorf(x + .5f); y = floorf(y + .5f);
	for (; *s; s++) {
		Glyph& g = f.g[k][(u8)*s]; if (g.w > 0 && *s != ' ') {
			UiQuad q = {}; q.tex = -1 - font; q.uv[0] = g.u0; q.uv[1] = g.v0; q.uv[2] = g.u1; q.uv[3] = g.v1; q.k[1] = 1;
			q.rect[0] = x + g.ox * sc; q.rect[1] = y; q.rect[2] = g.w * sc; q.rect[3] = g.h * sc;
			if (rot) { float mx = q.rect[0] + q.rect[2] / 2 - x0, my = q.rect[1] + q.rect[3] / 2 - y0; q.rect[0] = x0 + mx * cr - my * sr - q.rect[2] / 2; q.rect[1] = y0 + mx * sr + my * cr - q.rect[3] / 2; q.k[3] = rot; }
			if (outline > 0) { UiQuad o = q; o.color[3] = c[3] * outline; o.rect[1] += std::max(1.f, size * .055f); ui.push_back(o); }
			memcpy(q.color, c, 16); ui.push_back(q);
		}
		x += g.adv * sc;
	}
}

struct Plane { V3 n; float d; };
static void planes(const M4& m, Plane* p) {
	for (int i = 0; i < 5; i++) {
		int r = i / 2; float s = i % 2 ? -1.f : 1.f; const float* a = m.m + r * 4; const float* w = m.m + 12;
		if (i == 4) { p[i].n = { w[0], w[1], w[2] }; p[i].d = w[3]; } else { p[i].n = V3(w[0] + a[0] * s, w[1] + a[1] * s, w[2] + a[2] * s); p[i].d = w[3] + a[3] * s; }
		float l = len(p[i].n); p[i].n = p[i].n * (1 / l); p[i].d /= l;
	}
}
static bool inside(const Plane* p, int n, V3 c, float r) { for (int i = 0; i < n; i++) if (dot(p[i].n, c) + p[i].d < -r) return false; return true; }

struct Seen { V3 c; float r; u32 flags; int i; };
static std::vector<Seen> field;
struct Draw { int mesh, lod; UINT start, count; };
static std::vector<int> counts, starts, picked;
static std::vector<GpuInst> gpu;
struct List { std::vector<Draw> solid, glass, mirror, view; };

static void gather(List& out, const Plane* pl, int np, V3 eye, float minSize, u32 need, u32 skip, bool wantView, float slip, float slipFar) {
	static std::vector<int> ids[4]; static std::vector<u8> lod; lod.resize(gInst.size());
	for (auto& v : ids) v.clear();
	out.solid.clear(); out.glass.clear(); out.mirror.clear(); out.view.clear();
	for (const Seen& q : field) {
		if ((q.flags & need) != need || (q.flags & skip)) continue;
		int i = q.i; lod[i] = 0; if (q.flags & F_VIEW) { if (wantView) ids[3].push_back(i); continue; }
		V3 d = q.c - eye; float dd = dot(d, d); if (q.r * q.r < dd * minSize || !inside(pl, np, q.c, q.r)) continue;
		float ok = std::max(slip, sqrtf(dd) * slipFar); for (int k = LODS - 1; k > 0; k--) if (q.r * lodCell[k] < ok) { lod[i] = (u8)k; break; }
		ids[q.flags & F_MIRROR ? 2 : q.flags & F_GLASS ? 1 : 0].push_back(i);
	}
	std::vector<Draw>* o[4] = { &out.solid, &out.glass, &out.mirror, &out.view };
	for (int k = 0; k < 4; k++) {
		auto& v = ids[k]; if (v.empty()) continue;
		counts.assign(gMesh.size() * LODS + 1, 0); for (int i : v) counts[gInst[i].mesh * LODS + lod[i] + 1]++;
		for (size_t m = 1; m < counts.size(); m++) counts[m] += counts[m - 1];
		UINT base = (UINT)gpu.size(); gpu.resize(base + v.size());
		for (size_t m = 0; m + 1 < counts.size(); m++) if (counts[m + 1] > counts[m]) o[k]->push_back({ (int)m / LODS, (int)m % LODS, base + counts[m], (UINT)(counts[m + 1] - counts[m]) });
		for (int i : v) {
			const Inst& q = gInst[i]; GpuInst& g = gpu[base + counts[q.mesh * LODS + lod[i]]++]; const CF& c = q.cf; V3 s = q.scale;
			float r[12] = { c.x.x * s.x, c.y.x * s.y, c.z.x * s.z, c.p.x, c.x.y * s.x, c.y.y * s.y, c.z.y * s.z, c.p.y, c.x.z * s.x, c.y.z * s.y, c.z.z * s.z, c.p.z };
			memcpy(g.r, r, 48); g.c[0] = q.color[0]; g.c[1] = q.color[1]; g.c[2] = q.color[2]; g.c[3] = q.color[3];
			g.p[0] = q.skin; g.p[1] = q.emissive; g.p[2] = q.coat; g.p[3] = q.sway; g.s[0] = s.x; g.s[1] = s.y; g.s[2] = s.z; g.s[3] = (float)(q.flags & 255);
		}
	}
}
static void use(Shader& s) { ctx->IASetInputLayout(s.il.Get()); ctx->VSSetShader(s.vs.Get(), nullptr, 0); ctx->PSSetShader(s.ps.Get(), nullptr, 0); }
static void drawList(const std::vector<Draw>& l, ID3D11RasterizerState* one, ID3D11RasterizerState* two) {
	ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
	int last = -1;
	for (auto& d : l) {
		GpuMesh& m = meshes[d.mesh]; UINT count = m.count[d.lod]; if (!count) continue; ID3D11Buffer* vb[2] = { m.vb.Get(), instBuf.Get() }; UINT st[2] = { sizeof(Vtx), sizeof(GpuInst) }, of[2] = {};
		if (d.mesh != last) { last = d.mesh; ctx->IASetVertexBuffers(0, 2, vb, st, of); ctx->IASetIndexBuffer(m.ib.Get(), DXGI_FORMAT_R32_UINT, 0); ctx->RSSetState(gMesh[d.mesh].dbl ? two : one); }
		ctx->DrawIndexedInstanced(count, d.count, m.first[d.lod], 0, d.start);
		gfx.draws++; gfx.tris += count / 3 * d.count; gfx.drawn += d.count;
	}
}
static void drawTerrain(const Plane* pl, int np, ID3D11RasterizerState* rs) {
	ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST); ctx->RSSetState(rs);
	for (auto& kv : chunks) {
		Chunk& c = kv.second; if (!inside(pl, np, (c.lo + c.hi) * .5f, len(c.hi - c.lo) * .5f)) continue;
		UINT st = sizeof(TV), of = 0; UINT count = terrainCount; if (c.level) { if (c.dirty) farIndex(c); count = c.count; if (!count) continue; }
		ctx->IASetVertexBuffers(0, 1, c.vb.GetAddressOf(), &st, &of); ctx->IASetIndexBuffer(c.level ? c.ib.Get() : terrainIb.Get(), DXGI_FORMAT_R32_UINT, 0); ctx->DrawIndexed(count, 0, 0); gfx.draws++; gfx.tris += count / 3;
	}
}
static void drawGrass(const Plane* pl, V3 eye, float dist) {
	ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP); ctx->RSSetState(rNone.Get()); use(shGrass);
	for (auto& kv : chunks) {
		Chunk& c = kv.second; if (!c.blades) continue;
		float dx = std::max({ c.lo.x - eye.x, 0.f, eye.x - c.hi.x }), dz = std::max({ c.lo.z - eye.z, 0.f, eye.z - c.hi.z }), d = sqrtf(dx * dx + dz * dz);
		if (d > dist || !inside(pl, 5, (c.lo + c.hi) * .5f, len(c.hi - c.lo) * .5f + 3)) continue;
		UINT n = (UINT)(c.blades * clampf(1.15f - d / dist, .2f, 1)), st = 20, of = 0;
		ctx->IASetVertexBuffers(0, 1, c.grass.GetAddressOf(), &st, &of); ctx->DrawInstanced(7, n, 0, 0); gfx.draws++; gfx.tris += n * 5; gfx.blades += n;
	}
}
static void upload() { D3D11_MAPPED_SUBRESOURCE m; ctx->Map(cb.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &m); memcpy(m.pData, &fc, sizeof fc); ctx->Unmap(cb.Get(), 0); }
static void view(int w, int h) { D3D11_VIEWPORT v = { 0, 0, (float)w, (float)h, 0, 1 }; ctx->RSSetViewports(1, &v); }
static void full(Shader& s) { use(s); ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST); ctx->RSSetState(rUi.Get()); ctx->Draw(3, 0); }
static void bind(UINT slot, ID3D11ShaderResourceView* v) { ctx->PSSetShaderResources(slot, 1, &v); }
static void set4(float* o, V3 v, float w) { o[0] = v.x; o[1] = v.y; o[2] = v.z; o[3] = w; }

bool Gfx::sky(int k, const char* path, float peak, const V3* sh) {
	int a, b; std::vector<u8> px; if (k < 0 || k >= SKIES || !decode(path, a, b, px) || a != SKYW || b != SKYH) return false;
	if (!skyT) {
		D3D11_TEXTURE2D_DESC d = { SKYW, SKYH, 1, SKIES, DXGI_FORMAT_R8G8B8A8_UNORM, { 1, 0 }, D3D11_USAGE_DEFAULT, D3D11_BIND_SHADER_RESOURCE, 0, 0 };
		if (!ok(dev->CreateTexture2D(&d, nullptr, &skyT), "skies") || !ok(dev->CreateShaderResourceView(skyT.Get(), nullptr, &skySrv), "skies srv")) return false;
	}
	ctx->UpdateSubresource(skyT.Get(), k, nullptr, px.data(), SKYW * 4, 0); skyPeak[k] = peak; memcpy(skySh[k], sh, sizeof skySh[k]); return true;
}
static void skies() {
	if (!skyNow.t) {
		skyNow.w = 1024; skyNow.h = 256; D3D11_TEXTURE2D_DESC d = { 1024, 256, 0, 1, DXGI_FORMAT_R16G16B16A16_FLOAT, { 1, 0 }, D3D11_USAGE_DEFAULT, D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET, 0, D3D11_RESOURCE_MISC_GENERATE_MIPS };
		if (!ok(dev->CreateTexture2D(&d, nullptr, &skyNow.t), "sky now")) return;
		D3D11_RENDER_TARGET_VIEW_DESC v = {}; v.Format = d.Format; v.ViewDimension = D3D11_RTV_DIMENSION_TEXTURE2D; ok(dev->CreateShaderResourceView(skyNow.t.Get(), nullptr, &skyNow.srv), "sky now srv"); ok(dev->CreateRenderTargetView(skyNow.t.Get(), &v, &skyNow.rtv), "sky now rtv");
	}
	bind(9, skySrv.Get()); view(skyNow.w, skyNow.h); upload(); ctx->OMSetRenderTargets(1, skyNow.rtv.GetAddressOf(), nullptr); full(shSkyNow);
	ctx->OMSetRenderTargets(0, nullptr, nullptr); ctx->GenerateMips(skyNow.srv.Get()); bind(14, skyNow.srv.Get());
}

static void tape() {
	static Tex full; static ComPtr<ID3D11Texture2D> slot[3]; static double at[3] = {}; static int W = 0, H = 0, level = 0, next = 0;
	for (int i = 0; i < 3; i++) if (at[i] > 0) { D3D11_MAPPED_SUBRESOURCE m; if (ctx->Map(slot[i].Get(), 0, D3D11_MAP_READ, D3D11_MAP_FLAG_DO_NOT_WAIT, &m) == S_OK) { tapePicture(at[i], W, H, (u8*)m.pData, m.RowPitch); ctx->Unmap(slot[i].Get(), 0); at[i] = 0; } }
	if (at[next] > 0 || !tapeWants()) return;
	if (full.w != back.w || full.h != back.h) {
		for (double& t : at) t = 0; level = 0; while ((back.w >> level) > 960) level++; W = std::max(back.w >> level, 1); H = std::max(back.h >> level, 1); full = Tex(); full.w = back.w; full.h = back.h;
		D3D11_TEXTURE2D_DESC d; back.t->GetDesc(&d); d.MipLevels = level + 1; d.ArraySize = 1; d.Usage = D3D11_USAGE_DEFAULT; d.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET; d.CPUAccessFlags = 0; d.MiscFlags = D3D11_RESOURCE_MISC_GENERATE_MIPS;
		if (!ok(dev->CreateTexture2D(&d, nullptr, &full.t), "tape") || !ok(dev->CreateShaderResourceView(full.t.Get(), nullptr, &full.srv), "tape view")) return;
		d.Width = W; d.Height = H; d.MipLevels = 1; d.Usage = D3D11_USAGE_STAGING; d.BindFlags = 0; d.CPUAccessFlags = D3D11_CPU_ACCESS_READ; d.MiscFlags = 0; for (auto& s : slot) { s.Reset(); if (!ok(dev->CreateTexture2D(&d, nullptr, &s), "tape slot")) return; }
	}
	if (!full.srv || !slot[2]) return;
	ctx->CopySubresourceRegion(full.t.Get(), 0, 0, 0, 0, back.t.Get(), 0, nullptr); ctx->GenerateMips(full.srv.Get()); ctx->CopySubresourceRegion(slot[next].Get(), 0, 0, 0, 0, full.t.Get(), level, nullptr); at[next] = tapeTime() + 1e-6; next = (next + 1) % 3;
}
void Gfx::frame(double time) {
	double t0 = now(); draws = tris = drawn = blades = 0;
	if (fabsf(clampf(env.scale, .4f, 1) - scaled) > .001f) resize(w, h);
	int w = rw, h = rh;
	Query& Q = queries[qAt]; int qi = 0; bool wait = false;
	if (Q.used) {
		D3D11_QUERY_DATA_TIMESTAMP_DISJOINT dj; UINT64 ts[12]; HRESULT hr = ctx->GetData(Q.dis.Get(), &dj, sizeof dj, 0); wait = hr == S_FALSE; bool good = hr == S_OK && !dj.Disjoint;
		for (int i = 0; i < 12 && good; i++) good = ctx->GetData(Q.t[i].Get(), &ts[i], 8, 0) == S_OK;
		if (good) for (int i = 0; i < 11; i++) gpuMs[i] = gpuMs[i] * .9 + (double)(ts[i + 1] - ts[i]) / dj.Frequency * 1000 * .1;
	}
	if (wait) qi = 12; else ctx->Begin(Q.dis.Get()); auto stamp = [&] { if (qi < 12) ctx->End(Q.t[qi++].Get()); };
	auto finish = [&] {
	float bf[4] = {};
	if (!ui.empty()) {
		float s[4] = { (float)this->w, (float)this->h, 1.f / this->w, 1.f / this->h }; memcpy(fc.Screen, s, 16); upload();
		use(shUI); ctx->OMSetBlendState(bPre.Get(), bf, ~0u); ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP); ctx->RSSetState(rUi.Get()); UINT st = 64, of = 0;
		for (size_t at = 0; at < ui.size();) {
			size_t n = std::min(ui.size() - at, (size_t)8192); D3D11_MAPPED_SUBRESOURCE m; ctx->Map(uiBuf.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &m); float* o = (float*)m.pData; for (size_t i = 0; i < n; i++) memcpy(o + i * 16, &ui[at + i], 64); ctx->Unmap(uiBuf.Get(), 0);
			ctx->IASetVertexBuffers(0, 1, uiBuf.GetAddressOf(), &st, &of);
			for (size_t i = 0; i < n;) { size_t j = i; int t = ui[at + i].tex; while (j < n && ui[at + j].tex == t) j++; bind(7, t < 0 ? fonts[-1 - t].tex.srv.Get() : images[t < (int)images.size() ? t : 0].srv.Get()); ctx->DrawInstanced(4, (UINT)(j - i), 0, (UINT)i); draws++; i = j; }
			at += n;
		}
	}
	tape();
	stamp(); while (qi < 12) ctx->End(Q.t[qi++].Get()); if (!wait) { ctx->End(Q.dis.Get()); Q.used = true; qAt = (qAt + 1) % 4; }
	cpuMs = (now() - t0) * 1000;
	if (swap) swap->Present(vsync ? 1 : 0, vsync ? 0 : DXGI_PRESENT_ALLOW_TEARING); else ctx->Flush();
	shown++;
	};
	float asp = (float)w / h; V3 eye = cam.p; V3 sun = norm(env.sun);
	M4 P = persp(fov, asp, .12f), V = viewOf(cam); fc.VP = P * V; fc.InvVP = invert(fc.VP); fc.ViewVP = persp(viewFov, asp, .05f) * V;
	Plane pl[5]; planes(fc.VP, pl);
	std::sort(lights.begin(), lights.end(), [&](const Light& a, const Light& b) { V3 x = a.p - eye, y = b.p - eye; return dot(x, x) / (a.range * a.range) < dot(y, y) / (b.range * b.range); });
	int nl = std::min((int)lights.size(), 24), nv = std::min((int)volumes.size(), 16);
	for (int i = 0; i < nl; i++) { Light& l = lights[i]; float* o = fc.Lights[i]; set4(o, l.p, l.range); set4(o + 4, l.color, l.spot); set4(o + 8, l.dir, l.cosA); }
	std::sort(volumes.begin(), volumes.end(), [&](const Volume& a, const Volume& b) { return len(a.p - eye) - a.r < len(b.p - eye) - b.r; });
	for (int i = 0; i < nv; i++) { set4(fc.VolA[i], volumes[i].p, volumes[i].r); set4(fc.VolB[i], volumes[i].color, volumes[i].density); }
	float wrapT = (float)fmod(time, 3600);
	set4(fc.Cam, eye, wrapT); set4(fc.Sun, sun, env.sunPower); set4(fc.SunCol, env.sunColor, env.blur); set4(fc.SkyTop, env.top, env.ambient); set4(fc.SkyHor, env.hor, env.shade); set4(fc.Ground, env.ground, env.wet);
	float fog[4] = { env.fog, env.fogFall, env.mist, env.fogMax }; memcpy(fc.Fog, fog, 16); set4(fc.FogCol, env.fogColor, env.fogGlow);
	float scr[4] = { (float)w, (float)h, 1.f / w, 1.f / h }; memcpy(fc.Screen, scr, 16);
	float radii[3] = { 46, 170, 640 }; float cas[4] = { 40, 150, 600, env.lamps }; memcpy(fc.Cascade, cas, 16);
	float g0[4] = { env.saturation, env.contrast, env.exposure, env.vignette }; memcpy(fc.Grade0, g0, 16); set4(fc.Grade1, env.shadowTint, env.grain); set4(fc.Grade2, env.lightTint, env.hurt); set4(fc.Wind, env.wind, (float)nl);
	float vo[4] = { env.grassDist, env.shafts, (float)nv, (float)groundBase }; memcpy(fc.Vol, vo, 16);
	memset(fc.Clip, 0, 16);
	static V3 drift; static double drifted = time; drift = drift + env.wind * (float)std::min(std::max(time - drifted, 0.0), .5) * 11; drifted = time;
	fc.Cloud[0] = drift.x; fc.Cloud[1] = drift.z;
	{
		float a[4] = { env.skyA.x, env.skyA.y, env.skyA.z, env.skyB.x }, w[SKIES] = { a[0], a[1], a[2], a[3], env.skyB.y }; memcpy(fc.SkyA, a, 16); memcpy(fc.SkyK, skyPeak, 16);
		fc.SkyB[0] = env.skyB.y; fc.SkyB[1] = skyPeak[4]; fc.SkyB[2] = skyT ? env.skyB.z : 1; fc.SkyB[3] = env.disc; set4(fc.SkyR, norm(V3(env.skyTurn.x, 0, env.skyTurn.z)), 0); set4(fc.SkyT, env.skyTint, 1);
		for (int b = 0; b < 9; b++) { V3 q; for (int i = 0; i < SKIES; i++) q = q + skySh[i][b] * w[i]; set4(fc.SkySh[b], q, 0); }
	}

	V3 fwd = -cam.z; CF sc; sc.z = sun; sc.x = norm(cross(fabsf(sun.y) > .95f ? V3(1, 0, 0) : V3(0, 1, 0), sun)); sc.y = cross(sun, sc.x);
	M4 svp[3]; for (int i = 0; i < 3; i++) {
		float r = radii[i], tx = r * 2 / 2048; V3 c = eye + fwd * (cas[i] * .0f); V3 l = sc.idir(c); l.x = floorf(l.x / tx) * tx; l.y = floorf(l.y / tx) * tx; l.z = floorf(l.z / 4) * 4;
		CF s = sc; s.p = sc.dir(l) + sun * 900; svp[i] = ortho(r, 1, 1800) * viewOf(s); fc.ShadowVP[i] = svp[i];
	}
	if (env.hide > .5f) {
		ID3D11SamplerState* s3[3] = { sWrap.Get(), sEdge.Get(), sCmp.Get() }; ctx->PSSetSamplers(0, 3, s3); ctx->VSSetConstantBuffers(0, 1, cb.GetAddressOf()); ctx->PSSetConstantBuffers(0, 1, cb.GetAddressOf());
		float dark[4] = { 0, 0, 0, 1 }; stamp(); upload(); view(this->w, this->h); ctx->OMSetDepthStencilState(dNone.Get(), 0); ctx->OMSetRenderTargets(1, back.rtv.GetAddressOf(), nullptr); ctx->ClearRenderTargetView(back.rtv.Get(), dark); finish(); return;
	}
	field.clear(); for (int i = 0; i < (int)gInst.size(); i++) { const Inst& q = gInst[i]; if (q.alive && q.visible) field.push_back({ q.center, q.radius, q.flags, i }); }
	gpu.clear(); static List sh[3], mainL, reflL;
	int shade = (int)clampf(env.shade, 1, 3); for (int i = 0; i < 3; i++) sh[i].solid.clear();
	static M4 heldVP[3]; static V3 heldAt[3]; static int turn = 0, heldShade = 0; bool fresh[3]; turn++;
	for (int i = 0; i < 3; i++) {
		fresh[i] = i == 0 || shade != heldShade || (turn + i) % 2 == 0 || len(eye - heldAt[i]) > radii[i] * .04f;
		if (fresh[i]) heldVP[i] = svp[i], heldAt[i] = eye; else svp[i] = fc.ShadowVP[i] = heldVP[i];
	}
	heldShade = shade;
	for (int i = 0; i < shade; i++) if (fresh[i]) { Plane sp[5]; planes(svp[i], sp); gather(sh[i], sp, 4, eye, (i == 2 ? .0003f : i == 1 ? .0002f : .00006f) * env.detail, F_SHADOW, F_GLASS | F_VIEW, false, radii[i] * .0012f, 0); }
	gather(mainL, pl, 5, eye, .000007f * env.detail, 0, 0, true, 0, .0013f * sqrtf(env.detail));
	static ComPtr<ID3D11Query> seenQ; static bool asked = false, seen = true; UINT64 px;
	if (!seenQ) { D3D11_QUERY_DESC d = { D3D11_QUERY_OCCLUSION, 0 }; dev->CreateQuery(&d, &seenQ); }
	if (asked && ctx->GetData(seenQ.Get(), &px, 8, D3D11_ASYNC_GETDATA_DONOTFLUSH) == S_OK) seen = px > 0, asked = false;
	M4 mvp; bool mir = mirrorOn && eye.y > mirrorY && seen && !mainL.mirror.empty();
	Plane mp[9]; if (mir) {
		M4 R; R.m[5] = -1; R.m[7] = 2 * mirrorY; mvp = P * V * R; planes(mvp, mp); float x0 = 1e9f, x1 = -1e9f, z0 = 1e9f, z1 = -1e9f;
		for (auto& d : mainL.mirror) for (UINT k = 0; k < d.count; k++) {
			const float* r = gpu[d.start + k].r; const MeshInfo& f = gMesh[d.mesh];
			for (int c = 0; c < 8; c++) { V3 q(c & 1 ? f.hi.x : f.lo.x, c & 2 ? f.hi.y : f.lo.y, c & 4 ? f.hi.z : f.lo.z); float x = r[0] * q.x + r[1] * q.y + r[2] * q.z + r[3], z = r[8] * q.x + r[9] * q.y + r[10] * q.z + r[11]; x0 = std::min(x0, x); x1 = std::max(x1, x); z0 = std::min(z0, z); z1 = std::max(z1, z); }
		}
		V3 under(eye.x, 2 * mirrorY - eye.y, eye.z), rim[4] = { { x0, mirrorY, z0 }, { x1, mirrorY, z0 }, { x1, mirrorY, z1 }, { x0, mirrorY, z1 } }, mid((x0 + x1) / 2, mirrorY + 1, (z0 + z1) / 2);
		for (int k = 0; k < 4; k++) { V3 n = norm(cross(rim[k] - under, rim[(k + 1) % 4] - under)); if (dot(n, mid - under) < 0) n = n * -1; mp[5 + k].n = n; mp[5 + k].d = -dot(n, under); }
		gather(reflL, mp, 9, eye, .0002f, 0, F_VIEW | F_MIRROR | F_GLASS | F_NOREFLECT, false, 0, .004f); }
	if (gpu.size() > instCap) { instCap = (UINT)gpu.size() * 3 / 2 + 4096; instBuf = buffer(instCap * sizeof(GpuInst), D3D11_BIND_VERTEX_BUFFER, nullptr, true); }
	if (!gpu.empty()) { D3D11_MAPPED_SUBRESOURCE m; ctx->Map(instBuf.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &m); memcpy(m.pData, gpu.data(), gpu.size() * sizeof(GpuInst)); ctx->Unmap(instBuf.Get(), 0); }

	ID3D11SamplerState* ss[3] = { sWrap.Get(), sEdge.Get(), sCmp.Get() }; ctx->PSSetSamplers(0, 3, ss); ctx->VSSetConstantBuffers(0, 1, cb.GetAddressOf()); ctx->PSSetConstantBuffers(0, 1, cb.GetAddressOf());
	ID3D11ShaderResourceView* none[16] = {}; ctx->PSSetShaderResources(0, 16, none);
	float bf[4] = {}; ctx->OMSetBlendState(bOff.Get(), bf, ~0u);
	stamp(); ctx->OMSetDepthStencilState(dNone.Get(), 0); skies(); stamp();
	M4 keep = fc.VP;
	view(2048, 2048); ctx->OMSetDepthStencilState(dShadow.Get(), 0);
	for (int i = 0; i < 3; i++) {
		if (!fresh[i]) continue;
		ctx->OMSetRenderTargets(0, nullptr, shadowDsv[i].Get()); ctx->ClearDepthStencilView(shadowDsv[i].Get(), D3D11_CLEAR_DEPTH, 1, 0); fc.VP = svp[i]; upload(); if (i >= shade) continue;
		Plane sp[5]; planes(svp[i], sp); use(shTerrainShadow); drawTerrain(sp, 4, rShadow.Get()); use(shShadow); drawList(sh[i].solid, rShadow.Get(), rShadow.Get());
	}
	fc.VP = keep; stamp(); ctx->OMSetRenderTargets(0, nullptr, nullptr);
	for (int k = 0; k < 3; k++) bind(k, skinSrv[k].Get()); bind(3, shadowSrv.Get()); bind(12, peopleSrv.Get()); bind(13, wallImage >= 0 && wallImage < (int)images.size() ? images[wallImage].srv.Get() : nullptr);
	auto sceneSolid = [&](List& l, const Plane* p, ID3D11RasterizerState* one, bool grass) { use(shMain); drawList(l.solid, one, rNone.Get()); use(shTerrain); drawTerrain(p, 5, rNone.Get()); if (grass) drawGrass(p, eye, env.grassDist); };
	if (mir) {
		float cl[4] = { mirrorY - .05f, 1, 0, 0 }; memcpy(fc.Clip, cl, 16); fc.VP = mvp; M4 inv = fc.InvVP; fc.InvVP = invert(mvp); float s2[4] = { w * .5f, h * .5f, 2.f / w, 2.f / h }; memcpy(fc.Screen, s2, 16); upload();
		view(refl.w, refl.h); ctx->OMSetRenderTargets(1, refl.rtv.GetAddressOf(), reflD.dsv.Get()); ctx->ClearDepthStencilView(reflD.dsv.Get(), D3D11_CLEAR_DEPTH, 0, 0); ctx->OMSetDepthStencilState(dWrite.Get(), 0);
		sceneSolid(reflL, mp, rFront.Get(), false);
		ctx->OMSetDepthStencilState(dRead.Get(), 0); full(shSky);
		fc.VP = keep; fc.InvVP = inv; memcpy(fc.Screen, scr, 16);
	}
	float cl[4] = { 0, 0, mir ? 1.f : 0.f, mir ? mirrorY : 0.f }; memcpy(fc.Clip, cl, 16); upload(); stamp();

	view(w, h); ctx->ClearDepthStencilView(depthMS.dsv.Get(), D3D11_CLEAR_DEPTH, 0, 0); ctx->OMSetRenderTargets(0, nullptr, depthMS.dsv.Get()); ctx->OMSetDepthStencilState(dWrite.Get(), 0);
	use(shMain); ctx->PSSetShader(nullptr, nullptr, 0); drawList(mainL.view, rBack.Get(), rNone.Get()); drawList(mainL.solid, rBack.Get(), rNone.Get()); use(shTerrain); ctx->PSSetShader(nullptr, nullptr, 0); drawTerrain(pl, 5, rNone.Get());
	ctx->OMSetRenderTargets(1, depthLin.rtv.GetAddressOf(), nullptr); ctx->OMSetDepthStencilState(dNone.Get(), 0); bind(10, depthMS.srv.Get()); full(shCopyDepth); bind(10, nullptr); stamp();
	view(ao.w, ao.h); ctx->OMSetRenderTargets(1, aoTmp.rtv.GetAddressOf(), nullptr); bind(6, depthLin.srv.Get()); full(shAO);
	ctx->OMSetRenderTargets(1, ao.rtv.GetAddressOf(), nullptr); bind(7, aoTmp.srv.Get()); full(shAOBlur); bind(7, nullptr); stamp();

	view(w, h); ctx->OMSetRenderTargets(1, colorMS.rtv.GetAddressOf(), depthMS.dsv.Get()); float zero[4] = {}; ctx->ClearRenderTargetView(colorMS.rtv.Get(), zero);
	bind(5, ao.srv.Get()); if (mir) bind(4, refl.srv.Get()); ctx->OMSetDepthStencilState(dEqual.Get(), 0);
	if (env.wet > .02f) bind(7, hdr.srv.Get());
	use(shMain); drawList(mainL.view, rBack.Get(), rNone.Get()); sceneSolid(mainL, pl, rBack.Get(), true); use(shMirror); { bool ask = !asked; if (ask) ctx->Begin(seenQ.Get()); drawList(mainL.mirror, rBack.Get(), rNone.Get()); if (ask) { ctx->End(seenQ.Get()); asked = true; } } bind(7, nullptr); stamp();
	ctx->OMSetDepthStencilState(dRead.Get(), 0); full(shSky);
	ctx->OMSetBlendState(bPre.Get(), bf, ~0u); ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP); use(shWater); ctx->RSSetState(rNone.Get()); ctx->Draw(4, 0); draws++;
	use(shGlass); drawList(mainL.glass, rBack.Get(), rNone.Get()); stamp();

	static std::vector<std::pair<float, int>> order; order.clear(); for (int i = 0; i < (int)parts.size(); i++) order.push_back({ -dot(parts[i].p - eye, parts[i].p - eye), i });
	std::sort(order.begin(), order.end());
	UINT np = (UINT)std::min(order.size(), (size_t)12000);
	if (np) {
		D3D11_MAPPED_SUBRESOURCE m; ctx->Map(partBuf.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &m); float* o = (float*)m.pData;
		for (UINT i = 0; i < np; i++, o += 16) {
			Part& p = parts[order[i].second]; float t = p.age / p.life, a = p.alpha * clampf((1 - t) * 1.35f, 0, 1) * clampf(t * 14 + .15f, 0, 1); V3 c = p.c0 * (1 - t) + p.c1 * t; float e = 1 - (1 - t) * (1 - t);
			o[0] = p.p.x; o[1] = p.p.y; o[2] = p.p.z; o[3] = p.size0 + (p.size1 - p.size0) * e; o[4] = c.x; o[5] = c.y; o[6] = c.z; o[7] = a; V3 ax = p.ax; if (p.stretch > 0) ax = p.v * p.stretch;
			o[8] = ax.x; o[9] = ax.y; o[10] = ax.z; o[11] = p.rot; o[12] = p.sprite + clampf(t, 0, 1) * .99f; o[13] = p.additive; o[14] = p.lit + p.seed * .98f; o[15] = p.soft;
		}
		ctx->Unmap(partBuf.Get(), 0); use(shPart); bind(7, sprites.srv.Get()); ctx->VSSetShaderResources(3, 1, shadowSrv.GetAddressOf()); ctx->VSSetSamplers(2, 1, sCmp.GetAddressOf()); UINT st = 64, of = 0; ctx->IASetVertexBuffers(0, 1, partBuf.GetAddressOf(), &st, &of); ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP); ctx->RSSetState(rNone.Get()); ctx->DrawInstanced(4, np, 0, 0); draws++; bind(7, nullptr); ID3D11ShaderResourceView* off = nullptr; ctx->VSSetShaderResources(3, 1, &off);
	}
	stamp();
	ctx->OMSetBlendState(bOff.Get(), bf, ~0u); ctx->OMSetDepthStencilState(dNone.Get(), 0);
	ctx->OMSetRenderTargets(1, hdr.rtv.GetAddressOf(), nullptr); bind(11, colorMS.srv.Get()); full(shResolve); bind(11, nullptr);
	view(vol.w, vol.h); ctx->OMSetRenderTargets(1, vol.rtv.GetAddressOf(), nullptr); full(shVol);
	view(w, h); ctx->OMSetRenderTargets(1, hdr.rtv.GetAddressOf(), nullptr); ctx->OMSetBlendState(bAdd.Get(), bf, ~0u); bind(7, vol.srv.Get()); full(shVolUp); bind(7, nullptr); ctx->OMSetBlendState(bOff.Get(), bf, ~0u); stamp();
	for (int i = 0; i < 6; i++) {
		Tex& s = i ? bloom[i - 1] : hdr; float c[4] = { .5f / s.w, .5f / s.h, i ? 0.f : 1.f, 0 }; memcpy(fc.Clip, c, 16); upload();
		view(bloom[i].w, bloom[i].h); bind(7, nullptr); ctx->OMSetRenderTargets(1, bloom[i].rtv.GetAddressOf(), nullptr); bind(7, s.srv.Get()); full(shBright);
	}
	static ComPtr<ID3D11BlendState> sum; if (!sum) { D3D11_BLEND_DESC d = {}; auto& r = d.RenderTarget[0]; r.BlendEnable = TRUE; r.SrcBlend = r.DestBlend = r.SrcBlendAlpha = r.DestBlendAlpha = D3D11_BLEND_ONE; r.BlendOp = r.BlendOpAlpha = D3D11_BLEND_OP_ADD; r.RenderTargetWriteMask = 15; dev->CreateBlendState(&d, &sum); }
	ctx->OMSetBlendState(sum.Get(), bf, ~0u);
	for (int i = 4; i >= 0; i--) { Tex& s = bloom[i + 1]; float c[4] = { 1.f / s.w, 1.f / s.h, 0, 0 }; memcpy(fc.Clip, c, 16); upload(); view(bloom[i].w, bloom[i].h); bind(7, nullptr); ctx->OMSetRenderTargets(1, bloom[i].rtv.GetAddressOf(), nullptr); bind(7, s.srv.Get()); full(shBloomUp); }
	ctx->OMSetBlendState(bOff.Get(), bf, ~0u); stamp();
	view(this->w, this->h); bind(7, nullptr); ctx->OMSetRenderTargets(1, back.rtv.GetAddressOf(), nullptr); bind(7, hdr.srv.Get()); bind(8, bloom[0].srv.Get()); full(shTone); bind(8, nullptr);
	finish();
}

bool Gfx::shot(const char* path) {
	D3D11_TEXTURE2D_DESC d; back.t->GetDesc(&d); d.Usage = D3D11_USAGE_STAGING; d.BindFlags = 0; d.CPUAccessFlags = D3D11_CPU_ACCESS_READ; d.MiscFlags = 0; ComPtr<ID3D11Texture2D> s;
	if (!ok(dev->CreateTexture2D(&d, nullptr, &s), "shot")) return false;
	ctx->CopyResource(s.Get(), back.t.Get()); D3D11_MAPPED_SUBRESOURCE m; if (!ok(ctx->Map(s.Get(), 0, D3D11_MAP_READ, 0, &m), "shot map")) return false;
	std::vector<u8> px(w * h * 3); for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) { u8* q = (u8*)m.pData + y * m.RowPitch + x * 4; u8* o = &px[(y * w + x) * 3]; o[0] = q[2]; o[1] = q[1]; o[2] = q[0]; }
	ctx->Unmap(s.Get(), 0);
	ComPtr<IWICImagingFactory> f; if (!ok(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&f)), "wic")) return false;
	std::wstring wp(path, path + strlen(path)); ComPtr<IWICStream> st; f->CreateStream(&st); if (!ok(st->InitializeFromFilename(wp.c_str(), GENERIC_WRITE), "shot file")) return false;
	bool jpg = strstr(path, ".jpg") != nullptr; ComPtr<IWICBitmapEncoder> e; f->CreateEncoder(jpg ? GUID_ContainerFormatJpeg : GUID_ContainerFormatPng, nullptr, &e); e->Initialize(st.Get(), WICBitmapEncoderNoCache);
	ComPtr<IWICBitmapFrameEncode> fr; e->CreateNewFrame(&fr, nullptr); fr->Initialize(nullptr); fr->SetSize(w, h); WICPixelFormatGUID pf = GUID_WICPixelFormat24bppBGR; fr->SetPixelFormat(&pf); fr->WritePixels(h, w * 3, (UINT)px.size(), px.data()); fr->Commit(); e->Commit();
	int low = 255, high = 0; for (size_t i = 0; i + 2 < px.size(); i += 3 * 97) { int v = (px[i] + px[i + 1] * 2 + px[i + 2]) / 4; low = std::min(low, v); high = std::max(high, v); }
	if (high - low < 8) logf("WARN", "shot", "%s shows nothing, only one flat colour", path);
	logf("INFO", "shot", "%s", path);
	return true;
}
