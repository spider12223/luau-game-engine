#include "core.h"
#include <xaudio2.h>
#include <xapobase.h>
#include <atomic>
#pragma comment(lib, "xapobase.lib")
#pragma comment(lib, "xaudio2.lib")

struct Clip { std::vector<short> pcm; int rate = 44100, ch = 1; };
struct Voice { IXAudio2SourceVoice* v = nullptr; int id = 0; bool world = false, loop = false; V3 p; float vol = 1, pitch = 1, nearD = 10, farD = 200, fade = 0, gain = 1, rise = 0, away = -1, shift = 1, rate = 0, wait = 0, wall = 0, wallTo = 0, look = 0, rank = 1; bool dry = false; Clip* clip = nullptr; };
static float roofed = 0, walled = 0; static float loudest = .1f; static int looks = 0; static bool muted = false;
static IXAudio2* xa = nullptr; static IXAudio2MasteringVoice* master = nullptr; static IXAudio2SubmixVoice* verb = nullptr;
static std::unordered_map<std::string, Clip> clips; static std::vector<Voice> voices; static int nextId = 1; static CF ear; static int outCh = 2;

static XAPO_REGISTRATION_PROPERTIES limiterInfo = { { 0x5b3c1f52, 0x7a4e, 0x4d11, { 0x9c, 0x20, 0x41, 0x7e, 0x58, 0x6a, 0x90, 0x13 } }, L"Limiter", L"", 1, 0, XAPOBASE_DEFAULT_FLAG, 1, 1, 1, 1 };
static std::vector<float> tape; static int tapeRate = 48000; static bool taping = false;
static std::atomic<float> peakIn{ 0 }, least{ 1 };
struct Limiter : CXAPOBase {
	static const int AHEAD = 96; int ch = 2, at = 0; float gain = 1, up = 0, down = 0, line[AHEAD * 16] = {}, tops[AHEAD] = {};
	Limiter() : CXAPOBase(&limiterInfo) {}
	STDMETHOD(LockForProcess)(UINT32 a, const XAPO_LOCKFORPROCESS_BUFFER_PARAMETERS* i, UINT32 b, const XAPO_LOCKFORPROCESS_BUFFER_PARAMETERS* o) {
		ch = std::min<int>(i->pFormat->nChannels, 16); tapeRate = i->pFormat->nSamplesPerSec; if (taping) tape.reserve(tapeRate * 2 * 180); up = 1 - expf(-1.f / (i->pFormat->nSamplesPerSec * .28f)); down = 1 - expf(-5.f / AHEAD); return CXAPOBase::LockForProcess(a, i, b, o);
	}
	STDMETHOD_(void, Process)(UINT32, const XAPO_PROCESS_BUFFER_PARAMETERS* i, UINT32, XAPO_PROCESS_BUFFER_PARAMETERS* o, BOOL) {
		const float* in = (const float*)i->pBuffer; float* out = (float*)o->pBuffer; bool quiet = i->BufferFlags == XAPO_BUFFER_SILENT; float high = peakIn, low = least;
		for (UINT32 n = 0; n < i->ValidFrameCount; n++) {
			float* d = line + at * ch; float now_[16], top = 0; for (int c = 0; c < ch; c++) { now_[c] = quiet ? 0 : in[n * ch + c]; top = std::max(top, fabsf(now_[c])); }
			tops[at] = top; high = std::max(high, top); float most = 0; for (float q : tops) most = std::max(most, q);
			float want = most > .86f ? .86f / most : 1; gain += (want - gain) * (want < gain ? down : up); low = std::min(low, gain);
			for (int c = 0; c < ch; c++) { float y = d[c] * gain; d[c] = now_[c]; y = clampf(y, -.98f, .98f); if (taping && c < 2) tape.push_back(y); out[n * ch + c] = muted ? 0 : y; }
			at = (at + 1) % AHEAD;
		}
		peakIn = high; least = low; o->ValidFrameCount = i->ValidFrameCount; o->BufferFlags = XAPO_BUFFER_VALID;
	}
};
static XAPO_REGISTRATION_PROPERTIES echoInfo = { { 0x5b3c1f52, 0x7a4e, 0x4d11, { 0x9c, 0x20, 0x41, 0x7e, 0x58, 0x6a, 0x90, 0x14 } }, L"Echo", L"", 1, 0, XAPO_FLAG_FRAMERATE_MUST_MATCH | XAPO_FLAG_BITSPERSAMPLE_MUST_MATCH | XAPO_FLAG_BUFFERCOUNT_MUST_MATCH, 1, 1, 1, 1 };
struct Space { float decay, damp, early, late, delay; };
static std::atomic<float> space[5] = { 1.9f, .62f, .04f, .3f, .11f };
struct Echo : CXAPOBase {
	static const int N = 8, LEN = 4096, PRE = 32768; float rate = 48000, line[N][LEN] = {}, pre[PRE] = {}, low[N] = {}, now_[5] = { 1.9f, .62f, .04f, .3f, .11f }, hp = 0, was = 0; int at = 0, head = 0;
	Echo() : CXAPOBase(&echoInfo) {}
	STDMETHOD(LockForProcess)(UINT32 a, const XAPO_LOCKFORPROCESS_BUFFER_PARAMETERS* i, UINT32 b, const XAPO_LOCKFORPROCESS_BUFFER_PARAMETERS* o) { rate = (float)i->pFormat->nSamplesPerSec; return CXAPOBase::LockForProcess(a, i, b, o); }
	float tap(float back) const { float q = std::min(back * rate, PRE - 3.f); int k = (int)q; float f = q - k; return pre[(head - k) & (PRE - 1)] * (1 - f) + pre[(head - k - 1) & (PRE - 1)] * f; }
	STDMETHOD_(void, Process)(UINT32, const XAPO_PROCESS_BUFFER_PARAMETERS* i, UINT32, XAPO_PROCESS_BUFFER_PARAMETERS* o, BOOL) {
		static const int len[N] = { 1031, 1327, 1523, 1871, 2053, 2311, 2539, 2803 }; static const float back[6] = { .007f, .0113f, .0191f, .0274f, .0389f, .0532f };
		const float* in = (const float*)i->pBuffer; float* out = (float*)o->pBuffer; bool quiet = i->BufferFlags == XAPO_BUFFER_SILENT;
		for (int k = 0; k < 5; k++) now_[k] += (space[k] - now_[k]) * .06f;
		float g[N], mean = 0, want = now_[4]; for (int k = 0; k < N; k++) { g[k] = powf(.001f, len[k] / (rate * now_[0])); mean += g[k] * g[k] / N; } float late = now_[3] * sqrtf(1 - mean), keep = 1 - now_[1];
		for (UINT32 n = 0; n < i->ValidFrameCount; n++) {
			float x = quiet ? 0 : in[n]; hp += (x - hp) * .02f; x -= hp; head = (head + 1) & (PRE - 1); pre[head] = x;
			float l = 0, r = 0, sum = 0, y[N]; for (int k = 0; k < 6; k++) { float q = tap(back[k] + want * .3f); (k & 1 ? r : l) += (k & 2 ? -q : q); } l *= now_[2]; r *= now_[2];
			float feed = tap(want); for (int k = 0; k < N; k++) { low[k] += (line[k][(at - len[k]) & (LEN - 1)] - low[k]) * keep; y[k] = low[k]; sum += y[k]; }
			for (int k = 0; k < N; k++) { line[k][at] = feed + (y[k] - sum * (2.f / N)) * g[k] + 1e-20f; (k & 1 ? r : l) += (k & 2 ? -y[k] : y[k]) * late; }
			at = (at + 1) & (LEN - 1); out[n * 2] = l; out[n * 2 + 1] = r;
		}
		o->ValidFrameCount = i->ValidFrameCount; o->BufferFlags = XAPO_BUFFER_VALID;
	}
};
static bool loadWav(const std::string& path, Clip& c) {
	FILE* f = fopen(path.c_str(), "rb"); if (!f) return false;
	fseek(f, 0, SEEK_END); std::vector<u8> d(ftell(f)); fseek(f, 0, SEEK_SET); fread(d.data(), 1, d.size(), f); fclose(f);
	if (d.size() < 44 || memcmp(d.data(), "RIFF", 4)) return false; int ch = 1, bits = 16;
	for (size_t i = 12; i + 8 <= d.size();) {
		u32 n = *(u32*)&d[i + 4]; if (i + 8 + n > d.size()) n = (u32)(d.size() - i - 8);
		if (!memcmp(&d[i], "fmt ", 4)) { ch = *(short*)&d[i + 10]; c.rate = *(int*)&d[i + 12]; bits = *(short*)&d[i + 22]; }
		if (!memcmp(&d[i], "data", 4) && bits == 16) { short* s = (short*)&d[i + 8]; c.ch = std::min(ch, 2); size_t k = n / 2 / ch; c.pcm.resize(k * c.ch); for (size_t j = 0; j < k; j++) for (int q = 0; q < c.ch; q++) c.pcm[j * c.ch + q] = s[j * ch + q]; }
		i += 8 + n + (n & 1);
	}
	return !c.pcm.empty();
}
bool audioInit(const char* dir) {
	WIN32_FIND_DATAA fd; HANDLE h = FindFirstFileA((std::string(dir) + "/*.wav").c_str(), &fd); int n = 0;
	if (h != INVALID_HANDLE_VALUE) { do { std::string s = fd.cFileName; Clip c; if (loadWav(std::string(dir) + "/" + s, c)) { clips[s.substr(0, s.size() - 4)] = std::move(c); n++; } else logf("WARN", "audio", "%s could not be read", s.c_str()); } while (FindNextFileA(h, &fd)); FindClose(h); }
	logf("INFO", "audio", "%d sounds loaded", n); return true;
}
static void place() {
	static const Space set[3] = { { 1.9f, .62f, .04f, .3f, .11f }, { 1.5f, .34f, .3f, .55f, .022f }, { .65f, .25f, .45f, .6f, .006f } };
	float in = roofed, out = (1 - roofed) * walled, w[3] = { 1 - in - out, out, in }; for (int k = 0; k < 5; k++) { float q = 0; for (int j = 0; j < 3; j++) q += (&set[j].decay)[k] * w[j]; space[k] = q; }
}
static void listen(float dt) {
	static float sides[8], up = 0; static int turn = 0;
	for (int n = 0; n < 2; n++, turn++) { float a = (turn % 8) * .7854f; Hit h = worldRay(ear.p, { cosf(a), .06f, sinf(a) }, 80, F_QUERY); sides[turn % 8] = h.ok ? 1 - h.t / 110 : 0; }
	if (turn % 8 == 0) { Hit h = worldRay(ear.p, { 0, 1, 0 }, 34, F_QUERY); up = h.ok ? 1.f : 0.f; }
	float w = 0; for (float q : sides) w += q / 8; float k = std::min(dt * 3, 1.f), a = roofed, b = walled;
	roofed += (up * clampf(w * 2, 0, 1) - roofed) * k; walled += (clampf(w * 1.5f, 0, 1) - walled) * k;
	place();
}
static float hidden(V3 p) {
	V3 d = p - ear.p; float l = len(d); if (l < 5) return 0; d = d * (1 / l); looks++;
	if (!worldRay(ear.p, d, l - 3, F_QUERY).ok) return 0;
	V3 a = ear.p + V3{ 0, 14, 0 }, e = p + V3{ 0, 14, 0 } - a; float m = len(e); return worldRay(a, e * (1 / m), m - 3, F_QUERY).ok ? 1.f : .5f;
}
void audioDevice() {
	if (FAILED(XAudio2Create(&xa)) || FAILED(xa->CreateMasteringVoice(&master))) { logf("WARN", "audio", "no sound device, playing silent"); xa = nullptr; return; }
	XAUDIO2_VOICE_DETAILS d; master->GetVoiceDetails(&d); outCh = d.InputChannels;
	Echo* fx = new Echo; XAUDIO2_EFFECT_DESCRIPTOR v = { (IUnknown*)(IXAPO*)fx, TRUE, 2 }; XAUDIO2_EFFECT_CHAIN w = { 1, &v };
	if (FAILED(xa->CreateSubmixVoice(&verb, 1, d.InputSampleRate, 0, 0, nullptr, &w))) { verb = nullptr; logf("WARN", "audio", "no echo"); } fx->Release();
	Limiter* lim = new Limiter; XAUDIO2_EFFECT_DESCRIPTOR e = { (IUnknown*)(IXAPO*)lim, TRUE, (UINT32)outCh }; XAUDIO2_EFFECT_CHAIN c = { 1, &e };
	if (FAILED(master->SetEffectChain(&c))) logf("WARN", "audio", "no limiter"); lim->Release();
}
float audioLength(const char* name) { auto it = clips.find(name); return it == clips.end() ? 0 : (float)it->second.pcm.size() / it->second.ch / it->second.rate; }
static float loud(const Voice& v) { if (!v.world) return 9; float q = len(v.p - ear.p); return v.vol * v.gain * (1 - v.wall * .38f) * (q <= v.nearD ? 1 : clampf(1 - (q - v.nearD) / (v.farD - v.nearD), 0, 1) * (v.nearD / (v.nearD + (q - v.nearD) * .55f))); }
static void mix(Voice& v, float muffle, float masterVol) {
	float l = 1, r = 1, g = v.vol * v.gain * masterVol, wet = v.dry ? .03f : .05f + roofed * .2f + (1 - roofed) * walled * .22f, cut = 1;
	if (v.world) {
		V3 d = ear.ipoint(v.p); float q = len(d), a = q <= v.nearD ? 1 : clampf(1 - (q - v.nearD) / (v.farD - v.nearD), 0, 1) * (v.nearD / (v.nearD + (q - v.nearD) * .55f)); g *= a;
		float pan = q > .5f ? d.x / q * std::min(q / 6, 1.f) : 0, back = q > .5f && d.z > 0 ? .85f : 1; l = sqrtf(.5f * (1 - pan * .85f)) * 1.2f * back; r = sqrtf(.5f * (1 + pan * .85f)) * 1.2f * back;
		wet = clampf(wet + q / 260 + v.wall * .15f, 0, .6f); cut = clampf(1.05f - q / v.farD * 1.1f, .12f, 1) * (1 - v.wall * .52f); g *= (1 - v.wall * .38f) * v.rank * .78f * powf(clampf(loud(v) / loudest, .001f, 1), .7f);
	}
	if (v.clip->ch == 2) { float m[32] = {}, w[2] = { 0, 0 }; if (outCh > 1) { m[0] = g; m[3] = g; } else m[0] = m[1] = g * .5f; v.v->SetOutputMatrix(master, 2, outCh, m); if (verb) v.v->SetOutputMatrix(verb, 2, 1, w); return; }
	cut *= 1 - muffle * .85f; float m[16] = {}; m[0] = l * g; if (outCh > 1) m[1] = r * g; else m[0] = (l + r) * .5f * g;
	v.v->SetOutputMatrix(master, 1, outCh, m); if (verb) { float w = g * wet; v.v->SetOutputMatrix(verb, 1, 1, &w); }
	XAUDIO2_FILTER_PARAMETERS f = { LowPassFilter, std::min(cut * cut * 1.2f + .02f, 1.f), 1 }; v.v->SetFilterParameters(&f);
}
int audioPlay(const char* name, const V3* pos, float vol, float pitch, bool loop, float nearD, float farD) {
	auto it = clips.find(name); if (it == clips.end()) { logf("WARN", "audio", "sound '%s' does not exist", name); return 0; }
	Voice v; v.id = nextId++; v.clip = &it->second; v.vol = vol; v.pitch = pitch; v.loop = loop; v.nearD = nearD > 0 ? nearD : 12; v.farD = farD; v.dry = nearD <= 0; if (pos) { v.world = true; v.p = *pos; }
	if (loop) { v.gain = 0; v.rise = .18f; }
	if (!xa) return v.id;
	if (v.world && !loop) {
		float mine = loud(v); if (mine < .012f) return v.id;
		int same = 0; for (auto& o : voices) same += o.clip == v.clip && !o.loop;
		if (same >= 4 || voices.size() >= 140) {
			size_t low = voices.size(); float weak = mine;
			for (size_t i = 0; i < voices.size(); i++) if (!voices[i].loop && (same < 4 || voices[i].clip == v.clip)) { float q = loud(voices[i]); if (q < weak) { weak = q; low = i; } }
			if (low == voices.size()) return v.id;
			voices[low].v->DestroyVoice(); voices[low] = voices.back(); voices.pop_back();
		}
	}
	WORD ch = (WORD)v.clip->ch; WAVEFORMATEX w = { WAVE_FORMAT_PCM, ch, (DWORD)v.clip->rate, (DWORD)v.clip->rate * 2 * ch, (WORD)(2 * ch), 16, 0 }; XAUDIO2_SEND_DESCRIPTOR s[2] = { { 0, master }, { 0, verb } }; XAUDIO2_VOICE_SENDS sl = { verb ? 2u : 1u, s };
	if (FAILED(xa->CreateSourceVoice(&v.v, &w, XAUDIO2_VOICE_USEFILTER, 4, nullptr, &sl))) return v.id;
	XAUDIO2_BUFFER b = {}; b.Flags = XAUDIO2_END_OF_STREAM; b.AudioBytes = (UINT32)v.clip->pcm.size() * 2; b.pAudioData = (BYTE*)v.clip->pcm.data(); if (loop) b.LoopCount = XAUDIO2_LOOP_INFINITE;
	v.v->SubmitSourceBuffer(&b); v.v->SetFrequencyRatio(clampf(pitch, .1f, 4)); if (v.world && looks < 20) v.wall = v.wallTo = hidden(v.p);
	if (v.world && !loop) { float q = len(v.p - ear.p); if (q > 90) v.wait = std::min(q / 1250, 2.4f); }
	mix(v, 0, 1); if (v.wait <= 0) v.v->Start(); voices.push_back(v); return v.id;
}
void audioSet(int h, float vol, float pitch, const V3* pos) { for (auto& v : voices) if (v.id == h) { v.vol = vol; v.pitch = pitch; if (pos) v.p = *pos; } }
void audioStop(int h, float fade) { for (auto& v : voices) if (v.id == h) v.fade = std::max(fade, .01f); }
static void saveTape() {
	FILE* f = tape.empty() ? nullptr : fopen("logs/heard.wav", "wb"); if (!f) return; std::vector<short> q(tape.size()); for (size_t i = 0; i < q.size(); i++) q[i] = (short)(tape[i] * 32000);
	u32 n = (u32)q.size() * 2, h[11] = { 0x46464952, 36 + n, 0x45564157, 0x20746d66, 16, 0x20001, (u32)tapeRate, (u32)tapeRate * 4, 0x100004, 0x61746164, n }; fwrite(h, 1, 44, f); fwrite(q.data(), 1, n, f); fclose(f);
}
static void report(float dt) {
	static float t = 0; static int most = 0; most = std::max(most, (int)voices.size());
	if ((t += dt) > (muted ? 5 : 30)) { logf("INFO", "audio", "peak %.2f, turned down to %.2f, %d voices at most, street %.2f, room %.2f", peakIn.exchange(0), least.exchange(1), most, walled, roofed); t = 0; most = 0; if (taping) saveTape(); }
}
void audioFrame(const CF& cam, float dt, float muffle, float masterVol) {
	ear = cam; looks = 0; if (xa) { listen(dt); report(dt); }
	loudest = std::max(loudest * (1 - std::min(dt * 1.1f, .5f)), .08f); for (auto& v : voices) if (v.wait <= 0 && !v.dry) loudest = std::max(loudest, v.world ? loud(v) : v.vol * v.gain);
	static std::vector<std::pair<float, size_t>> order; order.clear(); for (size_t i = 0; i < voices.size(); i++) if (voices[i].world && voices[i].wait <= 0) order.push_back({ -loud(voices[i]), i });
	std::sort(order.begin(), order.end());
	for (size_t i = 0; i < order.size(); i++) { float want = i < 5 ? 1 : std::max(1.f / (1 + (i - 4) * .3f), .04f); Voice& v = voices[order[i].second]; v.rank += (want - v.rank) * std::min(dt * 14, 1.f); }
	for (size_t i = 0; i < voices.size();) {
		Voice& v = voices[i]; if (v.wait > 0) { v.wait -= dt; if (v.wait > 0) { i++; continue; } v.v->Start(); }
		if (v.world && v.loop) { v.look -= dt; if (v.look <= 0 && looks < 12) { v.look = .3f; v.wallTo = hidden(v.p); } v.wall += (v.wallTo - v.wall) * std::min(dt * 5, 1.f); }
		if (v.fade > 0) v.gain -= dt / v.fade; else if (v.rise > 0) { v.gain += dt / v.rise; if (v.gain >= 1) { v.gain = 1; v.rise = 0; } }
		if (v.loop && v.world && dt > 0) {
			float q = len(v.p - ear.p), speed = v.away < 0 ? 0 : (q - v.away) / dt; v.away = q;
			if (fabsf(speed) < 700) v.shift += (clampf(1100 / (1100 + speed), .72f, 1.4f) - v.shift) * std::min(dt * 9, 1.f);
		}
		float rate = clampf(v.pitch * v.shift, .1f, 4); if (fabsf(rate - v.rate) > .002f) { v.rate = rate; v.v->SetFrequencyRatio(rate); }
		XAUDIO2_VOICE_STATE s; v.v->GetState(&s, XAUDIO2_VOICE_NOSAMPLESPLAYED);
		if (v.fade > 0 && v.gain <= 0 || s.BuffersQueued == 0) { v.v->DestroyVoice(); voices[i] = voices.back(); voices.pop_back(); continue; }
		mix(v, muffle, masterVol); i++;
	}
}
void audioMute(bool keep) { muted = true; taping = keep; }
void audioClose() { for (auto& v : voices) v.v->DestroyVoice(); voices.clear(); if (xa) xa->Release(); xa = nullptr; saveTape(); }
