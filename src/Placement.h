#pragma once

#include "Handle.h"

// Save the ball's center, independently of the open panel's direction or size.
// 0..10000 represents a fraction of the whole monitor, including negative origins.
struct Placement {
    static constexpr int scale = 10000;
    int x = 0;
    int y = scale / 2;

    void load(const wchar_t* path) {
        auto read = [path](const wchar_t* key, int fallback) {
            const auto n = GetPrivateProfileIntW(L"edge", key, fallback, path);
            return n <= scale ? static_cast<int>(n) : fallback;
        };
        x = read(L"x", 0);
        y = read(L"y", scale / 2);
    }

    bool save(const wchar_t* path) const {
        wchar_t sx[16]{}, sy[16]{};
        _itow_s(x, sx, 10);
        _itow_s(y, sy, 10);
        return WritePrivateProfileStringW(L"edge", L"x", sx, path) &&
               WritePrivateProfileStringW(L"edge", L"y", sy, path);
    }

    static POINT clamp(POINT p, RECT screen, const Shape& s) {
        const LONG dx = std::min((screen.right - screen.left) / 2,
                                 static_cast<LONG>(s.radius() + s.px(8)));
        const LONG dy = std::min((screen.bottom - screen.top) / 2,
                                 static_cast<LONG>(s.panelRadius() + s.px(8)));
        return {std::clamp(p.x, screen.left + dx, screen.right - dx),
                std::clamp(p.y, screen.top + dy, screen.bottom - dy)};
    }

    POINT center(RECT screen, const Shape& s) const {
        return clamp({screen.left + MulDiv(x, screen.right - screen.left, scale),
                      screen.top + MulDiv(y, screen.bottom - screen.top, scale)}, screen, s);
    }

    void orient(RECT screen, Shape& s) const {
        const POINT p = center(screen, s);
        s.right = p.x - screen.left > screen.right - p.x;
        Shape expanded = s;
        expanded.open = expanded.details = true;
        const LONG space = s.right ? p.x - screen.left : screen.right - p.x;
        s.details = expanded.width() - expanded.radius() <= space;
    }

    void move(POINT cursor, POINT offset, RECT screen, const Shape& s) {
        const POINT p = clamp({cursor.x - offset.x, cursor.y - offset.y}, screen, s);
        x = MulDiv(p.x - screen.left, scale, screen.right - screen.left);
        y = MulDiv(p.y - screen.top, scale, screen.bottom - screen.top);
    }

    POINT origin(RECT screen, const Shape& s) const {
        const POINT p = center(screen, s);
        const POINT at = s.grip();
        return {p.x - at.x, p.y - at.y};
    }
};
