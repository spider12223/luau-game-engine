#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <winsock2.h>
#include <ws2tcpip.h>
#include <iphlpapi.h>
#include <mstcpip.h>
#include <bcrypt.h>
#include <winhttp.h>
#include <thread>
#include <mutex>
#include <atomic>
#include <deque>
#include <map>
#include <set>
#include "core.h"
#pragma comment(lib, "ws2_32.lib")
#pragma comment(lib, "iphlpapi.lib")
#pragma comment(lib, "bcrypt.lib")
#pragma comment(lib, "winhttp.lib")
typedef unsigned long long u64; typedef unsigned short u16;
#ifndef SIO_UDP_CONNRESET
#define SIO_UDP_CONNRESET _WSAIOW(IOC_VENDOR, 12)
#endif
static const u32 BIGGEST = 16u << 20; static const int BODY = 1130; static const wchar_t* BOARD = L"ntfy.sh";
struct Seg { u32 seq; std::string d; double at; int tries, passed; };
struct Link {
	int id; u64 tag; BCRYPT_KEY_HANDLE key; bool local, live, open, heardMe, over, lost, help; u8 got; std::vector<sockaddr_in6> spots; sockaddr_in6 at; double born, heard, spoke, probed;
	u64 n, top; std::string in, out; u32 next, base, want; std::deque<Seg> fly; std::map<u32, std::string> early; double rtt, var, room, slow, cut; bool owe;
};
static SOCKET sock = INVALID_SOCKET; static bool six = true; static std::deque<Link> links; static int nextLink = 1; static std::vector<Mail> inbox;
static BCRYPT_ALG_HANDLE aes, sha; static BCRYPT_KEY_HANDLE boardKey; static bool ready = false, localHost = false; static std::string topic; static u32 gBuild = 0;
static std::mutex mx; static std::vector<std::string> signals; static std::vector<sockaddr_in6> stuns, mine; static std::atomic<int> round_{0}; static bool boardOpen = false, boardLost = false; static int posts = 0;
enum { OFF, OPENING, OPEN, ASKING, KNOCKING, JOINED, FAILED }; static int state = OFF; static std::string why; static double since = 0, asked = 0, stunAt = 0; static u64 myTag = 0; static std::set<u64> used;
static const char* names[] = { "off", "opening", "open", "asking", "knocking", "joined", "failed" };

static void rnd(void* p, size_t n) { BCryptGenRandom(nullptr, (u8*)p, (ULONG)n, BCRYPT_USE_SYSTEM_PREFERRED_RNG); }
static bool begin() {
	if (ready) return true; WSADATA d; if (WSAStartup(MAKEWORD(2, 2), &d)) return false;
	if (BCryptOpenAlgorithmProvider(&aes, BCRYPT_AES_ALGORITHM, nullptr, 0) || BCryptSetProperty(aes, BCRYPT_CHAINING_MODE, (u8*)BCRYPT_CHAIN_MODE_GCM, sizeof BCRYPT_CHAIN_MODE_GCM, 0) || BCryptOpenAlgorithmProvider(&sha, BCRYPT_SHA256_ALGORITHM, nullptr, BCRYPT_ALG_HANDLE_HMAC_FLAG)) return false;
	return ready = true;
}
std::string netCode() { static const char* t = "23456789ABCDEFGHJKMNPQRSTUVWXYZ"; std::string c; while (c.size() < 8) { u8 b; rnd(&b, 1); if (b < 248) c += t[b % 31]; } return c; }
static BCRYPT_KEY_HANDLE makeKey(const u8* k) { BCRYPT_KEY_HANDLE h = nullptr; BCryptGenerateSymmetricKey(aes, &h, nullptr, 0, (u8*)k, 32, 0); return h; }
static u8 root[32];
static BCRYPT_KEY_HANDLE linkKey(u64 tag) { u8 k[32]; BCryptHash(sha, root, 32, (u8*)&tag, 8, k, 32); return makeKey(k); }
static void secret(const std::string& code) {
	u8 b[48]; static const std::string salt = gameInfo("salt", "one engine, many games"); BCryptDeriveKeyPBKDF2(sha, (u8*)code.data(), (ULONG)code.size(), (u8*)salt.c_str(), (ULONG)salt.size() + 1, 200000, b, sizeof b, 0);
	memcpy(root, b, 32); u8 k[32]; BCryptHash(sha, root, 32, (u8*)"board", 5, k, 32); boardKey = makeKey(k);
	topic = "bb"; char h[3]; for (int i = 32; i < 48; i++) { snprintf(h, 3, "%02x", b[i]); topic += h; }
}
static bool seal(BCRYPT_KEY_HANDLE key, const u8* nonce, const char* p, size_t n, std::string& out) {
	size_t a = out.size(); out.resize(a + n + 16); BCRYPT_AUTHENTICATED_CIPHER_MODE_INFO i; BCRYPT_INIT_AUTH_MODE_INFO(i); i.pbNonce = (u8*)nonce; i.cbNonce = 12; i.pbTag = (u8*)&out[a + n]; i.cbTag = 16; ULONG got = 0;
	return BCryptEncrypt(key, (u8*)p, (ULONG)n, &i, nullptr, 0, (u8*)&out[a], (ULONG)n, &got, 0) == 0;
}
static bool unseal(BCRYPT_KEY_HANDLE key, const u8* nonce, const char* p, size_t n, std::string& out) {
	if (n < 16) return false; n -= 16; out.resize(n); BCRYPT_AUTHENTICATED_CIPHER_MODE_INFO i; BCRYPT_INIT_AUTH_MODE_INFO(i); i.pbNonce = (u8*)nonce; i.cbNonce = 12; i.pbTag = (u8*)p + n; i.cbTag = 16; ULONG got = 0; u8 none;
	return BCryptDecrypt(key, (u8*)p, (ULONG)n, &i, nullptr, 0, n ? (u8*)&out[0] : &none, (ULONG)n, &got, 0) == 0;
}
static void nonceOf(u8* o, u32 way, u64 n) { memcpy(o, &way, 4); memcpy(o + 4, &n, 8); }

static sockaddr_in6 from4(u32 ip, u16 port) { sockaddr_in6 a = {}; a.sin6_family = AF_INET6; u8* b = a.sin6_addr.s6_addr; b[10] = b[11] = 255; memcpy(b + 12, &ip, 4); a.sin6_port = port; return a; }
static bool isFour(const sockaddr_in6& a) { return IN6_IS_ADDR_V4MAPPED(&a.sin6_addr); }
static bool same(const sockaddr_in6& a, const sockaddr_in6& b) { return a.sin6_port == b.sin6_port && !memcmp(&a.sin6_addr, &b.sin6_addr, 16); }
struct Late { double at; sockaddr_in6 to; std::string p; }; static std::vector<Late> late; static double lag = 0; static int loss = 0;
static int quiet = 0, dead = -1; void netRough(double l, int k, int q) { lag = l; loss = k; quiet = std::max(q, 0); dead = -1; if (q >= 0 || links.empty()) return; Link& c = links.front(); for (size_t i = 0; i < c.spots.size(); i++) if (same(c.spots[i], c.at)) dead = (int)i; logf("INFO", "net", "test: cut way %d of %d", dead + 1, (int)c.spots.size()); }
static void toss(const sockaddr_in6& a, const std::string& p, bool now_ = false) {
	if (loss && !now_ && rand() % 100 < loss) return; if (lag > 0 && !now_) { late.push_back({ now() + lag * (.8 + rand() % 41 * .01), a, p }); return; }
	if (six) { sendto(sock, p.data(), (int)p.size(), 0, (sockaddr*)&a, sizeof a); return; }
	if (!isFour(a)) return; sockaddr_in f = {}; f.sin_family = AF_INET; f.sin_port = a.sin6_port; memcpy(&f.sin_addr, a.sin6_addr.s6_addr + 12, 4); sendto(sock, p.data(), (int)p.size(), 0, (sockaddr*)&f, sizeof f);
}
static bool openSocket(int port) {
	if (sock != INVALID_SOCKET) closesocket(sock);
	six = port == 0; sock = socket(six ? AF_INET6 : AF_INET, SOCK_DGRAM, IPPROTO_UDP);
	if (six) { DWORD no = 0; if (sock == INVALID_SOCKET || setsockopt(sock, IPPROTO_IPV6, IPV6_V6ONLY, (char*)&no, sizeof no)) { if (sock != INVALID_SOCKET) closesocket(sock); six = false; sock = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP); } }
	if (sock == INVALID_SOCKET) return false;
	u_long on = 1; ioctlsocket(sock, FIONBIO, &on); int big = 4 << 20; setsockopt(sock, SOL_SOCKET, SO_RCVBUF, (char*)&big, sizeof big); setsockopt(sock, SOL_SOCKET, SO_SNDBUF, (char*)&big, sizeof big);
	BOOL off = FALSE; DWORD got; WSAIoctl(sock, SIO_UDP_CONNRESET, &off, sizeof off, nullptr, 0, &got, nullptr, nullptr);
	if (port > 0) { sockaddr_in a = {}; a.sin_family = AF_INET; a.sin_port = htons((u_short)port); a.sin_addr.s_addr = htonl(INADDR_LOOPBACK); BOOL alone = 1; setsockopt(sock, SOL_SOCKET, SO_EXCLUSIVEADDRUSE, (char*)&alone, sizeof alone); if (bind(sock, (sockaddr*)&a, sizeof a)) { closesocket(sock); sock = INVALID_SOCKET; return false; } }
	return true;
}
static u16 myPort() { sockaddr_in6 a = {}; int n = sizeof a; return getsockname(sock, (sockaddr*)&a, &n) ? 0 : a.sin6_port; }

static Link& fresh(u64 tag, int id, bool local) { links.push_back({}); Link& l = links.back(); l.id = id; l.tag = tag; l.key = linkKey(tag); l.local = local; l.born = l.heard = now(); l.rtt = .12; l.var = .04; l.room = 24; l.slow = 1e9; l.spoke = l.probed = l.cut = 0; l.got = 255; return l; }
static void pack(Link& l, const std::string& body, const sockaddr_in6* to = nullptr) {
	if (l.id) for (int i = 0; i < (int)l.spots.size(); i++) if ((i < quiet || i == dead) && same(l.spots[i], to ? *to : l.at)) return;
	std::string p; u64 n = ++l.n; p.append((char*)&l.tag, 8); p.append((char*)&n, 8); u8 o[12]; nonceOf(o, l.id ? 1 : 0, n);
	if (seal(l.key, o, body.data(), body.size(), p)) toss(to ? *to : l.at, p); if (!to) l.spoke = now();
}
static int route(Link& l, const sockaddr_in6& a) { for (size_t i = 0; i < l.spots.size(); i++) if (same(l.spots[i], a)) return (int)i; if (l.spots.size() < 24) { l.spots.push_back(a); return (int)l.spots.size() - 1; } return -1; }
static void probe(Link& l, int way) { std::string b(4, 0); b[1] = (char)((int)l.live | (int)l.lost << 1); b[2] = (char)way; b[3] = (char)l.got; pack(l, b, way < 0 ? nullptr : &l.spots[way]); }
static void ship(Link& l, const Seg* s) {
	std::string b(17, 0); b[0] = 1; memcpy(&b[1], &l.want, 4); u64 has = 0; for (auto& e : l.early) { u32 k = e.first - l.want - 1; if (k < 64) has |= 1ull << k; } memcpy(&b[5], &has, 8);
	u32 seq = s ? s->seq : 0xffffffffu; memcpy(&b[13], &seq, 4); if (s) b += s->d; pack(l, b); l.owe = false;
}
static void acked(Link& l, const Seg& s, double t) { if (s.tries == 1) { double r = t - s.at; l.var += (fabs(l.rtt - r) - l.var) * .25; l.rtt += (r - l.rtt) * .125; } l.room = std::min(l.room + (l.room < l.slow ? 1 : 1 / l.room), 900.); }
static void lose(Link& l, double t) { if (t - l.cut > l.rtt) { l.cut = t; l.slow = std::max(l.room * .6, 12.); l.room = l.slow; } }
static void read(Link& l, const std::string& b, double t) {
	if (b[0] == 2) { l.over = true; return; }
	if (b[0] == 0) { if (b.size() < 4) return; if ((u8)b[2] != 255) { l.got = (u8)b[2]; if (l.lost) l.help = true; } u8 w = (u8)b[3]; if (b[1] & 1 && w < l.spots.size()) { l.at = l.spots[w]; l.heardMe = true; } if (b[1] & 2) l.help = true; return; }
	if (b[0] != 1 || b.size() < 17) return;
	l.heardMe = true; u32 want, seq; u64 has; memcpy(&want, &b[1], 4); memcpy(&has, &b[5], 8); memcpy(&seq, &b[13], 4);
	if (want - l.base <= l.next - l.base) { l.base = want; while (!l.fly.empty() && (int)(l.fly.front().seq - want) < 0) { acked(l, l.fly.front(), t); l.fly.pop_front(); } }
	if (has) for (size_t i = 0; i < l.fly.size();) { u32 k = l.fly[i].seq - want - 1; if (k < 64 && (has >> k & 1)) { acked(l, l.fly[i], t); l.fly.erase(l.fly.begin() + i); for (size_t j = 0; j < i; j++) l.fly[j].passed++; } else i++; }
	if (seq == 0xffffffffu) return;
	l.owe = true; u32 ahead = seq - l.want; if (ahead > 4000) return;
	if (ahead) { l.early.emplace(seq, b.substr(17)); return; }
	l.in.append(b, 17); l.want++; for (auto e = l.early.find(l.want); e != l.early.end(); e = l.early.find(l.want)) { l.in += e->second; l.early.erase(e); l.want++; }
}

static std::string b64(const std::string& s) { DWORD n = 0; static const char* t = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/"; std::string o; u32 v = 0; int k = 0; for (u8 c : s) { v = v << 8 | c; k += 8; while (k >= 6) { k -= 6; o += t[v >> k & 63]; } } if (k) o += t[v << (6 - k) & 63]; (void)n; return o; }
static std::string un64(const char* s, size_t n) { std::string o; u32 v = 0; int k = 0; for (size_t i = 0; i < n; i++) { char c = s[i]; int d = c >= 'A' && c <= 'Z' ? c - 'A' : c >= 'a' && c <= 'z' ? c - 71 : c >= '0' && c <= '9' ? c + 4 : c == '+' ? 62 : c == '/' ? 63 : -1; if (d < 0) break; v = v << 6 | d; k += 6; if (k >= 8) { k -= 8; o += (char)(v >> k & 255); } } return o; }
static HINTERNET web() { static HINTERNET w = nullptr; static const std::string id = gameInfo("id", "Game"); static const std::wstring agent(id.begin(), id.end()); static std::once_flag once; std::call_once(once, [] { w = WinHttpOpen(agent.c_str(), WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, nullptr, nullptr, 0); WinHttpSetTimeouts(w, 8000, 8000, 8000, 100000); }); return w; }
static void postTo(std::string where, std::string body) {
	std::thread([where, body] {
		bool ok = false; HINTERNET c = WinHttpConnect(web(), BOARD, INTERNET_DEFAULT_HTTPS_PORT, 0); std::wstring path = L"/" + std::wstring(where.begin(), where.end());
		if (HINTERNET r = c ? WinHttpOpenRequest(c, L"POST", path.c_str(), nullptr, nullptr, nullptr, WINHTTP_FLAG_SECURE) : nullptr) {
			DWORD code = 0, n = sizeof code; if (WinHttpSendRequest(r, L"Cache: no\r\nFirebase: no\r\n", -1, (void*)body.data(), (DWORD)body.size(), (DWORD)body.size(), 0) && WinHttpReceiveResponse(r, nullptr)) { WinHttpQueryHeaders(r, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, nullptr, &code, &n, nullptr); ok = code == 200; }
			if (!ok) logf("WARN", "net", "the meeting server refused a message (%d, %d)", (int)code, (int)GetLastError()); WinHttpCloseHandle(r);
		}
		if (c) WinHttpCloseHandle(c); std::lock_guard<std::mutex> g(mx); posts += ok;
	}).detach();
}
static void listenAt(std::string where, int mark) {
	std::thread([where, mark] {
		int wait = 1;
		while (round_ == mark) {
			HINTERNET c = WinHttpConnect(web(), BOARD, INTERNET_DEFAULT_HTTPS_PORT, 0); std::wstring path = L"/" + std::wstring(where.begin(), where.end()) + L"/json";
			HINTERNET r = c ? WinHttpOpenRequest(c, L"GET", path.c_str(), nullptr, nullptr, nullptr, WINHTTP_FLAG_SECURE) : nullptr; std::string line;
			if (r && WinHttpSendRequest(r, nullptr, 0, nullptr, 0, 0, 0) && WinHttpReceiveResponse(r, nullptr)) for (;;) {
				char b[4096]; DWORD n = 0; if (!WinHttpQueryDataAvailable(r, &n) || !n || !WinHttpReadData(r, b, std::min<DWORD>(n, sizeof b), &n) || !n || round_ != mark) break; line.append(b, n);
				for (size_t e; (e = line.find('\n')) != std::string::npos; line.erase(0, e + 1)) {
					std::string s = line.substr(0, e); std::lock_guard<std::mutex> g(mx); if (s.find("\"event\":\"open\"") != std::string::npos) { boardOpen = true; boardLost = false; wait = 1; }
					size_t m = s.find("\"message\":\""); if (m != std::string::npos && s.size() < 5000) { m += 11; size_t z = s.find('"', m); if (z != std::string::npos && signals.size() < 64) signals.push_back(un64(s.data() + m, z - m)); }
				}
				if (line.size() > 65536) break;
			}
			if (r) WinHttpCloseHandle(r); if (c) WinHttpCloseHandle(c); if (round_ != mark) return;
			{ std::lock_guard<std::mutex> g(mx); boardOpen = false; boardLost = true; } logf("WARN", "net", "the meeting server is not answering, trying again in %d s", wait);
			for (int i = 0; i < wait * 10 && round_ == mark; i++) Sleep(100); wait = std::min(wait * 2, 30);
		}
	}).detach();
}
static void findMe(int mark) {
	std::thread([mark] {
		std::vector<sockaddr_in6> a, s; ULONG n = 32768; std::string b(n, 0); IP_ADAPTER_ADDRESSES* p = (IP_ADAPTER_ADDRESSES*)&b[0];
		ULONG e = GetAdaptersAddresses(AF_UNSPEC, GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST | GAA_FLAG_SKIP_DNS_SERVER, nullptr, p, &n); if (e == ERROR_BUFFER_OVERFLOW) { b.resize(n); p = (IP_ADAPTER_ADDRESSES*)&b[0]; e = GetAdaptersAddresses(AF_UNSPEC, GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST | GAA_FLAG_SKIP_DNS_SERVER, nullptr, p, &n); }
		if (!e) for (; p; p = p->Next) if (p->OperStatus == IfOperStatusUp && p->IfType != IF_TYPE_SOFTWARE_LOOPBACK) for (auto* u = p->FirstUnicastAddress; u && a.size() < 10; u = u->Next) {
			if (u->Address.lpSockaddr->sa_family == AF_INET) { u32 ip = ((sockaddr_in*)u->Address.lpSockaddr)->sin_addr.s_addr; if ((ip & 0xffff) != 0xfea9) a.push_back(from4(ip, 0)); }
			else if (u->Address.lpSockaddr->sa_family == AF_INET6 && u->DadState == IpDadStatePreferred) { sockaddr_in6 q = *(sockaddr_in6*)u->Address.lpSockaddr; if ((q.sin6_addr.s6_addr[0] & 0xe0) == 0x20) { q.sin6_port = 0; q.sin6_scope_id = 0; a.push_back(q); } }
		}
		for (auto h : { "stun.l.google.com:19302", "stun.cloudflare.com:3478" }) { std::string w = h; size_t k = w.find(':'); addrinfo q = {}, *r = nullptr; q.ai_family = AF_INET; q.ai_socktype = SOCK_DGRAM; if (!getaddrinfo(w.substr(0, k).c_str(), w.c_str() + k + 1, &q, &r) && r) { auto* f = (sockaddr_in*)r->ai_addr; s.push_back(from4(f->sin_addr.s_addr, f->sin_port)); freeaddrinfo(r); } }
		if (round_ != mark) return; std::lock_guard<std::mutex> g(mx); mine = a; stuns = s; stunAt = 0;
	}).detach();
}
static double patience = 26; static std::vector<sockaddr_in6> outside; static int stunTries = 0;
static const u8 COOKIE[4] = { 0x21, 0x12, 0xa4, 0x42 };
static void askStun() { std::string p(20, 0); p[1] = 1; memcpy(&p[4], COOKIE, 4); memcpy(&p[8], &myTag, 8); for (auto& s : stuns) toss(s, p); }
static void stunSaid(const char* p, int n) {
	if (p[0] != 1 || p[1] != 1 || memcmp(p + 8, &myTag, 8)) return;
	for (int i = 20; i + 4 <= n;) { int k = (u8)p[i] << 8 | (u8)p[i + 1], z = (u8)p[i + 2] << 8 | (u8)p[i + 3]; if (i + 4 + z > n) return;
		if (k == 0x20 && z >= 8 && p[i + 5] == 1) { u8 q[4]; for (int j = 0; j < 4; j++) q[j] = (u8)p[i + 8 + j] ^ COOKIE[j]; u16 port; u8 o[2] = { (u8)((u8)p[i + 6] ^ COOKIE[0]), (u8)((u8)p[i + 7] ^ COOKIE[1]) }; memcpy(&port, o, 2); u32 ip; memcpy(&ip, q, 4); sockaddr_in6 a = from4(ip, port);
			for (auto& s : outside) if (same(s, a)) return; outside.push_back(a); if (outside.size() == 2) logf("WARN", "net", "this router gives every connection a different door, so some friends may not get through"); else logf("INFO", "net", "found the way in from outside"); }
		i += 4 + ((z + 3) & ~3); }
}
static std::string signal(u8 kind, u64 tag, u8 answer = 0) {
	std::string b; b += (char)kind; b += (char)answer; b.append((char*)&gBuild, 4); b.append((char*)&tag, 8); std::vector<sockaddr_in6> a = outside; { std::lock_guard<std::mutex> g(mx); for (auto q : mine) { q.sin6_port = myPort(); a.push_back(q); } }
	b += (char)std::min<size_t>(a.size(), 12); for (size_t i = 0; i < a.size() && i < 12; i++) { b.append((char*)&a[i].sin6_addr, 16); b.append((char*)&a[i].sin6_port, 2); }
	std::string o(12, 0); rnd(&o[0], 12); u8 n[12]; memcpy(n, o.data(), 12); seal(boardKey, n, b.data(), b.size(), o); return b64(o);
}
static void fail(const char* t) { state = FAILED; why = t; round_++; logf("WARN", "net", "could not join: %s", t); }
static void heardSignal(const std::string& s, double t) {
	std::string b; if (s.size() < 28 || !unseal(boardKey, (const u8*)s.data(), s.data() + 12, s.size() - 12, b) || b.size() < 15) return;
	u32 build; u64 tag; memcpy(&build, &b[2], 4); memcpy(&tag, &b[6], 8); std::vector<sockaddr_in6> a; int n = (u8)b[14]; if (b.size() < 15 + n * 18) return;
	for (int i = 0; i < n; i++) { sockaddr_in6 q = {}; q.sin6_family = AF_INET6; memcpy(&q.sin6_addr, &b[15 + i * 18], 16); memcpy(&q.sin6_port, &b[31 + i * 18], 2); a.push_back(q); }
	if (state == OPEN && b[0] == 1) {
		int full = 0; for (Link& l : links) { full++; if (l.tag == tag) { postTo(topic + "b", signal(2, tag)); return; } } if (used.count(tag)) return;
		if (build != gBuild) { postTo(topic + "b", signal(2, tag, 1)); logf("WARN", "net", "a friend with another version (%u) asked to join", build); return; }
		if (full >= 49) { postTo(topic + "b", signal(2, tag, 2)); return; }
		used.insert(tag); Link& l = fresh(tag, nextLink++, false); l.spots = a; postTo(topic + "b", signal(2, tag)); logf("INFO", "net", "a friend is asking to join, link %d, %d ways to try", l.id, n);
	} else if (state == ASKING && b[0] == 2 && tag == myTag) {
		if (b[1] == 1) { fail(build > gBuild ? "Your friend has a newer version. Close the game and start it again to get it" : "Your friend has an older version. They need to close the game and start it again"); return; }
		if (b[1] == 2) { fail("That game is full"); return; }
		Link& l = fresh(tag, 0, false); l.spots = a; state = KNOCKING; since = t; logf("INFO", "net", "the host answered, %d ways to try", n);
	}
}
static bool start(const std::string& code, u32 build, int first) {
	bool keep = first == OPENING && !links.empty() && sock != INVALID_SOCKET;
	if (!begin() || !keep && !openSocket(0)) { state = FAILED; why = "This PC has no network"; return false; }
	round_++; gBuild = build; secret(code); rnd(&myTag, 8); outside.clear(); stunTries = 0; if (!keep) used.clear(); state = first; since = now(); asked = 0; stunAt = 0; { std::lock_guard<std::mutex> g(mx); boardOpen = boardLost = false; signals.clear(); mine.clear(); stuns.clear(); posts = 0; }
	askStun(); findMe(round_); listenAt(first == OPENING ? topic : topic + "b", round_); return true;
}
bool netHost(const std::string& code, u32 build) { return start(code, build, OPENING); }
bool netMeet(const std::string& code, u32 build, double wait) { patience = wait; return start(code, build, ASKING); }
void netShut() { if (state == OPEN || state == OPENING) { state = OFF; round_++; } }
const char* netState(std::string& w) { w = why; return names[state]; }
bool netServe(int port) { if (!begin() || !openSocket(port)) return false; secret("local"); localHost = true; return true; }
bool netJoin(int port) {
	if (!begin() || !openSocket(-1)) return false; secret("local"); rnd(&myTag, 8); Link& l = fresh(myTag, 0, true); l.spots.push_back(from4(htonl(INADDR_LOOPBACK), htons((u_short)port)));
	for (double t = now(); now() - t < 2 && !l.open; Sleep(5)) netPump(); if (!l.open) { links.clear(); return false; } return true;
}
void netPost(int id, const char* p, size_t n) {
	if (n > BIGGEST) return; u32 k = (u32)n;
	for (Link& l : links) if (l.id == id && l.open) { l.out.append((char*)&k, 4); l.out.append(p, n); return; }
}
static void take(double t) {
	static char b[65536];
	for (int i = 0; i < 20000; i++) {
		sockaddr_in6 a = {}; int an = sizeof a, n = recvfrom(sock, b, sizeof b, 0, (sockaddr*)&a, &an); if (n < 0) { if (WSAGetLastError() == WSAEWOULDBLOCK) return; if (WSAGetLastError() == WSAECONNRESET || WSAGetLastError() == WSAEMSGSIZE) continue; return; }
		if (a.sin6_family == AF_INET) { sockaddr_in f; memcpy(&f, &a, sizeof f); a = from4(f.sin_addr.s_addr, f.sin_port); }
		if (n >= 20 && !memcmp(b + 4, COOKIE, 4)) { stunSaid(b, n); continue; } if (n < 33) continue;
		u64 tag, k; memcpy(&tag, b, 8); memcpy(&k, b + 8, 8); Link* l = nullptr; for (Link& q : links) if (q.tag == tag) l = &q;
		bool made = false; if (!l) { if (!localHost || links.size() > 60 || used.count(tag)) continue; l = &fresh(tag, nextLink, true); made = true; }
		u8 o[12]; nonceOf(o, l->id ? 0 : 1, k); std::string s; if (!unseal(l->key, o, b + 16, n - 16, s) || s.empty()) { if (made) { BCryptDestroyKey(l->key); links.pop_back(); } continue; }
		if (made) { nextLink++; used.insert(tag); }
		size_t known = l->spots.size(); route(*l, a); if (!l->at.sin6_port) l->at = a; else if (k > l->top && l->open && l->spots.size() > known) { l->at = a; l->help = true; }
		l->top = std::max(l->top, k); l->live = true; read(*l, s, t); l->heard = t; l->lost = false;
	}
}
void netPump() {
	if (sock == INVALID_SOCKET) return; double t = now(); take(t);
	for (size_t i = 0; i < late.size();) if (late[i].at < t) { toss(late[i].to, late[i].p, true); late[i] = late.back(); late.pop_back(); } else i++;
	std::vector<std::string> news; bool open, lost; int sent; { std::lock_guard<std::mutex> g(mx); news.swap(signals); open = boardOpen; lost = boardLost; sent = posts; }
	if (state == OPENING || state == OPEN || state == ASKING || state == KNOCKING) {
		if (t > stunAt && (outside.empty() ? stunTries < 12 : true)) { std::lock_guard<std::mutex> g(mx); if (!stuns.empty()) { askStun(); stunTries++; stunAt = t + (outside.empty() ? .5 : 15); } }
		bool found = !outside.empty() || t - since > 5;
		if (state == OPENING) { if (open && found) { state = OPEN; logf("INFO", "net", "friends can join now"); } else if (t - since > 20) { state = FAILED; why = "The meeting server is not answering. Check your internet"; round_++; } }
		if (state == ASKING) {
			if (open && found && t > asked) { asked = t + 4; postTo(topic, signal(1, myTag)); }
			if (t - since > patience) fail(!sent ? "The meeting server is not answering. Check your internet" : "Nobody is hosting with that code. Check it with your friend");
		}
	}
	for (auto& s : news) heardSignal(s, t);
	if (state == KNOCKING && t - since > 20) { links.clear(); fail("Your routers will not let you connect to each other. Try a phone hotspot, or both join a free VPN like Radmin and try again"); }
	for (size_t i = 0; i < links.size();) {
		Link& l = links[i];
		if (!l.open) {
			if (t - l.probed > .12) { l.probed = t; for (size_t w = 0; w < l.spots.size(); w++) probe(l, (int)w); }
			if (l.live && l.heardMe) { l.open = true; l.heard = t; for (size_t w = 0; w < l.spots.size(); w++) probe(l, (int)w); logf("INFO", "net", "link %d is connected", l.id); if (l.id) inbox.push_back({ l.id, 1, {} }); else if (state == KNOCKING) { state = JOINED; round_++; } }
			else if (!l.over && t - l.born < 24) { i++; continue; }
		}
		if (l.over || t - l.heard > (l.open ? 15 : 24)) { if (l.open) { inbox.push_back({ l.id, 2, {} }); logf("INFO", "net", "link %d is gone, %s", l.id, l.over ? "they left" : "no answer for 15 s"); } else logf("WARN", "net", "link %d never got through", l.id); BCryptDestroyKey(l.key); links.erase(links.begin() + i); continue; }
		if (l.open) {
			if (t - l.heard > 3 && !l.lost) { l.lost = true; l.got = 255; logf("INFO", "net", "link %d went quiet, trying the other ways", l.id); }
			if ((l.lost || l.help) && t - l.probed > .5) { l.probed = t; l.help = false; for (size_t w = 0; w < l.spots.size(); w++) probe(l, (int)w); }
			size_t at = 0; u32 k; while (l.in.size() - at >= 4) { memcpy(&k, l.in.data() + at, 4); if (k > BIGGEST) { l.over = true; break; } if (l.in.size() - at - 4 < k) break; inbox.push_back({ l.id, 0, l.in.substr(at + 4, k) }); at += 4 + k; } l.in.erase(0, at);
			double rto = std::clamp(l.rtt + 4 * l.var, .08, 1.5);
			for (Seg& s : l.fly) if (s.passed >= 3 && t - s.at > l.rtt || t - s.at > rto * std::min(s.tries, 4)) { lose(l, t); s.at = t; s.tries++; s.passed = 0; ship(l, &s); }
			size_t from = 0; while (from < l.out.size() && l.fly.size() < l.room) { size_t n = std::min<size_t>(BODY, l.out.size() - from); l.fly.push_back({ l.next++, l.out.substr(from, n), t, 1, 0 }); from += n; ship(l, &l.fly.back()); } l.out.erase(0, from);
			if (l.owe) ship(l, nullptr); else if (t - l.spoke > 1) probe(l, -1);
			if (l.out.size() > 48u << 20) l.over = true;
		}
		i++;
	}
}
void netMail(std::vector<Mail>& got) { netPump(); got.swap(inbox); inbox.clear(); }
void netClose() { for (Link& l : links) if (l.open) { std::string b(1, 2); for (int i = 0; i < 3; i++) pack(l, b); } }
int netTell(int id, double& ping, size_t& waiting, double& silent) { for (Link& l : links) if (l.id == id && l.open) { ping = l.rtt; waiting = l.out.size(); silent = now() - l.heard; return 1; } return 0; }
