#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <objidl.h>
#include <vector>
#include "../src/Handle.h"

// This preview is drawn from the same pixels as the app. No user desktop data.
namespace {
using namespace Gdiplus;

bool preview(const wchar_t* path) {
    const CLSID png{0x557cf406, 0x1a04, 0x11d3, {0x9a,0x73,0,0,0xf8,0x1e,0xf3,0x2e}};
    Bitmap image(640, 152, PixelFormat32bppPARGB);
    {
        Graphics g(&image);
        g.Clear(Color(242, 243, 245));
        SolidBrush dark(Color(24, 25, 27));
        g.FillRectangle(&dark, 320, 0, 320, 152);
        for (int dx : {0, 320}) {
            const auto palette = Palette::neutral(dx == 0);
            auto draw = [&](Shape s, Health health, int x, int y) {
                std::vector<BYTE> pixels(4 * s.width() * s.height());
                if (!paint(pixels.data(), s, Part::outside, Part::outside, palette, health)) return false;
                Bitmap ctrl(s.width(), s.height(), 4 * s.width(), PixelFormat32bppPARGB, pixels.data());
                return g.DrawImage(&ctrl, dx + x - s.width()/2, y - s.height()/2, s.width(), s.height()) == Ok;
            };
            for (int i = 0; i < 5; ++i) {
                if (!draw({false, false, 168}, {unsigned(4 - i), 0}, 52 + 54 * i, 46)) return false;
            }
            if (!draw({true, dx != 0, 168}, {4, 42000}, 160, 105)) return false;
        }
    }
    return image.Save(path, &png) == Ok;
}
}

int wmain(int argc, wchar_t** argv) {
    if (argc != 2) return 2;
    Gdiplus::GdiplusStartupInput input;
    ULONG_PTR token{};
    if (Gdiplus::GdiplusStartup(&token, &input, nullptr) != Gdiplus::Ok) return 1;
    const bool ok = preview(argv[1]);
    Gdiplus::GdiplusShutdown(token);
    return ok ? 0 : 1;
}
