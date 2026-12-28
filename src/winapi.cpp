#include "winapi.h"

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <dwmapi.h>
#include <shellapi.h>
#include <winver.h>
#include <tlhelp32.h>
#include <algorithm>
#include <shobjidl.h>
#include <physicalmonitorenumerationapi.h>
#include <highlevelmonitorconfigurationapi.h>
#include <shlobj.h>
#include <mmdeviceapi.h>
#include <endpointvolume.h>
#include <atomic>
#include <chrono>
#include <thread>
#include <cwchar>

namespace winapi {

namespace {

HWND H(unsigned long long h) { return reinterpret_cast<HWND>(static_cast<uintptr_t>(h)); }

std::wstring exeOf(DWORD pid)
{
    std::wstring out;
    HANDLE p = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!p) return out;
    wchar_t buf[MAX_PATH * 2];
    DWORD n = static_cast<DWORD>(sizeof(buf) / sizeof(buf[0]));
    if (QueryFullProcessImageNameW(p, 0, buf, &n))
        out.assign(buf, n);
    CloseHandle(p);
    return out;
}

BOOL CALLBACK enumProc(HWND h, LPARAM lp)
{
    auto *out = reinterpret_cast<std::vector<Win> *>(lp);
    if (!IsWindowVisible(h)) return TRUE;
    if (GetWindow(h, GW_OWNER) != nullptr) return TRUE;
    const LONG ex = GetWindowLongW(h, GWL_EXSTYLE);
    if ((ex & WS_EX_TOOLWINDOW) && !(ex & WS_EX_APPWINDOW)) return TRUE;

    wchar_t title[512];
    const int n = GetWindowTextW(h, title, 512);
    if (n <= 0) return TRUE;

    wchar_t cls[128];
    GetClassNameW(h, cls, 128);
    if (!wcscmp(cls, L"Progman") || !wcscmp(cls, L"WorkerW") || !wcscmp(cls, L"Shell_TrayWnd"))
        return TRUE;

    BOOL cloaked = FALSE;
    DwmGetWindowAttribute(h, DWMWA_CLOAKED, &cloaked, sizeof(cloaked));
    if (cloaked) return TRUE;

    DWORD pid = 0;
    GetWindowThreadProcessId(h, &pid);
    if (pid == GetCurrentProcessId()) return TRUE;

    Win w;
    w.hwnd = static_cast<unsigned long long>(reinterpret_cast<uintptr_t>(h));
    w.title.assign(title, n);
    w.exe = exeOf(pid);
    w.minimized = IsIconic(h) != FALSE;
    out->push_back(std::move(w));
    return TRUE;
}

IAudioEndpointVolume *endpoint()
{
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    IMMDeviceEnumerator *en = nullptr;
    if (FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
                                __uuidof(IMMDeviceEnumerator), reinterpret_cast<void **>(&en))) || !en)
        return nullptr;
    IMMDevice *dev = nullptr;
    IAudioEndpointVolume *ep = nullptr;
    if (SUCCEEDED(en->GetDefaultAudioEndpoint(eRender, eConsole, &dev)) && dev) {
        dev->Activate(__uuidof(IAudioEndpointVolume), CLSCTX_ALL, nullptr, reinterpret_cast<void **>(&ep));
        dev->Release();
    }
    en->Release();
    return ep;
}

}

std::vector<Win> appWindows()
{
    std::vector<Win> out;
    EnumWindows(enumProc, reinterpret_cast<LPARAM>(&out));
    return out;
}

unsigned long long foregroundWindow()
{
    return static_cast<unsigned long long>(reinterpret_cast<uintptr_t>(GetForegroundWindow()));
}

void activateWindow(unsigned long long hwnd)
{
    HWND h = H(hwnd);
    if (IsIconic(h)) ShowWindow(h, SW_RESTORE);
    keybd_event(VK_MENU, 0, 0, 0);
    keybd_event(VK_MENU, 0, KEYEVENTF_KEYUP, 0);
    SetForegroundWindow(h);
}

void minimizeWindow(unsigned long long hwnd) { ShowWindow(H(hwnd), SW_MINIMIZE); }
void closeWindow(unsigned long long hwnd)    { PostMessageW(H(hwnd), WM_CLOSE, 0, 0); }

bool shellOpen(const std::wstring &target, const std::wstring &params, const std::wstring &cwd)
{
    const auto r = reinterpret_cast<INT_PTR>(
        ShellExecuteW(nullptr, L"open", target.c_str(), params.empty() ? nullptr : params.c_str(),
                      cwd.empty() ? nullptr : cwd.c_str(), SW_SHOWNORMAL));
    return r > 32;
}

std::wstring exeDescription(const std::wstring &exe)
{
    DWORD dummy = 0;
    const DWORD size = GetFileVersionInfoSizeW(exe.c_str(), &dummy);
    if (!size) return L"";
    std::vector<char> data(size);
    if (!GetFileVersionInfoW(exe.c_str(), 0, size, data.data())) return L"";

    struct LangCp { WORD lang, cp; };
    std::vector<LangCp> langs;
    LangCp *tr = nullptr;
    UINT len = 0;
    if (VerQueryValueW(data.data(), L"\\VarFileInfo\\Translation", reinterpret_cast<LPVOID *>(&tr), &len) && tr)
        for (UINT i = 0; i + sizeof(LangCp) <= len; i += sizeof(LangCp)) langs.push_back(tr[i / sizeof(LangCp)]);
    langs.push_back({0x0409, 0x04B0});
    langs.push_back({0x0409, 0x04E4});
    langs.push_back({0x0000, 0x04B0});
    for (const wchar_t *key : {L"FileDescription", L"ProductName"}) {
        for (const LangCp &l : langs) {
            wchar_t query[128];
            swprintf(query, 128, L"\\StringFileInfo\\%04x%04x\\%ls", l.lang, l.cp, key);
            wchar_t *text = nullptr;
            UINT n = 0;
            if (VerQueryValueW(data.data(), query, reinterpret_cast<LPVOID *>(&text), &n) && text && n > 1)
                return std::wstring(text, n - 1);
        }
    }
    return L"";
}

void showInExplorer(const std::wstring &path)
{
    const std::wstring arg = L"/select,\"" + path + L"\"";
    ShellExecuteW(nullptr, L"open", L"explorer.exe", arg.c_str(), nullptr, SW_SHOWNORMAL);
}

Volume getVolume()
{
    Volume v;
    IAudioEndpointVolume *ep = endpoint();
    if (!ep) return v;
    float level = 0;
    BOOL mute = FALSE;
    if (SUCCEEDED(ep->GetMasterVolumeLevelScalar(&level)) && SUCCEEDED(ep->GetMute(&mute))) {
        v.ok = true;
        v.level = static_cast<int>(level * 100.0f + 0.5f);
        v.muted = mute != FALSE;
    }
    ep->Release();
    return v;
}

void setVolume(int level)
{
    if (IAudioEndpointVolume *ep = endpoint()) {
        if (level < 0) level = 0;
        if (level > 100) level = 100;
        ep->SetMasterVolumeLevelScalar(level / 100.0f, nullptr);
        ep->Release();
    }
}

void setMute(bool muted)
{
    if (IAudioEndpointVolume *ep = endpoint()) {
        ep->SetMute(muted ? TRUE : FALSE, nullptr);
        ep->Release();
    }
}

Battery battery()
{
    Battery b;
    SYSTEM_POWER_STATUS s;
    if (!GetSystemPowerStatus(&s)) return b;
    if (s.BatteryFlag == 128 || s.BatteryLifePercent == 255)
        return b;
    b.present = true;
    b.percent = s.BatteryLifePercent;
    b.charging = (s.BatteryFlag & 8) != 0 || (s.ACLineStatus == 1 && s.BatteryLifePercent < 100);
    return b;
}

static bool g_appBarRegistered = false;

Rect appBarSet(unsigned long long hwnd, int edge, Rect wanted, int thickness)
{
    static const UINT edges[4] = {ABE_LEFT, ABE_TOP, ABE_RIGHT, ABE_BOTTOM};
    APPBARDATA abd{};
    abd.cbSize = sizeof(abd);
    abd.hWnd = H(hwnd);
    abd.uCallbackMessage = WM_USER + 1;
    abd.uEdge = edges[edge & 3];

    if (!g_appBarRegistered) {
        SHAppBarMessage(ABM_NEW, &abd);
        g_appBarRegistered = true;
    }
    abd.rc.left = wanted.l; abd.rc.top = wanted.t; abd.rc.right = wanted.r; abd.rc.bottom = wanted.b;
    SHAppBarMessage(ABM_QUERYPOS, &abd);
    switch (edge & 3) {
    case 0: abd.rc.right = abd.rc.left + thickness; break;
    case 1: abd.rc.bottom = abd.rc.top + thickness; break;
    case 2: abd.rc.left = abd.rc.right - thickness; break;
    default: abd.rc.top = abd.rc.bottom - thickness; break;
    }
    SHAppBarMessage(ABM_SETPOS, &abd);
    return {abd.rc.left, abd.rc.top, abd.rc.right, abd.rc.bottom};
}

void appBarRemove(unsigned long long hwnd)
{
    APPBARDATA abd{};
    abd.cbSize = sizeof(abd);
    abd.hWnd = H(hwnd);
    SHAppBarMessage(ABM_REMOVE, &abd);
    g_appBarRegistered = false;
}

Bitmap shellIcon(const std::wstring &source, int size)
{
    Bitmap out;
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    IShellItemImageFactory *factory = nullptr;
    if (FAILED(SHCreateItemFromParsingName(source.c_str(), nullptr, IID_PPV_ARGS(&factory))) || !factory)
        return out;
    HBITMAP hbmp = nullptr;
    SIZE sz{size, size};
    const HRESULT hr = factory->GetImage(sz, SIIGBF_ICONONLY, &hbmp);
    factory->Release();
    if (FAILED(hr) || !hbmp) return out;

    BITMAP bm{};
    GetObjectW(hbmp, sizeof(bm), &bm);
    if (bm.bmWidth <= 0 || bm.bmHeight <= 0) { DeleteObject(hbmp); return out; }

    BITMAPINFO bi{};
    bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bi.bmiHeader.biWidth = bm.bmWidth;
    bi.bmiHeader.biHeight = -bm.bmHeight;
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    bi.bmiHeader.biCompression = BI_RGB;
    std::vector<unsigned char> px(static_cast<size_t>(bm.bmWidth) * bm.bmHeight * 4);
    HDC dc = GetDC(nullptr);
    const int got = GetDIBits(dc, hbmp, 0, bm.bmHeight, px.data(), &bi, DIB_RGB_COLORS);
    ReleaseDC(nullptr, dc);
    DeleteObject(hbmp);
    if (!got) return out;

    bool anyAlpha = false;
    for (size_t i = 3; i < px.size(); i += 4)
        if (px[i]) { anyAlpha = true; break; }
    if (!anyAlpha)
        for (size_t i = 3; i < px.size(); i += 4) px[i] = 255;

    out.w = bm.bmWidth;
    out.h = bm.bmHeight;
    out.bgra = std::move(px);
    return out;
}

void pressKeys(const std::vector<int> &vks)
{
    for (int vk : vks) keybd_event(static_cast<BYTE>(vk), 0, 0, 0);
    for (auto it = vks.rbegin(); it != vks.rend(); ++it) keybd_event(static_cast<BYTE>(*it), 0, KEYEVENTF_KEYUP, 0);
}

int windowsBuild()
{
    typedef LONG(WINAPI * RtlGetVersionFn)(OSVERSIONINFOW *);
    HMODULE ntdll = GetModuleHandleW(L"ntdll.dll");
    if (!ntdll) return 0;
    auto fn = reinterpret_cast<RtlGetVersionFn>(reinterpret_cast<void *>(GetProcAddress(ntdll, "RtlGetVersion")));
    OSVERSIONINFOW vi{};
    vi.dwOSVersionInfoSize = sizeof(vi);
    return (fn && fn(&vi) == 0) ? static_cast<int>(vi.dwBuildNumber) : 0;
}

namespace {
HHOOK g_kbHook = nullptr;
std::function<void(int, bool)> g_kbCb;

LRESULT CALLBACK kbProc(int code, WPARAM w, LPARAM l)
{
    if (code < 0 || !g_kbHook) return CallNextHookEx(g_kbHook, code, w, l);
    const auto *info = reinterpret_cast<const KBDLLHOOKSTRUCT *>(l);
    if (info->flags & LLKHF_INJECTED) return CallNextHookEx(g_kbHook, code, w, l);
    const bool down = (w == WM_KEYDOWN || w == WM_SYSKEYDOWN);
    const bool up = (w == WM_KEYUP || w == WM_SYSKEYUP);
    if ((down || up) && g_kbCb) g_kbCb(static_cast<int>(info->vkCode), down);
    return 1;
}

bool isExtendedKey(int vk)
{
    return (vk >= 0x21 && vk <= 0x28) || vk == 0x2C || vk == 0x2D || vk == 0x2E || vk == 0x5B || vk == 0x5C ||
           vk == 0xA3 || vk == 0xA5 || vk == 0x6F || vk == 0x90;
}

void sendKey(int vk, bool up)
{
    INPUT in{};
    in.type = INPUT_KEYBOARD;
    in.ki.wVk = static_cast<WORD>(vk);
    in.ki.dwFlags = (up ? KEYEVENTF_KEYUP : 0) | (isExtendedKey(vk) ? KEYEVENTF_EXTENDEDKEY : 0);
    SendInput(1, &in, sizeof(INPUT));
    Sleep(12);
}
}

bool keyHookStart(std::function<void(int, bool)> cb)
{
    if (g_kbHook) return true;
    g_kbCb = std::move(cb);
    g_kbHook = SetWindowsHookExW(WH_KEYBOARD_LL, kbProc, GetModuleHandleW(nullptr), 0);
    return g_kbHook != nullptr;
}

void keyHookStop()
{
    if (g_kbHook) UnhookWindowsHookEx(g_kbHook);
    g_kbHook = nullptr;
    g_kbCb = nullptr;
}

void sendHotkey(const std::vector<int> &mods, int vk)
{
    std::thread([mods, vk]() {
        Sleep(50);
        for (int m : mods) sendKey(m, false);
        if (vk >= 0) { sendKey(vk, false); sendKey(vk, true); }
        for (auto it = mods.rbegin(); it != mods.rend(); ++it) sendKey(*it, true);
    }).detach();
}

namespace {
const wchar_t *kConsentBase = L"Software\\Microsoft\\Windows\\CurrentVersion\\CapabilityAccessManager\\ConsentStore";

std::wstring lowerCopy(std::wstring s)
{
    std::transform(s.begin(), s.end(), s.begin(), [](wchar_t ch) { return static_cast<wchar_t>(towlower(ch)); });
    return s;
}

bool readConsentLeaf(const std::wstring &path, ConsentEntry &e)
{
    HKEY k = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, path.c_str(), 0, KEY_READ, &k) != ERROR_SUCCESS) return false;
    wchar_t buf[256];
    DWORD type = 0, size = sizeof(buf) - sizeof(wchar_t);
    std::fill(buf, buf + 256, L'\0');
    if (RegQueryValueExW(k, L"Value", nullptr, &type, reinterpret_cast<LPBYTE>(buf), &size) == ERROR_SUCCESS && type == REG_SZ)
        e.value.assign(buf);
    unsigned long long last = 0;
    size = sizeof(last);
    if (RegQueryValueExW(k, L"LastUsedTimeStart", nullptr, &type, reinterpret_cast<LPBYTE>(&last), &size) == ERROR_SUCCESS &&
        type == REG_QWORD)
        e.lastStart = last;
    RegCloseKey(k);
    return true;
}

std::vector<std::wstring> subKeys(HKEY parent)
{
    std::vector<std::wstring> out;
    for (DWORD i = 0;; ++i) {
        wchar_t name[256];
        DWORD len = 256;
        if (RegEnumKeyExW(parent, i, name, &len, nullptr, nullptr, nullptr, nullptr) != ERROR_SUCCESS) break;
        out.emplace_back(name, len);
    }
    return out;
}
}

std::vector<ConsentEntry> consentEntries(const std::wstring &capability)
{
    std::vector<ConsentEntry> out;
    const std::wstring base = std::wstring(kConsentBase) + L"\\" + capability;
    HKEY cap = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, base.c_str(), 0, KEY_READ, &cap) != ERROR_SUCCESS) return out;
    for (const std::wstring &sub : subKeys(cap)) {
        if (lowerCopy(sub) == L"nonpackaged") {
            HKEY np = nullptr;
            if (RegOpenKeyExW(cap, sub.c_str(), 0, KEY_READ, &np) != ERROR_SUCCESS) continue;
            for (const std::wstring &sub2 : subKeys(np)) {
                ConsentEntry e;
                e.capability = capability;
                e.subkey = sub + L"\\" + sub2;
                e.app = L"[desktop] " + sub2;
                if (readConsentLeaf(base + L"\\" + e.subkey, e)) out.push_back(std::move(e));
            }
            RegCloseKey(np);
        } else {
            ConsentEntry e;
            e.capability = capability;
            e.subkey = sub;
            e.app = sub;
            if (readConsentLeaf(base + L"\\" + sub, e)) out.push_back(std::move(e));
        }
    }
    RegCloseKey(cap);
    return out;
}

bool consentSetValue(const std::wstring &capability, const std::wstring &subkey, bool allow)
{
    const std::wstring path = std::wstring(kConsentBase) + L"\\" + capability + L"\\" + subkey;
    HKEY k = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, path.c_str(), 0, KEY_SET_VALUE, &k) != ERROR_SUCCESS) return false;
    const std::wstring v = allow ? L"Allow" : L"Deny";
    const LONG rc = RegSetValueExW(k, L"Value", 0, REG_SZ, reinterpret_cast<const BYTE *>(v.c_str()),
                                   static_cast<DWORD>((v.size() + 1) * sizeof(wchar_t)));
    RegCloseKey(k);
    return rc == ERROR_SUCCESS;
}

std::wstring consentValue(const std::wstring &capability, const std::wstring &subkey)
{
    ConsentEntry e;
    readConsentLeaf(std::wstring(kConsentBase) + L"\\" + capability + L"\\" + subkey, e);
    return e.value;
}

int terminateMatching(const std::wstring &exePathLower, const std::wstring &packageLower,
                      const std::vector<std::wstring> &protectedNames)
{
    int count = 0;
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE) return 0;
    PROCESSENTRY32W pe{};
    pe.dwSize = sizeof(pe);
    for (BOOL ok = Process32FirstW(snap, &pe); ok; ok = Process32NextW(snap, &pe)) {
        const std::wstring name = lowerCopy(pe.szExeFile);
        if (std::find(protectedNames.begin(), protectedNames.end(), name) != protectedNames.end()) continue;
        const std::wstring exe = lowerCopy(exeOf(pe.th32ProcessID));
        if (exe.empty()) continue;
        bool match = false;
        if (!exePathLower.empty()) match = exe == exePathLower;
        else if (!packageLower.empty()) match = exe.find(L"\\windowsapps\\") != std::wstring::npos &&
                                                 exe.find(L"\\" + packageLower + L"_") != std::wstring::npos;
        if (!match) continue;
        if (HANDLE p = OpenProcess(PROCESS_TERMINATE, FALSE, pe.th32ProcessID)) {
            if (TerminateProcess(p, 1)) ++count;
            CloseHandle(p);
        }
    }
    CloseHandle(snap);
    return count;
}

namespace {
int ddcCall(int action, int value)
{
    POINT origin{0, 0};
    HMONITOR hmon = MonitorFromPoint(origin, MONITOR_DEFAULTTOPRIMARY);
    DWORD count = 0;
    if (!hmon || !GetNumberOfPhysicalMonitorsFromHMONITOR(hmon, &count) || !count) return -1;
    std::vector<PHYSICAL_MONITOR> mons(count);
    if (!GetPhysicalMonitorsFromHMONITOR(hmon, count, mons.data())) return -1;
    int result = -1;
    DWORD low = 0, cur = 0, high = 0;
    if (GetMonitorBrightness(mons[0].hPhysicalMonitor, &low, &cur, &high)) {
        const int span = static_cast<int>(high > low ? high - low : 1);
        if (action == 0) result = static_cast<int>((static_cast<int>(cur) - static_cast<int>(low)) * 100.0 / span + 0.5);
        else result = SetMonitorBrightness(mons[0].hPhysicalMonitor, static_cast<DWORD>(low + (value * span + 50) / 100)) ? 1 : 0;
    }
    DestroyPhysicalMonitors(count, mons.data());
    return result;
}
}

int ddcGetBrightness() { return ddcCall(0, 0); }
bool ddcSetBrightness(int percent) { return ddcCall(1, percent) == 1; }

void setNativeTaskbarVisible(bool visible)
{
    const int cmd = visible ? SW_SHOWNA : SW_HIDE;
    if (HWND tray = FindWindowW(L"Shell_TrayWnd", nullptr)) ShowWindow(tray, cmd);
    if (HWND second = FindWindowW(L"Shell_SecondaryTrayWnd", nullptr)) ShowWindow(second, cmd);
}

Fullscreen fullscreenOnMonitor(unsigned long long barHwnd)
{
    Fullscreen out;
    HWND fg = GetForegroundWindow();
    if (!fg) return out;
    DWORD pid = 0;
    GetWindowThreadProcessId(fg, &pid);
    if (pid == GetCurrentProcessId()) { out.ours = true; return out; }
    if (!IsWindowVisible(fg) || IsIconic(fg)) return out;
    wchar_t cls[128];
    GetClassNameW(fg, cls, 128);
    if (!_wcsicmp(cls, L"Progman") || !_wcsicmp(cls, L"WorkerW") || !_wcsicmp(cls, L"Shell_TrayWnd") ||
        !_wcsicmp(cls, L"Shell_SecondaryTrayWnd"))
        return out;
    const LONG style = GetWindowLongW(fg, GWL_STYLE);
    if ((style & WS_CAPTION) == WS_CAPTION) return out;
    RECT rc;
    if (!GetWindowRect(fg, &rc)) return out;
    HMONITOR mon = MonitorFromWindow(fg, MONITOR_DEFAULTTONEAREST);
    if (mon != MonitorFromWindow(H(barHwnd), MONITOR_DEFAULTTONEAREST)) return out;
    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    if (!GetMonitorInfoW(mon, &mi)) return out;
    const RECT &m = mi.rcMonitor;
    out.covers = rc.left <= m.left && rc.top <= m.top && rc.right >= m.right && rc.bottom >= m.bottom;
    return out;
}

namespace {

std::atomic<bool> g_hiderStop{false};
std::thread g_hiderThread;
HANDLE g_watchdog = nullptr;

UINT taskbarState()
{
    APPBARDATA abd{};
    abd.cbSize = sizeof(abd);
    abd.hWnd = FindWindowW(L"Shell_TrayWnd", nullptr);
    return static_cast<UINT>(SHAppBarMessage(ABM_GETSTATE, &abd));
}

void setTaskbarState(UINT state)
{
    APPBARDATA abd{};
    abd.cbSize = sizeof(abd);
    abd.hWnd = FindWindowW(L"Shell_TrayWnd", nullptr);
    abd.lParam = static_cast<LPARAM>(state);
    SHAppBarMessage(ABM_SETSTATE, &abd);
}

void showNativeTaskbars(bool show)
{
    for (const wchar_t *cls : {L"Shell_TrayWnd", L"Shell_SecondaryTrayWnd"}) {
        HWND h = FindWindowExW(nullptr, nullptr, cls, nullptr);
        while (h) {
            ShowWindow(h, show ? SW_SHOW : SW_HIDE);
            h = FindWindowExW(nullptr, h, cls, nullptr);
        }
    }
}

}

void taskbarHiderStart(const std::wstring &selfExe)
{
    if (g_hiderThread.joinable()) return;
    const UINT original = taskbarState();

    std::wstring cmd = L"\"" + selfExe + L"\" --taskbar-watchdog " + std::to_wstring(GetCurrentProcessId()) +
                       L" " + std::to_wstring(original);
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    const DWORD base = CREATE_NO_WINDOW | DETACHED_PROCESS | CREATE_NEW_PROCESS_GROUP;
    for (DWORD flags : {base | CREATE_BREAKAWAY_FROM_JOB, base}) {
        std::wstring buf = cmd;
        if (CreateProcessW(nullptr, &buf[0], nullptr, nullptr, FALSE, flags, nullptr, nullptr, &si, &pi)) {
            CloseHandle(pi.hThread);
            g_watchdog = pi.hProcess;
            break;
        }
    }

    g_hiderStop = false;
    g_hiderThread = std::thread([original]() {
        while (!g_hiderStop) {
            if (!(taskbarState() & ABS_AUTOHIDE)) setTaskbarState(ABS_AUTOHIDE);
            showNativeTaskbars(false);
            for (int i = 0; i < 25 && !g_hiderStop; ++i)
                std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
        showNativeTaskbars(true);
        setTaskbarState(original);
    });
}

void taskbarHiderStop()
{
    if (!g_hiderThread.joinable()) return;
    g_hiderStop = true;
    g_hiderThread.join();
    if (g_watchdog) {
        TerminateProcess(g_watchdog, 0);
        CloseHandle(g_watchdog);
        g_watchdog = nullptr;
    }
}

int runWatchdog(unsigned long parentPid, unsigned originalState)
{
    HANDLE h = OpenProcess(SYNCHRONIZE, FALSE, parentPid);
    if (h) {
        WaitForSingleObject(h, INFINITE);
        CloseHandle(h);
    }
    Sleep(200);
    showNativeTaskbars(true);
    setTaskbarState(originalState);
    return 0;
}

void setTopmost(unsigned long long hwnd)
{
    SetWindowPos(H(hwnd), HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
}

}

#else

namespace winapi {
std::vector<Win> appWindows() { return {}; }
unsigned long long foregroundWindow() { return 0; }
void activateWindow(unsigned long long) {}
void minimizeWindow(unsigned long long) {}
void closeWindow(unsigned long long) {}
bool shellOpen(const std::wstring &, const std::wstring &, const std::wstring &) { return false; }
std::wstring exeDescription(const std::wstring &) { return L""; }
void showInExplorer(const std::wstring &) {}
Volume getVolume() { return {}; }
void setVolume(int) {}
void setMute(bool) {}
Battery battery() { return {}; }
Fullscreen fullscreenOnMonitor(unsigned long long) { return {}; }
void taskbarHiderStart(const std::wstring &) {}
void taskbarHiderStop() {}
int runWatchdog(unsigned long, unsigned) { return 0; }
Rect appBarSet(unsigned long long, int edge, Rect w, int thickness)
{
    switch (edge & 3) {
    case 0: w.r = w.l + thickness; break;
    case 1: w.b = w.t + thickness; break;
    case 2: w.l = w.r - thickness; break;
    default: w.t = w.b - thickness; break;
    }
    return w;
}
void appBarRemove(unsigned long long) {}
Bitmap shellIcon(const std::wstring &, int) { return {}; }
void pressKeys(const std::vector<int> &) {}
int windowsBuild() { return 0; }
void sendHotkey(const std::vector<int> &, int) {}
bool keyHookStart(std::function<void(int, bool)>) { return false; }
void keyHookStop() {}
std::vector<ConsentEntry> consentEntries(const std::wstring &) { return {}; }
bool consentSetValue(const std::wstring &, const std::wstring &, bool) { return false; }
std::wstring consentValue(const std::wstring &, const std::wstring &) { return L""; }
int terminateMatching(const std::wstring &, const std::wstring &, const std::vector<std::wstring> &) { return 0; }
int ddcGetBrightness() { return -1; }
bool ddcSetBrightness(int) { return false; }
void setNativeTaskbarVisible(bool) {}
void setTopmost(unsigned long long) {}
}

#endif
