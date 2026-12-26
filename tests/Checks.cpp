#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#ifdef NDEBUG
#error The checks must be built with assertions enabled.
#endif
#include <windows.h>
#include <objidl.h>
#include <cassert>
#include <cstdio>
#include <utility>
#include <vector>
#include "../src/Client.h"
#include "../src/Placement.h"
#include "../src/TcpRtt.h"

namespace {
void geometry() {
    int count = 0;
    for (UINT dpi : {96u, 108u, 120u, 132u, 144u, 168u, 192u, 216u, 240u, 288u, 336u, 384u}) {
        for (RECT screen : {RECT{0, 0, 2560, 1600}, RECT{-1920, -100, 0, 980}}) {
            for (Placement pos : {Placement{0, 263}, Placement{10000, 0},
                                  Placement{5000, 5000}, Placement{9500, 10000}}) {
                Shape s{false, false, dpi};
                pos.orient(screen, s);
                const POINT center = pos.center(screen, s);
                for (bool open : {false, true}) {
                    s.open = open;
                    const auto top = pos.origin(screen, s);
                    assert(top.x >= screen.left && top.y >= screen.top);
                    assert(top.x + s.width() <= screen.right && top.y + s.height() <= screen.bottom);
                    assert(top.x + s.grip().x == center.x && top.y + s.grip().y == center.y);
                    assert(s.hit(s.grip()) == Part::grip);
                    assert(s.hit({0, 0}) == Part::outside);
                    if (open) {
                        assert(s.hit(s.button(Part::minimize)) == Part::minimize);
                        assert(s.hit(s.button(Part::window)) == Part::window);
                        const int labelX = s.right ? s.infoWidth()/2 : s.width() - s.infoWidth()/2;
                        assert(s.hit({labelX, s.height()/2}) == Part::info);
                        const int gap = s.right ? s.width() - 2 * s.radius() - 1 : 2 * s.radius();
                        assert(s.hit({gap, s.height()/2}) == Part::outside);
                        Shape compact = s;
                        compact.details = false;
                        for (Part action : {Part::minimize, Part::window}) {
                            assert(compact.button(action).x - compact.grip().x ==
                                   s.button(action).x - s.grip().x);
                            assert(compact.hit(compact.button(action)) == action);
                        }
                    }
                    std::vector<BYTE> pixels(4 * s.width() * s.height());
                    for (bool light : {true, false}) for (const Health health : {
                             Health{0, 0}, Health{1, 999000}, Health{2, 1234567},
                             Health{3, 750}, Health{4, 42000}}) {
                        const auto palette = Palette::neutral(light);
                        const auto hot = open ? (s.right ? Part::window : Part::minimize) : Part::outside;
                        assert(paint(pixels.data(), s, hot, light ? hot : Part::outside, palette, health));
                        for (int y = 0; y < s.height(); ++y) for (int x = 0; x < s.width(); ++x) {
                            const BYTE* argb = &pixels[4 * (y * s.width() + x)];
                            assert((argb[3] != 0) == (s.hit({x, y}) != Part::outside));
                            for (int i = 0; i < 3; ++i) assert(argb[i] <= argb[3]);
                        }
                        ++count;
                    }
                }
                const POINT cursor{screen.left + 320, screen.top + 280};
                pos.move(cursor, {3, -2}, screen, s);
                POINT moved = pos.center(screen, s);
                assert(moved.x == cursor.x - 3 && moved.y == cursor.y + 2);
            }
        }
    }
    Shape narrow{true, false, 384};
    Placement{5000, 5000}.orient({0, 0, 800, 600}, narrow);
    assert(!narrow.details && narrow.width() - narrow.radius() <= 400);
    std::printf("Passed %d layout and hit-test combinations.\n", count);
}

void latency() {
    tcp::Connection candidate{42};
    MIB_TCPROW_OWNER_PID v4{};
    v4.dwState = MIB_TCP_STATE_ESTAB;
    v4.dwOwningPid = 17;
    candidate.consider(v4);
    v4.dwOwningPid = candidate.pid;
    v4.dwState = MIB_TCP_STATE_TIME_WAIT;
    candidate.consider(v4);
    assert(candidate.matches == 0 && !candidate.sampleUs());
    v4.dwState = MIB_TCP_STATE_ESTAB;
    candidate.consider(v4);
    assert(candidate.matches == 1 && candidate.v4.dwState == MIB_TCP_STATE_ESTAB);
    MIB_TCP6ROW_OWNER_PID v6{};
    v6.dwState = MIB_TCP_STATE_ESTAB;
    v6.dwOwningPid = candidate.pid;
    v6.dwRemoteScopeId = 7;
    v6.ucRemoteAddr[15] = 1;
    candidate.consider(v6);
    assert(candidate.matches == 2 && !candidate.sampleUs());
    tcp::Connection single{42};
    single.consider(v6);
    assert(single.matches == 1 && single.v6.State == MIB_TCP_STATE_ESTAB &&
           single.v6.dwRemoteScopeId == 7 && single.v6.RemoteAddr.u.Byte[15] == 1);
    single.consider(v6);
    assert(!single.sampleUs());
    TCP_ESTATS_FINE_RTT_RW_v0 rw{TRUE};
    TCP_ESTATS_FINE_RTT_ROD_v0 data{1000, 61000, 29000, 42500};
    assert(tcp::fineRttUs(NO_ERROR, rw, data) == 42500);
    assert(!tcp::fineRttUs(ERROR_ACCESS_DENIED, rw, data));
    assert(!tcp::fineRttUs(NO_ERROR, {}, data));
    data.SumRtt = 99000;
    assert(!tcp::fineRttUs(NO_ERROR, rw, data));
    wchar_t text[24]{};
    for (const auto& [us, expected] : {std::pair{0u, L"TCP —"}, {750u, L"TCP <1 ms"},
         {42500u, L"TCP 43 ms"}, {999499u, L"TCP 999 ms"}, {999500u, L"TCP 1.0 s"},
         {1234567u, L"TCP 1.2 s"}, {41000000u, L"TCP 41 s"}}) {
        Health{4, us}.label(text);
        assert(!wcscmp(text, expected));
    }
    std::puts("Passed TCP selection, unavailable data and latency formatting checks.");
}

// Exercise only private hidden windows. The tests never enumerate real RDP sessions.
HWND addControls(HWND w) {
    HWND t = CreateWindowExW(0, TOOLBARCLASSNAMEW, nullptr, WS_CHILD, 0, 0, 0, 0,
                             w, nullptr, GetModuleHandleW(nullptr), nullptr);
    assert(t && !client::controls(w));
    SendMessageW(t, TB_BUTTONSTRUCTSIZE, sizeof(TBBUTTON), 0);
    TBBUTTON buttons[3]{};
    for (int i = 0; i < 3; ++i) {
        buttons[i].idCommand = i;
        buttons[i].fsState = TBSTATE_ENABLED;
    }
    assert(SendMessageW(t, TB_ADDBUTTONS, ARRAYSIZE(buttons), reinterpret_cast<LPARAM>(buttons)));
    assert(client::controls(w));
    return t;
}

void backgroundSessions() {
    const auto instance = GetModuleHandleW(nullptr);
    constexpr auto shellClass = L"TscShellContainerClass";
    constexpr auto barClass = L"BBarWindowClass";
    for (const auto name : {shellClass, barClass}) {
        WNDCLASSW wc{};
        wc.hInstance = instance;
        wc.lpszClassName = name;
        wc.lpfnWndProc = DefWindowProcW;
        assert(RegisterClassW(&wc));
    }
    auto session = [=](DWORD style) {
        HWND shell = CreateWindowExW(WS_EX_NOACTIVATE, shellClass, L"", WS_POPUP | style,
                                     0, 0, 800, 600, nullptr, nullptr, instance, nullptr);
        HWND bar = CreateWindowExW(WS_EX_NOACTIVATE, barClass, L"", WS_POPUP,
                                   0, 0, 200, 60, shell, nullptr, instance, nullptr);
        client::Target t{shell, bar, GetCurrentProcessId()};
        assert(t.valid() && !IsWindowVisible(shell) && !IsWindowVisible(bar));
        return t;
    };
    auto masked = [](HWND bar) {
        int kind{};
        assert(client::region(bar, kind));
        return kind == NULLREGION && GetPropW(bar, client::marker);
    };
    const auto first = session(WS_MINIMIZE);
    const auto second = session(WS_MINIMIZE);
    const auto normal = session(0);
    HWND child = addControls(normal.bar);
    // Focus can leave before minimization. Keyboard access to the bar wins.
    assert(client::backgroundBar(normal.shell, normal.bar, first.shell, true));
    for (HWND fg : {normal.shell, normal.bar, child})
        assert(!client::backgroundBar(normal.shell, normal.bar, fg, true));
    assert(!client::backgroundBar(normal.shell, normal.bar, first.shell, false));
    assert(client::backgroundBar(first.shell, first.bar, first.shell, false));
    first.syncInactive();
    assert(!masked(first.bar)); // no recognized toolbar yet
    HWND disabled = addControls(first.bar);
    SendMessageW(disabled, TB_ENABLEBUTTON, 0, FALSE);
    assert(!client::controls(first.bar));
    addControls(second.bar);
    first.syncInactive(); // already minimized on startup
    assert(masked(first.bar));
    assert(first.leaveOverlay() && masked(first.bar));
    second.syncInactive();
    assert(masked(second.bar) && masked(first.bar));
    assert(SetWindowRgn(first.bar, nullptr, FALSE));
    first.syncInactive(); // client reset the region
    assert(masked(first.bar));
    assert(client::mask(normal.bar) && normal.leaveOverlay() && !masked(normal.bar));
    assert(first.unmask() && !masked(first.bar) && masked(second.bar));
    assert(second.unmask() && !masked(second.bar));
    first.syncInactive();
    assert(masked(first.bar));
    assert(SetWindowRgn(first.bar, CreateRectRgn(1, 1, 20, 20), FALSE));
    first.syncInactive();
    int kind{};
    assert(!GetPropW(first.bar, client::marker) && client::region(first.bar, kind) && kind == SIMPLEREGION);
    assert(SetWindowRgn(first.bar, CreateRectRgn(0, 0, 0, 0), FALSE));
    assert(first.unmask() && client::region(first.bar, kind) && kind == NULLREGION);
    for (const auto& target : {first, second, normal}) assert(DestroyWindow(target.shell));
    assert(UnregisterClassW(barClass, instance) && UnregisterClassW(shellClass, instance));
    std::puts("Passed focus changes, minimized startup, independent bars and restoration.");
}

void nativeWindows() {
    HINSTANCE instance = GetModuleHandleW(nullptr);
    HWND w = CreateWindowExW(0, L"Static", L"", WS_POPUP, 0, 0, 200, 60,
                             nullptr, nullptr, instance, nullptr);
    assert(w);
    int kind{};
    assert(client::region(w, kind) && kind == ERROR);
    assert(client::mask(w) && client::mask(w));
    assert(client::region(w, kind) && kind == NULLREGION);
    assert(client::release(w) && client::release(w));
    assert(client::region(w, kind) && kind == ERROR && !GetPropW(w, client::marker));
    assert(SetWindowRgn(w, CreateRectRgn(0, 0, 0, 0), FALSE));
    assert(!client::mask(w) && client::release(w));
    assert(client::region(w, kind) && kind == NULLREGION);
    assert(SetWindowRgn(w, nullptr, FALSE) && client::mask(w));
    assert(SetWindowRgn(w, CreateRectRgn(8, 8, 32, 32), FALSE));
    assert(client::release(w) && !client::mask(w));
    assert(client::region(w, kind) && kind == SIMPLEREGION);

    INITCOMMONCONTROLSEX init{sizeof(init), ICC_BAR_CLASSES};
    assert(InitCommonControlsEx(&init));
    HWND t = addControls(w);
    SendMessageW(t, TB_ENABLEBUTTON, 1, FALSE);
    assert(!client::controls(w));
    SendMessageW(t, TB_ENABLEBUTTON, 1, TRUE);
    SendMessageW(t, TB_HIDEBUTTON, 0, TRUE);
    assert(!client::controls(w));
    client::Target invalid{w, t, GetCurrentProcessId()};
    assert(!invalid.valid() && !invalid.dispatch(client::Action::restore));
    assert(!invalid.dispatch(client::Action::minimize));
    assert(!client::quality(w));
    HWND status = CreateWindowExW(0, TOOLBARCLASSNAMEW, nullptr, WS_CHILD, 0, 0, 0, 0,
                                 w, nullptr, instance, nullptr);
    assert(status);
    SendMessageW(status, TB_BUTTONSTRUCTSIZE, sizeof(TBBUTTON), 0);
    TBBUTTON icons[5]{};
    const int ids[] = {4, 5, 6, 3, 7};
    for (int i = 0; i < 5; ++i) {
        icons[i].idCommand = ids[i];
        icons[i].fsState = TBSTATE_ENABLED;
    }
    for (int image = 3; image <= 8; ++image) {
        icons[2].iBitmap = image;
        assert(SendMessageW(status, TB_ADDBUTTONS, ARRAYSIZE(icons), reinterpret_cast<LPARAM>(icons)));
        assert(client::quality(w) == (image < 8 ? unsigned(image - 3) : 0));
        SendMessageW(status, TB_HIDEBUTTON, 6, TRUE);
        assert(!client::quality(w));
        SendMessageW(status, TB_HIDEBUTTON, 6, FALSE);
        SendMessageW(status, TB_ENABLEBUTTON, 6, FALSE);
        assert(!client::quality(w));
        for (int i = 0; i < 5; ++i) assert(SendMessageW(status, TB_DELETEBUTTON, 0, 0));
    }
    icons[2].iBitmap = 7;
    std::swap(icons[0], icons[1]);
    assert(SendMessageW(status, TB_ADDBUTTONS, ARRAYSIZE(icons), reinterpret_cast<LPARAM>(icons)));
    assert(!client::quality(w));
    DestroyWindow(w);
    std::puts("Passed restoration, foreign regions, toolbar state, quality and target checks.");
}
} // namespace

int main() {
    Gdiplus::GdiplusStartupInput input;
    ULONG_PTR token{};
    if (Gdiplus::GdiplusStartup(&token, &input, nullptr) != Gdiplus::Ok) return 1;
    geometry();
    latency();
    nativeWindows();
    backgroundSessions();
    Gdiplus::GdiplusShutdown(token);
    return 0;
}
