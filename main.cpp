#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cwchar>
#include <cwctype>
#include <map>
#include <random>
#include <string>
#include <vector>
#include "scores.hpp"
#include "yard.hpp"

namespace {

namespace tg = truck_game;
using Clock = std::chrono::steady_clock;

constexpr int top_bar = 66;
constexpr int bottom_bar = 58;
constexpr int view_top = top_bar;
constexpr int view_bottom = tg::canvas_height - bottom_bar;
constexpr int view_height = view_bottom - view_top;

tg::LevelConfig current_config;
tg::Level current_level;
tg::Mission mission;
tg::Rig rig;
tg::Input input;
Clock::time_point last_tick = Clock::now();
float pending_seconds = 0.0f;
bool focused = false;
bool moving = false;
tg::MovementBlock movement_block = tg::MovementBlock::none;
int zoom_mode = 1;
float camera_x = 0.0f;
float camera_y = 0.0f;
tg::BestTimes best_times;
std::wstring scores_path;
std::wstring scores_status;
bool scores_error = false;
bool scores_warning = false;
bool scores_dirty = false;
bool last_run_record = false;
bool show_scores = false;
int scores_selected = 0;
int scores_scroll = 0;
constexpr int scores_rows = 12;
bool entering_code = false;
bool show_objectives = true;
bool swallow_char = false;
std::wstring code_text;
HWND main_window = nullptr;
HFONT title_font = nullptr;
HFONT code_font = nullptr;
HFONT body_font = nullptr;
HFONT small_font = nullptr;
HFONT sign_font = nullptr;
HFONT door_font = nullptr;
std::wstring notice;
Clock::time_point notice_until{};

// ------------------------------------------------------------ helpers

void show_notice(const std::wstring& text) {
    notice = text;
    notice_until = Clock::now() + std::chrono::seconds(5);
}

std::wstring format_time(float seconds) {
    const int minutes = static_cast<int>(seconds / 60.0f);
    wchar_t text[32];
    std::swprintf(text, 32, L"%d:%05.2f", minutes, seconds - 60.0f * static_cast<float>(minutes));
    return text;
}

std::wstring format_ms(std::uint32_t ms) { return format_time(static_cast<float>(ms) / 1000.0f); }

std::wstring current_code() { return tg::level_code(current_level.config); }

const wchar_t* rig_name(tg::VehicleType type) {
    switch (type) {
    case tg::VehicleType::semi: return L"Semitruck + semitrailer";
    case tg::VehicleType::full: return L"Truck + full trailer";
    default: return L"Truck + center-axle trailer";
    }
}

const wchar_t* size_name(tg::YardSize size) {
    switch (size) {
    case tg::YardSize::small: return L"Small yard";
    case tg::YardSize::large: return L"Large yard";
    default: return L"Medium yard";
    }
}

void box(HDC dc, int x, int y, int width, int height, COLORREF color, int radius = 0) {
    HBRUSH brush = CreateSolidBrush(color);
    HGDIOBJ old_brush = SelectObject(dc, brush);
    HGDIOBJ old_pen = SelectObject(dc, GetStockObject(NULL_PEN));
    if (radius > 0) {
        RoundRect(dc, x, y, x + width, y + height, radius, radius);
    } else {
        Rectangle(dc, x, y, x + width + 1, y + height + 1);
    }
    SelectObject(dc, old_pen);
    SelectObject(dc, old_brush);
    DeleteObject(brush);
}

int px(float value) { return static_cast<int>(std::lround(value)); }

void fill(HDC dc, float left, float top, float right, float bottom, COLORREF color, int radius = 0) {
    box(dc, px(left), px(top), px(right - left), px(bottom - top), color, radius);
}

void fill(HDC dc, const tg::Rect& r, COLORREF color, int radius = 0) {
    fill(dc, r.left, r.top, r.right, r.bottom, color, radius);
}

void disc(HDC dc, float cx, float cy, float radius, COLORREF color) {
    HBRUSH brush = CreateSolidBrush(color);
    HGDIOBJ old_brush = SelectObject(dc, brush);
    HGDIOBJ old_pen = SelectObject(dc, GetStockObject(NULL_PEN));
    Ellipse(dc, px(cx - radius), px(cy - radius), px(cx + radius) + 1, px(cy + radius) + 1);
    SelectObject(dc, old_pen);
    SelectObject(dc, old_brush);
    DeleteObject(brush);
}

void frame(HDC dc, float left, float top, float right, float bottom, float width, COLORREF color) {
    fill(dc, left, top, right, top + width, color);
    fill(dc, left, bottom - width, right, bottom, color);
    fill(dc, left, top, left + width, bottom, color);
    fill(dc, right - width, top, right, bottom, color);
}

void label(HDC dc, int x, int y, const std::wstring& text, HFONT font, COLORREF color,
           UINT align = TA_LEFT) {
    HGDIOBJ previous = SelectObject(dc, font);
    SetTextColor(dc, color);
    const UINT old_align = SetTextAlign(dc, align | TA_TOP);
    TextOutW(dc, x, y, text.c_str(), static_cast<int>(text.size()));
    SetTextAlign(dc, old_align);
    SelectObject(dc, previous);
}

void panel(HDC dc, int x, int y, int width, int height) {
    box(dc, x + 3, y + 4, width, height, RGB(10, 16, 22), 16);
    box(dc, x, y, width, height, RGB(24, 36, 46), 16);
}

void progress_bar(HDC dc, int x, int y, int width, int height, float fraction, COLORREF color) {
    box(dc, x, y, width, height, RGB(44, 58, 70), height);
    const int filled = static_cast<int>(static_cast<float>(width) * std::clamp(fraction, 0.0f, 1.0f));
    if (filled > 0) box(dc, x, y, std::max(filled, height), height, color, height);
}

// ------------------------------------------------------------ cargo

enum class CargoShape { boxes, rolls, strips, drums };

struct CargoLook {
    COLORREF color;
    COLORREF accent;
    CargoShape shape;
};

const CargoLook* cargo_look(tg::Load load) {
    using S = CargoShape;
    static const CargoLook looks[tg::site_count][2] = {
        {{RGB(222, 168, 96), RGB(160, 112, 58), S::boxes}, {RGB(140, 170, 196), RGB(92, 120, 148), S::boxes}},
        {{RGB(236, 236, 226), RGB(176, 172, 160), S::rolls}, {RGB(212, 196, 156), RGB(160, 144, 110), S::boxes}},
        {{RGB(170, 182, 190), RGB(84, 96, 106), S::rolls}, {RGB(150, 92, 62), RGB(98, 62, 44), S::boxes}},
        {{RGB(226, 190, 128), RGB(176, 136, 80), S::strips}, {RGB(128, 140, 156), RGB(84, 96, 110), S::boxes}},
        {{RGB(52, 112, 182), RGB(30, 70, 120), S::drums}, {RGB(232, 236, 232), RGB(150, 160, 164), S::boxes}},
        {{RGB(214, 232, 244), RGB(140, 170, 196), S::boxes}, {RGB(196, 160, 112), RGB(146, 112, 72), S::boxes}},
    };
    if (load == tg::Load::empty) return nullptr;
    return &looks[static_cast<int>(current_level.site)][load == tg::Load::inbound_cargo ? 1 : 0];
}

void draw_cargo(HDC dc, int left, int top, int width, int height, const CargoLook& look) {
    switch (look.shape) {
    case CargoShape::boxes: {
        const int cell = (width - 4) / 2;
        for (int y = top + 2; y + cell <= top + height; y += cell + 2) {
            for (int c = 0; c < 2; ++c) {
                box(dc, left + 1 + c * (cell + 2), y, cell, cell, look.accent, 3);
                box(dc, left + 3 + c * (cell + 2), y + 2, cell - 4, cell - 4, look.color, 2);
            }
        }
        break;
    }
    case CargoShape::rolls: {
        const float r = static_cast<float>(width - 4) / 4.0f;
        for (float y = static_cast<float>(top) + r + 1; y + r <= static_cast<float>(top + height); y += 2 * r + 1) {
            for (int c = 0; c < 2; ++c) {
                const float cx = static_cast<float>(left) + 2 + r + static_cast<float>(c) * 2 * r;
                disc(dc, cx, y, r, look.accent);
                disc(dc, cx, y, r - 2, look.color);
                disc(dc, cx, y, r * 0.3f, look.accent);
            }
        }
        break;
    }
    case CargoShape::strips:
        for (int s = 0; s < 4; ++s) {
            const int w = (width - 2) / 4;
            box(dc, left + 1 + s * w, top + 2, w - 2, height - 4, look.accent, 2);
            box(dc, left + 2 + s * w, top + 3, w - 4, height - 6, look.color, 2);
        }
        break;
    case CargoShape::drums: {
        const float r = static_cast<float>(width - 2) / 6.0f;
        for (float y = static_cast<float>(top) + r + 1; y + r <= static_cast<float>(top + height); y += 2 * r) {
            for (int c = 0; c < 3; ++c) {
                const float cx = static_cast<float>(left) + 1 + r + static_cast<float>(c) * 2 * r;
                disc(dc, cx, y, r - 0.5f, look.color);
                disc(dc, cx, y, r * 0.35f, look.accent);
            }
        }
        break;
    }
    }
}

// ------------------------------------------------------------ vehicles

bool push_transform(HDC dc, float x, float y, float heading, int& saved) {
    saved = SaveDC(dc);
    if (!saved) return false;
    const float c = std::cos(heading);
    const float s = std::sin(heading);
    const XFORM rotation{c, s, -s, c, x, y};
    return ModifyWorldTransform(dc, &rotation, MWT_LEFTMULTIPLY) != FALSE;
}

// ------------------------------------------------------------ display orientation
// The simulation keeps the docks on the north wall; each level is shown turned by its
// seeded quarter turn, so docks (and the gate) can face any side of the screen. Driving
// is vehicle-relative, so the rotation changes nothing about the physics.

struct Display {
    float c = 1.0f, s = 0.0f;   // exact quarter-turn rotation
    float dx = 0.0f, dy = 0.0f; // puts the rotated yard + road at (0, 0)
    float width = 0.0f, height = 0.0f;
    float angle = 0.0f;

    tg::Point to_screen(tg::Point p) const { return {c * p.x - s * p.y + dx, s * p.x + c * p.y + dy}; }
    tg::Point from_screen(tg::Point p) const {
        const float x = p.x - dx;
        const float y = p.y - dy;
        return {c * x + s * y, -s * x + c * y};
    }
    // Display rect of an axis-aligned world rect.
    tg::Rect to_screen(float left, float top, float right, float bottom) const {
        const tg::Point a = to_screen({left, top});
        const tg::Point b = to_screen({right, bottom});
        return {std::min(a.x, b.x), std::min(a.y, b.y), std::max(a.x, b.x), std::max(a.y, b.y)};
    }
    XFORM xform() const { return {c, s, -s, c, dx, dy}; }
};

Display display_frame() {
    static const float turns[4][2] = {{1, 0}, {0, 1}, {-1, 0}, {0, -1}};
    const int k = current_level.rotation & 3;
    Display d;
    d.c = turns[k][0];
    d.s = turns[k][1];
    d.angle = static_cast<float>(k) * tg::pi / 2;
    const tg::Bounds b = tg::outer_bounds(current_level);
    const tg::Rect r = d.to_screen(b.left, b.top, b.right, b.bottom);
    d.dx = -r.left;
    d.dy = -r.top;
    d.width = r.right - r.left;
    d.height = r.bottom - r.top;
    return d;
}

// World text that stays readable however the yard is turned: upright text is always
// level on screen; otherwise it runs along the world (e.g. a sign along its building)
// but is never upside down. (x, y) is the text's top centre in world space.
void world_label(HDC dc, float x, float y, const std::wstring& text, HFONT font, COLORREF color,
                 bool upright = true) {
    const float k = static_cast<float>(current_level.rotation & 3);
    const float turn = upright ? -k * tg::pi / 2 : (k == 2 ? tg::pi : 0.0f);
    if (turn == 0.0f) {
        label(dc, px(x), px(y), text, font, color, TA_CENTER);
        return;
    }
    HGDIOBJ previous = SelectObject(dc, font);
    SIZE size{};
    GetTextExtentPoint32W(dc, text.c_str(), static_cast<int>(text.size()), &size);
    SelectObject(dc, previous);
    const float half = static_cast<float>(size.cy) / 2;
    int saved = 0;
    if (push_transform(dc, x, y + half, turn, saved)) label(dc, 0, px(-half), text, font, color, TA_CENTER);
    if (saved) RestoreDC(dc, saved);
}

void draw_truck_body(HDC dc, tg::VehicleType type, const CargoLook* cargo) {
    const bool semi = type == tg::VehicleType::semi;
    const bool full = type == tg::VehicleType::full;
    const int rear = static_cast<int>(tg::truck_rear(type));
    box(dc, -23, -40, 54, rear + 44, RGB(28, 37, 43), 14);
    box(dc, -28, 19, 10, 23, RGB(18, 25, 34), 4);
    box(dc, 18, 19, 10, 23, RGB(18, 25, 34), 4);
    if (semi) {
        box(dc, -28, 44, 10, 23, RGB(18, 25, 34), 4);
        box(dc, 18, 44, 10, 23, RGB(18, 25, 34), 4);
    }
    box(dc, -22, -45, 44, 37,
        semi ? RGB(55, 164, 159) : full ? RGB(107, 156, 80) : RGB(232, 90, 62), 9);
    box(dc, -16, -34, 32, 13, RGB(164, 220, 226), 4);
    box(dc, -13, -32, 5, 9, RGB(216, 242, 240), 2);
    box(dc, -20, -45, 9, 5, RGB(255, 232, 157), 2);
    box(dc, 11, -45, 9, 5, RGB(255, 232, 157), 2);
    box(dc, -25, -18, 6, 9, semi ? RGB(77, 191, 181) : RGB(239, 121, 84), 2);
    box(dc, 19, -18, 6, 9, semi ? RGB(77, 191, 181) : RGB(239, 121, 84), 2);
    if (semi) {
        box(dc, -20, -9, 40, 10, RGB(69, 184, 176), 4);
        box(dc, -15, 2, 30, 63, RGB(80, 99, 110), 4);
        box(dc, -24, 4, 8, 24, RGB(168, 183, 184), 3);
        box(dc, 16, 4, 8, 24, RGB(168, 183, 184), 3);
        box(dc, -24, 30, 8, 36, RGB(168, 183, 184), 3);
        box(dc, 16, 30, 8, 36, RGB(168, 183, 184), 3);
        box(dc, -13, 30, 26, 25, RGB(31, 44, 53), 22);
        box(dc, -3, 42, 6, 14, RGB(131, 150, 155), 2);
    } else {
        box(dc, -22, -5, 44, 52, RGB(61, 130, 170), 5);
        box(dc, -17, 0, 34, 41, RGB(43, 98, 137), 3);
        if (cargo) {
            draw_cargo(dc, -17, 0, 34, 41, *cargo);
        } else {
            for (int offset = 5; offset < 38; offset += 9) box(dc, -14, offset, 28, 2, RGB(72, 143, 180));
        }
    }
    box(dc, -20, rear - 7, 8, 4, RGB(243, 103, 80));
    box(dc, 12, rear - 7, 8, 4, RGB(243, 103, 80));
    box(dc, -16, rear - 3, 32, 3, RGB(181, 196, 198), 2);
}

bool draw_front_wheel(HDC dc, float x, float angle) {
    int saved = 0;
    const float c = std::cos(angle);
    const float s = std::sin(angle);
    saved = SaveDC(dc);
    if (!saved) return false;
    const XFORM steering{c, s, -s, c, x, -23.0f};
    const bool transformed = ModifyWorldTransform(dc, &steering, MWT_LEFTMULTIPLY) != FALSE;
    if (transformed) {
        box(dc, -6, -13, 12, 26, RGB(18, 25, 34), 4);
        box(dc, -3, -10, 6, 20, RGB(54, 68, 79), 2);
        box(dc, -1, -8, 2, 16, RGB(108, 126, 139));
    }
    return RestoreDC(dc, saved) != FALSE && transformed;
}

bool draw_truck(HDC dc, const tg::Truck& truck, const CargoLook* cargo) {
    int saved = 0;
    bool drawn = push_transform(dc, truck.x, truck.y, truck.heading, saved);
    if (drawn) {
        draw_truck_body(dc, truck.type, cargo);
        drawn = draw_front_wheel(dc, -27.0f, truck.wheel_angle) &&
                draw_front_wheel(dc, 27.0f, truck.wheel_angle);
    }
    return saved && RestoreDC(dc, saved) != FALSE && drawn;
}

bool draw_full_front_axle(HDC dc, const tg::Trailer& trailer) {
    const int saved = SaveDC(dc);
    if (!saved) return false;
    const float angle = trailer.front_heading - trailer.heading;
    const float c = std::cos(angle);
    const float s = std::sin(angle);
    const XFORM steering{c, s, -s, c, 0, -tg::full_wheelbase};
    const bool transformed = ModifyWorldTransform(dc, &steering, MWT_LEFTMULTIPLY) != FALSE;
    if (transformed) {
        box(dc, -3, -static_cast<int>(tg::full_drawbar), 6, static_cast<int>(tg::full_drawbar),
            RGB(170, 185, 183), 2);
        box(dc, -27, -3, 54, 6, RGB(170, 185, 183), 3);
        for (const int side : {-1, 1}) {
            box(dc, side * 27 - 5, -12, 10, 24, RGB(18, 25, 34), 4);
            box(dc, side * 27 - 2, -9, 4, 18, RGB(108, 126, 139), 2);
        }
        box(dc, -6, -6, 12, 12, RGB(214, 174, 89), 12);
    }
    return RestoreDC(dc, saved) != FALSE && transformed;
}

bool draw_trailer(HDC dc, const tg::Trailer& trailer, const CargoLook* cargo,
                  COLORREF parked_color = 0) {
    const auto dimensions = tg::trailer_dimensions(trailer.type);
    const int front = static_cast<int>(dimensions.front);
    const int back = static_cast<int>(dimensions.back);
    const int half = static_cast<int>(dimensions.half_width);
    const bool semi = trailer.type == tg::VehicleType::semi;
    const bool full = trailer.type == tg::VehicleType::full;
    int saved = 0;
    const bool transformed = push_transform(dc, trailer.x, trailer.y, trailer.heading, saved);
    if (transformed) {
        box(dc, -half + 4, -front + 5, half * 2 + 3, front + back + 3, RGB(28, 37, 43), 9);
        if (!semi && !full) {
            box(dc, -3, -static_cast<int>(dimensions.hitch_to_axle), 6,
                static_cast<int>(dimensions.hitch_to_axle) - front + 3, RGB(170, 185, 183), 2);
        }
        for (int axle = 0; axle <= (semi ? 1 : 0); ++axle) {
            box(dc, -half - 5, -10 + axle * 15, 9, 23, RGB(18, 25, 34), 4);
            box(dc, half - 4, -10 + axle * 15, 9, 23, RGB(18, 25, 34), 4);
        }
        if (!trailer.attached) {
            box(dc, -half - 5, -front + 24, 9, 8, RGB(214, 174, 89), 2);
            box(dc, half - 4, -front + 24, 9, 8, RGB(214, 174, 89), 2);
        }
        const COLORREF shell = parked_color ? parked_color
            : semi ? RGB(216, 226, 221) : full ? RGB(113, 156, 109) : RGB(195, 146, 78);
        const COLORREF floor = semi ? RGB(150, 160, 160) : full ? RGB(66, 104, 76) : RGB(120, 87, 53);
        box(dc, -half, -front, half * 2, front + back, shell, 5);
        box(dc, -half + 5, -front + 5, half * 2 - 10, front + back - 10, floor, 3);
        if (cargo) {
            draw_cargo(dc, -half + 6, -front + 6, half * 2 - 12, front + back - 12, *cargo);
        } else {
            for (int y = -front + 10; y < back - 8; y += 12) {
                box(dc, -half + 8, y, half * 2 - 16, 2,
                    semi ? RGB(176, 186, 186) : full ? RGB(96, 136, 104) : RGB(160, 116, 65));
            }
        }
        box(dc, -half + 3, back - 3, 8, 4, RGB(243, 103, 80), 2);
        box(dc, half - 11, back - 3, 8, 4, RGB(243, 103, 80), 2);
    }
    const bool axle_drawn = !transformed || !full || draw_full_front_axle(dc, trailer);
    return saved && RestoreDC(dc, saved) != FALSE && transformed && axle_drawn;
}

// ------------------------------------------------------------ yard

COLORREF container_color(const tg::Obstacle& o) {
    static const COLORREF colors[] = {RGB(176, 64, 52), RGB(46, 102, 160), RGB(52, 126, 86),
                                      RGB(206, 124, 42), RGB(112, 82, 140)};
    return colors[static_cast<unsigned>(o.x * 7.0f + o.y * 13.0f) % 5];
}

void stripes(HDC dc, const tg::Rect& r, int count, float gap, COLORREF color) {
    const bool vertical = r.bottom - r.top >= r.right - r.left;
    for (int i = 0; i < count; ++i) {
        const float t = (static_cast<float>(i) + 0.5f) / static_cast<float>(count);
        if (vertical) {
            const float x = r.left + t * (r.right - r.left);
            const float w = (r.right - r.left) / static_cast<float>(count) - gap;
            fill(dc, x - w / 2, r.top + gap, x + w / 2, r.bottom - gap, color, 4);
        } else {
            const float y = r.top + t * (r.bottom - r.top);
            const float h = (r.bottom - r.top) / static_cast<float>(count) - gap;
            fill(dc, r.left + gap, y - h / 2, r.right - gap, y + h / 2, color, 4);
        }
    }
}

void ribs(HDC dc, const tg::Rect& r, float spacing, COLORREF color) {
    const bool vertical = r.bottom - r.top >= r.right - r.left;
    if (vertical) {
        for (float y = r.top + spacing; y < r.bottom - 4; y += spacing) fill(dc, r.left + 3, y, r.right - 3, y + 2, color);
    } else {
        for (float x = r.left + spacing; x < r.right - 4; x += spacing) fill(dc, x, r.top + 3, x + 2, r.bottom - 3, color);
    }
}

void disc_grid(HDC dc, const tg::Rect& r, int columns, int rows, COLORREF color, COLORREF core) {
    const float w = (r.right - r.left) / static_cast<float>(columns);
    const float h = (r.bottom - r.top) / static_cast<float>(rows);
    const float radius = std::min(w, h) / 2 - 1;
    for (int c = 0; c < columns; ++c) {
        for (int row = 0; row < rows; ++row) {
            const float cx = r.left + w * (static_cast<float>(c) + 0.5f);
            const float cy = r.top + h * (static_cast<float>(row) + 0.5f);
            disc(dc, cx, cy, radius, color);
            if (core) disc(dc, cx, cy, radius * 0.35f, core);
        }
    }
}

void draw_obstacle(HDC dc, const tg::Obstacle& o) {
    using K = tg::ObstacleKind;
    const tg::Rect r = o.rect();
    const bool vertical = o.height >= o.width;
    fill(dc, r.left + 4, r.top + 5, r.right + 4, r.bottom + 5, RGB(44, 50, 56), 6);
    switch (o.kind) {
    case K::pallets:
        fill(dc, r, RGB(150, 108, 62), 4);
        fill(dc, r.left + 4, r.top + 4, r.right - 4, r.bottom - 4, RGB(214, 186, 132), 3);
        stripes(dc, {r.left + 6, r.top + 6, r.right - 6, r.bottom - 6}, 3, 4, RGB(176, 140, 88));
        break;
    case K::roll_cages:
        fill(dc, r, RGB(150, 162, 170), 3);
        ribs(dc, r, 8, RGB(96, 108, 116));
        break;
    case K::forklift: {
        fill(dc, r, RGB(232, 182, 48), 6);
        if (vertical) {
            fill(dc, r.left - 3, r.top + 8, r.left + 4, r.top + 22, RGB(20, 24, 28), 2);
            fill(dc, r.right - 4, r.top + 8, r.right + 3, r.top + 22, RGB(20, 24, 28), 2);
            fill(dc, r.left + 6, r.top + 26, r.right - 6, r.top + 42, RGB(40, 48, 56), 4);
            fill(dc, r.left + 8, r.top - 12, r.left + 12, r.top + 2, RGB(120, 126, 130));
            fill(dc, r.right - 12, r.top - 12, r.right - 8, r.top + 2, RGB(120, 126, 130));
        } else {
            fill(dc, r.left + 8, r.top - 3, r.left + 22, r.top + 4, RGB(20, 24, 28), 2);
            fill(dc, r.left + 8, r.bottom - 4, r.left + 22, r.bottom + 3, RGB(20, 24, 28), 2);
            fill(dc, r.left + 26, r.top + 6, r.left + 42, r.bottom - 6, RGB(40, 48, 56), 4);
            fill(dc, r.left - 12, r.top + 8, r.left + 2, r.top + 12, RGB(120, 126, 130));
            fill(dc, r.left - 12, r.bottom - 12, r.left + 2, r.bottom - 8, RGB(120, 126, 130));
        }
        break;
    }
    case K::dumpster:
        fill(dc, r, RGB(46, 110, 70), 5);
        fill(dc, r.left + 4, r.top + 4, r.right - 4, r.bottom - 4, RGB(64, 140, 90), 3);
        ribs(dc, r, 18, RGB(38, 90, 58));
        break;
    case K::container:
        fill(dc, r, container_color(o), 2);
        ribs(dc, r, 7, RGB(34, 40, 46));
        break;
    case K::reefer:
        fill(dc, r, RGB(228, 234, 236), 2);
        ribs(dc, r, 7, RGB(178, 188, 192));
        if (vertical) fill(dc, r.left + 4, r.top + 2, r.right - 4, r.top + 14, RGB(52, 104, 168), 2);
        else fill(dc, r.left + 2, r.top + 4, r.left + 14, r.bottom - 4, RGB(52, 104, 168), 2);
        break;
    case K::light_pole:
        disc(dc, o.x, o.y, 9, RGB(206, 196, 64));
        disc(dc, o.x, o.y, 5, RGB(70, 76, 80));
        break;
    case K::barrier: {
        const float length = vertical ? o.height : o.width;
        const int parts = static_cast<int>(length / 16.0f);
        for (int i = 0; i < parts; ++i) {
            const float a = static_cast<float>(i) * length / static_cast<float>(parts);
            const float b = a + length / static_cast<float>(parts);
            const COLORREF color = i % 2 ? RGB(236, 236, 236) : RGB(214, 52, 44);
            if (vertical) fill(dc, r.left, r.top + a, r.right, r.top + b, color);
            else fill(dc, r.left + a, r.top, r.left + b, r.bottom, color);
        }
        break;
    }
    case K::tank:
        disc(dc, o.x, o.y, o.width / 2, RGB(196, 204, 208));
        disc(dc, o.x, o.y, o.width / 2 - 8, RGB(222, 228, 230));
        disc(dc, o.x, o.y, 10, RGB(150, 160, 166));
        break;
    case K::silo:
        disc(dc, o.x, o.y, o.width / 2, RGB(150, 160, 168));
        disc(dc, o.x, o.y, o.width / 2 - 6, RGB(184, 192, 198));
        disc(dc, o.x, o.y, 8, RGB(110, 118, 124));
        break;
    case K::drums:
        disc_grid(dc, r, 2, 2, RGB(48, 104, 176), RGB(30, 64, 110));
        break;
    case K::ibc:
        fill(dc, r, RGB(140, 150, 156), 3);
        fill(dc, r.left + 4, r.top + 4, r.right - 4, r.bottom - 4, RGB(236, 238, 232), 3);
        disc(dc, o.x, o.y, 6, RGB(120, 130, 136));
        break;
    case K::paper_rolls:
        disc_grid(dc, r, 2, 2, RGB(236, 234, 222), RGB(150, 140, 120));
        break;
    case K::pulp_bales:
        fill(dc, r, RGB(170, 152, 116), 3);
        stripes(dc, r, 2, 4, RGB(214, 198, 160));
        break;
    case K::coils:
        disc_grid(dc, r, 2, 2, RGB(160, 172, 182), RGB(64, 72, 80));
        break;
    case K::scrap_bin:
        fill(dc, r, RGB(120, 74, 52), 3);
        fill(dc, r.left + 5, r.top + 5, r.right - 5, r.bottom - 5, RGB(92, 80, 72), 2);
        disc(dc, o.x - 12, o.y - 4, 8, RGB(140, 96, 70));
        disc(dc, o.x + 14, o.y + 3, 9, RGB(110, 110, 112));
        break;
    case K::beams:
        stripes(dc, r, 3, 3, RGB(156, 84, 58));
        break;
    case K::lumber:
        fill(dc, r, RGB(170, 128, 74), 3);
        stripes(dc, r, 3, 3, RGB(226, 186, 128));
        break;
    case K::logs:
        stripes(dc, r, 4, 2, RGB(122, 84, 52));
        break;
    case K::pipe_rack:
        fill(dc, r, RGB(88, 96, 104), 2);
        stripes(dc, r, 3, 5, RGB(186, 196, 204));
        break;
    }
}

const CargoLook* truck_cargo() {
    return mission.truck.serviced ? cargo_look(mission.truck.load) : nullptr;
}

bool is_bay(const std::vector<int>& bays, int bay) {
    return std::find(bays.begin(), bays.end(), bay) != bays.end();
}

bool stage_pending(tg::Load load) {
    return (mission.trailer.serviced && mission.trailer.load == load) ||
           (mission.truck.serviced && mission.truck.load == load);
}

bool draw_world(HDC dc) {
    const auto& level = current_level;
    const float w = level.width;
    const float h = level.height;
    // Gate-fence frame: `out` is distance beyond the gate fence, `along` runs along it.
    const bool bottom_gate = level.gate_side == tg::GateSide::bottom || level.gate_side == tg::GateSide::top;
    const float fence_length = bottom_gate ? w : h;
    const float gate_at = bottom_gate ? level.gate_x : level.gate_y;
    auto gate_rect = [&](float out0, float out1, float along0, float along1) -> tg::Rect {
        switch (level.gate_side) {
        case tg::GateSide::left: return {-out1, along0, -out0, along1};
        case tg::GateSide::right: return {w + out0, along0, w + out1, along1};
        case tg::GateSide::top: return {along0, -out1, along1, -out0};
        default: return {along0, h + out0, along1, h + out1};
        }
    };
    auto gate_point = [&](float out, float along) -> tg::Point {
        const tg::Rect r = gate_rect(out, out, along, along);
        return {r.left, r.top};
    };
    const float road = tg::road_height;
    fill(dc, 0, 0, w, h, RGB(78, 87, 93));
    for (float y = 80; y < h; y += 160) {
        for (float x = 60; x < w; x += 220) fill(dc, x, y, x + 90, y + 3, RGB(84, 93, 99));
    }
    fill(dc, gate_rect(0, road, 0, fence_length), RGB(54, 60, 66));
    fill(dc, gate_rect(24, 28, 0, fence_length), RGB(206, 210, 206));
    fill(dc, gate_rect(road - 28, road - 24, 0, fence_length), RGB(206, 210, 206));
    for (float t = 20; t < fence_length; t += 90) fill(dc, gate_rect(188, 193, t, t + 46), RGB(224, 190, 82));
    const tg::Point road_sign = gate_point(105, gate_at < fence_length / 2 ? gate_at + 360 : gate_at - 360);
    world_label(dc, road_sign.x, road_sign.y - 9, L"PUBLIC ROAD", door_font, RGB(130, 140, 146));

    // dock aprons and target doors
    const bool unloading = stage_pending(tg::Load::inbound_cargo);
    const bool loading = stage_pending(tg::Load::empty);
    for (int b = 0; b < static_cast<int>(level.bays.size()); ++b) {
        const float x = level.bays[b].x;
        const bool inbound = is_bay(level.inbound_bays, b);
        const bool outbound = is_bay(level.outbound_bays, b);
        if ((inbound && unloading) || (outbound && loading)) {
            const COLORREF tint = inbound ? RGB(52, 82, 122) : RGB(52, 112, 82);
            fill(dc, x - 46, tg::wall_y, x + 46, tg::wall_y + 170, tint);
            world_label(dc, x, tg::wall_y + 140, inbound ? L"UNLOAD" : L"LOAD", door_font,
                        inbound ? RGB(150, 196, 246) : RGB(150, 232, 182));
        }
        const COLORREF line = RGB(214, 186, 84);
        fill(dc, x - 50, tg::wall_y, x - 47, tg::wall_y + 170, line);
        fill(dc, x + 47, tg::wall_y, x + 50, tg::wall_y + 170, line);
    }

    for (const auto& building : level.buildings) {
        const auto& r = building.rect;
        const COLORREF stripe = building.role == tg::Role::outbound ? RGB(66, 170, 110)
            : building.role == tg::Role::inbound ? RGB(70, 132, 206) : RGB(120, 132, 140);
        fill(dc, r.left + 8, r.top + 10, r.right + 8, r.bottom + 6, RGB(40, 46, 52));
        fill(dc, r, RGB(150, 160, 166));
        for (float y = r.top + 12; y < r.bottom - 20; y += 16) fill(dc, r.left + 6, y, r.right - 6, y + 3, RGB(136, 146, 152));
        fill(dc, r.left, r.bottom - 16, r.right, r.bottom, stripe);
        const std::wstring name = tg::building_name(level, building);
        box(dc, px((r.left + r.right) / 2) - 9 * static_cast<int>(name.size()) - 14, px(r.top + 28),
            18 * static_cast<int>(name.size()) + 28, 40, RGB(36, 46, 56), 10);
        world_label(dc, (r.left + r.right) / 2, r.top + 34, name, sign_font, RGB(236, 242, 240), false);
        for (int i = 0; i < building.bay_count; ++i) {
            const int b = building.first_bay + i;
            const float x = level.bays[b].x;
            const bool target = (is_bay(level.inbound_bays, b) && unloading) ||
                                (is_bay(level.outbound_bays, b) && loading);
            fill(dc, x - tg::bay_door / 2, r.bottom - 14, x + tg::bay_door / 2, r.bottom,
                 target ? RGB(236, 220, 120) : RGB(58, 66, 74));
            fill(dc, x - 46, r.bottom - 4, x - 38, r.bottom + 4, RGB(22, 24, 26));
            fill(dc, x + 38, r.bottom - 4, x + 46, r.bottom + 4, RGB(22, 24, 26));
            world_label(dc, x, r.bottom - 44, L"D" + std::to_wstring(b + 1), door_font,
                        target ? RGB(255, 236, 140) : RGB(60, 70, 78));
        }
    }

    // yard fence and gate
    const float gate_left = gate_at - level.gate_width / 2;
    const float gate_right = gate_at + level.gate_width / 2;
    const COLORREF fence = RGB(176, 186, 186);
    if (level.gate_side != tg::GateSide::bottom) fill(dc, 0, h - 3, w, h + 3, fence);
    if (level.gate_side != tg::GateSide::left) fill(dc, -3, 0, 3, h, fence);
    if (level.gate_side != tg::GateSide::right) fill(dc, w - 3, 0, w + 3, h, fence);
    if (level.gate_side != tg::GateSide::top) fill(dc, 0, -3, w, 3, fence);
    fill(dc, gate_rect(-3, 3, 0, gate_left), fence);
    fill(dc, gate_rect(-3, 3, gate_right, fence_length), fence);
    for (float t = 0; t < fence_length; t += 60) {
        if (t < gate_left - 6 || t > gate_right + 6) fill(dc, gate_rect(-5, 5, t - 4, t + 4), RGB(120, 130, 130));
    }
    for (const float t : {gate_left, gate_right}) {
        fill(dc, gate_rect(-12, 12, t - 8, t + 8), RGB(30, 34, 38));
        fill(dc, gate_rect(-9, 9, t - 5, t + 5), RGB(240, 196, 52));
    }
    for (float t = gate_left + 10; t < gate_right - 10; t += 24) fill(dc, gate_rect(-2, 2, t, t + 12), RGB(240, 240, 240));
    const tg::Point gate_sign = gate_point(136, gate_at);
    world_label(dc, gate_sign.x, gate_sign.y - 16, L"GATE", sign_font, RGB(200, 206, 206));

    for (const auto& obstacle : level.obstacles) draw_obstacle(dc, obstacle);
    static const COLORREF parked[] = {RGB(196, 204, 210), RGB(170, 190, 214), RGB(214, 200, 170)};
    for (std::size_t i = 0; i < level.parked.size(); ++i) {
        if (!draw_trailer(dc, level.parked[i], nullptr, parked[i % 3])) return false;
    }

    // dock work progress over the door
    for (const tg::UnitJob* job : {&mission.trailer, &mission.truck}) {
        if (job->bay < 0) continue;
        const float x = level.bays[job->bay].x;
        const float fraction = job->progress / tg::unit_duration(*job);
        fill(dc, x - 48, tg::wall_y - 84, x + 48, tg::wall_y - 62, RGB(24, 36, 46), 8);
        fill(dc, x - 42, tg::wall_y - 78, x - 42 + 84 * std::min(fraction, 1.0f), tg::wall_y - 68,
             job->load == tg::Load::inbound_cargo ? RGB(110, 170, 240) : RGB(110, 220, 150), 6);
    }

    const CargoLook* trailer_cargo = cargo_look(mission.trailer.load);
    if (!draw_truck(dc, rig.truck, truck_cargo()) || !draw_trailer(dc, rig.trailer, trailer_cargo)) {
        return false;
    }
    if (!rig.trailer.attached) {
        for (const auto point : {tg::hitch(rig.truck), tg::hitch(rig.trailer)}) {
            disc(dc, point.x, point.y, 5, RGB(147, 220, 186));
        }
    }
    return true;
}

// ------------------------------------------------------------ camera & HUD

float view_scale() {
    if (zoom_mode == 0) return 1.0f;
    if (zoom_mode == 1) return 0.7f;
    const Display d = display_frame();
    return std::min(static_cast<float>(tg::canvas_width) / (d.width + 40.0f),
                    static_cast<float>(view_height) / (d.height + 40.0f));
}

// Camera centre in display space (the rotated yard + road, origin at its corner).
void update_camera() {
    const float scale = view_scale();
    const float half_w = static_cast<float>(tg::canvas_width) / scale / 2;
    const float half_h = static_cast<float>(view_height) / scale / 2;
    const Display d = display_frame();
    auto clamp_axis = [](float target, float half, float size) {
        if (2 * half >= size) return size / 2;
        return std::clamp(target, half, size - half);
    };
    const tg::Point focus = d.to_screen(tg::local_point(rig.truck.x, rig.truck.y, rig.truck.heading, 0, 60));
    camera_x = clamp_axis(focus.x, half_w, d.width);
    camera_y = clamp_axis(focus.y, half_h, d.height);
}

struct Row {
    std::wstring text;
    bool done;
    float progress;  // <0 when not docked
};

std::wstring door_list(const std::vector<int>& bays) {
    std::wstring text = bays.size() > 1 ? L"doors " : L"door ";
    for (std::size_t i = 0; i < bays.size(); ++i) {
        if (i) text += L"+";
        text += std::to_wstring(bays[i] + 1);
    }
    return text;
}

std::vector<Row> objective_rows() {
    const auto& level = current_level;
    const auto& info = level.info();
    std::vector<Row> rows;
    rows.push_back({L"Drive in through the gate (clock starts)", mission.entered, -1.0f});
    for (const bool truck_unit : {false, true}) {
        const tg::UnitJob& job = truck_unit ? mission.truck : mission.trailer;
        if (!job.serviced) continue;
        const std::wstring unit = truck_unit ? L"Truck: " : L"Trailer: ";
        if (level.has_inbound) {
            const bool active = job.load == tg::Load::inbound_cargo && job.bay >= 0;
            rows.push_back({unit + L"unload " + info.inbound_cargo + L" at " + info.inbound_building +
                                L" " + door_list(level.inbound_bays),
                            job.load != tg::Load::inbound_cargo,
                            active ? job.progress / tg::unload_seconds : -1.0f});
        }
        const bool active = job.load == tg::Load::empty && job.bay >= 0;
        rows.push_back({unit + L"load " + info.outbound_cargo + L" at " + info.outbound_building +
                            L" " + door_list(level.outbound_bays),
                        job.load == tg::Load::outbound_cargo,
                        active ? job.progress / tg::load_seconds : -1.0f});
    }
    rows.push_back({L"Hitch up and leave through the gate", mission.finished, -1.0f});
    return rows;
}

std::wstring objective_hint() {
    if (mission.finished) return L"Job complete! R replays this code, N rolls a new yard.";
    if (!mission.entered) return L"Steer through the gate. The clock starts as your bumper crosses the fence line.";
    if (tg::job_done(mission)) {
        return rig.trailer.attached ? L"All loaded. Drive out of the gate onto the road."
                                    : L"Back the truck onto the trailer hitch and press T before leaving.";
    }
    for (const tg::UnitJob* job : {&mission.trailer, &mission.truck}) {
        if (job->bay >= 0) {
            return moving && job != &mission.trailer ? L"Hold still at the door..."
                : job->load == tg::Load::inbound_cargo ? L"Unloading - stay put." : L"Loading - stay put.";
        }
    }
    const bool truck_waiting = mission.truck.serviced && mission.truck.load != tg::Load::outbound_cargo;
    const bool trailer_waiting = mission.trailer.load != tg::Load::outbound_cargo;
    if (truck_waiting && rig.trailer.attached && !trailer_waiting) {
        return L"Truck body next: drop the trailer clear of the doors (T), back the truck in.";
    }
    if (truck_waiting && rig.trailer.attached && trailer_waiting) {
        return L"Back the trailer square into a lit door, release it (T), then back the truck into the other.";
    }
    if (!current_level.approaches.empty() && mission.trailer.load != tg::Load::outbound_cargo &&
        (!current_level.has_inbound || mission.trailer.load == tg::Load::empty)) {
        return L"Goods block the straight line: drive along the dock past the door, then reverse in through a 90\x00B0 turn.";
    }
    wchar_t text[160];
    std::swprintf(text, 160, L"Reverse square against a lit door: within %d px of centre and %.0f\x00B0 of straight, then stop.",
                  static_cast<int>(current_level.dock_offset), current_level.dock_angle * 180.0f / tg::pi);
    return text;
}

void draw_minimap(HDC dc) {
    const auto& level = current_level;
    const Display d = display_frame();
    const float s = std::min(300.0f / d.width, 240.0f / d.height);
    const int mw = px(d.width * s);
    const int mh = px(d.height * s);
    const int ox = tg::canvas_width - mw - 18;
    const int oy = view_top + 14;
    panel(dc, ox - 8, oy - 8, mw + 16, mh + 16);
    auto r = [&](float l, float t, float rr, float b, COLORREF color) {
        const tg::Rect q = d.to_screen(l, t, rr, b);
        fill(dc, static_cast<float>(ox) + q.left * s, static_cast<float>(oy) + q.top * s,
             static_cast<float>(ox) + q.right * s, static_cast<float>(oy) + q.bottom * s, color);
    };
    auto dot = [&](float x, float y, float radius, COLORREF color) {
        const tg::Point p = d.to_screen({x, y});
        disc(dc, static_cast<float>(ox) + p.x * s, static_cast<float>(oy) + p.y * s, radius, color);
    };
    const tg::Bounds outer = tg::outer_bounds(level);
    r(outer.left, outer.top, outer.right, outer.bottom, RGB(54, 60, 66));
    r(0, 0, level.width, level.height, RGB(78, 87, 93));
    const bool unloading = stage_pending(tg::Load::inbound_cargo);
    const bool loading = stage_pending(tg::Load::empty);
    for (int b = 0; b < static_cast<int>(level.bays.size()); ++b) {
        const bool lit = (is_bay(level.inbound_bays, b) && unloading) || (is_bay(level.outbound_bays, b) && loading);
        if (!lit) continue;
        const float x = level.bays[b].x;
        r(x - 46, tg::wall_y, x + 46, tg::wall_y + 170,
          is_bay(level.inbound_bays, b) ? RGB(80, 140, 220) : RGB(80, 200, 130));
    }
    for (const auto& building : level.buildings) {
        r(building.rect.left, building.rect.top, building.rect.right, building.rect.bottom, RGB(160, 170, 176));
    }
    for (const auto& o : level.obstacles) {
        const auto q = o.rect();
        r(q.left, q.top, q.right, q.bottom, RGB(214, 150, 80));
    }
    for (const auto& t : level.parked) r(t.x - 28, t.y - 114, t.x + 28, t.y + 28, RGB(120, 132, 140));
    const COLORREF fence = RGB(200, 206, 206);
    const float g = level.gate_width / 2;
    if (level.gate_side == tg::GateSide::bottom) {
        r(0, level.height - 4, level.gate_x - g, level.height + 4, fence);
        r(level.gate_x + g, level.height - 4, level.width, level.height + 4, fence);
    } else if (level.gate_side == tg::GateSide::top) {
        r(0, -4, level.gate_x - g, 4, fence);
        r(level.gate_x + g, -4, level.width, 4, fence);
    } else {
        r(level.gate_x - 4, 0, level.gate_x + 4, level.gate_y - g, fence);
        r(level.gate_x - 4, level.gate_y + g, level.gate_x + 4, level.height, fence);
    }
    dot(rig.trailer.x, rig.trailer.y, 3.5f, RGB(255, 236, 140));
    dot(rig.truck.x, rig.truck.y, 4.5f, RGB(255, 110, 80));
    const float scale = view_scale();
    const float half_w = static_cast<float>(tg::canvas_width) / scale / 2;
    const float half_h = static_cast<float>(view_height) / scale / 2;
    const float vl = std::max(0.0f, camera_x - half_w);
    const float vt = std::max(0.0f, camera_y - half_h);
    const float vr = std::min(d.width, camera_x + half_w);
    const float vb = std::min(d.height, camera_y + half_h);
    frame(dc, static_cast<float>(ox) + vl * s, static_cast<float>(oy) + vt * s,
          static_cast<float>(ox) + vr * s, static_cast<float>(oy) + vb * s, 1.5f, RGB(236, 242, 240));
}

void draw_objectives(HDC dc) {
    const auto rows = objective_rows();
    const int width = 660;
    const int height = 52 + static_cast<int>(rows.size()) * 30 + 34;
    const int x = 16;
    const float middle = static_cast<float>(view_top + view_height / 2);
    const float truck_screen_y = middle + (display_frame().to_screen({rig.truck.x, rig.truck.y}).y - camera_y) * view_scale();
    static bool at_bottom = false;
    if (truck_screen_y < middle - 120.0f) at_bottom = true;
    if (truck_screen_y > middle + 120.0f) at_bottom = false;
    const int y = at_bottom ? view_bottom - height - 14 : view_top + 14;
    panel(dc, x, y, width, height);
    const auto& info = current_level.info();
    std::wstring title = std::wstring(info.name) + L"  \x00B7  ";
    title += current_level.has_inbound ? L"Unload, then load" : L"Collect a load";
    title += current_level.service_truck ? L"  \x00B7  truck + trailer" : L"  \x00B7  trailer only";
    label(dc, x + 16, y + 12, title, body_font, RGB(239, 245, 242));
    bool active_found = false;
    for (std::size_t i = 0; i < rows.size(); ++i) {
        const auto& row = rows[i];
        const int ry = y + 48 + static_cast<int>(i) * 30;
        const bool active = !row.done && !active_found;
        active_found = active_found || active;
        if (row.done) {
            box(dc, x + 18, ry + 3, 16, 16, RGB(80, 190, 120), 6);
            box(dc, x + 22, ry + 9, 8, 4, RGB(24, 36, 46), 2);
        } else {
            box(dc, x + 18, ry + 3, 16, 16, active ? RGB(240, 196, 52) : RGB(70, 84, 96), 6);
            box(dc, x + 21, ry + 6, 10, 10, RGB(24, 36, 46), 4);
        }
        const COLORREF color = row.done ? RGB(118, 150, 140) : active ? RGB(239, 245, 242) : RGB(158, 180, 187);
        label(dc, x + 44, ry, row.text, small_font, color);
        if (row.progress >= 0.0f) {
            progress_bar(dc, x + width - 112, ry + 6, 94, 10, row.progress, RGB(110, 220, 150));
        }
    }
    label(dc, x + 18, y + height - 30, objective_hint(), small_font, RGB(240, 196, 52));
}

void draw_hud(HDC dc) {
    box(dc, 0, 0, tg::canvas_width, top_bar, RGB(19, 32, 44));
    box(dc, 20, 16, 5, 34, RGB(239, 121, 84), 4);
    label(dc, 36, 12, L"TRUCK YARD", title_font, RGB(239, 245, 242));
    box(dc, 262, 12, 214, 42, RGB(35, 49, 61), 12);
    label(dc, 369, 14, current_code(), code_font, RGB(255, 236, 140), TA_CENTER);
    const auto& cfg = current_level.config;
    label(dc, 492, 12, rig_name(cfg.rig), body_font, RGB(239, 245, 242));
    wchar_t detail[96];
    std::swprintf(detail, 96, L"%ls  \x00B7  Difficulty %d  \x00B7  %ls", size_name(cfg.size), cfg.difficulty,
                  current_level.info().name);
    label(dc, 492, 36, detail, small_font, RGB(158, 180, 187));

    const auto best = best_times.find(current_code());
    std::wstring best_text = L"BEST  " + (best == best_times.end() ? std::wstring(L"--") : format_ms(best->second.ms));
    label(dc, 1060, 24, best_text, body_font, RGB(158, 180, 187));
    const std::wstring time = mission.entered ? format_time(mission.time) : L"0:00.00";
    box(dc, 1300, 10, 284, 46, mission.finished ? RGB(35, 79, 69) : RGB(35, 49, 61), 12);
    label(dc, 1316, 22, mission.finished ? L"FINAL" : mission.entered ? L"TIME" : L"READY", small_font,
          RGB(158, 180, 187));
    label(dc, 1568, 12, time, code_font, mission.finished ? RGB(150, 240, 190) : RGB(239, 245, 242), TA_RIGHT);

    box(dc, 0, view_bottom, tg::canvas_width, bottom_bar, RGB(19, 32, 44));
    label(dc, 20, view_bottom + 6,
          L"ARROWS drive   T release/hitch   R restart   1/2/3 rig   Y yard size   D difficulty   N new yard   "
          L"C/Enter type code   Ctrl+C copy   Ctrl+V paste   TAB zoom   H objectives   B best times   ESC quit",
          small_font, RGB(200, 215, 216));
    std::wstring message;
    switch (movement_block) {
    case tg::MovementBlock::yard: message = L"Edge of the map. Steer or drive away."; break;
    case tg::MovementBlock::obstacle: message = L"Something's in the way. Steer or drive the other way."; break;
    case tg::MovementBlock::collision:
        message = rig.trailer.attached ? L"Trailer contact. Straighten the wheels, then drive forward."
                                       : L"Vehicle contact. Steer or drive away from the trailer.";
        break;
    case tg::MovementBlock::jackknife: message = L"Turn too sharp. Straighten the wheels, then drive forward."; break;
    case tg::MovementBlock::none:
        message = !notice.empty() && Clock::now() < notice_until ? notice
            : rig.trailer.attached ? L"Trailer attached."
            : L"Trailer parked. Line up the green hitch markers and press T to reconnect.";
        break;
    }
    label(dc, 20, view_bottom + 30, message, small_font, RGB(240, 196, 52));
    const wchar_t* status = !focused ? L"PAUSED - CLICK TO DRIVE"
        : movement_block != tg::MovementBlock::none ? L"BLOCKED"
        : moving ? L"ON THE MOVE" : L"READY";
    label(dc, tg::canvas_width - 20, view_bottom + 30, status, small_font, RGB(147, 220, 186), TA_RIGHT);
    const wchar_t* zooms[] = {L"ZOOM: CLOSE", L"ZOOM: WIDE", L"ZOOM: WHOLE YARD"};
    label(dc, tg::canvas_width - 260, view_bottom + 30, zooms[zoom_mode], small_font, RGB(158, 180, 187), TA_RIGHT);
}

std::vector<std::wstring> score_codes() {
    std::vector<std::wstring> codes;
    for (const auto& entry : best_times) codes.push_back(entry.first);
    return codes;
}

void select_score(int index, int count) {
    scores_selected = count == 0 ? 0 : std::clamp(index, 0, count - 1);
    if (scores_selected < scores_scroll) scores_scroll = scores_selected;
    if (scores_selected >= scores_scroll + scores_rows) scores_scroll = scores_selected - scores_rows + 1;
    scores_scroll = std::clamp(scores_scroll, 0, std::max(0, count - scores_rows));
}

void open_scores() {
    const auto codes = score_codes();
    const auto here = std::find(codes.begin(), codes.end(), current_code());
    scores_scroll = 0;
    select_score(here == codes.end() ? 0 : static_cast<int>(here - codes.begin()), static_cast<int>(codes.size()));
    show_scores = true;
    input = {};
}

void draw_scores(HDC dc, int cx, int cy) {
    const int width = 900;
    const int height = 140 + scores_rows * 30 + 96;
    const int x = cx - width / 2;
    const int y = cy - height / 2;
    panel(dc, x, y, width, height);
    label(dc, cx, y + 14, L"BEST TIMES", title_font, RGB(240, 196, 52), TA_CENTER);
    const auto codes = score_codes();
    const int count = static_cast<int>(codes.size());
    const int cols[] = {x + 34, x + 180, x + 440, x + 570, x + 700, x + 866};
    const int header_y = y + 66;
    label(dc, cols[0], header_y, L"LEVEL", small_font, RGB(158, 180, 187));
    label(dc, cols[1], header_y, L"RIG", small_font, RGB(158, 180, 187));
    label(dc, cols[2], header_y, L"YARD", small_font, RGB(158, 180, 187));
    label(dc, cols[3], header_y, L"DIFFICULTY", small_font, RGB(158, 180, 187));
    label(dc, cols[4], header_y, L"SET ON", small_font, RGB(158, 180, 187));
    label(dc, cols[5], header_y, L"TIME", small_font, RGB(158, 180, 187), TA_RIGHT);
    box(dc, x + 20, header_y + 24, width - 40, 2, RGB(52, 68, 80));
    const int list_y = header_y + 34;
    if (count == 0) {
        label(dc, cx, list_y + 80, L"No best times yet.", body_font, RGB(239, 245, 242), TA_CENTER);
        label(dc, cx, list_y + 110, L"Finish a job (drive out of the gate) to set one.", small_font,
              RGB(158, 180, 187), TA_CENTER);
    }
    const std::wstring here = current_code();
    for (int row = 0; row < scores_rows && scores_scroll + row < count; ++row) {
        const int index = scores_scroll + row;
        const std::wstring& code = codes[static_cast<std::size_t>(index)];
        const tg::BestTime& best = best_times[code];
        const int ry = list_y + row * 30;
        if (index == scores_selected) box(dc, x + 20, ry - 2, width - 40, 28, RGB(44, 66, 82), 8);
        const COLORREF color = code == here ? RGB(255, 236, 140) : RGB(239, 245, 242);
        label(dc, cols[0], ry, code, body_font, color);
        tg::LevelConfig config;
        if (tg::parse_level_code(code, config)) {
            label(dc, cols[1], ry + 2, rig_name(config.rig), small_font, color);
            label(dc, cols[2], ry + 2, size_name(config.size), small_font, color);
            label(dc, cols[3], ry + 2, std::to_wstring(config.difficulty), small_font, color);
        }
        label(dc, cols[4], ry + 2, best.date.empty() ? std::wstring(L"--") : best.date, small_font, color);
        label(dc, cols[5], ry, format_ms(best.ms), body_font, color, TA_RIGHT);
    }
    const int footer_y = y + height - 64;
    wchar_t counter[64];
    std::swprintf(counter, 64, count > scores_rows ? L"%d levels  \x00B7  %d-%d shown" : L"%d levels", count,
                  scores_scroll + 1, std::min(count, scores_scroll + scores_rows));
    label(dc, x + 34, footer_y - 26, counter, small_font, RGB(158, 180, 187));
    label(dc, x + width - 34, footer_y - 26,
          L"Up/Down select  \x00B7  Enter play level  \x00B7  B or Esc close", small_font, RGB(158, 180, 187),
          TA_RIGHT);
    std::wstring status = scores_status.size() > 110 ? scores_status.substr(0, 107) + L"..." : scores_status;
    label(dc, x + 34, footer_y, status, small_font,
          scores_error ? RGB(255, 140, 120) : scores_warning ? RGB(240, 196, 52) : RGB(118, 150, 140));
    label(dc, x + 34, footer_y + 24, L"File: " + (scores_path.empty() ? std::wstring(L"unavailable") : scores_path),
          small_font, RGB(118, 150, 140));
}

void draw_overlays(HDC dc) {
    const int cx = tg::canvas_width / 2;
    const int cy = view_top + view_height / 2;
    if (show_scores) {
        draw_scores(dc, cx, cy);
    } else if (entering_code) {
        panel(dc, cx - 280, cy - 100, 560, 200);
        label(dc, cx, cy - 82, L"ENTER LEVEL CODE", body_font, RGB(239, 245, 242), TA_CENTER);
        box(dc, cx - 200, cy - 40, 400, 56, RGB(12, 20, 28), 12);
        label(dc, cx, cy - 32, code_text + L"_", code_font, RGB(255, 236, 140), TA_CENTER);
        label(dc, cx, cy + 34, L"Rig S/C/F, size S/M/L, difficulty 1-3, number: e.g. CM2-04821", small_font,
              RGB(158, 180, 187), TA_CENTER);
        label(dc, cx, cy + 58, L"Enter loads  \x00B7  Esc cancels  \x00B7  Ctrl+V pastes", small_font,
              RGB(158, 180, 187), TA_CENTER);
    } else if (mission.finished) {
        panel(dc, cx - 260, cy - 120, 520, 244);
        label(dc, cx, cy - 104, L"JOB COMPLETE", title_font, RGB(150, 240, 190), TA_CENTER);
        label(dc, cx, cy - 52, format_time(mission.time), code_font, RGB(239, 245, 242), TA_CENTER);
        const auto best = best_times.find(current_code());
        label(dc, cx, cy - 6,
              last_run_record || best == best_times.end() ? std::wstring(L"New best time for this code!")
                                                          : L"Best: " + format_ms(best->second.ms),
              body_font, RGB(240, 196, 52), TA_CENTER);
        label(dc, cx, cy + 26, L"Share code " + current_code() + L" so others can race the same yard.",
              small_font, RGB(200, 215, 216), TA_CENTER);
        label(dc, cx, cy + 54, L"R replay  \x00B7  N new yard  \x00B7  Ctrl+C copy code  \x00B7  B best times",
              small_font, RGB(158, 180, 187), TA_CENTER);
        label(dc, cx, cy + 80, scores_error ? L"Best time NOT saved to disk - press B for details."
                                            : L"Best times are saved on this computer.",
              small_font, scores_error ? RGB(255, 140, 120) : RGB(118, 150, 140), TA_CENTER);
    } else if (!focused) {
        panel(dc, cx - 190, cy - 44, 380, 88);
        label(dc, cx, cy - 28, L"Paused - click the window to drive", body_font, RGB(239, 245, 242), TA_CENTER);
        label(dc, cx, cy + 4, L"The clock is stopped while paused.", small_font, RGB(158, 180, 187), TA_CENTER);
    }
}

bool render(HDC dc) {
    SetBkMode(dc, TRANSPARENT);
    if (!SetGraphicsMode(dc, GM_ADVANCED)) return false;
    box(dc, 0, 0, tg::canvas_width, tg::canvas_height, RGB(43, 86, 66));
    const int saved = SaveDC(dc);
    if (!saved) return false;
    const float scale = view_scale();
    const XFORM view{scale, 0, 0, scale,
                     static_cast<float>(tg::canvas_width) / 2 - camera_x * scale,
                     static_cast<float>(view_top + view_height / 2) - camera_y * scale};
    const XFORM yard_turn = display_frame().xform();
    bool drawn = IntersectClipRect(dc, 0, view_top, tg::canvas_width, view_bottom) != ERROR &&
                 SetWorldTransform(dc, &view) != FALSE &&
                 ModifyWorldTransform(dc, &yard_turn, MWT_LEFTMULTIPLY) != FALSE && draw_world(dc);
    drawn = RestoreDC(dc, saved) != FALSE && drawn;
    if (!drawn) return false;
    if (show_objectives) draw_objectives(dc);
    draw_minimap(dc);
    draw_hud(dc);
    draw_overlays(dc);
    return true;
}

// ------------------------------------------------------------ game flow

void update_title() {
    if (main_window) SetWindowTextW(main_window, (L"Truck Yard - " + current_code()).c_str());
}

void restart(const std::wstring& message) {
    rig = tg::start_rig(current_level);
    mission = tg::start_mission(current_level);
    last_run_record = false;
    input = {};
    moving = false;
    movement_block = tg::MovementBlock::none;
    pending_seconds = 0.0f;
    last_tick = Clock::now();
    update_camera();
    show_notice(message);
}

bool load_level(const tg::LevelConfig& config) {
    try {
        current_level = tg::generate_level(config);
    } catch (const std::runtime_error&) {
        MessageBoxW(main_window,
                    L"Unable to verify a drivable yard. No new level was loaded.",
                    L"Truck Yard - access check failed", MB_OK | MB_ICONERROR);
        return false;
    }
    current_config = current_level.config;
    update_title();
    const Display d = display_frame();
    const tg::Point in = tg::gate_inward(current_level);
    const float out_x = -(d.c * in.x - d.s * in.y);
    const float out_y = -(d.s * in.x + d.c * in.y);
    static const wchar_t* sides[] = {L"top", L"right", L"bottom", L"left"};
    const int gate_side = out_y < -0.5f ? 0 : out_x > 0.5f ? 1 : out_y > 0.5f ? 2 : 3;
    const std::wstring layout = std::wstring(L" Docks ") + sides[current_level.rotation & 3] + L", gate " +
                                sides[gate_side] + L".";
    restart(L"Level " + current_code() +
            (current_level.access_fallback ? L" ready (verified safe layout)."
             : !current_level.approaches.empty() ? L" ready. Tight bay: the loading door needs a 90\x00B0 reverse."
                                                 : L" ready.") + layout);
    return true;
}

std::uint32_t random_number() {
    static std::mt19937 engine(std::random_device{}() ^
                               static_cast<unsigned>(Clock::now().time_since_epoch().count()));
    return static_cast<std::uint32_t>(engine() % tg::level_numbers);
}

bool copy_code(HWND window) {
    const std::wstring code = current_code();
    if (!OpenClipboard(window)) return false;
    bool ok = EmptyClipboard() != FALSE;
    HGLOBAL memory = ok ? GlobalAlloc(GMEM_MOVEABLE, (code.size() + 1) * sizeof(wchar_t)) : nullptr;
    if (memory) {
        void* data = GlobalLock(memory);
        if (data) {
            std::copy(code.c_str(), code.c_str() + code.size() + 1, static_cast<wchar_t*>(data));
            GlobalUnlock(memory);
            ok = SetClipboardData(CF_UNICODETEXT, memory) != nullptr;
        } else {
            ok = false;
        }
        if (!ok) GlobalFree(memory);
    } else {
        ok = false;
    }
    CloseClipboard();
    return ok;
}

std::wstring clipboard_text(HWND window) {
    std::wstring text;
    if (!OpenClipboard(window)) return text;
    HANDLE memory = GetClipboardData(CF_UNICODETEXT);
    if (memory) {
        const auto* data = static_cast<const wchar_t*>(GlobalLock(memory));
        if (data) {
            text = data;
            GlobalUnlock(memory);
        }
    }
    CloseClipboard();
    return text.substr(0, 40);
}

bool try_load_code(const std::wstring& text) {
    tg::LevelConfig config;
    if (!tg::parse_level_code(text, config)) {
        show_notice(L"\"" + text + L"\" isn't a level code. Codes look like CM2-04821.");
        return false;
    }
    return load_level(config);
}

void handle_events(unsigned events) {
    if (events & tg::event_entered) show_notice(L"Clock started. Find the lit doors.");
    if (events & tg::event_unloaded) show_notice(L"Unloaded! Now head to the loading doors.");
    if (events & tg::event_loaded) {
        show_notice(tg::job_done(mission) ? L"Loaded! Hitch up if needed and leave through the gate."
                                          : L"Loaded! Finish the remaining work.");
    }
    if (events & tg::event_finished) {
        last_run_record = tg::improve_best(best_times, current_code(), tg::to_ms(mission.time), tg::today_date());
        std::wstring text = L"Job complete in " + format_time(mission.time) + L"!";
        if (last_run_record || scores_dirty) {
            std::wstring error;
            if (tg::save_best_times(scores_path, best_times, error)) {
                scores_dirty = false;
                scores_error = false;
                scores_warning = false;
                scores_status = L"Saved on this computer.";
                if (last_run_record) text += L" New best time saved.";
            } else {
                scores_dirty = true;
                scores_error = true;
                scores_status = L"Not saved: " + error;
                text += L" Couldn't save the best time: " + error;
            }
        }
        show_notice(text);
    }
}

void handle_code_key(HWND window, WPARAM key) {
    const bool ctrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
    if (key == VK_RETURN) {
        if (try_load_code(code_text)) entering_code = false;
    } else if (key == VK_ESCAPE) {
        entering_code = false;
    } else if (key == VK_BACK) {
        if (!code_text.empty()) code_text.pop_back();
    } else if (ctrl && key == 'V') {
        code_text = clipboard_text(window);
        swallow_char = true;
    }
    last_tick = Clock::now();
}

void handle_scores_key(WPARAM key) {
    const auto codes = score_codes();
    const int count = static_cast<int>(codes.size());
    switch (key) {
    case VK_UP: select_score(scores_selected - 1, count); break;
    case VK_DOWN: select_score(scores_selected + 1, count); break;
    case VK_PRIOR: select_score(scores_selected - scores_rows, count); break;
    case VK_NEXT: select_score(scores_selected + scores_rows, count); break;
    case VK_HOME: select_score(0, count); break;
    case VK_END: select_score(count - 1, count); break;
    case VK_RETURN:
        if (count > 0 && try_load_code(codes[static_cast<std::size_t>(scores_selected)])) show_scores = false;
        break;
    case 'B': case VK_ESCAPE: show_scores = false; break;
    default: break;
    }
    last_tick = Clock::now();
}

void handle_key(HWND window, WPARAM key, bool first_press) {
    const bool ctrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
    if (!first_press) return;
    switch (key) {
    case 'T':
        switch (tg::toggle_coupling(rig, &current_level.world)) {
        case tg::CouplingResult::released:
            show_notice(L"Trailer released. Line up the green hitches and press T to reconnect.");
            break;
        case tg::CouplingResult::attached: show_notice(L"Trailer connected."); break;
        case tg::CouplingResult::too_far: show_notice(L"Too far away. Bring the two green hitch markers together."); break;
        case tg::CouplingResult::misaligned:
            show_notice(rig.trailer.type == tg::VehicleType::full
                ? L"Align the truck with the full trailer's drawbar before connecting."
                : L"Face the same direction as the trailer before connecting.");
            break;
        case tg::CouplingResult::blocked: show_notice(L"Can't connect: something would collide."); break;
        }
        break;
    case '1': case '2': case '3': case VK_NUMPAD1: case VK_NUMPAD2: case VK_NUMPAD3: {
        auto config = current_config;
        config.rig = key == '3' || key == VK_NUMPAD3 ? tg::VehicleType::full
            : key == '2' || key == VK_NUMPAD2 ? tg::VehicleType::semi : tg::VehicleType::truck;
        load_level(config);
        break;
    }
    case 'R': restart(L"Restarted " + current_code() + L". The clock resets."); break;
    case 'N': {
        auto config = current_config;
        config.number = random_number();
        load_level(config);
        break;
    }
    case 'Y': {
        auto config = current_config;
        config.size = static_cast<tg::YardSize>((static_cast<int>(config.size) + 1) % 3);
        load_level(config);
        break;
    }
    case 'D': {
        auto config = current_config;
        config.difficulty = config.difficulty % 3 + 1;
        load_level(config);
        break;
    }
    case 'H': show_objectives = !show_objectives; break;
    case 'B': open_scores(); break;
    case VK_TAB:
        zoom_mode = (zoom_mode + 1) % 3;
        update_camera();
        break;
    case 'C':
        if (ctrl) {
            show_notice(copy_code(window) ? L"Copied " + current_code() + L" to the clipboard."
                                          : std::wstring(L"Couldn't copy to the clipboard."));
        } else {
            entering_code = true;
            swallow_char = true;
            code_text.clear();
            input = {};
        }
        break;
    case VK_RETURN:
        entering_code = true;
        swallow_char = true;
        code_text.clear();
        input = {};
        break;
    case 'V':
        if (ctrl) try_load_code(clipboard_text(window));
        break;
    case VK_ESCAPE: DestroyWindow(window); break;
    default: break;
    }
}

LRESULT CALLBACK window_proc(HWND window, UINT message, WPARAM key, LPARAM details) {
    switch (message) {
    case WM_SETFOCUS:
        focused = true;
        last_tick = Clock::now();
        pending_seconds = 0.0f;
        return 0;
    case WM_KILLFOCUS:
        focused = false;
        input = {};
        rig.truck.wheel_angle = 0.0f;
        moving = false;
        movement_block = tg::MovementBlock::none;
        InvalidateRect(window, nullptr, FALSE);
        return 0;
    case WM_CHAR:
        if (entering_code) {
            if (swallow_char) {
                swallow_char = false;
            } else if ((std::iswalnum(static_cast<wint_t>(key)) || key == L'-') && code_text.size() < 12) {
                code_text += static_cast<wchar_t>(std::towupper(static_cast<wint_t>(key)));
            }
        }
        return 0;
    case WM_KEYDOWN:
    case WM_KEYUP: {
        const bool pressed = message == WM_KEYDOWN;
        const bool first_press = pressed && (details & (1LL << 30)) == 0;
        if (entering_code) {
            if (pressed) handle_code_key(window, key);
            return 0;
        }
        if (show_scores) {
            if (pressed) handle_scores_key(key);
            return 0;
        }
        switch (key) {
        case VK_LEFT: input.left = pressed; break;
        case VK_RIGHT: input.right = pressed; break;
        case VK_UP: input.up = pressed; break;
        case VK_DOWN: input.down = pressed; break;
        default:
            if (pressed) handle_key(window, key, first_press);
            break;
        }
        return 0;
    }
    case WM_TIMER: {
        const auto now = Clock::now();
        const float seconds = std::min(std::chrono::duration<float>(now - last_tick).count(), 0.05f);
        last_tick = now;
        if (focused && !entering_code && !show_scores) {
            pending_seconds += seconds;
            moving = false;
            movement_block = tg::MovementBlock::none;
            while (pending_seconds >= tg::simulation_step) {
                const auto before = rig.truck;
                const auto block = tg::move(rig, input, tg::simulation_step, &current_level.world);
                if (block != tg::MovementBlock::none) movement_block = block;
                const bool step_moving = before.x != rig.truck.x || before.y != rig.truck.y ||
                                         before.heading != rig.truck.heading;
                moving = moving || step_moving;
                handle_events(tg::update_mission(mission, current_level, rig, step_moving,
                                                 tg::simulation_step));
                pending_seconds -= tg::simulation_step;
            }
        } else {
            pending_seconds = 0.0f;
            moving = false;
            movement_block = tg::MovementBlock::none;
        }
        update_camera();
        InvalidateRect(window, nullptr, FALSE);
        return 0;
    }
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT: {
        PAINTSTRUCT paint_info{};
        HDC target = BeginPaint(window, &paint_info);
        RECT client{};
        bool failed = !target || !GetClientRect(window, &client);
        if (!failed && client.right > 0 && client.bottom > 0) {
            HDC canvas = CreateCompatibleDC(target);
            HBITMAP canvas_bitmap = CreateCompatibleBitmap(target, tg::canvas_width, tg::canvas_height);
            HDC composed = CreateCompatibleDC(target);
            HBITMAP composed_bitmap = CreateCompatibleBitmap(target, client.right, client.bottom);
            if (!canvas || !canvas_bitmap || !composed || !composed_bitmap) {
                failed = true;
            } else {
                HGDIOBJ previous_canvas = SelectObject(canvas, canvas_bitmap);
                HGDIOBJ previous_composed = SelectObject(composed, composed_bitmap);
                if (!previous_canvas || !previous_composed) {
                    failed = true;
                } else {
                    const bool rendered = render(canvas);
                    const float scale = std::min(static_cast<float>(client.right) / tg::canvas_width,
                                                 static_cast<float>(client.bottom) / tg::canvas_height);
                    const int width = static_cast<int>(tg::canvas_width * scale);
                    const int height = static_cast<int>(tg::canvas_height * scale);
                    failed = !rendered ||
                             !FillRect(composed, &client, static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH))) ||
                             !SetStretchBltMode(composed, HALFTONE) || !SetBrushOrgEx(composed, 0, 0, nullptr) ||
                             (width > 0 && height > 0 &&
                              !StretchBlt(composed, (client.right - width) / 2, (client.bottom - height) / 2,
                                          width, height, canvas, 0, 0, tg::canvas_width, tg::canvas_height,
                                          SRCCOPY)) ||
                             !BitBlt(target, 0, 0, client.right, client.bottom, composed, 0, 0, SRCCOPY);
                }
                if (previous_canvas) SelectObject(canvas, previous_canvas);
                if (previous_composed) SelectObject(composed, previous_composed);
            }
            if (composed_bitmap) DeleteObject(composed_bitmap);
            if (composed) DeleteDC(composed);
            if (canvas_bitmap) DeleteObject(canvas_bitmap);
            if (canvas) DeleteDC(canvas);
        }
        EndPaint(window, &paint_info);
        if (failed) {
            KillTimer(window, 1);
            MessageBoxW(window, L"Unable to draw the game.", L"Truck Yard", MB_OK | MB_ICONERROR);
            PostMessageW(window, WM_CLOSE, 0, 0);
        }
        return 0;
    }
    case WM_GETMINMAXINFO: {
        auto* limits = reinterpret_cast<MINMAXINFO*>(details);
        limits->ptMinTrackSize = {800, 480};
        return 0;
    }
    case WM_DESTROY:
        KillTimer(window, 1);
        PostQuitMessage(0);
        return 0;
    default:
        return DefWindowProcW(window, message, key, details);
    }
}

HFONT make_font(int height, int weight) {
    return CreateFontW(-height, 0, 0, 0, weight, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                       CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");
}

} // namespace

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR command_line, int show_command) {
    SetProcessDPIAware();
    tg::LevelConfig config;
    if (!command_line || !*command_line || !tg::parse_level_code(command_line, config)) {
        config.rig = tg::VehicleType::truck;
        config.size = tg::YardSize::medium;
        config.difficulty = 1;
        config.number = random_number();
    }
    if (!load_level(config)) return 1;
    {
        std::wstring error;
        scores_path = tg::default_best_times_path(error);
        const tg::ScoreLoad loaded = scores_path.empty() ? tg::ScoreLoad{false, false, 0, error}
                                                         : tg::load_best_times(scores_path, best_times);
        scores_error = !loaded.ok;
        if (!loaded.ok) {
            scores_status = L"Best times unavailable: " + loaded.error;
            show_notice(L"Couldn't load best times (press B for details). New times may not be saved.");
        } else if (loaded.bad_lines > 0) {
            scores_warning = true;
            scores_status = L"Skipped " + std::to_wstring(loaded.bad_lines) +
                            L" unreadable line(s). A .bak copy of the file is kept on the next save.";
            show_notice(L"Some saved best times were unreadable and were skipped (press B for details).");
        } else {
            scores_status = loaded.missing ? L"Best times are saved here when you finish a job."
                                           : L"Saved on this computer.";
        }
    }
    title_font = make_font(30, FW_BOLD);
    code_font = make_font(32, FW_BOLD);
    body_font = make_font(19, FW_SEMIBOLD);
    small_font = make_font(16, FW_NORMAL);
    sign_font = make_font(26, FW_BOLD);
    door_font = make_font(20, FW_BOLD);

    WNDCLASSW window_class{};
    window_class.lpfnWndProc = window_proc;
    window_class.hInstance = instance;
    window_class.lpszClassName = L"TruckYardWindow";
    window_class.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    const ATOM registered = RegisterClassW(&window_class);
    RECT work{0, 0, 1600, 900};
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
    const float fit = std::min({1.0f, 0.94f * static_cast<float>(work.right - work.left) / tg::canvas_width,
                                0.90f * static_cast<float>(work.bottom - work.top) / tg::canvas_height});
    RECT bounds{0, 0, static_cast<int>(tg::canvas_width * fit), static_cast<int>(tg::canvas_height * fit)};
    AdjustWindowRect(&bounds, WS_OVERLAPPEDWINDOW, FALSE);
    const int window_w = bounds.right - bounds.left;
    const int window_h = bounds.bottom - bounds.top;
    main_window = registered ? CreateWindowExW(
        0, window_class.lpszClassName, L"Truck Yard", WS_OVERLAPPEDWINDOW,
        work.left + std::max(0L, (work.right - work.left - window_w) / 2),
        work.top + std::max(0L, (work.bottom - work.top - window_h) / 2), window_w, window_h,
        nullptr, nullptr, instance, nullptr) : nullptr;

    int result = 1;
    if (!main_window) {
        MessageBoxW(nullptr, L"Unable to create the game window.", L"Truck Yard", MB_OK | MB_ICONERROR);
    } else if (!SetTimer(main_window, 1, 16, nullptr)) {
        MessageBoxW(main_window, L"Unable to start the game timer.", L"Truck Yard", MB_OK | MB_ICONERROR);
        DestroyWindow(main_window);
    } else {
        update_title();
        ShowWindow(main_window, show_command);
        MSG message{};
        BOOL received;
        while ((received = GetMessageW(&message, nullptr, 0, 0)) > 0) {
            TranslateMessage(&message);
            DispatchMessageW(&message);
        }
        if (received == -1) {
            MessageBoxW(nullptr, L"The Windows message loop failed.", L"Truck Yard", MB_OK | MB_ICONERROR);
        } else {
            result = static_cast<int>(message.wParam);
        }
    }
    for (HFONT font : {title_font, code_font, body_font, small_font, sign_font, door_font}) DeleteObject(font);
    return result;
}
