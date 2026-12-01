#pragma once

#include <algorithm>
#include <cmath>
#include <initializer_list>
#include <vector>

namespace truck_game {

constexpr int canvas_width = 1600;
constexpr int canvas_height = 900;
constexpr float pi = 3.14159265358979f;
// The bounds keep the whole truck on the asphalt at any heading.
constexpr float min_x = 115.0f;
constexpr float max_x = 845.0f;
constexpr float min_y = 209.0f;
constexpr float max_y = 487.0f;
constexpr float driving_speed = 230.0f;
constexpr float reverse_speed = 140.0f;
constexpr float simulation_step = 1.0f / 120.0f;
constexpr float wheelbase = 54.0f;
constexpr float max_wheel_angle = 0.6f;
constexpr float wheel_animation_speed = 4.0f;
constexpr float yard_left = 57.0f;
constexpr float yard_right = 903.0f;
constexpr float yard_top = 151.0f;
constexpr float yard_bottom = 545.0f;
constexpr float max_articulation = 1.1f;
constexpr float max_full_articulation = 1.2f;
constexpr float full_drawbar = 56.0f;
constexpr float full_wheelbase = 66.0f;

enum class VehicleType { truck, semi, full };

// Drivable world limits; defaults are the original fixed practice yard.
struct Bounds {
    float left = yard_left;
    float top = yard_top;
    float right = yard_right;
    float bottom = yard_bottom;
};

struct Input {
    bool left = false;
    bool right = false;
    bool up = false;
    bool down = false;
};

// heading is in radians: 0 faces up, positive values turn clockwise.
struct Truck {
    float x = 480.0f;
    float y = 360.0f;
    float heading = 0.0f;
    float wheel_angle = 0.0f;
    VehicleType type = VehicleType::truck;
};

inline float truck_rear(VehicleType type) {
    return type == VehicleType::semi ? 70.0f : 50.0f;
}

// Keeps the whole truck on the asphalt at any heading.
inline float yard_margin(VehicleType type) {
    return type == VehicleType::semi ? 76.0f : 58.0f;
}

inline void move(Truck& truck, const Input& input, float seconds,
                 const Bounds& bounds = {}) {
    if (seconds <= 0.0f) {
        return;
    }

    const float turn = static_cast<float>(input.right) - static_cast<float>(input.left);
    const float wheel_step = wheel_animation_speed * seconds;
    truck.wheel_angle += std::clamp(turn * max_wheel_angle - truck.wheel_angle,
                                   -wheel_step, wheel_step);
    float speed = 0.0f;
    if (input.up && !input.down) {
        speed = driving_speed;
    } else if (input.down && !input.up) {
        speed = -reverse_speed;
    }

    if (speed == 0.0f) {
        return;
    }

    const float distance = speed * seconds;
    const float curvature = std::tan(truck.wheel_angle) / wheelbase;
    const float travel_heading = truck.heading + distance * curvature * 0.5f;
    const float margin = yard_margin(truck.type);
    const float x = std::clamp(truck.x + std::sin(travel_heading) * distance,
                               bounds.left + margin, bounds.right - margin);
    const float y = std::clamp(truck.y - std::cos(travel_heading) * distance,
                               bounds.top + margin, bounds.bottom - margin);
    // Use actual travel so a truck blocked by the yard boundary cannot pivot in place.
    const float travelled = std::copysign(std::hypot(x - truck.x, y - truck.y), distance);
    truck.heading = std::remainder(truck.heading + travelled * curvature, 2.0f * pi);
    truck.x = x;
    truck.y = y;
}

struct Point {
    float x;
    float y;
};

struct TrailerDimensions {
    float hitch_to_axle;
    float front;
    float back;
    float half_width;
};

inline TrailerDimensions trailer_dimensions(VehicleType type) {
    if (type == VehicleType::full) return {full_drawbar + full_wheelbase, 84, 22, 25};
    return type == VehicleType::semi ? TrailerDimensions{100, 114, 28, 28}
                                     : TrailerDimensions{95, 45, 28, 25};
}

inline float hitch_offset(VehicleType type) {
    return type == VehicleType::semi ? 42.0f : 54.0f;
}

inline Point local_point(float x, float y, float heading, float dx, float dy) {
    const float c = std::cos(heading);
    const float s = std::sin(heading);
    return {x + c * dx - s * dy, y + s * dx + c * dy};
}

inline Point hitch(const Truck& truck) {
    return local_point(truck.x, truck.y, truck.heading, 0, hitch_offset(truck.type));
}

// Position is the fixed (rear, for a full trailer) axle, not the coupling point.
struct Trailer {
    float x = 0.0f;
    float y = 0.0f;
    float heading = 0.0f;
    VehicleType type = VehicleType::truck;
    bool attached = false;
    float front_heading = 0.0f;
};

inline Point front_axle(const Trailer& trailer) {
    return local_point(trailer.x, trailer.y, trailer.heading, 0, -full_wheelbase);
}

inline float drawbar_heading(const Trailer& trailer) {
    return trailer.type == VehicleType::full ? trailer.front_heading : trailer.heading;
}

inline Point hitch(const Trailer& trailer) {
    if (trailer.type == VehicleType::full) {
        const auto axle = front_axle(trailer);
        return local_point(axle.x, axle.y, trailer.front_heading, 0, -full_drawbar);
    }
    return local_point(trailer.x, trailer.y, trailer.heading, 0,
                       -trailer_dimensions(trailer.type).hitch_to_axle);
}

inline void place_hitch(Trailer& trailer, Point point) {
    if (trailer.type == VehicleType::full) {
        const auto axle = local_point(point.x, point.y, trailer.front_heading, 0, full_drawbar);
        const auto rear = local_point(axle.x, axle.y, trailer.heading, 0, full_wheelbase);
        trailer.x = rear.x;
        trailer.y = rear.y;
        return;
    }
    const float length = trailer_dimensions(trailer.type).hitch_to_axle;
    trailer.x = point.x - std::sin(trailer.heading) * length;
    trailer.y = point.y + std::cos(trailer.heading) * length;
}

struct Rig {
    Truck truck;
    Trailer trailer;
};

inline Rig make_rig(VehicleType type = VehicleType::truck) {
    Rig rig;
    rig.truck.y = 295.0f;
    rig.truck.type = type;
    rig.trailer.type = type;
    rig.trailer.attached = true;
    place_hitch(rig.trailer, hitch(rig.truck));
    return rig;
}

inline bool inside_yard(const Trailer& trailer, const Bounds& bounds = {}) {
    const auto dimensions = trailer_dimensions(trailer.type);
    const float front = trailer.type == VehicleType::full ? dimensions.front :
        std::max(dimensions.front, dimensions.hitch_to_axle + 4.0f);
    for (int side = -1; side <= 1; side += 2) {
        for (int end = 0; end < 2; ++end) {
            const auto corner = local_point(
                trailer.x, trailer.y, trailer.heading,
                static_cast<float>(side) * (dimensions.half_width + 7.0f),
                end == 0 ? -front : dimensions.back + 4.0f);
            if (corner.x < bounds.left || corner.x > bounds.right ||
                corner.y < bounds.top || corner.y > bounds.bottom) {
                return false;
            }
        }
    }
    if (trailer.type == VehicleType::full) {
        const auto axle = front_axle(trailer);
        for (const float x : {-32.0f, 32.0f}) {
            for (const float y : {-13.0f, 13.0f}) {
                const auto point = local_point(axle.x, axle.y, trailer.front_heading, x, y);
                if (point.x < bounds.left || point.x > bounds.right ||
                    point.y < bounds.top || point.y > bounds.bottom) return false;
            }
        }
        const auto coupling = hitch(trailer);
        if (coupling.x - 4 < bounds.left || coupling.x + 4 > bounds.right ||
            coupling.y - 4 < bounds.top || coupling.y + 4 > bounds.bottom) return false;
    }
    return true;
}

struct BodyBox {
    Point center;
    Point side;
    Point length;
    float half_width;
    float half_length;
};

inline BodyBox body_box(float x, float y, float heading,
                        float left, float top, float right, float bottom) {
    const float c = std::cos(heading);
    const float s = std::sin(heading);
    return {local_point(x, y, heading, (left + right) * 0.5f, (top + bottom) * 0.5f),
            {c, s}, {-s, c}, (right - left) * 0.5f, (bottom - top) * 0.5f};
}

inline float dot(Point a, Point b) {
    return a.x * b.x + a.y * b.y;
}

inline bool overlaps(const BodyBox& a, const BodyBox& b) {
    const Point delta{b.center.x - a.center.x, b.center.y - a.center.y};
    for (const Point axis : {a.side, a.length, b.side, b.length}) {
        const float radius_a = a.half_width * std::abs(dot(a.side, axis)) +
                               a.half_length * std::abs(dot(a.length, axis));
        const float radius_b = b.half_width * std::abs(dot(b.side, axis)) +
                               b.half_length * std::abs(dot(b.length, axis));
        if (std::abs(dot(delta, axis)) >= radius_a + radius_b - 0.001f) {
            return false;
        }
    }
    return true;
}

inline bool bodies_collide(const Truck& truck, const Trailer& trailer) {
    const auto dimensions = trailer_dimensions(trailer.type);
    const float half = dimensions.half_width + 5.0f;
    const auto trailer_body = body_box(trailer.x, trailer.y, trailer.heading,
                                       -half, -dimensions.front, half, dimensions.back);
    const auto truck_front = body_box(truck.x, truck.y, truck.heading,
                                      -28.0f, -45.0f, 28.0f,
                                      truck.type == VehicleType::semi ? -8.0f
                                                                      : truck_rear(truck.type));
    if (overlaps(truck_front, trailer_body)) return true;
    if (trailer.type == VehicleType::full) {
        const auto axle = front_axle(trailer);
        const auto bogie = body_box(axle.x, axle.y, trailer.front_heading, -31, -12, 31, 12);
        const auto truck_body = body_box(truck.x, truck.y, truck.heading,
                                         -28, -45, 28, truck_rear(truck.type));
        if (overlaps(truck_body, bogie)) return true;
    }

    if (truck.type == VehicleType::semi) {
        constexpr float max_hitch_clearance = 65.0f;
        constexpr float raised_nose_behind_hitch = 50.0f;
        const auto tractor_rear = body_box(truck.x, truck.y, truck.heading,
                                           -28.0f, -8.0f, 28.0f, truck_rear(truck.type));
        const auto truck_hitch = hitch(truck);
        const auto trailer_hitch = hitch(trailer);
        const bool at_fifth_wheel = trailer.type == VehicleType::semi &&
            std::hypot(truck_hitch.x - trailer_hitch.x,
                       truck_hitch.y - trailer_hitch.y) <= max_hitch_clearance &&
            std::abs(std::remainder(truck.heading - trailer.heading, 2.0f * pi)) <=
                max_articulation;
        // Only the aligned tractor chassis can pass under the raised trailer nose.
        const auto trailer_rear = at_fifth_wheel
            ? body_box(trailer.x, trailer.y, trailer.heading, -half,
                       -dimensions.hitch_to_axle + raised_nose_behind_hitch,
                       half, dimensions.back)
            : trailer_body;
        return overlaps(tractor_rear, trailer_rear);
    }
    return false;
}

struct World {
    Bounds bounds;
    std::vector<BodyBox> obstacles;
};

inline BodyBox truck_box(const Truck& truck) {
    return body_box(truck.x, truck.y, truck.heading, -32, -46, 32, truck_rear(truck.type));
}

// Collision outline of a trailer: body with wheels, plus drawbar and full-trailer bogie.
inline int trailer_boxes(const Trailer& trailer, BodyBox* boxes) {
    const auto d = trailer_dimensions(trailer.type);
    int count = 0;
    boxes[count++] = body_box(trailer.x, trailer.y, trailer.heading,
                              -d.half_width - 5, -d.front, d.half_width + 5, d.back);
    if (trailer.type == VehicleType::full) {
        const auto axle = front_axle(trailer);
        boxes[count++] = body_box(axle.x, axle.y, trailer.front_heading, -32, -13, 32, 13);
        boxes[count++] = body_box(axle.x, axle.y, trailer.front_heading,
                                  -3, -full_drawbar, 3, -13);
    } else if (trailer.type == VehicleType::truck) {
        boxes[count++] = body_box(trailer.x, trailer.y, trailer.heading,
                                  -3, -d.hitch_to_axle, 3, -d.front);
    }
    return count;
}

inline bool hits_obstacle(const BodyBox& box, const World& world) {
    const float reach = std::hypot(box.half_width, box.half_length);
    for (const auto& obstacle : world.obstacles) {
        const float limit = reach + std::hypot(obstacle.half_width, obstacle.half_length);
        const float dx = obstacle.center.x - box.center.x;
        const float dy = obstacle.center.y - box.center.y;
        if (dx * dx + dy * dy < limit * limit && overlaps(box, obstacle)) return true;
    }
    return false;
}

inline bool trailer_hits_world(const Trailer& trailer, const World& world) {
    BodyBox boxes[3];
    const int count = trailer_boxes(trailer, boxes);
    for (int i = 0; i < count; ++i) {
        if (hits_obstacle(boxes[i], world)) return true;
    }
    return false;
}

inline bool rig_hits_world(const Rig& rig, const World& world) {
    return hits_obstacle(truck_box(rig.truck), world) ||
           (rig.trailer.attached && trailer_hits_world(rig.trailer, world));
}

inline float articulation(const Rig& rig) {
    return std::remainder(rig.truck.heading - rig.trailer.heading, 2.0f * pi);
}

inline bool jackknifed(const Rig& rig) {
    if (rig.trailer.type != VehicleType::full) {
        return std::abs(articulation(rig)) > max_articulation;
    }
    return std::abs(std::remainder(rig.truck.heading - rig.trailer.front_heading,
                                   2.0f * pi)) > max_full_articulation ||
           std::abs(std::remainder(rig.trailer.front_heading - rig.trailer.heading,
                                   2.0f * pi)) > max_full_articulation;
}

inline float following_heading(float heading, Point previous, Point current, float length) {
    const float dx = current.x - previous.x;
    const float dy = current.y - previous.y;
    const float midpoint = heading +
        (dx * std::cos(heading) + dy * std::sin(heading)) / (2.0f * length);
    return std::remainder(heading +
        (dx * std::cos(midpoint) + dy * std::sin(midpoint)) / length, 2.0f * pi);
}

enum class MovementBlock { none, yard, collision, jackknife, obstacle };

// With a world, the rig is limited to its bounds and stops at its obstacles.
inline MovementBlock move(Rig& rig, const Input& input, float seconds,
                          const World* world = nullptr) {
    if (seconds <= 0.0f) return MovementBlock::none;
    const Bounds bounds = world ? world->bounds : Bounds{};
    MovementBlock blocked = MovementBlock::none;
    const Point start{rig.truck.x, rig.truck.y};
    while (seconds > 0.0f) {
        const float step = std::min(seconds, simulation_step);
        const auto previous_hitch = hitch(rig.truck);
        Rig next = rig;
        move(next.truck, input, step, bounds);
        if (next.trailer.attached) {
            const auto current_hitch = hitch(next.truck);
            // A trailer axle rolls along its heading; lateral hitch travel turns it.
            if (next.trailer.type == VehicleType::full) {
                const auto previous_axle = front_axle(rig.trailer);
                next.trailer.front_heading = following_heading(next.trailer.front_heading,
                    previous_hitch, current_hitch, full_drawbar);
                const auto current_axle = local_point(current_hitch.x, current_hitch.y,
                    next.trailer.front_heading, 0, full_drawbar);
                next.trailer.heading = following_heading(next.trailer.heading,
                    previous_axle, current_axle, full_wheelbase);
            } else {
                next.trailer.heading = following_heading(next.trailer.heading,
                    previous_hitch, current_hitch,
                    trailer_dimensions(next.trailer.type).hitch_to_axle);
            }
            place_hitch(next.trailer, current_hitch);
        }
        MovementBlock reason = MovementBlock::none;
        if (next.trailer.attached && jackknifed(next)) {
            reason = MovementBlock::jackknife;
        } else if (next.trailer.attached && !inside_yard(next.trailer, bounds)) {
            reason = MovementBlock::yard;
        } else if (bodies_collide(next.truck, next.trailer)) {
            reason = MovementBlock::collision;
        } else if (world && rig_hits_world(next, *world)) {
            reason = MovementBlock::obstacle;
        }
        if (reason == MovementBlock::none) {
            rig = next;
        } else {
            blocked = reason;
            rig.truck.wheel_angle = next.truck.wheel_angle;
        }
        seconds -= step;
    }
    const float margin = yard_margin(rig.truck.type);
    if (blocked == MovementBlock::none && input.up != input.down &&
        rig.truck.x == start.x && rig.truck.y == start.y &&
        (rig.truck.x == bounds.left + margin || rig.truck.x == bounds.right - margin ||
         rig.truck.y == bounds.top + margin || rig.truck.y == bounds.bottom - margin)) {
        return MovementBlock::yard;
    }
    return blocked;
}

enum class CouplingResult { released, attached, too_far, misaligned, blocked };

inline CouplingResult toggle_coupling(Rig& rig, const World* world = nullptr) {
    if (rig.trailer.attached) {
        rig.trailer.attached = false;
        return CouplingResult::released;
    }
    const auto truck_hitch = hitch(rig.truck);
    const auto trailer_hitch = hitch(rig.trailer);
    if (std::hypot(truck_hitch.x - trailer_hitch.x,
                   truck_hitch.y - trailer_hitch.y) > 18.0f) {
        return CouplingResult::too_far;
    }
    if (std::abs(std::remainder(rig.truck.heading - drawbar_heading(rig.trailer),
                                2.0f * pi)) > 0.4f) {
        return CouplingResult::misaligned;
    }
    Trailer next = rig.trailer;
    place_hitch(next, truck_hitch);
    if (!inside_yard(next, world ? world->bounds : Bounds{}) ||
        bodies_collide(rig.truck, next) || (world && trailer_hits_world(next, *world))) {
        return CouplingResult::blocked;
    }
    next.attached = true;
    rig.trailer = next;
    return CouplingResult::attached;
}

} // namespace truck_game
