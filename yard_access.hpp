#pragma once

// Included by yard.hpp after the level, physics and mission definitions.
namespace truck_game {
namespace access {

struct Action {
    Input input;
    bool coupling = false;
};

struct Result {
    bool completed;
    const char* stage;
};

inline Input steer(float wheel, float target) {
    Input input;
    target = std::clamp(target, -max_wheel_angle, max_wheel_angle);
    if (target > wheel + 0.02f) {
        input.right = !(wheel < -0.02f && target <= 0.0f);
    } else if (target < wheel - 0.02f) {
        input.left = !(wheel > 0.02f && target >= 0.0f);
    } else if (std::abs(target) > 0.05f) {
        (target > 0 ? input.right : input.left) = true;
    }
    return input;
}

struct Driver {
    const Level& level;
    Rig rig;
    Mission mission;
    float clock = 0.0f;
    MovementBlock last = MovementBlock::none;
    std::vector<Action>* witness;

    explicit Driver(const Level& l, std::vector<Action>* actions = nullptr)
        : level(l), rig(start_rig(l)), mission(start_mission(l)), witness(actions) {}

    void step(const Input& input) {
        const auto before = rig.truck;
        last = move(rig, input, simulation_step, &level.world);
        const bool moving = before.x != rig.truck.x || before.y != rig.truck.y ||
                            before.heading != rig.truck.heading;
        update_mission(mission, level, rig, moving, simulation_step);
        clock += simulation_step;
        if (witness) witness->push_back({input, false});
    }

    bool couple(CouplingResult expected) {
        const auto result = toggle_coupling(rig, &level.world);
        if (witness) witness->push_back({{}, true});
        return result == expected;
    }
};

inline std::vector<Point> rounded_path(const std::vector<Point>& points, float radius) {
    std::vector<Point> path;
    auto add_line = [&](Point a, Point b) {
        const float length = std::hypot(b.x - a.x, b.y - a.y);
        const int steps = std::max(1, static_cast<int>(length / 6.0f));
        for (int i = 1; i <= steps; ++i) {
            const float t = static_cast<float>(i) / steps;
            path.push_back({a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t});
        }
    };
    path.push_back(points[0]);
    Point cursor = points[0];
    for (std::size_t i = 1; i + 1 < points.size(); ++i) {
        const Point p = points[i];
        const Point a = points[i - 1];
        const Point b = points[i + 1];
        const float la = std::hypot(p.x - a.x, p.y - a.y);
        const float lb = std::hypot(b.x - p.x, b.y - p.y);
        const float r = std::min({radius, la * 0.5f, lb * 0.5f});
        const Point in{p.x + (a.x - p.x) / la * r, p.y + (a.y - p.y) / la * r};
        const Point out{p.x + (b.x - p.x) / lb * r, p.y + (b.y - p.y) / lb * r};
        add_line(cursor, in);
        for (int s = 1; s <= 16; ++s) {
            const float t = s / 16.0f;
            const float u = 1 - t;
            path.push_back({u * u * in.x + 2 * u * t * p.x + t * t * out.x,
                            u * u * in.y + 2 * u * t * p.y + t * t * out.y});
        }
        cursor = out;
    }
    add_line(cursor, points.back());
    return path;
}

// Pure pursuit of the truck's rear axle. All motion goes through the real physics.
inline bool drive_forward(Driver& d, const std::vector<Point>& path) {
    std::size_t index = 0;
    float blocked = 0.0f;
    const float limit = d.clock + 90.0f;
    while (d.clock < limit) {
        const Point p{d.rig.truck.x, d.rig.truck.y};
        float best = 1e9f;
        for (std::size_t i = index; i < std::min(path.size(), index + 60); ++i) {
            const float dist = std::hypot(path[i].x - p.x, path[i].y - p.y);
            if (dist < best) {
                best = dist;
                index = i;
            }
        }
        if (index + 1 >= path.size() && best < 12.0f) return true;
        std::size_t ahead = index;
        while (ahead + 1 < path.size() &&
               std::hypot(path[ahead].x - p.x, path[ahead].y - p.y) < 75.0f) ++ahead;
        const Point t = path[ahead];
        const float wanted = std::atan2(t.x - p.x, -(t.y - p.y));
        const float alpha = std::remainder(wanted - d.rig.truck.heading, 2.0f * pi);
        const float distance = std::max(30.0f, std::hypot(t.x - p.x, t.y - p.y));
        const float wheel = std::atan(2.0f * wheelbase * std::sin(alpha) / distance);
        Input input = steer(d.rig.truck.wheel_angle, wheel);
        input.up = true;
        d.step(input);
        blocked = d.last == MovementBlock::none ? 0.0f : blocked + simulation_step;
        if (blocked > 0.5f) return false;
    }
    return false;
}

inline float wrap(float a) { return std::remainder(a, 2.0f * pi); }

inline bool reverse_to(Driver& d, float target_x, bool use_trailer, bool to_hitch,
                       const Point& hitch_goal) {
    const float limit = d.clock + 30.0f;
    float blocked = 0.0f;
    const float h = hitch_offset(d.rig.truck.type);
    while (d.clock < limit) {
        float wheel = 0.0f;
        const auto& truck = d.rig.truck;
        const auto& trailer = d.rig.trailer;
        if (!use_trailer) {
            const Point ref = to_hitch ? hitch(truck) : unit_rear(d.rig, Unit::truck);
            const float e = wrap(truck.heading - pi);
            const float e_goal = std::clamp(-(ref.x - target_x) / 70.0f, -0.4f, 0.4f);
            wheel = std::atan(wheelbase * (e - e_goal) / 28.0f);
        } else if (trailer.type != VehicleType::full) {
            const float length = trailer_dimensions(trailer.type).hitch_to_axle;
            const Point rear = unit_rear(d.rig, Unit::trailer);
            const float e = wrap(trailer.heading - pi);
            const float e_goal = std::clamp(-(rear.x - target_x) / 140.0f, -0.3f, 0.3f);
            const float phi_goal = std::asin(std::clamp(length * (e - e_goal) / 45.0f, -0.5f, 0.5f));
            const float phi = wrap(truck.heading - trailer.heading);
            const float rate = std::sin(phi) / length + (phi - phi_goal) / 16.0f;
            wheel = std::atan(rate * wheelbase / (1.0f + h * std::cos(phi) / length));
        } else {
            const Point rear = unit_rear(d.rig, Unit::trailer);
            const float e = wrap(trailer.heading - pi);
            const float e_goal = std::clamp(-(rear.x - target_x) / 220.0f, -0.25f, 0.25f);
            const float psi = wrap(trailer.front_heading - trailer.heading);
            const float psi_goal = std::asin(std::clamp(full_wheelbase * (e - e_goal) / 80.0f, -0.5f, 0.5f));
            const float phi = wrap(truck.heading - trailer.front_heading);
            const float phi_goal = std::asin(std::clamp(
                full_drawbar * (std::sin(psi) / full_wheelbase + (psi - psi_goal) / 30.0f), -0.6f, 0.6f));
            const float rate = std::sin(phi) / full_drawbar + (phi - phi_goal) / 12.0f;
            wheel = std::atan(rate * wheelbase / (1.0f + h * std::cos(phi) / full_drawbar));
        }
        Input input = steer(truck.wheel_angle, wheel);
        input.down = true;
        d.step(input);
        if (to_hitch) {
            const Point a = hitch(d.rig.truck);
            if (std::hypot(a.x - hitch_goal.x, a.y - hitch_goal.y) < 6.0f) return true;
        }
        blocked = d.last == MovementBlock::none ? 0.0f : blocked + simulation_step;
        if (blocked > 0.2f) return d.last == MovementBlock::obstacle ||
                                   (to_hitch && d.last == MovementBlock::collision);
    }
    return false;
}

inline void wait(Driver& d, float seconds) {
    const float end = d.clock + seconds;
    while (d.clock < end && !d.mission.finished) d.step({});
}

inline const Approach* approach_at(const Level& level, float door_x) {
    for (const auto& a : level.approaches) {
        if (std::abs(level.bays[a.bay].x - door_x) < 1.0f) return &a;
    }
    return nullptr;
}

// Route origin for the first leg: the gate rather than a dock door.
constexpr float at_gate = -1.0e9f;

struct Router {
    const Level& level;
    bool side_gate() const {
        return level.gate_side == GateSide::left || level.gate_side == GateSide::right;
    }
    float gate_loop() const {
        return level.gate_side == GateSide::right ? level.loop_right : level.loop_left;
    }
    // From a dock (or the gate road) to the lower lane; tight bays are left along their lane.
    std::vector<Point> leave(float from_x) const {
        if (from_x == at_gate) {
            // Bottom and dock-wall gates run straight onto the lower lane.
            if (!side_gate()) return {{level.gate_x, lower_lane}};
            return {{gate_loop(), level.gate_y}};
        }
        if (const auto* a = approach_at(level, from_x)) {
            // Depart a little below the arrival lane: a docked rig's axle is already near it.
            const float y = a->lane_y + (level.config.rig == VehicleType::full ? 0.0f : 35.0f);
            return {{from_x, y}, {a->exit_x, y}, {a->exit_x, lower_lane}};
        }
        return {{from_x, lower_lane}};
    }
    std::vector<Point> to_stage(float from_x, float door_x) const {
        auto p = leave(from_x);
        // A side gate's road meets its loop leg directly, possibly above the lower lane.
        const bool side_entry = from_x == at_gate && side_gate();
        if (const auto* a = approach_at(level, door_x)) {
            const float loop_x = a->side > 0 ? level.loop_left : level.loop_right;
            const float stop = door_x + a->side * approach_pull(level.config.rig);
            if (!side_entry) p.push_back({loop_x, lower_lane});
            p.insert(p.end(), {{loop_x, a->lane_y}, {stop, a->lane_y}});
        } else {
            const float loop_x = from_x == at_gate ? gate_loop() : level.loop_left;
            if (!side_entry) p.push_back({loop_x, lower_lane});
            p.insert(p.end(), {{loop_x, upper_lane}, {door_x, upper_lane}, {door_x, stage_y}});
        }
        return p;
    }
    std::vector<Point> to_exit(float from_x) const {
        const bool tight = approach_at(level, from_x) != nullptr;
        auto p = leave(from_x);
        from_x = p.back().x;
        if (side_gate()) {
            // Straight down to the gate road (which may lie above the lower lane), then out
            // through the side fence.
            if (!tight) p.back().y = level.gate_y;
            const float out = level.gate_side == GateSide::left ? -300.0f : level.width + 300.0f;
            p.insert(p.end(), {{from_x, level.gate_y}, {out, level.gate_y}});
            return p;
        }
        const float gx = level.gate_x;
        if (level.gate_side == GateSide::top) {
            // Back up between the buildings: a U-turn off the lower lane, or round the loop
            // onto the upper lane when the gate is too close for one.
            if (std::abs(gx - from_x) >= 2.0f * loop_radius) {
                p.insert(p.end(), {{gx, lower_lane}, {gx, -300.0f}});
            } else {
                p.insert(p.end(), {{level.loop_left, lower_lane}, {level.loop_left, upper_lane},
                                   {gx, upper_lane}, {gx, -300.0f}});
            }
            return p;
        }
        const float exit_y = level.height + 300.0f;
        if (gx < from_x - 2.0f * loop_radius || (tight && gx > from_x + 2.0f * loop_radius)) {
            p.insert(p.end(), {{gx, lower_lane}, {gx, exit_y}});
        } else {
            p.insert(p.end(), {{level.loop_left, lower_lane}, {level.loop_left, upper_lane},
                               {level.loop_right, upper_lane}, {level.loop_right, lower_lane},
                               {gx, lower_lane}, {gx, exit_y}});
        }
        return p;
    }
};

inline std::vector<Point> join(Point start, std::vector<Point> rest) {
    rest.insert(rest.begin(), start);
    std::vector<Point> clean;
    for (const auto& p : rest) {
        if (clean.empty() || std::hypot(p.x - clean.back().x, p.y - clean.back().y) > 1.0f) clean.push_back(p);
    }
    return clean;
}

inline Point truck_point(const Driver& d) { return {d.rig.truck.x, d.rig.truck.y}; }

// Rear-point reference for the trailer: along the lane, a quarter arc of radius r,
// then straight up into the door. Gives the trailer heading to hold and the signed
// cross-track error, generalising reverse_to's straight-line controller.
struct QuarterTurn {
    float door, lane, r, side;
    void at(Point p, float& heading, float& cross) const {
        const float cx = door + side * r;
        const float cy = lane - r;
        Point c;
        float mx, my;  // reversing direction of travel
        if ((p.x - cx) * side > 0 && p.y > cy) {
            c = {p.x, lane};
            mx = -side;
            my = 0;
        } else if (p.y > cy) {
            const float a = std::atan2(p.y - cy, p.x - cx);
            c = {cx + r * std::cos(a), cy + r * std::sin(a)};
            mx = -side * std::sin(a);
            my = side * std::cos(a);
        } else {
            c = {door, p.y};
            mx = 0;
            my = -1;
        }
        heading = std::atan2(-mx, my);
        cross = (p.x - c.x) * (-my) + (p.y - c.y) * mx;
    }
};

inline bool reverse_quarter(Driver& d, const QuarterTurn& path) {
    const float limit = d.clock + 30.0f;
    float blocked = 0.0f;
    const auto& truck = d.rig.truck;
    const auto& trailer = d.rig.trailer;
    const float h = hitch_offset(truck.type);
    const bool full = trailer.type == VehicleType::full;
    const float preview = full ? 30.0f : 0.0f;
    while (d.clock < limit) {
        const Point rear = unit_rear(d.rig, Unit::trailer);
        float wanted, cross, ahead, unused;
        path.at(rear, wanted, cross);
        path.at({rear.x - std::sin(trailer.heading) * preview, rear.y + std::cos(trailer.heading) * preview},
                ahead, unused);
        wanted += wrap(ahead - wanted);
        const float e = wrap(trailer.heading - wanted);
        float wheel;
        if (!full) {
            const float length = trailer_dimensions(trailer.type).hitch_to_axle;
            const float e_goal = std::clamp(-cross / 60.0f, -0.3f, 0.3f);
            const float phi_goal = std::asin(std::clamp(length * (e - e_goal) / 25.0f, -0.85f, 0.85f));
            const float phi = wrap(truck.heading - trailer.heading);
            const float rate = std::sin(phi) / length + (phi - phi_goal) / 16.0f;
            wheel = std::atan(rate * wheelbase / (1.0f + h * std::cos(phi) / length));
        } else {
            const float e_goal = std::clamp(-cross / 63.0f, -0.3f, 0.3f);
            const float psi = wrap(trailer.front_heading - trailer.heading);
            const float psi_goal = std::asin(std::clamp(full_wheelbase * (e - e_goal) / 45.0f, -0.85f, 0.85f));
            const float phi = wrap(truck.heading - trailer.front_heading);
            const float phi_goal = std::asin(std::clamp(
                full_drawbar * (std::sin(psi) / full_wheelbase + (psi - psi_goal) / 30.0f), -0.6f, 0.6f));
            const float rate = std::sin(phi) / full_drawbar + (phi - phi_goal) / 12.0f;
            wheel = std::atan(rate * wheelbase / (1.0f + h * std::cos(phi) / full_drawbar));
        }
        Input input = steer(truck.wheel_angle, wheel);
        input.down = true;
        d.step(input);
        blocked = d.last == MovementBlock::none ? 0.0f : blocked + simulation_step;
        if (blocked > 0.2f) return d.last == MovementBlock::obstacle;
    }
    return false;
}

// Drive along the wall lane past the door, then reverse through a quarter turn. Each
// radius is tried from the same pulled-up pose; failed tries are rolled back, so the
// witness stays one continuous, replayable control sequence.
inline bool dock_tight(Driver& d, const Approach& a, const std::vector<int>& bays) {
    const Rig rig = d.rig;
    const Mission mission = d.mission;
    const float clock = d.clock;
    const auto last = d.last;
    const std::size_t actions = d.witness ? d.witness->size() : 0;
    const float door = d.level.bays[a.bay].x;
    for (const float r : approach_radii(d.rig.truck.type)) {
        const Point rear = unit_rear(d.rig, Unit::trailer);
        if (rear.y - r > wall_y + 30.0f &&
            reverse_quarter(d, {door, rear.y, r, a.side}) &&
            docked_bay(d.level, d.rig, Unit::trailer, bays) >= 0) return true;
        d.rig = rig;
        d.mission = mission;
        d.clock = clock;
        d.last = last;
        if (d.witness) d.witness->resize(actions);
    }
    return false;
}

inline bool dock(Driver& d, const Router& router, float from_x, float door_x, bool use_trailer,
                 const std::vector<int>& bays) {
    if (!drive_forward(d, rounded_path(join(truck_point(d), router.to_stage(from_x, door_x)), loop_radius))) {
        return false;
    }
    if (const auto* a = approach_at(d.level, door_x); a && use_trailer) return dock_tight(d, *a, bays);
    return reverse_to(d, door_x, use_trailer, false, {});
}

inline bool valid_targets(const Level& level, const std::vector<int>& targets) {
    if (targets.size() != (level.service_truck ? 2u : 1u)) return false;
    for (const int b : targets) {
        if (b < 0 || b >= static_cast<int>(level.bays.size()) || level.bays[b].occupied) return false;
    }
    return !level.service_truck || targets[0] != targets[1];
}

// A successful run is a witness, not a heuristic connectivity score: it starts in
// the actual spawn pose and uses only digital steering, driving, waiting and T.
// Bounded legs reject difficult-to-certify candidates rather than hanging generation.
inline Result validate(const Level& level, std::vector<Action>* witness = nullptr) {
    if (witness) witness->clear();
    if (!valid_targets(level, level.outbound_bays) ||
        (level.has_inbound && !valid_targets(level, level.inbound_bays))) return {false, "targets"};
    Driver d(level, witness);
    if (rig_hits_world(d.rig, level.world) || !inside_yard(d.rig.trailer, level.world.bounds) ||
        bodies_collide(d.rig.truck, d.rig.trailer) || truck_entered(level, d.rig.truck) ||
        !rig_outside(level, d.rig)) return {false, "spawn"};
    const Router router{level};
    float from_x = at_gate;
    const char* stage = "entry / trailer approach";
    auto service = [&](const std::vector<int>& bays, Load needed) {
        const float door = level.bays[bays[0]].x;
        stage = "trailer docking";
        if (!dock(d, router, from_x, door, true, bays)) return false;
        if (!level.service_truck) {
            wait(d, load_seconds + 0.5f);
            if (d.mission.trailer.load != needed) return false;
        } else {
            stage = "release";
            if (!d.couple(CouplingResult::released)) return false;
            const float door2 = level.bays[bays[1]].x;
            stage = "truck docking";
            if (!dock(d, router, door, door2, false, bays)) return false;
            wait(d, load_seconds + 0.5f);
            if (d.mission.truck.load != needed || d.mission.trailer.load != needed) return false;
            stage = "return / reconnection";
            if (!drive_forward(d, rounded_path(join(truck_point(d), router.to_stage(door2, door)), loop_radius)) ||
                !reverse_to(d, hitch(d.rig.trailer).x, false, true, hitch(d.rig.trailer)) ||
                !d.couple(CouplingResult::attached)) return false;
        }
        from_x = door;
        return true;
    };
    if (level.has_inbound && !service(level.inbound_bays, Load::empty)) return {false, stage};
    if (!service(level.outbound_bays, Load::outbound_cargo)) return {false, stage};
    if (!d.mission.entered || d.mission.finished) return {false, "mission sequencing"};
    if (!drive_forward(d, rounded_path(join(truck_point(d), router.to_exit(from_x)), loop_radius))) {
        return {false, "exit"};
    }
    wait(d, 0.1f);
    return {d.mission.finished && job_done(d.mission) && d.rig.trailer.attached &&
            rig_outside(level, d.rig) && d.mission.time > 1.0f && d.mission.time <= d.clock, "completion"};
}

} // namespace access

namespace detail {

inline Level ensure_access(Level candidate) {
    if (access::validate(candidate).completed) return candidate;
    Level fallback = safe_layout(candidate);
    const auto result = access::validate(fallback);
    if (!result.completed) {
        throw std::runtime_error(std::string("The safe yard layout failed its full-job access check: ") +
                                 result.stage);
    }
    return fallback;
}

} // namespace detail

inline Level generate_level(const LevelConfig& requested) {
    return detail::ensure_access(detail::generate_candidate(requested));
}

} // namespace truck_game
