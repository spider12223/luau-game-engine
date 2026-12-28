#include "core.h"
#include <deque>
#include <mutex>
#include <thread>
#include <atomic>
#include <condition_variable>
#include <wincodec.h>
#include <wrl/client.h>
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "oleaut32.lib")
using Microsoft::WRL::ComPtr;

std::string gameInfo(const char* key, const char* other) {
	static const std::unordered_map<std::string, std::string> all = [] {
		std::unordered_map<std::string, std::string> m; FILE* f = fopen("game.txt", "rb"); if (!f) return m; char b[512];
		while (fgets(b, sizeof b, f)) { std::string s = b; while (!s.empty() && (s.back() == '\n' || s.back() == '\r')) s.pop_back(); size_t k = s.find('='); if (k != std::string::npos) m[s.substr(0, k)] = s.substr(k + 1); }
		fclose(f); return m;
	}();
	auto it = all.find(key); return it == all.end() ? other : it->second;
}

static const double KEEP = 30, STEP = .2;
struct Line { double t; unsigned long long n; std::string s; };
struct Raw { double t; int w, h; std::vector<u8> px; };
struct Pic { double t; std::string jpg; };
static std::mutex lineLock, picLock, rawLock; static std::condition_variable rawReady;
static std::deque<Line> lines; static std::deque<Pic> pics; static std::deque<Raw> raws;
static std::atomic<bool> tapeOn{ false }, tapeEnd{ false }; static std::thread encoder; static std::atomic<bool> saving{ false };
static std::atomic<const char*> toast{ "" }; static double toastTill = 0, nextPic = 0, nextState = 0;
static std::atomic<double> played{ 0 }; static unsigned long long lineNo = 0;

void tapeLine(const char* s) { double t = played; std::lock_guard<std::mutex> g(lineLock); lines.push_back({ t, ++lineNo, s }); while (lines.size() > 6000 || (!lines.empty() && lines.front().t < t - KEEP - 5 && lines.size() > 400)) lines.pop_front(); }
static std::string linesSince(unsigned long long n, const char* only) { std::lock_guard<std::mutex> g(lineLock); std::string o; for (auto& l : lines) if (l.n > n && (!only || strstr(only, l.s.substr(0, 5).c_str()))) o += l.s + "\n"; return o; }

static std::string jpeg(IWICImagingFactory* f, const Raw& r) {
	ComPtr<IStream> st; if (FAILED(CreateStreamOnHGlobal(nullptr, TRUE, &st))) return "";
	ComPtr<IWICBitmapEncoder> e; if (FAILED(f->CreateEncoder(GUID_ContainerFormatJpeg, nullptr, &e)) || FAILED(e->Initialize(st.Get(), WICBitmapEncoderNoCache))) return "";
	ComPtr<IWICBitmapFrameEncode> fr; ComPtr<IPropertyBag2> bag; e->CreateNewFrame(&fr, &bag);
	PROPBAG2 o = {}; o.pstrName = (LPOLESTR)L"ImageQuality"; VARIANT v; VariantInit(&v); v.vt = VT_R4; v.fltVal = .55f; bag->Write(1, &o, &v);
	fr->Initialize(bag.Get()); fr->SetSize(r.w, r.h); WICPixelFormatGUID pf = GUID_WICPixelFormat24bppBGR; fr->SetPixelFormat(&pf);
	if (FAILED(fr->WritePixels(r.h, r.w * 3, (UINT)r.px.size(), (BYTE*)r.px.data())) || FAILED(fr->Commit()) || FAILED(e->Commit())) return "";
	HGLOBAL h; GetHGlobalFromStream(st.Get(), &h); STATSTG s; st->Stat(&s, STATFLAG_NONAME); std::string out((const char*)GlobalLock(h), (size_t)s.cbSize.QuadPart); GlobalUnlock(h); return out;
}
static void encode() {
	CoInitializeEx(nullptr, COINIT_MULTITHREADED); { ComPtr<IWICImagingFactory> f; CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&f));
	while (f) {
		Raw r; { std::unique_lock<std::mutex> g(rawLock); rawReady.wait(g, [] { return tapeEnd || !raws.empty(); }); if (tapeEnd) break; r = std::move(raws.front()); raws.pop_front(); }
		std::string j = jpeg(f.Get(), r); std::lock_guard<std::mutex> g(picLock); pics.push_back({ r.t, std::move(j) }); while (!pics.empty() && pics.front().t < r.t - KEEP) pics.pop_front();
	} } CoUninitialize();
}
bool tapeWants() { double t = played; if (!tapeOn || t < nextPic) return false; nextPic = t + STEP; return true; }
double tapeTime() { return played; }
void tapePicture(double t, int w, int h, const u8* rgba, int pitch) {
	Raw r = { t, w, h }; r.px.resize(w * h * 3); for (int y = 0; y < h; y++) { const u8* q = rgba + y * pitch; u8* o = &r.px[y * w * 3]; for (int x = 0; x < w; x++, q += 4, o += 3) { o[0] = q[2]; o[1] = q[1]; o[2] = q[0]; } }
	{ std::lock_guard<std::mutex> g(rawLock); if (raws.size() < 8) raws.push_back(std::move(r)); } rawReady.notify_one();
}

static const char* keyName(int k) {
	static const std::unordered_map<int, const char*> m = { { 1, "MouseLeft" }, { 2, "MouseRight" }, { 4, "MouseMiddle" }, { VK_SHIFT, "Shift" }, { VK_CONTROL, "Ctrl" }, { VK_SPACE, "Space" }, { VK_ESCAPE, "Escape" }, { VK_TAB, "Tab" }, { VK_RETURN, "Return" }, { VK_BACK, "Backspace" }, { VK_UP, "Up" }, { VK_DOWN, "Down" }, { VK_LEFT, "Left" }, { VK_RIGHT, "Right" }, { VK_MENU, "Alt" } };
	static char b[4]; auto it = m.find(k); if (it != m.end()) return it->second; if (k >= VK_F1 && k <= VK_F12) { snprintf(b, sizeof b, "F%d", k - VK_F1 + 1); return b; }
	if ((k >= '0' && k <= '9') || (k >= 'A' && k <= 'Z')) { b[0] = (char)k; b[1] = 0; return b; } return nullptr;
}
static bool held[256]; static float turnX = 0, turnY = 0, slowest = 0; static int frames = 0;
void tapeFrame(double dt, double real) {
	played = played + dt; if (!tapeOn) return;
	for (int k = 0; k < 256; k++) held[k] = held[k] || gIn.down[k] || gIn.pressed[k];
	turnX += gIn.dx; turnY += gIn.dy; frames++; slowest = std::max(slowest, (float)real * 1000);
	static double at = 0; double t = played; if (t < at) return;
	std::string s = "INPUT "; for (int k = 0; k < 256; k++) if (held[k]) if (const char* n = keyName(k)) { s += n; s += ' '; }
	char b[160]; snprintf(b, sizeof b, "| mouse at %.0f %.0f moved %.0f %.0f | %d frames, slowest %.0f ms", gIn.mx, gIn.my, turnX, turnY, frames, slowest); tapeLine((s + b).c_str());
	memset(held, 0, sizeof held); turnX = turnY = slowest = 0; frames = 0; at = t + STEP;
	if (t >= nextState) { nextState = t + 1; std::string d = scriptDescribe(); if (!d.empty()) tapeLine(("STATE " + d).c_str()); }
}

static std::string version() { std::string o; FILE* f = fopen("game/Version.luau", "rb"); if (!f) return ""; int c; while ((c = fgetc(f)) != EOF) if (c >= '0' && c <= '9') o += (char)c; fclose(f); return o; }
static u32 crc(const std::string& s) {
	static u32 T[256]; static bool made = [] { for (u32 i = 0; i < 256; i++) { u32 c = i; for (int k = 0; k < 8; k++) c = c & 1 ? 0xEDB88320u ^ (c >> 1) : c >> 1; T[i] = c; } return true; }(); (void)made;
	u32 c = ~0u; for (u8 b : s) c = T[(c ^ b) & 255] ^ (c >> 8); return ~c;
}
static bool zip(const std::string& path, const std::vector<std::pair<std::string, std::string>>& files) {
	std::string dir; std::vector<u32> at; FILE* f = fopen(path.c_str(), "wb"); if (!f) return false; u32 pos = 0; bool ok = true;
	auto put = [](std::string& o, u32 v, int n) { for (int i = 0; i < n; i++) o += (char)(v >> (i * 8)); };
	auto head = [&](std::string& o, const std::string& name, const std::string& body, bool central) {
		put(o, central ? 0x02014b50 : 0x04034b50, 4); if (central) put(o, 20, 2); put(o, 20, 2); put(o, 0, 2); put(o, 0, 2); put(o, 0, 2); put(o, 0x21, 2); put(o, crc(body), 4); put(o, (u32)body.size(), 4); put(o, (u32)body.size(), 4); put(o, (u32)name.size(), 2); put(o, 0, 2); if (central) { put(o, 0, 2); put(o, 0, 2); put(o, 0, 2); put(o, 0, 4); put(o, pos, 4); } o += name;
	};
	for (auto& [name, body] : files) { std::string h; head(h, name, body, false); head(dir, name, body, true); ok = ok && fwrite(h.data(), 1, h.size(), f) == h.size() && fwrite(body.data(), 1, body.size(), f) == body.size(); pos += (u32)(h.size() + body.size()); }
	std::string e; put(e, 0x06054b50, 4); put(e, 0, 4); put(e, (u32)files.size(), 2); put(e, (u32)files.size(), 2); put(e, (u32)dir.size(), 4); put(e, pos, 4); put(e, 0, 2);
	ok = ok && fwrite(dir.data(), 1, dir.size(), f) == dir.size() && fwrite(e.data(), 1, e.size(), f) == e.size(); return fclose(f) == 0 && ok;
}
static std::string tapeWrite(const char* why, double t, std::vector<Pic> P, std::vector<Line> L) {
	CreateDirectoryA("replays", nullptr);
	if (!strcmp(why, "error")) { std::vector<std::string> old; WIN32_FIND_DATAA fd; HANDLE h = FindFirstFileA("replays/*_error.zip", &fd); if (h != INVALID_HANDLE_VALUE) { do old.push_back(fd.cFileName); while (FindNextFileA(h, &fd)); FindClose(h); } std::sort(old.begin(), old.end()); for (size_t i = 0; i + 19 < old.size(); i++) DeleteFileA(("replays/" + old[i]).c_str()); } SYSTEMTIME d; GetLocalTime(&d); char name[160]; snprintf(name, sizeof name, "replays/%04d-%02d-%02d_%02d-%02d-%02d_%s.zip", d.wYear, d.wMonth, d.wDay, d.wHour, d.wMinute, d.wSecond, why);
	std::vector<std::pair<std::string, std::string>> files; std::string text = gameInfo("title", "Game") + (version().empty() ? "" : ", version " + version()) + ", saved because: " + why + "\nSeconds before saving, then what happened. INPUT is what the player pressed, STATE is what the game says about itself.\n\n";
	size_t p = 0; char b[80]; auto picture = [&](double until) { for (; p < P.size() && P[p].t <= until; p++) { snprintf(b, sizeof b, "%03d.jpg", (int)p + 1); files.push_back({ b, std::move(P[p].jpg) }); snprintf(b, sizeof b, "%7.2f PICTURE %03d.jpg\n", P[p].t - t, (int)p + 1); text += b; } };
	for (auto& l : L) { picture(l.t); snprintf(b, sizeof b, "%7.2f ", l.t - t); text += b + l.s + "\n"; } picture(1e12);
	files.insert(files.begin(), { "timeline.txt", text }); return zip(name, files) ? name : "";
}
static void collect(double t, std::vector<Pic>& P, std::vector<Line>& L, bool crash) {
	std::unique_lock<std::mutex> a(picLock, std::defer_lock), b(lineLock, std::defer_lock); if (crash) { if (!a.try_lock() || !b.try_lock()) return; } else { a.lock(); b.lock(); }
	P.assign(pics.begin(), pics.end()); for (auto& l : lines) if (l.t >= t - KEEP) L.push_back(l);
}
static std::string save(double t, const std::string& w) {
	std::vector<Pic> P; std::vector<Line> L; collect(t, P, L, false); std::string n = tapeWrite(w.c_str(), t, std::move(P), std::move(L));
	if (n.empty()) logf("WARN", "replay", "the replay could not be written"); else logf("INFO", "replay", "saved %s", n.c_str());
	toast = n.empty() ? "The replay could not be saved" : "Saved the last 30 seconds in the replays folder"; toastTill = now() + 4; saving = false; return n;
}
std::string tapeSave(const char* why, bool wait) {
	if (!tapeOn || saving.exchange(true)) return "";
	double t = played; std::string w = why; toast = "Saving the last 30 seconds"; toastTill = now() + 20; Sleep(wait ? 300 : 0);
	if (wait) return save(t, w);
	std::thread([t, w] { Sleep(300); save(t, w); }).detach(); return "";
}
void tapeCrash() { if (!tapeOn) return; double t = played; std::vector<Pic> P; std::vector<Line> L; collect(t, P, L, true); tapeWrite("crash", t, std::move(P), std::move(L)); }
void tapeStart() { tapeOn = true; encoder = std::thread(encode); }
void tapeStop() { for (int i = 0; i < 300 && saving; i++) Sleep(10); if (!tapeOn) return; tapeOn = false; tapeEnd = true; rawReady.notify_all(); encoder.join(); }
void tapeOverlay() {
	double t = now(); if (t > toastTill) return; float c[4] = { 1, 1, 1, (float)std::min(1., (toastTill - t) * 2) }, s = gfx.h / 1080.f * 24; const char* m = toast; gfx.text(m, gfx.w * .5f - gfx.textWidth(m, s, 0) * .5f, gfx.h * .79f, s, c, 0, .8f);
}

static std::mutex orderLock; static std::string order, answer; static std::atomic<int> phase{ 0 }; static unsigned long long orderAt = 0; static bool live = false;
void remoteOpen(const std::string& name, bool live_) {
	live = live_; std::string path = "\\\\.\\pipe\\" + name; logf("INFO", "remote", "listening on %s", path.c_str());
	std::thread([path] {
		for (;;) {
			HANDLE p = CreateNamedPipeA(path.c_str(), PIPE_ACCESS_DUPLEX | FILE_FLAG_FIRST_PIPE_INSTANCE, PIPE_TYPE_BYTE | PIPE_WAIT | PIPE_REJECT_REMOTE_CLIENTS, 1, 1 << 16, 1 << 16, 0, nullptr);
			if (p == INVALID_HANDLE_VALUE) { logf("ERROR", "remote", "the name %s is taken", path.c_str()); return; }
			if (ConnectNamedPipe(p, nullptr) || GetLastError() == ERROR_PIPE_CONNECTED) {
				std::string in; char b[4096]; DWORD n; while (in.size() < 1 << 20 && ReadFile(p, b, sizeof b, &n, nullptr) && n) { in.append(b, n); if (in.back() == 0) break; }
				if (!in.empty() && in.back() == 0) {
					in.pop_back(); { std::lock_guard<std::mutex> g(orderLock); order = in; } phase = 1; while (phase != 3) Sleep(1);
					std::string out; { std::lock_guard<std::mutex> g(orderLock); out = answer; } phase = 0; WriteFile(p, out.data(), (DWORD)out.size(), &n, nullptr); FlushFileBuffers(p);
				}
			}
			DisconnectNamedPipe(p); CloseHandle(p);
		}
	}).detach();
}
bool remoteTurn() {
	if (phase == 1) { std::string o; { std::lock_guard<std::mutex> g(orderLock); o = order; } { std::lock_guard<std::mutex> g(lineLock); orderAt = lineNo; } scriptOrder(o); phase = 2; }
	if (phase == 2) { std::string a; if (!scriptPilot(a)) return true; std::lock_guard<std::mutex> g(orderLock); answer = a + linesSince(orderAt, "ERROR WARN "); phase = 3; }
	return live;
}
void remoteClose() { if (phase == 2) { { std::lock_guard<std::mutex> g(orderLock); answer = scriptSaid() + "the game closed\n" + linesSince(orderAt, "ERROR WARN "); } phase = 3; } for (int i = 0; i < 200 && phase == 3; i++) Sleep(5); Sleep(30); }
