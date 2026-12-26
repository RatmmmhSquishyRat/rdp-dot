#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#ifdef NDEBUG
#error The checks must be built with assertions enabled.
#endif
#include <windows.h>
#include <objidl.h>
#include <cassert>
#include <cstdio>
#include <vector>
#include "../src/Client.h"
#include "../src/Placement.h"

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
                    }
                    std::vector<BYTE> pixels(4 * s.width() * s.height());
                    for (bool light : {true, false}) {
                        const auto palette = Palette::neutral(light);
                        const auto hot = open ? (s.right ? Part::window : Part::minimize) : Part::outside;
                        assert(paint(pixels.data(), s, hot, light ? hot : Part::outside, palette));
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
    std::printf("Passed %d layout and hit-test combinations.\n", count);
}

// Exercise only private hidden windows. The tests never enumerate real RDP sessions.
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
    HWND t = CreateWindowExW(0, TOOLBARCLASSNAMEW, nullptr, WS_CHILD, 0, 0, 0, 0,
                             w, nullptr, instance, nullptr);
    assert(t && !client::controls(w));
    SendMessageW(t, TB_BUTTONSTRUCTSIZE, sizeof(TBBUTTON), 0);
    TBBUTTON buttons[3]{};
    for (int i = 0; i < 3; ++i) {
        buttons[i].idCommand = i;
        buttons[i].fsState = TBSTATE_ENABLED;
    }
    assert(SendMessageW(t, TB_ADDBUTTONS, ARRAYSIZE(buttons), reinterpret_cast<LPARAM>(buttons)));
    assert(client::controls(w));
    SendMessageW(t, TB_ENABLEBUTTON, 1, FALSE);
    assert(!client::controls(w));
    SendMessageW(t, TB_ENABLEBUTTON, 1, TRUE);
    SendMessageW(t, TB_HIDEBUTTON, 0, TRUE);
    assert(!client::controls(w));
    client::Target invalid{w, t, GetCurrentProcessId()};
    assert(!invalid.valid() && !invalid.dispatch(client::Action::restore));
    assert(!invalid.dispatch(client::Action::minimize));
    DestroyWindow(w);
    std::puts("Passed restoration, foreign regions, toolbar state and target checks.");
}
} // namespace

int main() {
    Gdiplus::GdiplusStartupInput input;
    ULONG_PTR token{};
    if (Gdiplus::GdiplusStartup(&token, &input, nullptr) != Gdiplus::Ok) return 1;
    geometry();
    nativeWindows();
    Gdiplus::GdiplusShutdown(token);
    return 0;
}
