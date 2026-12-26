#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <windowsx.h>
#include <objidl.h>
#include <shlobj.h>
#include <string_view>
#include "Client.h"
#include "Placement.h"
#include "TcpRtt.h"

namespace {
constexpr wchar_t windowClass[] = L"RdpDot.Control.v1";
constexpr UINT refresh = WM_APP + 1;
constexpr UINT_PTR tick = 1;
constexpr UINT_PTR pressTick = 2;
constexpr DWORD hoverMs = 150;
constexpr ULONGLONG graceMs = 300;
constexpr ULONGLONG sampleMs = 1000;

struct Overlay {
    HWND hwnd{};
    client::Target target;
    RECT screen{};
    Shape shape;
    Health health;
    Palette colors = Palette::neutral(true);
    Placement placement;
    Part hot = Part::outside;
    Part held = Part::outside;
    POINT start{}, grabOffset{};
    bool dragging = false;
    bool rightPressed = false;
    bool tracked = false;
    bool restoring = false;
    HWND failedShell{};
    DWORD failedPid{};
    ULONGLONG retryAfter = 0;
    ULONGLONG inspectAfter = 0;
    ULONGLONG sampleAfter = 0;
    ULONGLONG closeAfter = 0;
    ULONGLONG actionDeadline = 0;
    wchar_t settings[MAX_PATH]{};

    void loadPosition() {
        wchar_t dir[MAX_PATH]{};
        if (FAILED(SHGetFolderPathW(nullptr, CSIDL_LOCAL_APPDATA, nullptr, SHGFP_TYPE_CURRENT, dir)) ||
            wcslen(dir) + ARRAYSIZE(L"\\RdpDot\\position.ini") > ARRAYSIZE(settings)) return;
        wcscat_s(dir, L"\\RdpDot");
        if (!CreateDirectoryW(dir, nullptr) && GetLastError() != ERROR_ALREADY_EXISTS) return;
        wcscpy_s(settings, dir);
        wcscat_s(settings, L"\\position.ini");
        placement.load(settings);
    }

    bool render() {
        if (!target.bar) return false;
        SIZE size{shape.width(), shape.height()};
        BITMAPINFO info{};
        info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        info.bmiHeader.biWidth = size.cx;
        info.bmiHeader.biHeight = -size.cy;
        info.bmiHeader.biPlanes = 1;
        info.bmiHeader.biBitCount = 32;
        info.bmiHeader.biCompression = BI_RGB;
        void* data{};
        HDC dc = CreateCompatibleDC(nullptr);
        if (!dc) return false;
        HBITMAP bits = CreateDIBSection(dc, &info, DIB_RGB_COLORS, &data, nullptr, 0);
        bool ok = false;
        if (bits && data && paint(static_cast<BYTE*>(data), shape, hot, held, colors, health)) {
            HGDIOBJ previous = SelectObject(dc, bits);
            if (previous && previous != HGDI_ERROR) {
                POINT src{}, dest = placement.origin(screen, shape);
                BLENDFUNCTION blend{AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
                ok = UpdateLayeredWindow(hwnd, nullptr, &dest, &size, dc, &src,
                                         0, &blend, ULW_ALPHA) != FALSE;
                SelectObject(dc, previous);
            }
        }
        if (bits) DeleteObject(bits);
        DeleteDC(dc);
        return ok;
    }

    void trackPointer() {
        TRACKMOUSEEVENT track{sizeof(track), TME_LEAVE, hwnd, hoverMs};
        if (!shape.open) track.dwFlags |= TME_HOVER;
        tracked = TrackMouseEvent(&track) != FALSE;
    }

    void resetPress() {
        // WM_MOUSEHOVER is one-shot. A drag can end on the dot without a new entry.
        const bool rearm = held == Part::grip && !shape.open && target.bar && !restoring;
        if (dragging && *settings) placement.save(settings);
        KillTimer(hwnd, pressTick);
        held = Part::outside;
        dragging = false;
        if (GetCapture() == hwnd) ReleaseCapture();
        if (rearm) trackPointer();
    }

    void collapse() {
        shape.open = false;
        health.tcpUs = 0;
        closeAfter = 0;
    }

    void detach() {
        if (!target.bar) return;
        restoring = !target.leaveOverlay();
        inspectAfter = 0;
        if (!restoring) target = {};
        resetPress();
        rightPressed = false;
        collapse();
        health = {};
        sampleAfter = 0;
        actionDeadline = 0;
        hot = Part::outside;
        tracked = false;
        ShowWindow(hwnd, SW_HIDE);
    }

    void fallback() {
        // Leave the native bar available until the user switches away or
        // leaves full screen. A second launch is also an explicit retry.
        failedShell = target.shell;
        failedPid = target.id;
        detach();
    }

    void redraw() {
        if (target.bar && !restoring && !render()) fallback();
    }

    void cancel() {
        rightPressed = false;
        if (held == Part::outside) return;
        resetPress();
        hot = Part::outside;
        redraw();
    }

    bool updateBar() const {
        return target.syncBar(WindowFromPoint(placement.center(screen, shape)) == hwnd);
    }

    bool sample() {
        const Health next{client::quality(target.bar),
                          shape.open && shape.details ? tcp::rttUs(target.id) : 0};
        sampleAfter = GetTickCount64() + sampleMs;
        const bool changed = next.bars != health.bars || next.tcpUs != health.tcpUs;
        health = next;
        return changed;
    }

    void check(bool foregroundChanged = false) {
        checkForeground();
        const auto now = GetTickCount64();
        if (foregroundChanged || now >= inspectAfter) {
            client::syncBackground(target.bar);
            inspectAfter = now + 1000;
        }
    }

    void checkForeground() {
        RECT bounds{};
        HWND fg = GetForegroundWindow();
        if (target.bar && (restoring || !target.active(bounds))) detach();
        if (restoring || GetTickCount64() < retryAfter) return;
        if (failedShell) {
            if (fg == failedShell && client::pid(fg) == failedPid &&
                client::fullscreen(fg, bounds)) return;
            failedShell = nullptr;
        }
        if (!target.bar) {
            if (!client::fullscreen(fg, bounds)) return;
            client::Target next;
            if (!next.find(fg) || !next.active(bounds)) {
                retryAfter = GetTickCount64() + 600;
                return;
            }
            target = next;
            shape.dpi = GetDpiForWindow(fg);
            screen = bounds;
            placement.orient(screen, shape);
            colors = Palette::system();
            sample();
            if (!shape.dpi || !render() ||
                !SetWindowPos(hwnd, HWND_TOPMOST, 0, 0, 0, 0,
                    SWP_NOMOVE | SWP_NOSIZE | SWP_SHOWWINDOW | SWP_NOACTIVATE) ||
                !target.active(bounds) || !updateBar()) fallback();
            return;
        }
        // Either button should take us out of active full screen. A posted
        // command may be ignored. Restore native controls instead of retrying.
        if (actionDeadline && GetTickCount64() >= actionDeadline) {
            fallback();
            return;
        }
        const UINT dpi = GetDpiForWindow(fg);
        if (!dpi || !EqualRect(&bounds, &screen) || dpi != shape.dpi) {
            detach();
            return;
        }
        // Layered windows may be reconstructed by the client on a mode change.
        if (!updateBar()) {
            fallback();
            return;
        }
        if (held != Part::outside || rightPressed || actionDeadline) return;
        const auto now = GetTickCount64();
        bool changed = false;
        if (shape.open) {
            POINT cursor{};
            // Allow a short crossing of the transparent gap without making it clickable.
            if (GetCursorPos(&cursor) && WindowFromPoint(cursor) == hwnd) {
                closeAfter = 0;
            } else if (!closeAfter) {
                closeAfter = now + graceMs;
            } else if (now >= closeAfter) {
                collapse();
                hot = Part::outside;
                changed = true;
            }
        }
        if (now >= sampleAfter && sample()) changed = true;
        if (changed) redraw();
    }

    void hover(POINT pt, WPARAM keys) {
        tracked = false;
        RECT bounds{};
        POINT cursor{};
        if (shape.open || restoring || actionDeadline || held != Part::outside || rightPressed ||
            (keys & (MK_LBUTTON | MK_RBUTTON | MK_MBUTTON | MK_XBUTTON1 | MK_XBUTTON2)) ||
            shape.hit(pt) != Part::grip || !GetCursorPos(&cursor) || WindowFromPoint(cursor) != hwnd ||
            !target.active(bounds)) return;
        hot = Part::grip;
        shape.open = true;
        closeAfter = 0;
        sample();
        redraw();
    }

    void mouseMove(POINT pt) {
        if (!target.bar || restoring) return;
        if (!tracked) trackPointer();
        if (held == Part::grip) {
            POINT p = pt;
            ClientToScreen(hwnd, &p);
            if (std::max(std::abs(p.y - start.y), std::abs(p.x - start.x)) >= shape.px(3))
                dragging = true;
            if (dragging) {
                const POINT old = placement.origin(screen, shape);
                const bool wasOpen = shape.open;
                collapse();
                placement.move(p, grabOffset, screen, shape);
                placement.orient(screen, shape);
                POINT dest = placement.origin(screen, shape);
                if (wasOpen) {
                    redraw();
                } else if ((old.x != dest.x || old.y != dest.y) &&
                           !SetWindowPos(hwnd, nullptr, dest.x, dest.y, 0, 0,
                                        SWP_NOZORDER | SWP_NOSIZE | SWP_NOACTIVATE)) detach();
                return;
            }
        }
        Part now = shape.hit(pt);
        if (now != Part::outside) closeAfter = 0;
        if (now != hot) {
            hot = now;
            redraw();
        }
    }

    void press(POINT pt) {
        RECT bounds{};
        if (actionDeadline) return;
        if (restoring || !target.active(bounds)) { detach(); return; }
        const Part part = shape.hit(pt);
        if (part == Part::outside || part == Part::info) return;
        held = part;
        start = pt;
        ClientToScreen(hwnd, &start);
        const POINT center = placement.center(screen, shape);
        grabOffset = {start.x - center.x, start.y - center.y};
        SetCapture(hwnd);
        if (!SetTimer(hwnd, pressTick, 16, nullptr)) { cancel(); return; }
        hot = held;
        redraw();
    }

    // The no-activate window can lose mouse messages outside the bubble.
    // Poll only during a press. A missed release cancels without invoking a command.
    void trackPress() {
        if (held == Part::outside) return;
        RECT bounds{};
        if (!target.active(bounds)) { detach(); return; }
        const int primary = GetSystemMetrics(SM_SWAPBUTTON) ? VK_RBUTTON : VK_LBUTTON;
        POINT p{};
        if (!(GetAsyncKeyState(primary) & 0x8000) || !GetCursorPos(&p) || !ScreenToClient(hwnd, &p)) {
            cancel();
        } else if (held == Part::grip) {
            mouseMove(p);
        }
    }

    void click(POINT pt) {
        Part action = held;
        const bool execute = !dragging && (action == Part::minimize || action == Part::window) &&
                             action == shape.hit(pt);
        resetPress();
        RECT bounds{};
        if (!target.active(bounds)) { detach(); return; }
        if (!execute) {
            hot = shape.hit(pt);
            redraw();
            return;
        }
        const auto current = target;
        collapse();
        hot = Part::outside;
        const auto command = action == Part::minimize ? client::Action::minimize : client::Action::restore;
        if (!render() || !current.dispatch(command)) fallback();
        else actionDeadline = GetTickCount64() + 1200;
    }
};

Overlay edge;

LRESULT CALLBACK route(HWND w, UINT message, WPARAM wp, LPARAM lp) {
    const POINT point{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
    switch (message) {
    case WM_MOUSEACTIVATE: return MA_NOACTIVATE;
    case WM_SETCURSOR:
        SetCursor(LoadCursorW(nullptr, edge.dragging || edge.hot == Part::grip ? IDC_SIZEALL :
                              edge.hot == Part::info ? IDC_ARROW : IDC_HAND));
        return TRUE;
    case WM_LBUTTONDOWN: edge.rightPressed = false; edge.press(point); return 0;
    case WM_LBUTTONUP: edge.click(point); return 0;
    case WM_MOUSEMOVE: edge.mouseMove(point); return 0;
    case WM_MOUSEHOVER: edge.hover(point, wp); return 0;
    case WM_MOUSELEAVE:
        edge.tracked = false;
        edge.rightPressed = false;
        if (edge.shape.open) edge.closeAfter = GetTickCount64() + graceMs;
        if (edge.hot != Part::outside) {
            edge.hot = Part::outside;
            edge.redraw();
        }
        return 0;
    case WM_CANCELMODE:
    case WM_CAPTURECHANGED: edge.cancel(); return 0;
    case WM_THEMECHANGED:
    case WM_SYSCOLORCHANGE:
    case WM_SETTINGCHANGE:
        edge.colors = Palette::system();
        edge.redraw();
        return 0;
    case WM_RBUTTONDOWN: {
        RECT bounds{};
        const auto part = edge.shape.hit(point);
        edge.rightPressed = edge.target.active(bounds) && part != Part::outside && part != Part::info;
        return 0;
    }
    case WM_RBUTTONUP: {
        RECT bounds{};
        const auto part = edge.shape.hit(point);
        const bool quit = edge.rightPressed && part != Part::outside && part != Part::info &&
                          edge.target.active(bounds);
        edge.rightPressed = false;
        if (quit) DestroyWindow(w);
        return 0;
    }
    case WM_CLOSE: DestroyWindow(w); return 0;
    case WM_DESTROY: edge.detach(); PostQuitMessage(0); return 0;
    case WM_ENDSESSION:
        if (wp) {
            DestroyWindow(w);
            client::recoverAll();
        }
        return 0;
    case WM_TIMER:
        if (wp == pressTick) edge.trackPress();
        else edge.check();
        return 0;
    case refresh:
        // Keep the original event, even if the same client regained focus by now.
        if (!wp || reinterpret_cast<HWND>(wp) != edge.failedShell) edge.failedShell = nullptr;
        if (wp && edge.target.bar && reinterpret_cast<HWND>(wp) != edge.target.shell)
            edge.detach();
        edge.check(true);
        return 0;
    }
    return DefWindowProcW(w, message, wp, lp);
}

void CALLBACK foreground(HWINEVENTHOOK, DWORD, HWND window, LONG, LONG, DWORD, DWORD) {
    PostMessageW(edge.hwnd, refresh, reinterpret_cast<WPARAM>(window), 0);
}

bool stopRequested(std::wstring_view args) {
    // Windows PowerShell 5 may append a space to Start-Process arguments.
    constexpr auto spaces = L" \t\r\n";
    const auto first = args.find_first_not_of(spaces);
    if (first == args.npos) return false;
    args = args.substr(first, args.find_last_not_of(spaces) - first + 1);
    return args.size() == 6 && !_wcsnicmp(args.data(), L"--stop", args.size());
}

// A successful --stop is a synchronization point for replacing the executable.
int notifyExisting(bool stop) {
    HWND existing{};
    for (int i = 0; i < 20 && !(existing = FindWindowW(windowClass, nullptr)); ++i) Sleep(25);
    if (!existing) return 5;
    const DWORD id = client::pid(existing);
    HANDLE process = OpenProcess(SYNCHRONIZE | PROCESS_QUERY_LIMITED_INFORMATION, FALSE, id);
    if (!process) return 5;
    wchar_t current[MAX_PATH]{}, other[MAX_PATH]{};
    DWORD n = ARRAYSIZE(other);
    const DWORD length = GetModuleFileNameW(nullptr, current, ARRAYSIZE(current));
    const bool same = length && length < ARRAYSIZE(current) &&
        QueryFullProcessImageNameW(process, 0, other, &n) && !_wcsicmp(current, other) &&
        client::pid(existing) == id && client::isClass(existing, windowClass);
    const bool sent = same && PostMessageW(existing, stop ? WM_CLOSE : refresh, 0, 0);
    const bool ok = sent && (!stop || WaitForSingleObject(process, 3000) == WAIT_OBJECT_0);
    CloseHandle(process);
    if (!ok) return 5;
    return !stop || client::recoverAll() ? 0 : 6;
}
} // namespace

_Use_decl_annotations_
int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR args, int) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    HANDLE lock = CreateMutexW(nullptr, FALSE, L"Local\\RdpDot.{7138F02D-94DA-41D3-9F19-BC61DBB6D8A5}");
    if (!lock) return 1;
    const bool running = GetLastError() == ERROR_ALREADY_EXISTS;
    const bool stop = stopRequested(args);
    if (running) return notifyExisting(stop);
    if (!client::recoverAll()) return 6;
    if (stop) return 0;

    Gdiplus::GdiplusStartupInput input;
    ULONG_PTR token{};
    if (Gdiplus::GdiplusStartup(&token, &input, nullptr) != Gdiplus::Ok) return 2;
    WNDCLASSW wc{};
    wc.hInstance = instance;
    wc.lpszClassName = windowClass;
    wc.lpfnWndProc = route;
    if (!RegisterClassW(&wc)) return 3;
    edge.hwnd = CreateWindowExW(WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW | WS_EX_LAYERED | WS_EX_TOPMOST,
        windowClass, L"RDP Dot", WS_POPUP,
        0, 0, 1, 1, nullptr, nullptr, instance, nullptr);
    if (!edge.hwnd || !SetTimer(edge.hwnd, tick, 150, nullptr)) return 4;
    // Out-of-context only. The timer covers same-window transitions and hook failure.
    HWINEVENTHOOK hook = SetWinEventHook(EVENT_SYSTEM_FOREGROUND, EVENT_SYSTEM_FOREGROUND,
        nullptr, foreground, 0, 0, WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS);
    edge.loadPosition();
    edge.check();
    MSG msg{};
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    edge.detach();
    if (hook) UnhookWinEvent(hook);
    const bool restored = client::recoverAll();
    Gdiplus::GdiplusShutdown(token);
    CloseHandle(lock);
    return restored ? 0 : 6;
}
