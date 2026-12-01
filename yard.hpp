#pragma once

#include <cstdint>
#include <cwchar>
#include <stdexcept>
#include <string>
#include <vector>
#include "truck.hpp"

namespace truck_game {

// Deterministic SplitMix64 generator: identical level codes give identical yards.
struct Random {
    std::uint64_t state;
    explicit Random(std::uint64_t seed) : state(seed) {}
    std::uint64_t next() {
        state += 0x9E3779B97F4A7C15ull;
        std::uint64_t z = state;
        z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
        z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
        return z ^ (z >> 31);
    }
    float uniform() { return static_cast<float>(next() >> 40) * (1.0f / 16777216.0f); }
    float range(float low, float high) { return low + (high - low) * uniform(); }
    int below(int count) { return static_cast<int>(next() % static_cast<std::uint64_t>(count)); }
    bool chance(float probability) { return uniform() < probability; }
};

enum class YardSize { small, medium, large };

struct LevelConfig {
    VehicleType rig = VehicleType::truck;
    YardSize size = YardSize::medium;
    int difficulty = 2;          // 1 easy .. 3 hard
    std::uint32_t number = 0;    // 0 .. 99999
};

constexpr std::uint32_t level_numbers = 100000;

inline std::wstring level_code(const LevelConfig& config) {
    const wchar_t rig = config.rig == VehicleType::semi ? L'S'
                      : config.rig == VehicleType::full ? L'F' : L'C';
    const wchar_t size = config.size == YardSize::small ? L'S'
                       : config.size == YardSize::large ? L'L' : L'M';
    wchar_t text[16];
    std::swprintf(text, 16, L"%c%c%d-%05u", rig, size, config.difficulty,
                  static_cast<unsigned>(config.number % level_numbers));
    return text;
}

// Accepts codes such as "CM2-04821", case-insensitive, ignoring spaces and dashes.
inline bool parse_level_code(const std::wstring& text, LevelConfig& config) {
    std::wstring code;
    for (const wchar_t c : text) {
        if (c == L' ' || c == L'-' || c == L'\t') continue;
        code += (c >= L'a' && c <= L'z') ? static_cast<wchar_t>(c - 32) : c;
    }
    if (code.size() != 8) return false;
    LevelConfig parsed;
    switch (code[0]) {
    case L'C': parsed.rig = VehicleType::truck; break;
    case L'S': parsed.rig = VehicleType::semi; break;
    case L'F': parsed.rig = VehicleType::full; break;
    default: return false;
    }
    switch (code[1]) {
    case L'S': parsed.size = YardSize::small; break;
    case L'M': parsed.size = YardSize::medium; break;
    case L'L': parsed.size = YardSize::large; break;
    default: return false;
    }
    if (code[2] < L'1' || code[2] > L'3') return false;
    parsed.difficulty = code[2] - L'0';
    std::uint32_t number = 0;
    for (std::size_t i = 3; i < 8; ++i) {
        if (code[i] < L'0' || code[i] > L'9') return false;
        number = number * 10 + static_cast<std::uint32_t>(code[i] - L'0');
    }
    parsed.number = number;
    config = parsed;
    return true;
}

// Yard layout, in world pixels. Buildings line the north fence; their dock doors face
// south. Below the doors are painted bay lanes, then a protected maneuvering apron,
// then a mixed storage band split by the protected gate road.
constexpr float wall_y = 210.0f;
constexpr float lane_depth = 190.0f;
constexpr float apron_top = wall_y + lane_depth;
constexpr float loop_radius = 170.0f;
constexpr float upper_lane = apron_top + 75.0f;
constexpr float lower_lane = upper_lane + 2.0f * loop_radius;
constexpr float stage_y = lower_lane + 120.0f;
constexpr float apron_bottom = stage_y + 100.0f;
constexpr float road_height = 380.0f;
constexpr float bay_pitch = 120.0f;
constexpr float bay_door = 78.0f;
constexpr float target_margin = 470.0f;
constexpr float loop_reach = 300.0f;
constexpr float corridor_half = 170.0f;
constexpr float unload_seconds = 5.0f;
constexpr float load_seconds = 6.0f;

struct Rect {
    float left, top, right, bottom;
};

inline bool rects_overlap(const Rect& a, const Rect& b, float margin = 0.0f) {
    return a.left < b.right + margin && b.left < a.right + margin &&
           a.top < b.bottom + margin && b.top < a.bottom + margin;
}

enum class Site { distribution, paper, steel, sawmill, chemical, food };
constexpr int site_count = 6;

enum class ObstacleKind {
    pallets, roll_cages, forklift, dumpster, container, reefer, light_pole, barrier,
    tank, silo, drums, ibc, paper_rolls, pulp_bales, coils, scrap_bin, beams,
    lumber, logs, pipe_rack
};

struct Obstacle {
    ObstacleKind kind;
    float x, y, width, height;  // axis-aligned, centered
    Rect rect() const { return {x - width / 2, y - height / 2, x + width / 2, y + height / 2}; }
    BodyBox box() const { return body_box(x, y, 0, -width / 2, -height / 2, width / 2, height / 2); }
};

enum class Role { outbound, inbound, other };

struct Building {
    Rect rect;
    Role role = Role::other;
    int name = 0;  // index into site's building names for Role::other
    int first_bay = 0;
    int bay_count = 0;
};

struct Bay {
    float x;
    int building;
    bool occupied = false;
};

struct SiteInfo {
    const wchar_t* name;
    const wchar_t* outbound_building;
    const wchar_t* outbound_cargo;
    const wchar_t* inbound_building;
    const wchar_t* inbound_cargo;
    const wchar_t* other_buildings[3];
    ObstacleKind themed[5];
};

inline const SiteInfo& site_info(Site site) {
    using K = ObstacleKind;
    static const SiteInfo sites[site_count] = {
        {L"Distribution centre", L"DISPATCH WAREHOUSE", L"Grocery pallets",
         L"GOODS IN", L"Supplier pallets", {L"CROSS-DOCK", L"RETURNS", L"TYRE SHOP"},
         {K::pallets, K::roll_cages, K::forklift, K::dumpster, K::container}},
        {L"Paper mill", L"PAPER STORE", L"Paper rolls", L"MILL INTAKE", L"Pulp bales",
         {L"PULP HALL", L"WINDER HALL", L"STORES"},
         {K::paper_rolls, K::pulp_bales, K::forklift, K::container, K::silo}},
        {L"Steel works", L"COIL WAREHOUSE", L"Steel coils", L"MELT SHOP", L"Scrap steel",
         {L"ROLLING MILL", L"STOCKYARD", L"WORKSHOP"},
         {K::coils, K::scrap_bin, K::beams, K::container, K::forklift}},
        {L"Sawmill", L"TIMBER SHED", L"Sawn timber", L"WORKSHOP", L"Blades & fittings",
         {L"DRYING KILNS", L"PLANING MILL", L"SAW HALL"},
         {K::lumber, K::logs, K::silo, K::forklift, K::dumpster}},
        {L"Chemical plant", L"FILLING HALL", L"Chemical drums", L"RAW MATERIALS",
         L"Bulk chemicals", {L"LAB", L"MIXING HALL", L"PUMP HOUSE"},
         {K::tank, K::drums, K::ibc, K::pipe_rack, K::barrier}},
        {L"Food factory", L"COLD STORE", L"Frozen food", L"PACKAGING HALL", L"Packaging",
         {L"BAKERY", L"PROCESSING", L"CANTEEN"},
         {K::reefer, K::pallets, K::roll_cages, K::dumpster, K::forklift}},
    };
    return sites[static_cast<int>(site)];
}

inline void obstacle_size(ObstacleKind kind, float& width, float& height) {
    switch (kind) {
    case ObstacleKind::pallets: width = 46; height = 46; break;
    case ObstacleKind::roll_cages: width = 36; height = 58; break;
    case ObstacleKind::forklift: width = 34; height = 62; break;
    case ObstacleKind::dumpster: width = 78; height = 46; break;
    case ObstacleKind::container: width = 56; height = 134; break;
    case ObstacleKind::reefer: width = 56; height = 134; break;
    case ObstacleKind::light_pole: width = 18; height = 18; break;
    case ObstacleKind::barrier: width = 20; height = 96; break;
    case ObstacleKind::tank: width = 100; height = 100; break;
    case ObstacleKind::silo: width = 72; height = 72; break;
    case ObstacleKind::drums: width = 46; height = 46; break;
    case ObstacleKind::ibc: width = 42; height = 42; break;
    case ObstacleKind::paper_rolls: width = 54; height = 54; break;
    case ObstacleKind::pulp_bales: width = 46; height = 62; break;
    case ObstacleKind::coils: width = 50; height = 50; break;
    case ObstacleKind::scrap_bin: width = 84; height = 52; break;
    case ObstacleKind::beams: width = 40; height = 150; break;
    case ObstacleKind::lumber: width = 46; height = 132; break;
    case ObstacleKind::logs: width = 72; height = 156; break;
    case ObstacleKind::pipe_rack: width = 30; height = 220; break;
    }
}

// Difficulty-3 "tight" bay: goods stacked in front of the door block the straight-in
// line, leaving a lane along the dock wall. The rig drives along it past the door and
// reverses in through a quarter turn.
struct Approach {
    int bay = -1;
    float side = 1.0f;    // +1: rig waits east of the door before reversing, -1: west
    float lane_y = 0.0f;  // centre line of the lane along the dock wall
    Rect block{};         // bounding box of the stacked goods
    ObstacleKind goods = ObstacleKind::pallets;
    float exit_x = 0.0f;  // where a departing rig leaves the lane, clear of the goods
};

inline float approach_lane(VehicleType type) { return type == VehicleType::full ? 530.0f : 500.0f; }

// Quarter-turn radii (for the trailer rear) the certifier tries, best first.
inline std::vector<float> approach_radii(VehicleType type) {
    return type == VehicleType::full ? std::vector<float>{230.0f, 200.0f, 260.0f}
                                     : std::vector<float>{160.0f, 190.0f, 130.0f};
}

// How far past the door the truck's rear axle stops before reversing.
inline float approach_pull(VehicleType type) {
    const auto radii = approach_radii(type);
    return *std::max_element(radii.begin(), radii.end()) + 40.0f +
           trailer_dimensions(type).hitch_to_axle + hitch_offset(type);
}

// Fence holding the entry gate, in the level's canonical frame (docks on the north wall).
// A top gate sits in the dock wall itself, in a gap left between the buildings.
enum class GateSide { bottom, left, right, top };
constexpr int gate_side_count = 4;
// Half of the building-free gap around a dock-wall gate: its whole protected road fits.
constexpr float dock_gate_half = corridor_half + 10.0f;
// Side gates sit low enough for the entry run to turn up the loop leg onto the upper lane.
constexpr float side_gate_min_y = upper_lane + 300.0f;

struct Level {
    LevelConfig config;
    Site site = Site::distribution;
    float width = 1500.0f;   // yard; the public road lies outside the gate fence
    float height = 1160.0f;
    GateSide gate_side = GateSide::bottom;
    float gate_x = 750.0f;   // gate centre on its fence line
    float gate_y = 1160.0f;
    float gate_width = 220.0f;
    // Quarter turns (clockwise) from the canonical frame to the screen. Physics and
    // controls are vehicle-relative, so this only changes which screen side the docks face.
    int rotation = 0;
    float loop_left = 0.0f;
    float loop_right = 0.0f;
    bool service_truck = false;  // load/unload the truck body as well as the trailer
    bool has_inbound = false;
    bool access_fallback = false;
    std::vector<Building> buildings;
    std::vector<Bay> bays;
    std::vector<Obstacle> obstacles;
    std::vector<Trailer> parked;  // trailers occupying other dock doors
    std::vector<int> inbound_bays;
    std::vector<int> outbound_bays;
    std::vector<Rect> protected_zones;
    std::vector<Approach> approaches;
    float dock_offset = 16.0f;
    float dock_angle = 0.12f;
    World world;

    const SiteInfo& info() const { return site_info(site); }
};

inline const wchar_t* building_name(const Level& level, const Building& building) {
    const auto& info = level.info();
    if (building.role == Role::outbound) return info.outbound_building;
    if (building.role == Role::inbound) return info.inbound_building;
    return info.other_buildings[building.name % 3];
}

inline Point gate_inward(const Level& level) {
    switch (level.gate_side) {
    case GateSide::left: return {1.0f, 0.0f};
    case GateSide::right: return {-1.0f, 0.0f};
    case GateSide::top: return {0.0f, 1.0f};
    default: return {0.0f, -1.0f};
    }
}

// Signed distance of a point beyond the gate fence (negative: inside the yard).
inline float beyond_fence(const Level& level, Point p) {
    switch (level.gate_side) {
    case GateSide::left: return -p.x;
    case GateSide::right: return p.x - level.width;
    case GateSide::top: return -p.y;
    default: return p.y - level.height;
    }
}

// Yard plus the public road outside the gate fence.
inline Bounds outer_bounds(const Level& level) {
    switch (level.gate_side) {
    case GateSide::left: return {-road_height, 0.0f, level.width, level.height};
    case GateSide::right: return {0.0f, 0.0f, level.width + road_height, level.height};
    case GateSide::top: return {0.0f, -road_height, level.width, level.height};
    default: return {0.0f, 0.0f, level.width, level.height + road_height};
    }
}

inline Rig start_rig(const Level& level) {
    Rig rig;
    const Point in = gate_inward(level);
    rig.truck.type = level.config.rig;
    rig.truck.x = level.gate_x - in.x * 160.0f;
    rig.truck.y = level.gate_y - in.y * 160.0f;
    rig.truck.heading = std::atan2(in.x, -in.y);
    rig.trailer.type = level.config.rig;
    rig.trailer.attached = true;
    rig.trailer.heading = rig.truck.heading;
    rig.trailer.front_heading = rig.truck.heading;
    place_hitch(rig.trailer, hitch(rig.truck));
    return rig;
}

inline Trailer parked_trailer(float x) {
    Trailer trailer;
    trailer.type = VehicleType::semi;
    trailer.heading = pi;
    trailer.front_heading = pi;
    trailer.x = x;
    trailer.y = wall_y + 2.0f + trailer_dimensions(VehicleType::semi).back;
    return trailer;
}

namespace detail {

inline std::uint64_t level_seed(const LevelConfig& config) {
    return 0x5452554B59415244ull ^ (static_cast<std::uint64_t>(config.number) * 0x9E3779B1ull) ^
           (static_cast<std::uint64_t>(config.rig) << 40) ^
           (static_cast<std::uint64_t>(config.size) << 44) ^
           (static_cast<std::uint64_t>(config.difficulty) << 48);
}

inline bool eligible(const Level& level, float x) {
    return x >= target_margin && x <= level.width - target_margin;
}

// Orientation and gate fence come from their own stream, so they never disturb the
// building, job and obstacle draws.
struct GatePlan {
    int rotation;
    GateSide side;
    float along;  // 0..1 position along the usable part of the gate's fence
};

inline GatePlan gate_plan(const LevelConfig& config) {
    Random orient(level_seed(config) ^ 0x4F5249454E544154ull);
    GatePlan plan;
    plan.rotation = orient.below(4);
    const float side = orient.uniform();
    plan.along = orient.uniform();
    plan.side = side < 0.25f ? GateSide::left : side < 0.5f ? GateSide::right
              : side < 0.75f ? GateSide::bottom : GateSide::top;
    return plan;
}

inline float dock_gate_x(const Level& level, const GatePlan& plan) {
    return target_margin + plan.along * (level.width - 2.0f * target_margin);
}

// Lays buildings out along [from, to] of the dock wall, in the given widths.
inline void place_row(Level& level, Random& random, std::vector<float> widths, float from, float to) {
    const int count = static_cast<int>(widths.size());
    if (count == 0) return;
    float total = 0;
    for (const float w : widths) total += w;
    const float available = to - from - 50.0f * static_cast<float>(count - 1);
    if (total > available) {
        for (auto& w : widths) w *= available / total;
        total = available;
    }
    std::vector<float> gaps(count + 1);
    float gap_total = 0;
    for (auto& g : gaps) {
        g = random.range(0.2f, 1.0f);
        gap_total += g;
    }
    const float spare = available - total;
    float x = from;
    for (int i = 0; i < count; ++i) {
        x += spare * gaps[i] / gap_total + (i > 0 ? 50.0f : 0.0f);
        Building building;
        building.rect = {x, random.range(24.0f, 64.0f), x + widths[i], wall_y};
        building.name = random.below(3);
        const int bays = static_cast<int>((widths[i] - 50.0f) / bay_pitch);
        building.first_bay = static_cast<int>(level.bays.size());
        building.bay_count = std::max(bays, 0);
        const float first = x + (widths[i] - static_cast<float>(bays - 1) * bay_pitch) / 2;
        for (int b = 0; b < bays; ++b) {
            level.bays.push_back({first + static_cast<float>(b) * bay_pitch,
                                  static_cast<int>(level.buildings.size())});
        }
        level.buildings.push_back(building);
        x += widths[i];
    }
}

inline void layout_buildings(Level& level, Random& random) {
    level.buildings.clear();
    level.bays.clear();
    const int count = level.config.size == YardSize::small ? 2 + random.below(2)
                    : level.config.size == YardSize::medium ? 3 : 3 + random.below(2);
    std::vector<float> widths;
    for (int i = 0; i < count; ++i) widths.push_back(random.range(330.0f, 620.0f));
    if (level.gate_side != GateSide::top) {
        place_row(level, random, widths, 40.0f, level.width - 40.0f);
        return;
    }
    // Dock-wall gate: split the buildings either side of a gap wide enough for its road.
    const float left_end = level.gate_x - dock_gate_half;
    const float right_start = level.gate_x + dock_gate_half;
    const float lengths[2] = {left_end - 40.0f, level.width - 40.0f - right_start};
    int room[2];
    for (int s = 0; s < 2; ++s) room[s] = std::max(0, static_cast<int>((lengths[s] + 50.0f) / 260.0f));
    int left = std::min(room[0], static_cast<int>(std::lround(count * lengths[0] / (lengths[0] + lengths[1]))));
    int right = std::min(room[1], count - left);
    left = std::min(room[0], count - right);
    place_row(level, random, {widths.begin(), widths.begin() + left}, 40.0f, left_end);
    place_row(level, random, {widths.begin() + left, widths.begin() + left + right}, right_start,
              level.width - 40.0f);
}

// Starting bay indices in a building that can host the job (1 or 2 adjacent doors).
inline std::vector<int> target_choices(const Level& level, const Building& building, int doors) {
    std::vector<int> choices;
    for (int i = 0; i + doors <= building.bay_count; ++i) {
        bool ok = true;
        for (int d = 0; d < doors; ++d) {
            ok = ok && eligible(level, level.bays[building.first_bay + i + d].x);
        }
        if (ok) choices.push_back(building.first_bay + i);
    }
    return choices;
}

inline bool assign_roles(Level& level, Random& random) {
    const int doors = level.service_truck ? 2 : 1;
    std::vector<int> candidates;
    for (int i = 0; i < static_cast<int>(level.buildings.size()); ++i) {
        if (!target_choices(level, level.buildings[i], doors).empty()) candidates.push_back(i);
    }
    if (candidates.empty()) return false;
    const int outbound = candidates[random.below(static_cast<int>(candidates.size()))];
    level.buildings[outbound].role = Role::outbound;
    auto choices = target_choices(level, level.buildings[outbound], doors);
    const int first = choices[random.below(static_cast<int>(choices.size()))];
    for (int d = 0; d < doors; ++d) level.outbound_bays.push_back(first + d);
    if (level.has_inbound) {
        std::vector<int> others;
        for (const int c : candidates) {
            if (c != outbound) others.push_back(c);
        }
        if (others.empty()) {
            level.has_inbound = false;
        } else {
            const int inbound = others[random.below(static_cast<int>(others.size()))];
            level.buildings[inbound].role = Role::inbound;
            choices = target_choices(level, level.buildings[inbound], doors);
            const int start = choices[random.below(static_cast<int>(choices.size()))];
            for (int d = 0; d < doors; ++d) level.inbound_bays.push_back(start + d);
        }
    }
    return true;
}

inline bool is_target(const Level& level, int bay) {
    for (const int b : level.outbound_bays) if (b == bay) return true;
    for (const int b : level.inbound_bays) if (b == bay) return true;
    return false;
}

inline bool free_spot(const Level& level, const Rect& rect) {
    if (rect.left < 12 || rect.top < 12 || rect.right > level.width - 12 ||
        rect.bottom > level.height - 14) return false;
    for (const auto& zone : level.protected_zones) {
        if (rects_overlap(rect, zone, 24.0f)) return false;
    }
    for (const auto& building : level.buildings) {
        if (rects_overlap(rect, building.rect, 14.0f)) return false;
    }
    for (const auto& obstacle : level.obstacles) {
        if (rects_overlap(rect, obstacle.rect(), 14.0f)) return false;
    }
    return true;
}

inline bool try_place(Level& level, ObstacleKind kind, float x, float y, bool rotated) {
    float w, h;
    obstacle_size(kind, w, h);
    if (rotated && kind != ObstacleKind::light_pole) std::swap(w, h);
    const Obstacle obstacle{kind, x, y, w, h};
    if (!free_spot(level, obstacle.rect())) return false;
    level.obstacles.push_back(obstacle);
    return true;
}

inline void place_obstacles(Level& level, Random& random) {
    const auto& info = level.info();
    const float area = level.width * level.height / (1500.0f * 1260.0f);
    const int base[] = {9, 19, 32};
    const int target = static_cast<int>(static_cast<float>(base[level.config.difficulty - 1]) * area);
    int placed = 0;
    for (int attempt = 0; attempt < target * 80 && placed < target; ++attempt) {
        const ObstacleKind kind = random.chance(0.12f) ? ObstacleKind::light_pole
                                : random.chance(0.08f) ? ObstacleKind::barrier
                                : info.themed[random.below(5)];
        const bool rotated = random.chance(0.5f);
        const float x = random.range(20.0f, level.width - 20.0f);
        const float y = random.range(20.0f, level.height - 20.0f);
        if (!try_place(level, kind, x, y, rotated)) continue;
        ++placed;
        // Real yards store goods in rows.
        if (kind != ObstacleKind::light_pole && random.chance(0.5f)) {
            const auto& last = level.obstacles.back();
            const bool along_x = random.chance(0.5f);
            const float step = (along_x ? last.width : last.height) + 12.0f;
            const int extra = 1 + random.below(3);
            float cx = last.x;
            float cy = last.y;
            for (int i = 0; i < extra && placed < target; ++i) {
                cx += along_x ? step : 0.0f;
                cy += along_x ? 0.0f : step;
                if (!try_place(level, kind, cx, cy, rotated)) break;
                ++placed;
            }
        }
    }
}

// Separate stream: easier difficulties and the ordinary obstacle draw are unaffected.
inline void plan_approaches(Level& level) {
    level.approaches.clear();
    if (level.config.difficulty != 3 || level.access_fallback || level.service_truck) return;
    Random random(level_seed(level.config) ^ 0x5449474854424159ull);
    if (!random.chance(0.7f)) return;
    const VehicleType rig = level.config.rig;
    const float reach = approach_pull(rig) + 130.0f;  // truck body and margin beyond the axle
    const int bay = level.outbound_bays[0];
    const float x = level.bays[bay].x;
    const bool east = x + reach <= level.width - 40.0f;
    const bool west = x - reach >= 40.0f;
    Approach a;
    a.bay = bay;
    if (level.gate_side == GateSide::bottom || level.gate_side == GateSide::top) {
        // Prefer waiting on the side away from the gate, so the exit never doubles back.
        const float away = x >= level.gate_x ? 1.0f : -1.0f;
        a.side = (away > 0 ? east : west) ? away : -away;
    } else {
        // A side gate's road joins the loop on its own side; arrive along the lane from there.
        a.side = level.gate_side == GateSide::left ? 1.0f : -1.0f;
        if (!(a.side > 0 ? east : west)) return;
    }
    a.lane_y = approach_lane(rig);
    const float half = random.range(85.0f, 125.0f);
    const float centre = x + random.range(-15.0f, 15.0f);
    const float top = a.lane_y + random.range(92.0f, 108.0f);
    a.block = {centre - half, top, centre + half,
               std::min(lower_lane - 64.0f, top + random.range(110.0f, 150.0f))};
    const auto& themed = level.info().themed;
    ObstacleKind kind = themed[random.below(5)];
    if (kind == ObstacleKind::forklift) kind = ObstacleKind::container;
    a.goods = kind;
    // Leave along the lane, past the goods, then down; keep the gate turn >= 2 loop radii away.
    a.exit_x = x + a.side * (half + 260.0f);
    if ((level.gate_side == GateSide::bottom || level.gate_side == GateSide::top) &&
        std::abs(level.gate_x - a.exit_x) < 2.0f * loop_radius + 20.0f) {
        a.exit_x = level.gate_x + a.side * (2.0f * loop_radius + 20.0f);
    }
    const float extent = std::max(reach, std::abs(a.exit_x - x) + 100.0f);
    if (a.side > 0) level.loop_right = std::max(level.loop_right, x + extent);
    else level.loop_left = std::min(level.loop_left, x - extent);
    level.approaches.push_back(a);
}

// Fills each planned block with a tidy stack of the site's goods.
inline void stack_approach_goods(Level& level) {
    for (auto& a : level.approaches) {
        float w, h;
        obstacle_size(a.goods, w, h);
        const float depth = a.block.bottom - a.block.top;
        if (h > depth) std::swap(w, h);
        if (h > depth) {
            a.goods = ObstacleKind::pallets;
            obstacle_size(a.goods, w, h);
        }
        const float gap = 8.0f;
        const float span = a.block.right - a.block.left;
        const int cols = std::max({1, static_cast<int>((span + gap) / (w + gap)),
                                   static_cast<int>(std::ceil((140.0f + gap) / (w + gap)))});
        const int rows = std::max(1, static_cast<int>((depth + gap) / (h + gap)));
        const float total_w = cols * w + (cols - 1) * gap;
        const float total_h = rows * h + (rows - 1) * gap;
        // Always straddle the door's straight line.
        const float door = level.bays[a.bay].x;
        const float slack = total_w / 2 - 70.0f;
        const float cx = std::clamp((a.block.left + a.block.right) / 2, door - slack, door + slack);
        const float left = cx - total_w / 2;
        a.block = {left, a.block.top, left + total_w, a.block.top + total_h};
        for (int r = 0; r < rows; ++r) {
            for (int c = 0; c < cols; ++c) {
                level.obstacles.push_back({a.goods, left + c * (w + gap) + w / 2,
                                           a.block.top + r * (h + gap) + h / 2, w, h});
            }
        }
    }
}

inline void finish_layout(Level& level, Random& random) {
    const int d = level.config.difficulty - 1;
    const float occupied_chance[] = {0.15f, 0.4f, 0.65f};
    for (int i = 0; i < static_cast<int>(level.bays.size()); ++i) {
        if (!level.access_fallback && !is_target(level, i) && random.chance(occupied_chance[d])) {
            level.bays[i].occupied = true;
            level.parked.push_back(parked_trailer(level.bays[i].x));
        }
    }
    const float gate_widths[] = {240.0f, 215.0f, 195.0f};
    level.gate_width = gate_widths[d];
    const bool dock_gap = level.gate_side == GateSide::top;  // buildings left a gate gap
    level.gate_side = GateSide::bottom;
    const float bottom_x = level.access_fallback ? level.width / 2
                                                 : random.range(target_margin, level.width - target_margin);
    level.gate_x = bottom_x;
    level.gate_y = level.height;
    const GatePlan plan = gate_plan(level.config);
    level.rotation = plan.rotation;
    if (!level.access_fallback && (plan.side != GateSide::top || dock_gap)) {
        level.gate_side = plan.side;
        if (plan.side == GateSide::left || plan.side == GateSide::right) {
            level.gate_x = plan.side == GateSide::left ? 0.0f : level.width;
            level.gate_y = side_gate_min_y + plan.along * (level.height - 150.0f - side_gate_min_y);
        } else if (plan.side == GateSide::top) {
            // The buildings were laid out around this gap (layout_buildings).
            level.gate_x = dock_gate_x(level, plan);
            level.gate_y = 0.0f;
        }
    }
    const bool side_gate = level.gate_side == GateSide::left || level.gate_side == GateSide::right;
    const float offsets[] = {18.0f, 13.0f, 9.0f};
    const float angles[] = {0.13f, 0.10f, 0.075f};
    level.dock_offset = offsets[d];
    level.dock_angle = angles[d];

    float low = side_gate ? level.bays[level.outbound_bays[0]].x : level.gate_x;
    float high = low;
    for (const int b : level.outbound_bays) {
        low = std::min(low, level.bays[b].x);
        high = std::max(high, level.bays[b].x);
    }
    for (const int b : level.inbound_bays) {
        low = std::min(low, level.bays[b].x);
        high = std::max(high, level.bays[b].x);
    }
    level.loop_left = low - loop_reach;
    level.loop_right = high + loop_reach;
    plan_approaches(level);
    if (side_gate && !level.approaches.empty()) {
        // A tight bay's exit drops from the dock lane before turning to the side gate; the
        // drop needs room for both 90-degree turns, so that gate stays below the staging line.
        level.gate_y = stage_y + plan.along * (level.height - 150.0f - stage_y);
    }

    // Conservative reserved space; full-job simulation below is the acceptance test.
    level.protected_zones = {
        {std::max(0.0f, level.loop_left - 140.0f), apron_top,
         std::min(level.width, level.loop_right + 140.0f), apron_bottom},
    };
    if (level.gate_side == GateSide::top) {
        // Road from the dock-wall gate down between the buildings onto the apron.
        level.protected_zones.push_back({level.gate_x - corridor_half, -10.0f,
                                         level.gate_x + corridor_half, apron_top + 1.0f});
    } else if (!side_gate) {
        level.protected_zones.push_back({level.gate_x - corridor_half, apron_bottom - 10.0f,
                                         level.gate_x + corridor_half, level.height + 10.0f});
    } else {
        // Gate road along gate_y to the loop leg on the gate's side, and the exit's drop
        // from the lower lane down to the gate road.
        const bool left = level.gate_side == GateSide::left;
        const float loop_x = left ? level.loop_left : level.loop_right;
        const float exit_x = level.approaches.empty() ? level.bays[level.outbound_bays[0]].x
                                                      : level.approaches[0].exit_x;
        const float top = level.gate_y - corridor_half;
        const float bottom = std::min(level.height + 10.0f, level.gate_y + corridor_half);
        level.protected_zones.push_back(left ? Rect{6.0f, top, exit_x + corridor_half, bottom}
                                             : Rect{exit_x - corridor_half, top, level.width - 6.0f, bottom});
        for (const float x : {loop_x, exit_x}) {
            if (bottom <= apron_bottom - 10.0f) break;  // the gate road runs through the apron
            level.protected_zones.push_back({std::max(6.0f, x - corridor_half), apron_bottom - 10.0f,
                                             std::min(level.width - 6.0f, x + corridor_half), bottom});
        }
    }
    for (const auto& building : level.buildings) {
        level.protected_zones.push_back({building.rect.left - 20.0f, wall_y,
                                         building.rect.right + 20.0f, apron_top + 1.0f});
    }
    if (!level.access_fallback) place_obstacles(level, random);
    stack_approach_goods(level);

    auto& world = level.world;
    world.bounds = outer_bounds(level);
    for (const auto& building : level.buildings) {
        const auto& r = building.rect;
        world.obstacles.push_back(body_box(0, 0, 0, r.left, r.top, r.right, r.bottom));
    }
    for (const auto& obstacle : level.obstacles) world.obstacles.push_back(obstacle.box());
    for (const auto& trailer : level.parked) {
        BodyBox boxes[3];
        const int count = trailer_boxes(trailer, boxes);
        for (int i = 0; i < count; ++i) world.obstacles.push_back(boxes[i]);
    }
    const float gate_low = (side_gate ? level.gate_y : level.gate_x) - level.gate_width / 2;
    const float gate_high = (side_gate ? level.gate_y : level.gate_x) + level.gate_width / 2;
    if (level.gate_side == GateSide::top) {
        world.obstacles.push_back(body_box(0, 0, 0, 0, -4, gate_low, 4));
        world.obstacles.push_back(body_box(0, 0, 0, gate_high, -4, level.width, 4));
    } else if (!side_gate) {
        world.obstacles.push_back(body_box(0, 0, 0, 0, level.height - 4, gate_low, level.height + 4));
        world.obstacles.push_back(body_box(0, 0, 0, gate_high, level.height - 4,
                                           level.width, level.height + 4));
    } else {
        const float x = level.gate_x;
        world.obstacles.push_back(body_box(0, 0, 0, x - 4, 0, x + 4, gate_low));
        world.obstacles.push_back(body_box(0, 0, 0, x - 4, gate_high, x + 4, level.height));
    }
}

inline Level safe_layout(const Level& source) {
    Level level;
    level.config = source.config;
    level.site = source.site;
    level.width = source.width;
    level.height = source.height;
    level.service_truck = source.service_truck;
    level.has_inbound = source.has_inbound;
    level.access_fallback = true;
    // Two separated warehouses, two doors each, and a central straight gate road.
    // Only rig/size/difficulty/job flags affect these collision geometries.
    const float center = level.width / 2;
    for (int i = 0; i < 2; ++i) {
        const float first = center + (i == 0 ? -240.0f : 120.0f);
        Building building;
        building.rect = {first - 65.0f, 40, first + bay_pitch + 65.0f, wall_y};
        building.role = i == 0 ? Role::outbound : level.has_inbound ? Role::inbound : Role::other;
        building.first_bay = i * 2;
        building.bay_count = 2;
        level.buildings.push_back(building);
        for (int b = 0; b < 2; ++b) level.bays.push_back({first + b * bay_pitch, i});
    }
    level.outbound_bays = level.service_truck ? std::vector<int>{0, 1} : std::vector<int>{0};
    if (level.has_inbound) {
        level.inbound_bays = level.service_truck ? std::vector<int>{2, 3} : std::vector<int>{2};
    }
    Random random(level_seed(level.config));
    finish_layout(level, random);
    return level;
}

inline Level generate_candidate(const LevelConfig& requested) {
    Level level;
    level.config = requested;
    level.config.difficulty = std::clamp(requested.difficulty, 1, 3);
    level.config.number = requested.number % level_numbers;
    const LevelConfig& config = level.config;
    Random random(level_seed(config));
    switch (config.size) {
    case YardSize::small: level.width = 1500; level.height = 1260; break;
    case YardSize::medium: level.width = 1900; level.height = 1400; break;
    case YardSize::large: level.width = 2400; level.height = 1560; break;
    }
    level.site = static_cast<Site>(random.below(site_count));
    level.service_truck = config.rig != VehicleType::semi && random.chance(0.5f);
    const bool wants_inbound = random.chance(0.45f);
    if (const GatePlan plan = gate_plan(config); plan.side == GateSide::top) {
        level.gate_side = GateSide::top;
        level.gate_x = dock_gate_x(level, plan);
    }
    for (int attempt = 0; attempt < 42; ++attempt) {
        // If the dock-wall gap leaves no workable doors, the gate moves to the bottom fence.
        if (attempt == 21) level.gate_side = GateSide::bottom;
        level.has_inbound = wants_inbound;
        level.outbound_bays.clear();
        level.inbound_bays.clear();
        layout_buildings(level, random);
        if (assign_roles(level, random)) {
            // Prefer another layout over silently dropping a wanted inbound stage.
            if (wants_inbound && !level.has_inbound && attempt < 6) continue;
            finish_layout(level, random);
            return level;
        }
    }
    level.has_inbound = wants_inbound;
    return safe_layout(level);
}

} // namespace detail

// ---------------------------------------------------------------- mission

enum class Unit { truck, trailer };
enum class Load { inbound_cargo, empty, outbound_cargo };

struct UnitJob {
    bool serviced = false;
    Load load = Load::empty;
    float progress = 0.0f;  // seconds at the current door
    int bay = -1;           // door the unit is docked at, or -1
};

struct Mission {
    bool entered = false;
    bool finished = false;
    float time = 0.0f;
    UnitJob truck;
    UnitJob trailer;
};

enum MissionEvent : unsigned {
    event_none = 0,
    event_entered = 1,
    event_unloaded = 2,
    event_loaded = 4,
    event_finished = 8,
};

inline Mission start_mission(const Level& level) {
    Mission mission;
    const Load initial = level.has_inbound ? Load::inbound_cargo : Load::empty;
    mission.trailer = {true, initial};
    mission.truck = {level.service_truck, initial};
    return mission;
}

inline float unit_heading(const Rig& rig, Unit unit) {
    return unit == Unit::truck ? rig.truck.heading : rig.trailer.heading;
}

inline Point unit_rear(const Rig& rig, Unit unit) {
    if (unit == Unit::truck) {
        return local_point(rig.truck.x, rig.truck.y, rig.truck.heading, 0,
                           truck_rear(rig.truck.type));
    }
    return local_point(rig.trailer.x, rig.trailer.y, rig.trailer.heading, 0,
                       trailer_dimensions(rig.trailer.type).back);
}

// The unit's rear must touch the door, centered and square to the building.
inline int docked_bay(const Level& level, const Rig& rig, Unit unit,
                      const std::vector<int>& candidates) {
    if (unit == Unit::truck && rig.trailer.attached) return -1;
    if (std::abs(std::remainder(unit_heading(rig, unit) - pi, 2.0f * pi)) > level.dock_angle) {
        return -1;
    }
    const Point rear = unit_rear(rig, unit);
    if (rear.y < wall_y - 2.0f || rear.y > wall_y + 16.0f) return -1;
    for (const int bay : candidates) {
        if (std::abs(rear.x - level.bays[bay].x) <= level.dock_offset) return bay;
    }
    return -1;
}

inline const std::vector<int>& unit_targets(const Level& level, const UnitJob& job) {
    static const std::vector<int> none;
    if (!job.serviced) return none;
    if (job.load == Load::inbound_cargo) return level.inbound_bays;
    if (job.load == Load::empty) return level.outbound_bays;
    return none;
}

inline bool job_done(const Mission& mission) {
    return (!mission.truck.serviced || mission.truck.load == Load::outbound_cargo) &&
           mission.trailer.load == Load::outbound_cargo;
}

inline bool truck_entered(const Level& level, const Truck& truck) {
    return beyond_fence(level, local_point(truck.x, truck.y, truck.heading, 0, -45)) < 0.0f;
}

inline bool rig_outside(const Level& level, const Rig& rig) {
    BodyBox boxes[4];
    int count = trailer_boxes(rig.trailer, boxes);
    boxes[count++] = truck_box(rig.truck);
    const Point n = gate_inward(level);
    for (int i = 0; i < count; ++i) {
        const auto& b = boxes[i];
        const float extent = b.half_width * std::abs(b.side.x * n.x + b.side.y * n.y) +
                             b.half_length * std::abs(b.length.x * n.x + b.length.y * n.y);
        if (beyond_fence(level, b.center) - extent <= 4.0f) return false;
    }
    return true;
}

// Advances the timer and dock work. rig_moving: the truck moved during this update.
inline unsigned update_mission(Mission& mission, const Level& level, const Rig& rig,
                               bool rig_moving, float seconds) {
    if (mission.finished) return event_none;
    unsigned events = event_none;
    if (!mission.entered && truck_entered(level, rig.truck)) {
        mission.entered = true;
        events |= event_entered;
    }
    if (!mission.entered) return events;
    mission.time += seconds;
    for (const Unit unit : {Unit::truck, Unit::trailer}) {
        UnitJob& job = unit == Unit::truck ? mission.truck : mission.trailer;
        const auto& targets = unit_targets(level, job);
        const int bay = targets.empty() ? -1 : docked_bay(level, rig, unit, targets);
        if (bay != job.bay) {
            job.bay = bay;
            job.progress = 0.0f;
        }
        const bool still = unit == Unit::trailer && !rig.trailer.attached ? true : !rig_moving;
        if (bay < 0 || !still) continue;
        job.progress += seconds;
        const bool unloading = job.load == Load::inbound_cargo;
        if (job.progress >= (unloading ? unload_seconds : load_seconds)) {
            job.load = unloading ? Load::empty : Load::outbound_cargo;
            job.progress = 0.0f;
            job.bay = -1;
            events |= unloading ? event_unloaded : event_loaded;
        }
    }
    if (job_done(mission) && rig.trailer.attached && rig_outside(level, rig)) {
        mission.finished = true;
        events |= event_finished;
    }
    return events;
}

inline float unit_duration(const UnitJob& job) {
    return job.load == Load::inbound_cargo ? unload_seconds : load_seconds;
}

} // namespace truck_game

#include "yard_access.hpp"
