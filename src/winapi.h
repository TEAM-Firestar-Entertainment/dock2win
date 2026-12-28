#pragma once
#include <functional>
#include <string>
#include <vector>

namespace winapi {

struct Win
{
    unsigned long long hwnd = 0;
    std::wstring title;
    std::wstring exe;
    bool minimized = false;
};

std::vector<Win> appWindows();
unsigned long long foregroundWindow();
void activateWindow(unsigned long long hwnd);
void minimizeWindow(unsigned long long hwnd);
void closeWindow(unsigned long long hwnd);

bool shellOpen(const std::wstring &target, const std::wstring &params = L"", const std::wstring &cwd = L"");
std::wstring exeDescription(const std::wstring &exePath);
void showInExplorer(const std::wstring &path);

struct Volume { bool ok = false; int level = 0; bool muted = false; };
Volume getVolume();
void setVolume(int level);
void setMute(bool muted);

struct Battery { bool present = false; int percent = 0; bool charging = false; };
Battery battery();

struct Rect { int l = 0, t = 0, r = 0, b = 0; };
Rect appBarSet(unsigned long long hwnd, int edge, Rect wanted, int thickness);
void appBarRemove(unsigned long long hwnd);

struct Bitmap { int w = 0, h = 0; std::vector<unsigned char> bgra; };
Bitmap shellIcon(const std::wstring &source, int size);

void pressKeys(const std::vector<int> &vks);
int  windowsBuild();

void sendHotkey(const std::vector<int> &mods, int vk);
bool keyHookStart(std::function<void(int vk, bool down)> cb);
void keyHookStop();

struct ConsentEntry
{
    std::wstring capability, subkey, app, value;
    unsigned long long lastStart = 0;
};
std::vector<ConsentEntry> consentEntries(const std::wstring &capability);
bool consentSetValue(const std::wstring &capability, const std::wstring &subkey, bool allow);
std::wstring consentValue(const std::wstring &capability, const std::wstring &subkey);
int terminateMatching(const std::wstring &exePathLower, const std::wstring &packageLower,
                      const std::vector<std::wstring> &protectedNames);

int  ddcGetBrightness();
bool ddcSetBrightness(int percent);

void setNativeTaskbarVisible(bool visible);

struct Fullscreen { bool covers = false; bool ours = false; };
Fullscreen fullscreenOnMonitor(unsigned long long barHwnd);

void taskbarHiderStart(const std::wstring &selfExe);
void taskbarHiderStop();
int  runWatchdog(unsigned long parentPid, unsigned originalState);
void setTopmost(unsigned long long hwnd);

}
