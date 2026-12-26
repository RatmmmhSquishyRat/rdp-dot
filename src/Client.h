#pragma once

#include <windows.h>
#include <commctrl.h>
#include <cwchar>

// The only foreign windows this program modifies belong to the built-in client.
namespace client {
enum class Action { minimize, restore };
constexpr wchar_t marker[] = L"RdpDot.{7138F02D-94DA-41D3-9F19-BC61DBB6D8A5}.empty";
inline bool isClass(HWND w, const wchar_t* expected) {
    wchar_t name[80]{};
    return w && GetClassNameW(w, name, ARRAYSIZE(name)) && !wcscmp(name, expected);
}

inline DWORD pid(HWND w) {
    DWORD value = 0;
    GetWindowThreadProcessId(w, &value);
    return value;
}

inline bool inbox(DWORD id) {
    wchar_t expected[MAX_PATH]{}, path[MAX_PATH]{};
    DWORD size = ARRAYSIZE(path);
    constexpr wchar_t suffix[] = L"\\mstsc.exe";
    const UINT length = GetSystemDirectoryW(expected, ARRAYSIZE(expected));
    if (!length || length > ARRAYSIZE(expected) - ARRAYSIZE(suffix)) return false;
    wcscat_s(expected, suffix);
    HANDLE p = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, id);
    if (!p) return false;
    const bool same = QueryFullProcessImageNameW(p, 0, path, &size) &&
                      !_wcsicmp(path, expected);
    CloseHandle(p);
    return same;
}

inline bool fullscreen(HWND shell, RECT& screen) {
    if (!isClass(shell, L"TscShellContainerClass") || IsIconic(shell) || !IsWindowVisible(shell) ||
        (GetWindowLongW(shell, GWL_STYLE) & WS_CAPTION)) return false;
    MONITORINFO info{};
    info.cbSize = sizeof(info);
    RECT client{};
    if (!GetMonitorInfoW(MonitorFromWindow(shell, MONITOR_DEFAULTTONULL), &info) ||
        !GetClientRect(shell, &client)) return false;
    MapWindowPoints(shell, nullptr, reinterpret_cast<POINT*>(&client), 2);
    screen = info.rcMonitor;
    return EqualRect(&client, &screen);
}

inline bool owns(HWND shell, HWND bar, DWORD id) {
    return id && isClass(bar, L"BBarWindowClass") && GetWindow(bar, GW_OWNER) == shell &&
           pid(bar) == id && pid(shell) == id && isClass(shell, L"TscShellContainerClass");
}

inline bool region(HWND bar, int& kind) {
    HRGN copy = CreateRectRgn(0, 0, 0, 0);
    if (!copy) return false;
    kind = GetWindowRgn(bar, copy);
    DeleteObject(copy);
    return true;
}

inline bool release(HWND bar) {
    if (!GetPropW(bar, marker)) return true;
    int kind;
    if (!region(bar, kind)) return false;
    if (kind == NULLREGION && !SetWindowRgn(bar, nullptr, TRUE)) return false;
    RemovePropW(bar, marker);
    return !GetPropW(bar, marker);
}

// Reclaim only a tagged empty region if the previous helper was forced to exit.
inline BOOL CALLBACK recover(HWND w, LPARAM failures) {
    if (isClass(w, L"BBarWindowClass") && GetPropW(w, marker) &&
        owns(GetWindow(w, GW_OWNER), w, pid(w)) && inbox(pid(w)) && !release(w)) {
        *reinterpret_cast<bool*>(failures) = true;
    }
    return TRUE;
}

inline bool recoverAll() {
    bool failed = false;
    return EnumWindows(recover, reinterpret_cast<LPARAM>(&failed)) && !failed;
}

inline bool mask(HWND bar) {
    int kind;
    if (!region(bar, kind)) return false;
    if (kind == NULLREGION) return GetPropW(bar, marker) != nullptr;
    // Never replace an existing nonempty custom region. GetWindowRgn reports
    // ERROR for the ordinary unshaped window used by this version of mstsc.
    if (kind != ERROR) return false;
    if (!SetPropW(bar, marker, reinterpret_cast<HANDLE>(1))) return false;
    HRGN empty = CreateRectRgn(0, 0, 0, 0);
    if (!empty || !SetWindowRgn(bar, empty, TRUE)) {
        if (empty) DeleteObject(empty);
        RemovePropW(bar, marker);
        return false;
    }
    // After a successful SetWindowRgn the system owns the HRGN.
    if (region(bar, kind) && kind == NULLREGION) return true;
    release(bar);
    return false;
}

// The 26100 client puts Minimize, Restore, Close in slots 0, 1, 2. Never
// forward arbitrary command IDs or address the remote input canvas.
inline bool controls(HWND bar) {
    for (HWND t = nullptr; (t = FindWindowExW(bar, t, TOOLBARCLASSNAMEW, nullptr)) != nullptr; ) {
        if (pid(t) != pid(bar)) continue;
        auto read = [t](UINT msg, WPARAM arg, DWORD_PTR expected) {
            DWORD_PTR value{};
            return SendMessageTimeoutW(t, msg, arg, 0, SMTO_ABORTIFHUNG | SMTO_BLOCK,
                                       80, &value) && value == expected;
        };
        auto enabled = [t](WPARAM command) {
            DWORD_PTR state{};
            return SendMessageTimeoutW(t, TB_GETSTATE, command, 0,
                                       SMTO_ABORTIFHUNG | SMTO_BLOCK, 80, &state) &&
                   (state & (TBSTATE_HIDDEN | TBSTATE_ENABLED)) == TBSTATE_ENABLED;
        };
        if (read(TB_BUTTONCOUNT, 0, 3) && read(TB_COMMANDTOINDEX, 0, 0) &&
            read(TB_COMMANDTOINDEX, 1, 1) && read(TB_COMMANDTOINDEX, 2, 2) &&
            enabled(0) && enabled(1)) return true;
    }
    return false;
}

struct Target {
    HWND shell{};
    HWND bar{};
    DWORD id{};

    bool valid() const { return owns(shell, bar, id); }
    bool active(RECT& screen) const {
        return shell && shell == GetForegroundWindow() && valid() && fullscreen(shell, screen);
    }

    bool unmask() const {
        // Never operate on a recycled handle. If the owner is being torn down,
        // restore only the tagged bar of the original client.
        return !bar || pid(bar) != id || !isClass(bar, L"BBarWindowClass") || release(bar);
    }

    bool syncBar(bool reachable) const {
        GUITHREADINFO gui{};
        gui.cbSize = sizeof(gui);
        const DWORD thread = GetWindowThreadProcessId(bar, nullptr);
        if (!valid() || shell != GetForegroundWindow()) return false;
        if (!reachable || !thread || !GetGUIThreadInfo(thread, &gui) ||
            gui.hwndFocus == bar || (gui.hwndFocus && IsChild(bar, gui.hwndFocus))) return unmask();
        return mask(bar);
    }

    bool dispatch(Action action) const {
        RECT bounds{};
        // Toolbar messages can wait for another process. Recheck focus after them.
        if (!active(bounds) || !controls(bar) || !active(bounds)) return false;
        switch (action) {
        case Action::minimize: return PostMessageW(shell, WM_SYSCOMMAND, SC_MINIMIZE, 0) != FALSE;
        case Action::restore: return PostMessageW(bar, WM_COMMAND, MAKEWPARAM(1, 0), 0) != FALSE;
        }
        return false;
    }

    static BOOL CALLBACK locate(HWND candidate, LPARAM param) {
        auto& target = *reinterpret_cast<Target*>(param);
        if (!owns(target.shell, candidate, target.id)) return TRUE;
        target.bar = candidate;
        return FALSE;
    }

    bool find(HWND w) {
        Target candidate{w, nullptr, pid(w)};
        if (!inbox(candidate.id)) return false;
        EnumWindows(locate, reinterpret_cast<LPARAM>(&candidate));
        if (!candidate.valid() || !controls(candidate.bar)) return false;
        *this = candidate;
        return true;
    }
};
} // namespace client
