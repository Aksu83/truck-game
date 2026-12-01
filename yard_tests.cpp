// Level generation, mission, runtime certification, and independent witness replay.
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include "yard.hpp"

using namespace truck_game;

namespace {

int failures = 0;

void check(bool condition, const char* message, const std::wstring& code = L"") {
    if (!condition) {
        std::fwprintf(stderr, L"FAILED %ls: %hs\n", code.c_str(), message);
        ++failures;
    }
}

constexpr float dt = simulation_step;
using access::Driver;

bool in_approach(const Level& level, const Rect& r) {
    for (const auto& a : level.approaches) {
        if (r.left >= a.block.left - 0.5f && r.right <= a.block.right + 0.5f &&
            r.top >= a.block.top - 0.5f && r.bottom <= a.block.bottom + 0.5f) return true;
    }
    return false;
}

bool drive_job(const Level& level) {
    const auto result = access::validate(level);
    if (!result.completed) std::printf("Access failed at %s\n", result.stage);
    return result.completed;
}

void check_codes() {
    LevelConfig config{VehicleType::full, YardSize::large, 3, 4821};
    check(level_code(config) == L"FL3-04821", "code formatting");
    LevelConfig parsed;
    check(parse_level_code(L" fl3 04821 ", parsed) && level_code(parsed) == L"FL3-04821",
          "code parsing is case and separator tolerant");
    check(!parse_level_code(L"XL3-04821", parsed) && !parse_level_code(L"FL4-04821", parsed) &&
          !parse_level_code(L"FL3-0482", parsed) && !parse_level_code(L"FL3-0482A", parsed),
          "invalid codes are rejected");
    for (std::uint32_t n = 0; n < 300; n += 7) {
        for (int r = 0; r < 3; ++r) {
            LevelConfig c{static_cast<VehicleType>(r), static_cast<YardSize>(n % 3),
                          static_cast<int>(1 + n % 3), n * 331 % level_numbers};
            LevelConfig back;
            check(parse_level_code(level_code(c), back) && level_code(back) == level_code(c),
                  "code round trip");
        }
    }
}

bool same(const Level& a, const Level& b) {
    if (a.approaches.size() != b.approaches.size()) return false;
    for (std::size_t i = 0; i < a.approaches.size(); ++i) {
        const auto& x = a.approaches[i];
        const auto& y = b.approaches[i];
        if (x.bay != y.bay || x.side != y.side || x.block.left != y.block.left ||
            x.block.top != y.block.top || x.block.right != y.block.right ||
            x.block.bottom != y.block.bottom || x.goods != y.goods) return false;
    }
    if (a.site != b.site || a.gate_x != b.gate_x || a.gate_y != b.gate_y || a.gate_side != b.gate_side ||
        a.rotation != b.rotation || a.service_truck != b.service_truck ||
        a.has_inbound != b.has_inbound || a.access_fallback != b.access_fallback ||
        a.obstacles.size() != b.obstacles.size() ||
        a.bays.size() != b.bays.size() || a.inbound_bays != b.inbound_bays ||
        a.outbound_bays != b.outbound_bays || a.world.obstacles.size() != b.world.obstacles.size()) {
        return false;
    }
    for (std::size_t i = 0; i < a.obstacles.size(); ++i) {
        if (a.obstacles[i].x != b.obstacles[i].x || a.obstacles[i].y != b.obstacles[i].y ||
            a.obstacles[i].kind != b.obstacles[i].kind) return false;
    }
    for (std::size_t i = 0; i < a.bays.size(); ++i) {
        if (a.bays[i].x != b.bays[i].x || a.bays[i].occupied != b.bays[i].occupied) return false;
    }
    return true;
}

bool same_world(const World& a, const World& b) {
    if (a.bounds.left != b.bounds.left || a.bounds.top != b.bounds.top ||
        a.bounds.right != b.bounds.right || a.bounds.bottom != b.bounds.bottom ||
        a.obstacles.size() != b.obstacles.size()) return false;
    for (std::size_t i = 0; i < a.obstacles.size(); ++i) {
        const auto& x = a.obstacles[i];
        const auto& y = b.obstacles[i];
        if (x.center.x != y.center.x || x.center.y != y.center.y ||
            x.side.x != y.side.x || x.side.y != y.side.y ||
            x.length.x != y.length.x || x.length.y != y.length.y ||
            x.half_width != y.half_width || x.half_length != y.half_length) return false;
    }
    return true;
}

// Replays only recorded public controls, without the validator's routing or
// steering helpers, and checks every committed state including detached trailers.
bool replay(const Level& level, const std::vector<access::Action>& actions) {
    Rig rig = start_rig(level);
    Mission mission = start_mission(level);
    unsigned events = 0;
    int releases = 0;
    int attachments = 0;
    int services = 0;
    for (const auto& action : actions) {
        if (action.coupling) {
            const bool attached = rig.trailer.attached;
            const auto result = toggle_coupling(rig, &level.world);
            if (result != (attached ? CouplingResult::released : CouplingResult::attached)) return false;
            if (attached) ++releases;
            else ++attachments;
        } else {
            const auto before = rig.truck;
            const Mission previous = mission;
            move(rig, action.input, simulation_step, &level.world);
            const bool moved = before.x != rig.truck.x || before.y != rig.truck.y ||
                               before.heading != rig.truck.heading;
            events |= update_mission(mission, level, rig, moved, simulation_step);
            for (const auto unit : {Unit::truck, Unit::trailer}) {
                const auto& old = unit == Unit::truck ? previous.truck : previous.trailer;
                const auto& job = unit == Unit::truck ? mission.truck : mission.trailer;
                if (old.load == job.load) continue;
                const auto& targets = unit_targets(level, old);
                const int index = unit == Unit::trailer ? 0 : 1;
                if (index >= static_cast<int>(targets.size()) ||
                    docked_bay(level, rig, unit, targets) != targets[index]) return false;
                ++services;
            }
        }
        if (rig_hits_world(rig, level.world) || trailer_hits_world(rig.trailer, level.world) ||
            bodies_collide(rig.truck, rig.trailer) || !inside_yard(rig.trailer, level.world.bounds) ||
            (rig.trailer.attached && jackknifed(rig))) return false;
        const auto box = truck_box(rig.truck);
        const float ex = std::abs(box.side.x) * box.half_width + std::abs(box.length.x) * box.half_length;
        const float ey = std::abs(box.side.y) * box.half_width + std::abs(box.length.y) * box.half_length;
        if (!std::isfinite(box.center.x) || !std::isfinite(box.center.y) ||
            box.center.x - ex < level.world.bounds.left || box.center.x + ex > level.world.bounds.right ||
            box.center.y - ey < level.world.bounds.top || box.center.y + ey > level.world.bounds.bottom) return false;
    }
    const int visits = level.has_inbound ? 2 : 1;
    return mission.finished && job_done(mission) && rig.trailer.attached && rig_outside(level, rig) &&
           (events & event_entered) && (events & event_loaded) && (events & event_finished) &&
           (!level.has_inbound || (events & event_unloaded)) &&
           services == visits * (level.service_truck ? 2 : 1) &&
           releases == (level.service_truck ? visits : 0) && releases == attachments;
}

void check_access_fallbacks() {
    int combinations = 0;
    for (int r = 0; r < 3; ++r) {
        for (int size = 0; size < 3; ++size) {
            for (int difficulty = 1; difficulty <= 3; ++difficulty) {
                for (int both = 0; both <= (r == static_cast<int>(VehicleType::semi) ? 0 : 1); ++both) {
                    for (int inbound = 0; inbound < 2; ++inbound) {
                        Level source = detail::generate_candidate({static_cast<VehicleType>(r),
                            static_cast<YardSize>(size), difficulty, 0});
                        source.service_truck = both != 0;
                        source.has_inbound = inbound != 0;
                        const Level fallback = detail::safe_layout(source);
                        std::vector<access::Action> actions;
                        const auto result = access::validate(fallback, &actions);
                        const auto code = level_code(source.config);
                        if (!result.completed) std::printf("Fallback %d/%d failed at %s\n", both, inbound, result.stage);
                        check(result.completed, "every fallback geometry completes a real full job", code);
                        check(result.completed && replay(fallback, actions),
                              "fallback witness replays collision-free through every required door and exit", code);
                        for (int site = 0; site < site_count; ++site) {
                            source.config.number = level_numbers - 1;
                            source.site = static_cast<Site>(site);
                            const Level other = detail::safe_layout(source);
                            check(same_world(fallback.world, other.world) &&
                                  fallback.gate_x == other.gate_x &&
                                  fallback.loop_left == other.loop_left && fallback.loop_right == other.loop_right &&
                                  fallback.outbound_bays == other.outbound_bays &&
                                  fallback.inbound_bays == other.inbound_bays,
                                  "seed and site do not change the finite fallback access geometries", code);
                        }
                        ++combinations;
                    }
                }
            }
        }
    }
    std::printf("Certified and independently replayed all %d fallback rig/size/difficulty/job geometries.\n",
                combinations);
}

void check_rejection_and_recovery() {
    for (const auto type : {VehicleType::truck, VehicleType::semi, VehicleType::full}) {
        Level source = detail::generate_candidate({type, YardSize::small, 3, 4821});
        source.service_truck = type != VehicleType::semi;
        source.has_inbound = true;
        const Level clear = detail::safe_layout(source);
        check(access::validate(clear).completed, "negative-test starting yard is drivable");
        for (int blocked = 0; blocked < 4; ++blocked) {
            Level broken = clear;
            broken.access_fallback = false;
            if (blocked == 0) {
                broken.world.obstacles.push_back(body_box(0, 0, 0, 0, broken.height - 8,
                                                         broken.width, broken.height + 8));
            } else {
                const auto& targets = blocked == 1 ? broken.inbound_bays : broken.outbound_bays;
                const int index = blocked == 3 && broken.service_truck ? 1 : 0;
                const float x = broken.bays[targets[index]].x;
                broken.world.obstacles.push_back(body_box(0, 0, 0, x - 40, wall_y + 20,
                                                          x + 40, apron_top - 5));
            }
            check(!access::validate(broken).completed,
                  "blocked gate, inbound, outbound, or truck door cannot receive an access certificate");
            const Level recovered = detail::ensure_access(broken);
            check(recovered.access_fallback && same(recovered, clear) &&
                  same_world(recovered.world, clear.world),
                  "rejected layout deterministically becomes the fixed safe layout");
            check(recovered.config.rig == broken.config.rig && recovered.service_truck == broken.service_truck &&
                  recovered.has_inbound == broken.has_inbound && recovered.site == broken.site &&
                  level_code(recovered.config) == level_code(broken.config),
                  "fallback preserves the code, rig, site, and required cargo services");
        }
        Level invalid = clear;
        invalid.outbound_bays.clear();
        check(!access::validate(invalid).completed, "missing job doors are rejected");
        invalid = clear;
        invalid.world.obstacles.push_back(body_box(clear.gate_x, clear.height + 160, 0, -50, -50, 50, 50));
        check(!access::validate(invalid).completed, "overlapping spawn is rejected");

        Level exit_trap = clear;
        exit_trap.world.obstacles.push_back(body_box(clear.loop_right,
            (upper_lane + lower_lane) / 2, 0, -50, -50, 50, 50));
        const auto exit_result = access::validate(exit_trap);
        check(!exit_result.completed && std::strcmp(exit_result.stage, "exit") == 0,
              "certification includes exit after all cargo has been serviced");

        Level impossible = clear;
        impossible.height = 300.0f;
        bool rejected = false;
        try {
            detail::ensure_access(impossible);
        } catch (const std::runtime_error&) {
            rejected = true;
        }
        check(rejected, "an invalid fallback fails explicitly instead of returning an inaccessible level");
    }
}

void check_generation() {
    int variety_sites[site_count] = {};
    int inbound = 0;
    int both = 0;
    int fallbacks = 0;
    int obstacles_by_difficulty[3] = {};
    for (std::uint32_t n = 0; n < 1500; ++n) {
        const LevelConfig config{static_cast<VehicleType>(n % 3), static_cast<YardSize>((n / 3) % 3),
                                 static_cast<int>(1 + (n / 9) % 3), n * 7919 % level_numbers};
        const Level level = generate_level(config);
        const auto code = level_code(config);
        const Level repeated = generate_level(config);
        check(same(level, repeated) && same_world(level.world, repeated.world),
              "same code generates the same level and collision geometry", code);
        ++variety_sites[static_cast<int>(level.site)];
        inbound += level.has_inbound;
        both += level.service_truck;
        fallbacks += level.access_fallback;
        obstacles_by_difficulty[config.difficulty - 1] += static_cast<int>(level.obstacles.size());
        check(config.rig != VehicleType::semi || !level.service_truck,
              "semitractors have no cargo body to load", code);
        check(level.outbound_bays.size() == (level.service_truck ? 2u : 1u) &&
              (!level.has_inbound || level.inbound_bays.size() == level.outbound_bays.size()),
              "job has doors for every serviced unit", code);
        for (const auto& list : {level.inbound_bays, level.outbound_bays}) {
            for (const int b : list) {
                check(!level.bays[b].occupied && level.bays[b].x >= target_margin &&
                      level.bays[b].x <= level.width - target_margin, "target doors are free and reachable", code);
            }
        }
        if (level.has_inbound) {
            check(level.bays[level.inbound_bays[0]].building != level.bays[level.outbound_bays[0]].building,
                  "inbound and outbound use different buildings", code);
        }
        for (const auto& obstacle : level.obstacles) {
            const Rect r = obstacle.rect();
            check(r.left >= 0 && r.right <= level.width && r.top >= 0 && r.bottom <= level.height,
                  "obstacles are inside the yard", code);
            for (const auto& zone : level.protected_zones) {
                check(in_approach(level, r) || !rects_overlap(r, zone), "protected driving space is clear", code);
            }
            for (const auto& building : level.buildings) {
                check(!rects_overlap(r, building.rect), "obstacles avoid buildings", code);
            }
        }
        // The protected space really is free of every collidable thing except fences
        // and a tight bay's deliberate goods stack.
        World probe;
        for (std::size_t i = 0; i < level.world.obstacles.size(); ++i) {
            const std::size_t o = i - level.buildings.size();
            if (i >= level.buildings.size() && o < level.obstacles.size() &&
                in_approach(level, level.obstacles[o].rect())) continue;
            probe.obstacles.push_back(level.world.obstacles[i]);
        }
        for (const auto& zone : level.protected_zones) {
            // Building dock lanes hold parked trailers; a dock-wall gate road starts at the fence.
            if (zone.top < apron_top - 1.0f && zone.top >= 0.0f) continue;
            const auto box = body_box(0, 0, 0, zone.left + 1, std::max(zone.top + 1, 6.0f), zone.right - 1,
                                      std::min(zone.bottom, level.height - 6.0f));
            check(!hits_obstacle(box, probe), "no collider intrudes into the apron or gate road", code);
        }
        const Rig rig = start_rig(level);
        check(!rig_hits_world(rig, level.world) && inside_yard(rig.trailer, level.world.bounds) &&
              !truck_entered(level, rig.truck) && rig_outside(level, rig),
              "rig starts outside the gate, clear of everything", code);
    }
    for (int s = 0; s < site_count; ++s) check(variety_sites[s] > 100, "all site themes appear");
    check(inbound > 400 && inbound < 1100, "inbound unloading is a random factor");
    check(both > 300 && both < 700, "truck-and-trailer jobs are a random factor");
    check(obstacles_by_difficulty[0] < obstacles_by_difficulty[1] &&
          obstacles_by_difficulty[1] < obstacles_by_difficulty[2], "harder levels have more obstacles");
    const Level small = generate_level({VehicleType::truck, YardSize::small, 2, 1});
    const Level large = generate_level({VehicleType::truck, YardSize::large, 2, 1});
    check(small.width < large.width && small.height < large.height, "yard sizes vary");
    check(level_code(generate_level({VehicleType::truck, YardSize::small, 2, 1}).config) == L"CS2-00001",
          "level keeps its code");
    std::printf("Validated 1500 repeated generated codes (%d used the safe fallback).\n", fallbacks);
}

void check_mission_rules() {
    LevelConfig config{VehicleType::truck, YardSize::small, 1, 0};
    Level level;
    for (std::uint32_t n = 0;; ++n) {
        config.number = n;
        level = generate_level(config);
        if (!level.has_inbound && !level.service_truck) break;
    }
    Driver d(level);
    for (int i = 0; i < 60; ++i) d.step({});
    check(!d.mission.entered && d.mission.time == 0.0f, "timer waits at the gate");
    Input up;
    up.up = true;
    while (!d.mission.entered && d.clock < 5.0f) d.step(up);
    check(d.mission.entered && d.mission.time <= dt * 1.01f, "timer starts on yard entry");
    for (int i = 0; i < 20; ++i) d.step(up);
    Input back;
    back.down = true;
    for (int i = 0; i < 360; ++i) d.step(back);
    check(rig_outside(level, d.rig) && !d.mission.finished && d.mission.time > 2.0f,
          "leaving before the job does not stop the timer");

    // Docked pose: the unit's rear square against the door.
    Rig docked = start_rig(level);
    const float door = level.bays[level.outbound_bays[0]].x;
    docked.truck.heading = pi;
    docked.trailer.heading = pi;
    docked.trailer.front_heading = pi;
    const float back_offset = trailer_dimensions(docked.trailer.type).back;
    docked.trailer.x = door;
    docked.trailer.y = wall_y + 1.0f + back_offset;
    const auto coupling = hitch(docked.trailer);
    docked.truck.x = coupling.x;
    docked.truck.y = coupling.y + hitch_offset(docked.truck.type);
    Mission mission = start_mission(level);
    mission.entered = true;
    update_mission(mission, level, docked, true, 1.0f);
    check(mission.trailer.load == Load::empty, "moving units do not load");
    float worked = 0.0f;
    while (mission.trailer.load == Load::empty && worked < 20.0f) {
        update_mission(mission, level, docked, false, 0.1f);
        worked += 0.1f;
    }
    check(mission.trailer.load == Load::outbound_cargo && std::abs(worked - load_seconds) < 0.25f,
          "a still, docked trailer loads in the stated time");
    Rig skewed = docked;
    skewed.trailer.x += level.dock_offset + 2.0f;
    check(docked_bay(level, skewed, Unit::trailer, level.outbound_bays) < 0, "off-centre docking is rejected");
    skewed = docked;
    skewed.trailer.heading += level.dock_angle + 0.02f;
    check(docked_bay(level, skewed, Unit::trailer, level.outbound_bays) < 0, "crooked docking is rejected");
    check(!rig_hits_world(docked, level.world), "docked pose is collision free");

    // A restart is a fresh attempt: no carried-over time or cargo.
    const Mission fresh = start_mission(level);
    check(!fresh.entered && fresh.time == 0.0f && fresh.trailer.load == Load::empty && !fresh.finished,
          "restart clears progress");
    Mission truck_job = start_mission(generate_level({VehicleType::full, YardSize::small, 1, 3}));
    truck_job.trailer.load = Load::outbound_cargo;
    check(!truck_job.truck.serviced || !job_done(truck_job), "both units must be serviced");
}

void check_drivability() {
    int driven = 0;
    int with_inbound = 0;
    int with_truck = 0;
    for (int rig = 0; rig < 3; ++rig) {
        for (int size = 0; size < 3; ++size) {
            for (int difficulty = 1; difficulty <= 3; ++difficulty) {
                for (std::uint32_t n = 0; n < 6; ++n) {
                    const LevelConfig config{static_cast<VehicleType>(rig), static_cast<YardSize>(size),
                        difficulty, n == 5 ? level_numbers - 1
                                          : (n * 104729u + rig * 31u + size * 7u) % level_numbers};
                    const Level level = generate_level(config);
                    std::vector<access::Action> actions;
                    const bool ok = access::validate(level, &actions).completed;
                    check(ok && replay(level, actions),
                          "generated witness replays gate -> every assigned door -> gate", level_code(config));
                    ++driven;
                    with_inbound += level.has_inbound;
                    with_truck += level.service_truck;
                }
            }
        }
    }
    std::printf("Drove %d generated jobs (%d with inbound unloading, %d truck+trailer).\n",
                driven, with_inbound, with_truck);
    check(with_inbound > 0 && with_truck > 0, "drivability covers every job type");
}

// Hard levels sometimes stack goods in front of the outbound door: the straight-in line is
// blocked, and the certified witness reverses in through a roughly 90-degree turn.
void check_tight_approaches() {
    int tight[3] = {};
    int eligible[3] = {};
    int replayed[3] = {};
    for (std::uint32_t n = 0; n < 240; ++n) {
        const LevelConfig config{static_cast<VehicleType>(n % 3), static_cast<YardSize>((n / 3) % 3),
                                 static_cast<int>(1 + (n / 9) % 3), n * 6007u % level_numbers};
        const Level level = generate_level(config);
        const auto code = level_code(config);
        const int rig = n % 3;
        if (config.difficulty < 3 || level.service_truck || level.access_fallback) {
            check(level.approaches.empty(), "tight approaches only on difficulty 3 trailer jobs", code);
            continue;
        }
        ++eligible[rig];
        if (level.approaches.empty()) continue;
        ++tight[rig];
        const auto& a = level.approaches[0];
        const float door = level.bays[a.bay].x;
        check(a.bay == level.outbound_bays[0] && a.block.left < door - 60.0f && a.block.right > door + 60.0f &&
              a.block.top > a.lane_y + 60.0f && a.block.bottom < lower_lane - 40.0f,
              "goods sit across the door's straight line, below the dock lane", code);

        // Straight in: a rig aligned with the door hits the goods within a short pull-out,
        // far too little run to straighten a trailer.
        Rig straight = start_rig(level);
        straight.truck.heading = straight.trailer.heading = straight.trailer.front_heading = pi;
        straight.truck.wheel_angle = 0.0f;
        straight.trailer.x = door;
        straight.trailer.y = wall_y + 1.0f + trailer_dimensions(straight.trailer.type).back;
        const auto coupling = hitch(straight.trailer);
        straight.truck.x = coupling.x;
        straight.truck.y = coupling.y + hitch_offset(straight.truck.type);
        check(!rig_hits_world(straight, level.world), "the docked pose itself is free", code);
        // Reversing straight in needs a pose with the whole rig aligned outside the door.
        const auto body = truck_box(straight.truck);
        const float length = body.center.y + body.half_length - wall_y;
        float run = 0.0f;
        while (run < 400.0f && !rig_hits_world(straight, level.world)) {
            run += 2.0f;
            straight.truck.y += 2.0f;
            straight.trailer.y += 2.0f;
        }
        check(run < length - 30.0f, "straight-in approach is blocked by the goods", code);

        if (replayed[rig] >= 4) continue;
        ++replayed[rig];
        std::vector<access::Action> actions;
        check(access::validate(level, &actions).completed && replay(level, actions),
              "tight level certifies and its witness replays", code);
        // The witness reverses with the trailer turned roughly square to the door.
        Rig rig_state = start_rig(level);
        float widest = 0.0f;
        for (const auto& action : actions) {
            if (action.coupling) {
                toggle_coupling(rig_state, &level.world);
                continue;
            }
            move(rig_state, action.input, simulation_step, &level.world);
            if (action.input.down && rig_state.trailer.attached &&
                std::abs(rig_state.trailer.x - door) < 400.0f && rig_state.trailer.y < a.block.top) {
                widest = std::max(widest, std::abs(std::remainder(rig_state.trailer.heading - pi, 2.0f * pi)));
            }
        }
        check(widest > 1.3f, "docking needs a roughly 90-degree reverse", code);
    }
    std::printf("Tight bays: truck %d/%d, semi %d/%d, full %d/%d eligible hard levels.\n",
                tight[0], eligible[0], tight[1], eligible[1], tight[2], eligible[2]);
    for (int r = 0; r < 3; ++r) check(replayed[r] > 0, "every rig gets tight bays");
}

// Docks face any screen side (rotation) and the gate sits on any fence, including the dock
// wall itself. Every combination must certify with real entry and exit, per rig.
void check_orientations() {
    constexpr int G = gate_side_count;
    int combos[G][4] = {};      // gate side x dock rotation
    int generated[G] = {};
    int fallbacks[G] = {};
    int tight_by_gate[G] = {};
    int replayed[G][3] = {};    // gate side x rig
    float side_low = 1e9f;
    int dock_planned = 0;
    int dock_moved = 0;  // dock-wall plans whose building gap left no workable doors
    for (std::uint32_t n = 0; n < 960; ++n) {
        const LevelConfig config{static_cast<VehicleType>(n % 3), static_cast<YardSize>((n / 3) % 3),
                                 static_cast<int>(1 + (n / 9) % 3), (n * 4513u + 17u) % level_numbers};
        const Level candidate = detail::generate_candidate(config);
        const Level level = generate_level(config);
        const auto code = level_code(config);
        const int g = static_cast<int>(candidate.gate_side);
        ++generated[g];
        if (detail::gate_plan(config).side == GateSide::top) {
            ++dock_planned;
            dock_moved += candidate.gate_side != GateSide::top;
        }
        fallbacks[g] += level.access_fallback;
        check(level.rotation >= 0 && level.rotation < 4, "rotation is a quarter turn", code);
        check(level.rotation == candidate.rotation, "fallback keeps the yard's orientation", code);
        if (level.access_fallback) continue;
        ++combos[g][level.rotation];
        tight_by_gate[g] += !level.approaches.empty();
        // Gate geometry: on its fence, inside the side, clear of the dock buildings.
        const float half = level.gate_width / 2;
        if (level.gate_side == GateSide::bottom || level.gate_side == GateSide::top) {
            check(level.gate_y == (level.gate_side == GateSide::top ? 0.0f : level.height) &&
                  level.gate_x >= target_margin && level.gate_x <= level.width - target_margin,
                  "bottom / dock-wall gate lies on its fence, clear of the corners", code);
        } else {
            check(level.gate_x == (level.gate_side == GateSide::left ? 0.0f : level.width) &&
                  level.gate_y >= side_gate_min_y && level.gate_y + half < level.height &&
                  (level.approaches.empty() || level.gate_y >= stage_y),
                  "side gate lies on its fence; tight-bay exits have room to drop to it", code);
            side_low = std::min(side_low, level.gate_y);
        }
        if (level.gate_side == GateSide::top) {
            // The opening and its road between the buildings are physically clear.
            for (const auto& building : level.buildings) {
                check(building.rect.right <= level.gate_x - corridor_half ||
                      building.rect.left >= level.gate_x + corridor_half,
                      "dock-wall gate road passes between buildings", code);
            }
            for (const auto& trailer : level.parked) {
                check(std::abs(trailer.x - level.gate_x) > corridor_half + 28.0f,
                      "no parked trailer blocks the dock-wall gate road", code);
            }
            const auto road = body_box(0, 0, 0, level.gate_x - half + 2, -road_height + 2,
                                       level.gate_x + half - 2, apron_top);
            check(!hits_obstacle(road, level.world), "dock-wall gate opening is clear to the apron", code);
        }
        const Rig start = start_rig(level);
        const Point in = gate_inward(level);
        check(std::abs(std::sin(start.truck.heading) - in.x) < 1e-5f &&
              std::abs(-std::cos(start.truck.heading) - in.y) < 1e-5f && !truck_entered(level, start.truck) &&
              rig_outside(level, start) && !rig_hits_world(start, level.world),
              "rig starts on the road facing in through the gate", code);
        const int r = static_cast<int>(config.rig);
        if (replayed[g][r] >= 3) continue;
        ++replayed[g][r];
        std::vector<access::Action> actions;
        check(access::validate(level, &actions).completed && replay(level, actions),
              "every gate side certifies gate -> doors -> gate and replays", code);
    }
    for (int g = 0; g < G; ++g) {
        for (int k = 0; k < 4; ++k) check(combos[g][k] > 0, "every gate side appears with every dock side");
        for (int r = 0; r < 3; ++r) check(replayed[g][r] > 0, "every rig is certified through every gate side");
        check(fallbacks[g] * 20 < generated[g], "no gate side often needs the safe fallback");
        check(tight_by_gate[g] > 0, "tight bays occur with every gate side");
    }
    check(side_low < lower_lane, "side gates also open beside the apron, above the lower lane");
    check(dock_moved * 5 < dock_planned, "most dock-wall gate plans keep their dock-wall gate");

    // Timer boundaries through side and dock-wall fences: starts on entry, stops only on a
    // complete exit.
    bool timed[G] = {};
    for (std::uint32_t n = 0; n < 400; ++n) {
        const Level level = generate_level({VehicleType::semi, YardSize::medium, 1, n});
        const int g = static_cast<int>(level.gate_side);
        if (level.gate_side == GateSide::bottom || level.access_fallback || timed[g]) continue;
        timed[g] = true;
        Driver d(level);
        Input up;
        up.up = true;
        while (!d.mission.entered && d.clock < 5.0f) d.step(up);
        const bool at_fence = level.gate_side == GateSide::top ? d.rig.truck.y < 80.0f
                                                                : d.rig.truck.y > upper_lane;
        check(d.mission.entered && d.mission.time <= dt * 1.01f && at_fence,
              "timer starts as the bumper crosses the gate fence", level_code(level.config));
        Input back;
        back.down = true;
        for (int i = 0; i < 360; ++i) d.step(back);
        check(rig_outside(level, d.rig) && !d.mission.finished,
              "leaving through the gate early does not finish", level_code(level.config));
    }
    check(timed[1] && timed[2] && timed[3], "timer checked through every non-bottom gate side");
    std::printf("Gate sides bottom/left/right/dock wall: %d/%d/%d/%d generated "
                "(%d/%d/%d/%d safe fallbacks); tight bays %d/%d/%d/%d; "
                "%d of %d dock-wall plans moved to the bottom fence.\n",
                generated[0], generated[1], generated[2], generated[3],
                fallbacks[0], fallbacks[1], fallbacks[2], fallbacks[3],
                tight_by_gate[0], tight_by_gate[1], tight_by_gate[2], tight_by_gate[3],
                dock_moved, dock_planned);
}

} // namespace

int main(int argc, char** argv) {
    check_codes();
    check_access_fallbacks();
    check_rejection_and_recovery();
    check_generation();
    check_orientations();
    check_tight_approaches();
    check_mission_rules();
    if (argc > 1) {
        LevelConfig config;
        std::wstring code(argv[1], argv[1] + std::strlen(argv[1]));
        if (parse_level_code(code, config)) {
            std::printf("%s\n", drive_job(generate_level(config)) ? "drove ok" : "failed");
        }
    } else {
        check_drivability();
    }
    if (failures) {
        std::printf("%d yard checks failed.\n", failures);
        return 1;
    }
    std::printf("All yard generation, mission, and drivability checks passed.\n");
    return 0;
}
