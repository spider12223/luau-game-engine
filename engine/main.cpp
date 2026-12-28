#include "core.h"
#include <windowsx.h>
#include <dbghelp.h>
#include <psapi.h>
#include <mmsystem.h>
#pragma comment(lib, "dbghelp.lib")
#pragma comment(lib, "psapi.lib")
void audioDevice();
Input gIn; bool gQuit = false;
static HWND win; static bool wantFull = false; static WINDOWPLACEMENT place = { sizeof place };

static void fullscreen(bool on) {
	DWORD st = GetWindowLongA(win, GWL_STYLE);
	if (on) { MONITORINFO mi = { sizeof mi }; GetWindowPlacement(win, &place); GetMonitorInfoA(MonitorFromWindow(win, MONITOR_DEFAULTTOPRIMARY), &mi); SetWindowLongA(win, GWL_STYLE, st & ~WS_OVERLAPPEDWINDOW); SetWindowPos(win, HWND_TOP, mi.rcMonitor.left, mi.rcMonitor.top, mi.rcMonitor.right - mi.rcMonitor.left, mi.rcMonitor.bottom - mi.rcMonitor.top, SWP_NOOWNERZORDER | SWP_FRAMECHANGED); }
	else { SetWindowLongA(win, GWL_STYLE, st | WS_OVERLAPPEDWINDOW); SetWindowPlacement(win, &place); SetWindowPos(win, nullptr, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOOWNERZORDER | SWP_FRAMECHANGED); }
	wantFull = on;
}
static void key(int k, bool d) { if (k < 0 || k > 255) return; if (d && !gIn.down[k]) gIn.pressed[k] = true; if (!d && gIn.down[k]) gIn.released[k] = true; gIn.down[k] = d; }
static LRESULT CALLBACK proc(HWND h, UINT m, WPARAM w, LPARAM l) {
	switch (m) {
	case WM_CLOSE: gQuit = true; return 0;
	case WM_SIZE: if (w != SIZE_MINIMIZED && LOWORD(l) && gfx.w) gfx.resize(LOWORD(l), HIWORD(l)); return 0;
	case WM_KEYDOWN: case WM_SYSKEYDOWN: if (w == VK_F8) { if (!(l & (1 << 30))) tapeSave("player"); return 0; } if (w == VK_F11 || (w == VK_RETURN && (l & (1 << 29)))) { if (!(l & (1 << 30))) fullscreen(!wantFull); return 0; } key((int)w, true); if (w == VK_F4 && (l & (1 << 29))) gQuit = true; return 0;
	case WM_KEYUP: case WM_SYSKEYUP: key((int)w, false); return 0;
	case WM_CHAR: if (w >= 32 && w < 127) gIn.typed += (char)w; return 0;
	case WM_LBUTTONDOWN: key(1, true); SetCapture(h); return 0; case WM_LBUTTONUP: key(1, false); ReleaseCapture(); return 0;
	case WM_RBUTTONDOWN: key(2, true); return 0; case WM_RBUTTONUP: key(2, false); return 0;
	case WM_MBUTTONDOWN: key(4, true); return 0; case WM_MBUTTONUP: key(4, false); return 0;
	case WM_MOUSEWHEEL: gIn.wheel += GET_WHEEL_DELTA_WPARAM(w) / 120.f; return 0;
	case WM_MOUSEMOVE: gIn.mx = (float)GET_X_LPARAM(l); gIn.my = (float)GET_Y_LPARAM(l); return 0;
	case WM_INPUT: { RAWINPUT r; UINT n = sizeof r; if (GetRawInputData((HRAWINPUT)l, RID_INPUT, &r, &n, sizeof(RAWINPUTHEADER)) != (UINT)-1 && r.header.dwType == RIM_TYPEMOUSE && !(r.data.mouse.usFlags & MOUSE_MOVE_ABSOLUTE)) { gIn.dx += r.data.mouse.lLastX; gIn.dy += r.data.mouse.lLastY; } break; }
	case WM_KILLFOCUS: gIn.focused = false; for (int i = 0; i < 256; i++) key(i, false); return 0;
	case WM_SETFOCUS: gIn.focused = true; return 0;
	}
	return DefWindowProcA(h, m, w, l);
}
static LONG WINAPI crash(EXCEPTION_POINTERS* e) {
	logf("ERROR", "crash", "exception 0x%08x at %p", (unsigned)e->ExceptionRecord->ExceptionCode, e->ExceptionRecord->ExceptionAddress);
	HANDLE p = GetCurrentProcess(); SymInitialize(p, nullptr, TRUE); CONTEXT c = *e->ContextRecord; STACKFRAME64 f = {}; f.AddrPC.Offset = c.Rip; f.AddrFrame.Offset = c.Rbp; f.AddrStack.Offset = c.Rsp; f.AddrPC.Mode = f.AddrFrame.Mode = f.AddrStack.Mode = AddrModeFlat;
	for (int i = 0; i < 24 && StackWalk64(IMAGE_FILE_MACHINE_AMD64, p, GetCurrentThread(), &f, &c, nullptr, SymFunctionTableAccess64, SymGetModuleBase64, nullptr); i++) {
		char b[sizeof(SYMBOL_INFO) + 256]; SYMBOL_INFO* s = (SYMBOL_INFO*)b; s->SizeOfStruct = sizeof(SYMBOL_INFO); s->MaxNameLen = 255; DWORD64 o = 0; IMAGEHLP_LINE64 ln = { sizeof ln }; DWORD lo = 0;
		bool n = SymFromAddr(p, f.AddrPC.Offset, &o, s), g = SymGetLineFromAddr64(p, f.AddrPC.Offset, &lo, &ln); logf("ERROR", "crash", "  %s %s:%d", n ? s->Name : "?", g ? ln.FileName : "", g ? (int)ln.LineNumber : 0);
	}
	logCrash(); tapeCrash(); logClose(); return EXCEPTION_EXECUTE_HANDLER;
}
int main(int argc, char** argv) {
	SetUnhandledExceptionFilter(crash); SetProcessDPIAware(); timeBeginPeriod(1);
	wchar_t home[1024]; GetModuleFileNameW(nullptr, home, 1024); if (wchar_t* cut = wcsrchr(home, L'\\')) { *cut = 0; SetCurrentDirectoryW(home); }
	if (argc == 1 && !gameInfo("update", "").empty()) { STARTUPINFOW si = { sizeof si }; PROCESS_INFORMATION pi; AllowSetForegroundWindow(ASFW_ANY); if (CreateProcessW(L"Update.exe", nullptr, nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi)) { CloseHandle(pi.hThread); CloseHandle(pi.hProcess); return 0; } }
	std::vector<std::string> args; bool hidden = false, aside = false; int W = 1600, H = 900, frames = 0; double fixed = 0;
	for (int i = 1; i < argc; i++) { std::string a = argv[i]; args.push_back(a); if (a == "--aside") aside = true; else if (a == "--hidden") { hidden = true; fixed = 1 / 60.; } else if (!strncmp(argv[i], "--size=", 7)) sscanf(argv[i] + 7, "%dx%d", &W, &H); else if (!strncmp(argv[i], "--frames=", 9)) frames = atoi(argv[i] + 9); else if (!strncmp(argv[i], "--dt=", 5)) fixed = atof(argv[i] + 5); }
	for (auto& a : args) if (a == "--real=1") fixed = 0;
	logOpen("logs", hidden); std::string said; for (auto& a : args) said += " " + a; logf("INFO", "main", "start %s%s", hidden ? "hidden test run" : "window", said.c_str());
	if (!hidden) {
		WNDCLASSEXA wc = { sizeof wc }; wc.lpfnWndProc = proc; wc.hInstance = GetModuleHandleA(nullptr); wc.lpszClassName = "EngineWindow"; wc.hCursor = LoadCursorA(nullptr, IDC_ARROW); wc.hIcon = LoadIconA(wc.hInstance, MAKEINTRESOURCEA(1)); wc.hbrBackground = (HBRUSH)GetStockObject(BLACK_BRUSH); RegisterClassExA(&wc);
		RECT r = { 0, 0, W, H }; AdjustWindowRect(&r, WS_OVERLAPPEDWINDOW, FALSE); gfx.w = 0;
		win = CreateWindowExA(0, "EngineWindow", gameInfo("title", "Game").c_str(), WS_OVERLAPPEDWINDOW, std::max(0, (GetSystemMetrics(SM_CXSCREEN) - (int)(r.right - r.left)) / 2), std::max(0, (GetSystemMetrics(SM_CYSCREEN) - (int)(r.bottom - r.top)) / 2), r.right - r.left, r.bottom - r.top, nullptr, nullptr, wc.hInstance, nullptr);
		RAWINPUTDEVICE rd = { 1, 2, 0, win }; RegisterRawInputDevices(&rd, 1, sizeof rd);
	}
	if (!gfx.init(win, W, H)) { logf("ERROR", "main", "graphics could not start"); logClose(); if (win) MessageBoxA(win, "The graphics could not start. Update your graphics driver and try again.", gameInfo("title", "Game").c_str(), MB_ICONWARNING); return 2; }
	audioInit("assets/sfx"); bool tape = std::find(args.begin(), args.end(), "--sound=2") != args.end(), heard = tape || std::find(args.begin(), args.end(), "--sound=1") != args.end(); if (aside || hidden) audioMute(tape); if (!hidden || heard) audioDevice();
	if (aside) { SetWindowPos(win, HWND_BOTTOM, -6000, 0, 0, 0, SWP_NOSIZE | SWP_NOACTIVATE); ShowWindow(win, SW_SHOWNOACTIVATE); }
	else if (win) { ShowWindow(win, SW_SHOW); SetForegroundWindow(win); if (std::find(args.begin(), args.end(), "--windowed") == args.end()) fullscreen(true); }
	gfx.vsync = std::find(args.begin(), args.end(), "--uncapped") == args.end();
	if (!scriptInit("game", args)) { logf("ERROR", "main", "the game script could not start"); logClose(); return 3; }
	std::string remote; bool live = false; for (auto& a : args) { if (!a.compare(0, 9, "--remote=")) remote = a.substr(9); if (a == "--live=1") live = true; }
	if (!remote.empty()) { scriptRemote(); remoteOpen(remote, live); }
	if (hidden ? std::find(args.begin(), args.end(), "--tape=1") != args.end() : std::find(args.begin(), args.end(), "--tape=0") == args.end()) tapeStart();
	double last = now(), rep = last, worst = 0, sumT = 0, sumS = 0; int n = 0, total = 0; std::vector<float> times; bool cursor = true;
	double broke = 0; bool told = false;
	while (!gQuit) {
		MSG m; while (PeekMessageA(&m, nullptr, 0, 0, PM_REMOVE)) { TranslateMessage(&m); DispatchMessageA(&m); }
		if (!remote.empty() && !remoteTurn()) { Sleep(1); last = now(); continue; }
		double t = now(), real = t - last, dt = fixed > 0 ? fixed : std::min(real, .1); last = t;
		if (win) { bool lock = gIn.locked && gIn.focused; if (lock) { RECT r; GetClientRect(win, &r); POINT c = { r.right / 2, r.bottom / 2 }; ClientToScreen(win, &c); SetCursorPos(c.x, c.y); } if (lock == cursor) { cursor = !lock; ShowCursor(cursor); } if (!gIn.focused) gIn.dx = gIn.dy = 0; }
		netPump(); double s0 = now(); if (!scriptFrame(dt)) break; netPump(); double s1 = now();
		static double clock = 0; clock += dt; int shown = gfx.shown; tapeFrame(dt, real); tapeOverlay(); gfx.frame(clock); if (gErrors && !broke) broke = now(); if (broke && !told && now() - broke > 2) { told = true; tapeSave("error"); }
		static bool lost = false; if (gfx.shown == shown && !lost) { lost = true; logf("ERROR", "gfx", "a frame was drawn but never shown on the screen"); }
		if (total > 600 && now() - t > (win ? .025 : .06)) logf("WARN", "slow", "frame took %.0f ms: script %.0f, drawing %.0f", (now() - t) * 1000, (s1 - s0) * 1000, (now() - s1) * 1000);
		memset(gIn.pressed, 0, 256); memset(gIn.released, 0, 256); gIn.dx = gIn.dy = gIn.wheel = 0; gIn.typed.clear();
		n++; total++; worst = std::max(worst, real); sumT += real; sumS += s1 - s0; times.push_back((float)(real * 1000));
		if (t - rep > 5) {
			std::sort(times.begin(), times.end()); PROCESS_MEMORY_COUNTERS mc; GetProcessMemoryInfo(GetCurrentProcess(), &mc, sizeof mc); double g = 0; char b[300] = ""; for (int i = 0; i < 11; i++) { g += gfx.gpuMs[i]; snprintf(b + strlen(b), sizeof b - strlen(b), "%s %.2f ", gPassNames[i], gfx.gpuMs[i]); }
			logf("INFO", "perf", "%.0f fps, median %.1f ms, slowest 1%% %.1f ms, worst %.1f ms | script %.2f ms | gpu %.2f ms | %d draws %.2fM tris %d things %dk grass %d particles | ram %zu MB, script %zu MB", n / sumT, times[times.size() / 2], times[times.size() * 99 / 100], worst * 1000, sumS / n * 1000, g, gfx.draws, gfx.tris / 1e6, gfx.drawn, gfx.blades / 1000, (int)gfx.parts.size(), mc.WorkingSetSize >> 20, scriptMemory() >> 20);
			logf("INFO", "perf", "gpu ms: %s", b); rep = t; n = 0; worst = sumT = sumS = 0; times.clear();
		}
		if (frames && total >= frames) break;
		if (hidden && gErrors > 40) { logf("ERROR", "main", "stopping early: too many errors"); break; }
	}
	if (broke && !told) { Sleep(50); tapeSave("error", true); }
	remoteClose(); tapeStop(); netClose(); scriptClose(); audioClose(); logf("INFO", "main", "end after %d frames, %d errors, %d warnings", total, gErrors, gWarnings); logClose();
	return gErrors ? 1 : 0;
}
