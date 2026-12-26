#pragma once

#include <gdiplus.h>
#include <algorithm>
#include <cmath>
#include <cwchar>

enum class Part { outside, grip, info, minimize, window };

struct Health {
    unsigned bars{}; // Zero means the native client has no usable rating.
    ULONG tcpUs{};

    void label(wchar_t (&text)[24]) const {
        if (!tcpUs) wcscpy_s(text, L"TCP —");
        else if (tcpUs < 1000) wcscpy_s(text, L"TCP <1 ms");
        else if (tcpUs < 999500) swprintf_s(text, L"TCP %lu ms", (tcpUs + 500) / 1000);
        else if (tcpUs < 10000000) swprintf_s(text, L"TCP %.1f s", tcpUs / 1000000.);
        else swprintf_s(text, L"TCP %.0f s", tcpUs / 1000000.);
    }
};

struct Capsule {
    int x, y, halfWidth, radius;

    // Distance from the pixel center to the boundary, positive inside.
    float inset(POINT pt) const {
        const float dx = std::max(0.f, std::abs(pt.x + .5f - x) - (halfWidth - radius));
        const float dy = pt.y + .5f - y;
        return radius - std::sqrt(dx * dx + dy * dy);
    }
};

struct Shape {
    bool open = false;
    bool right = false; // The dot is on the right when the controls open left.
    UINT dpi = 96;
    bool details = true;

    int px(int dip) const { return MulDiv(dip, static_cast<int>(dpi), 96); }
    int radius() const { return std::max(10, px(9)); }
    int panelRadius() const { return std::max(radius(), px(11)); }
    int slot() const { return px(24); }
    int infoWidth() const { return details ? 2 * px(36) : 0; }
    int width() const { return 2 * radius() + (open ? px(3) + 2 * slot() + infoWidth() : 0); }
    int height() const { return 2 * (open ? panelRadius() : radius()); }

    POINT grip() const {
        return {open && right ? width() - radius() : radius(), height() / 2};
    }
    Capsule ball() const { return {grip().x, grip().y, radius(), radius()}; }
    Capsule panel() const {
        const int half = slot() + infoWidth() / 2;
        return {right ? half : width() - half, height() / 2, half, panelRadius()};
    }
    // Keep the original controls next to the dot, even as the reading changes.
    int divider() const { return right ? infoWidth() : width() - infoWidth(); }
    int buttonsX() const { return divider() + (right ? slot() : -slot()); }
    POINT button(Part item) const {
        return {buttonsX() - slot() / 2 + (item == Part::window ? slot() : 0), height() / 2};
    }
    Part hit(POINT pt) const {
        if (ball().inset(pt) > -.5f) return Part::grip;
        if (!open || panel().inset(pt) <= -.5f) return Part::outside;
        if (right ? pt.x < divider() : pt.x >= divider()) return Part::info;
        return pt.x < buttonsX() ? Part::minimize : Part::window;
    }
};

struct Palette {
    Gdiplus::Color face, ink, border, hover, down;
    Gdiplus::Color good, fair, weak;
    bool contrast = false;

    static Palette neutral(bool light) {
        using Gdiplus::Color;
        if (light) return {Color(249,249,249), Color(38,38,38), Color(176,176,176),
                           Color(234,234,234), Color(218,218,218),
                           Color(12,119,81), Color(162,91,0), Color(190,51,49)};
        return {Color(42,42,42), Color(248,248,248), Color(99,99,99),
                Color(61,61,61), Color(77,77,77),
                Color(111,216,164), Color(255,197,100), Color(255,141,137)};
    }

    static Palette system() {
        HIGHCONTRASTW hc{};
        hc.cbSize = sizeof(hc);
        if (SystemParametersInfoW(SPI_GETHIGHCONTRAST, sizeof(hc), &hc, 0) &&
            (hc.dwFlags & HCF_HIGHCONTRASTON)) {
            Gdiplus::Color bg, fg;
            bg.SetFromCOLORREF(GetSysColor(COLOR_WINDOW));
            fg.SetFromCOLORREF(GetSysColor(COLOR_WINDOWTEXT));
            return {bg, fg, fg, bg, bg, fg, fg, fg, true};
        }
        DWORD light = 1, bytes = sizeof(light);
        auto result = RegGetValueW(HKEY_CURRENT_USER,
            L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
            L"AppsUseLightTheme", RRF_RT_REG_DWORD, nullptr, &light, &bytes);
        return neutral(result != ERROR_SUCCESS || light != 0);
    }
};

// A layered window intercepts even nearly transparent pixels. Never draw a
// shadow outside the hit area. Use the same distance function for both.
inline void surface(BYTE* pixels, int stride, Capsule c, Gdiplus::Color fill,
                    Gdiplus::Color edge, int opacity) {
    for (int y = c.y - c.radius; y < c.y + c.radius; ++y) {
        for (int x = c.x - c.halfWidth; x < c.x + c.halfWidth; ++x) {
            const float d = c.inset({x, y});
            if (d <= -.5f) continue;
            const float inside = std::clamp(d - .5f, 0.f, 1.f);
            const int a = std::max(1, int(opacity * std::min(1.f, d + .5f) + .5f));
            auto mix = [&](int fg, int bg) {
                return static_cast<BYTE>((bg + inside * (fg - bg)) * a / 255.f + .5f);
            };
            BYTE* dst = pixels + (y * stride + x) * 4;
            dst[0] = mix(fill.GetB(), edge.GetB());
            dst[1] = mix(fill.GetG(), edge.GetG());
            dst[2] = mix(fill.GetR(), edge.GetR());
            dst[3] = static_cast<BYTE>(a);
        }
    }
}

inline void signalBars(Gdiplus::Graphics& g, const Shape& s, const Palette& colors, unsigned bars) {
    using namespace Gdiplus;
    const auto center = s.grip();
    const REAL r = static_cast<REAL>(s.radius());
    const REAL weight = std::round(.18f * r);
    Pen bar(colors.ink, weight);
    bar.SetStartCap(LineCapRound);
    bar.SetEndCap(LineCapRound);
    if (!bars) {
        g.DrawLine(&bar, center.x - .32f * r, REAL(center.y), center.x + .32f * r, REAL(center.y));
        return;
    }
    const auto active = bars >= 3 ? colors.good : bars == 2 ? colors.fair : colors.weak;
    const REAL step = std::round(.32f * r);
    const REAL x0 = std::floor(center.x - 1.5f * step - weight / 2.f) + weight / 2.f;
    const REAL bottom = center.y + std::round(.43f * r) - weight / 2.f;
    for (unsigned i = 0; i < 4; ++i) {
        if (i >= bars && colors.contrast) break;
        bar.SetColor(i < bars ? active : colors.border);
        const REAL x = x0 + step * i;
        const REAL h = std::round(r * (.32f + i * .22f));
        g.DrawLine(&bar, x, bottom - h + weight, x, bottom);
    }
}

inline void reading(Gdiplus::Graphics& g, const Shape& s, const Palette& colors, Health health) {
    using namespace Gdiplus;
    const int inset = s.px(5);
    SolidBrush line(colors.border);
    g.FillRectangle(&line, s.divider(), inset, std::max(1, s.px(1) / 2), s.height() - 2 * inset);

    wchar_t text[24]{};
    health.label(text);
    const Font font(L"Segoe UI", REAL(s.px(11)), FontStyleRegular, UnitPixel);
    StringFormat format(StringFormat::GenericTypographic());
    format.SetAlignment(StringAlignmentCenter);
    format.SetLineAlignment(StringAlignmentCenter);
    format.SetFormatFlags(StringFormatFlagsNoWrap);
    const RectF area(REAL(s.right ? 0 : s.divider()), 0.f, REAL(s.infoWidth()), REAL(s.height()));
    SolidBrush ink(colors.ink);
    g.SetTextRenderingHint(TextRenderingHintAntiAliasGridFit);
    g.DrawString(text, -1, &font, area, &format, &ink);
}

inline bool paint(BYTE* pixels, const Shape& s, Part hot, Part held, const Palette& colors,
                  Health health) {
    using namespace Gdiplus;
    const bool lit = s.open || hot == Part::grip;
    const auto fill = held == Part::grip ? colors.down : lit ? colors.hover : colors.face;
    std::fill_n(pixels, 4 * s.width() * s.height(), BYTE{0});
    surface(pixels, s.width(), s.ball(), fill, colors.border, lit ? 255 : 230);
    if (s.open) surface(pixels, s.width(), s.panel(), colors.face, colors.border, 255);

    Bitmap bitmap(s.width(), s.height(), 4 * s.width(), PixelFormat32bppPARGB, pixels);
    Graphics g(&bitmap);
    if (g.GetLastStatus() != Ok) return false;
    g.SetSmoothingMode(SmoothingModeAntiAlias);
    g.SetPixelOffsetMode(PixelOffsetModeHalf);
    signalBars(g, s, colors, health.bars);
    if (!s.open) return g.GetLastStatus() == Ok;
    if (s.details) reading(g, s, colors, health);
    const REAL r = static_cast<REAL>(s.radius());
    Pen icon(colors.ink, std::max(1.35f, r * .106f));
    icon.SetLineJoin(LineJoinRound);
    const REAL a = std::max(4.5f, std::round(.43f * r));
    for (Part item : {Part::minimize, Part::window}) {
        const POINT p = s.button(item);
        const REAL x = static_cast<REAL>(p.x), y = static_cast<REAL>(p.y);
        if (hot == item) {
            const REAL h = s.panelRadius() * .81f;
            SolidBrush highlight(held == item ? colors.down : colors.hover);
            g.FillEllipse(&highlight, x - h, y - h, 2.f * h, 2.f * h);
        }
        if (item == Part::minimize) {
            g.DrawLine(&icon, x - a, y + 1.f, x + a, y + 1.f);
        } else {
            const REAL b = std::round(.42f * a);
            g.DrawRectangle(&icon, x - a, y - b, a + b, a + b);
            const PointF rear[] = {{x - b, y - a + 1.f}, {x - b, y - a},
                                   {x + a, y - a}, {x + a, y + b}, {x + a - 1.f, y + b}};
            g.DrawLines(&icon, rear, ARRAYSIZE(rear));
        }
    }
    return g.GetLastStatus() == Ok;
}
