#include <cmath>
#include <cstdlib>
#include <iostream>

#include "scores.hpp"
#include "truck.hpp"

namespace {
void check(bool condition, const char* message) {
    if (!condition) {
        std::cerr << "FAIL: " << message << '\n';
        std::exit(1);
    }
}

std::string read_all(const std::wstring& path) {
    HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    if (file == INVALID_HANDLE_VALUE) return {};
    char buffer[4096];
    DWORD read = 0;
    const BOOL ok = ReadFile(file, buffer, sizeof(buffer), &read, nullptr);
    CloseHandle(file);
    return ok ? std::string(buffer, read) : std::string();
}

bool write_all(const std::wstring& path, const std::string& text) {
    HANDLE file = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr);
    if (file == INVALID_HANDLE_VALUE) return false;
    DWORD written = 0;
    const BOOL ok = WriteFile(file, text.data(), static_cast<DWORD>(text.size()), &written, nullptr);
    CloseHandle(file);
    return ok && written == text.size();
}

void check_scores() {
    using namespace truck_game;
    BestTimes parsed;
    const int bad = parse_best_times(
        "# header\r\nCM2-04821\t83450\t2026-12-01\r\nCM2-04821\t90000\t2026-11-30\nbad line\n"
        "SM3-00007\t12x\nFL1-00001\t0\ncm1-00001\t500\n\nFS1-00042\t61000\n",
        parsed);
    check(bad == 4 && parsed.size() == 2 && parsed[L"CM2-04821"].ms == 83450 &&
              parsed[L"CM2-04821"].date == L"2026-12-01" && parsed[L"FS1-00042"].ms == 61000,
          "best-times parser keeps the fastest valid line per code and counts bad lines");
    BestTimes reparsed;
    check(parse_best_times(format_best_times(parsed), reparsed) == 0 && reparsed.size() == 2 &&
              reparsed[L"CM2-04821"].ms == 83450 && reparsed[L"FS1-00042"].date.empty(),
          "best-times format round-trips");
    check(to_ms(83.4504f) == 83450 && to_ms(0.0f) == 0, "times convert to whole milliseconds");
    check(!improve_best(parsed, L"CM2-04821", 83450, L"x") && !improve_best(parsed, L"CM2-04821", 90000, L"x") &&
              improve_best(parsed, L"CM2-04821", 80000, L"2026-12-02") && parsed[L"CM2-04821"].ms == 80000,
          "only a strictly faster time replaces a best time");

    wchar_t temp[MAX_PATH];
    check(GetTempPathW(MAX_PATH, temp) > 0, "temp folder available");
    const std::wstring folder = std::wstring(temp) + L"truck-score-test-" + std::to_wstring(GetCurrentProcessId());
    const std::wstring path = folder + L"\\best-times.txt";
    BestTimes first_run;
    check(load_best_times(path, first_run).missing && first_run.empty(), "missing file loads as no times");
    improve_best(first_run, L"SM3-00007", 120500, L"2026-12-01");
    std::wstring error;
    check(save_best_times(path, first_run, error) && error.empty(), "best time saves and creates its folder");

    BestTimes second_run;
    const ScoreLoad reload = load_best_times(path, second_run);
    check(reload.ok && !reload.missing && reload.bad_lines == 0 && second_run.size() == 1 &&
              second_run[L"SM3-00007"].ms == 120500 && second_run[L"SM3-00007"].date == L"2026-12-01",
          "a restarted game reloads the saved best time");

    BestTimes other_window = first_run;
    improve_best(other_window, L"CL2-00100", 99000, L"2026-12-01");
    check(save_best_times(path, other_window, error), "a second game window saves");
    improve_best(second_run, L"SM3-00007", 110000, L"2026-12-02");
    check(save_best_times(path, second_run, error) && second_run.size() == 2, "saving merges other windows' times");
    BestTimes third_run;
    load_best_times(path, third_run);
    check(third_run.size() == 2 && third_run[L"SM3-00007"].ms == 110000 && third_run[L"CL2-00100"].ms == 99000,
          "merged file keeps every level's fastest time");

    check(write_all(path, read_all(path) + "garbage\n"), "damage the score file");
    BestTimes damaged;
    check(load_best_times(path, damaged).bad_lines == 1 && damaged.size() == 2, "damaged lines are skipped");
    check(save_best_times(path, damaged, error) && read_all(path + L".bak").find("garbage") != std::string::npos,
          "a damaged file is backed up before it is rewritten");

    BestTimes blocked;
    improve_best(blocked, L"FS1-00001", 1000, L"");
    const std::wstring not_a_folder = path + L"\\best-times.txt";
    check(!save_best_times(not_a_folder, blocked, error) && !error.empty() && blocked.size() == 1,
          "an unwritable location reports an error and keeps the time in memory");

    DeleteFileW(path.c_str());
    DeleteFileW((path + L".bak").c_str());
    RemoveDirectoryW(folder.c_str());
    std::cout << "Best-time storage checks passed.\n";
}

bool close(float a, float b) {
    return std::abs(a - b) < 0.01f;
}

truck_game::Input keys(bool left, bool right, bool up, bool down) {
    truck_game::Input input;
    input.left = left;
    input.right = right;
    input.up = up;
    input.down = down;
    return input;
}

void check_coupling(const truck_game::Rig& rig) {
    const auto truck_hitch = truck_game::hitch(rig.truck);
    const auto trailer_hitch = truck_game::hitch(rig.trailer);
    check(close(truck_hitch.x, trailer_hitch.x) &&
              close(truck_hitch.y, trailer_hitch.y),
          "attached trailer stays on the truck's hitch");
}

void check_trailers() {
    using namespace truck_game;
    for (const auto type : {VehicleType::truck, VehicleType::semi}) {
        auto rig = make_rig(type);
        const auto start = rig;
        check_coupling(rig);
        check(inside_yard(rig.trailer), "selected rig starts inside the yard");
        move(rig, keys(false, true, false, false), 0.25f);
        check(close(rig.truck.heading, 0) && close(rig.trailer.heading, 0) &&
                  close(rig.trailer.x, start.trailer.x) &&
                  close(rig.trailer.y, start.trailer.y) && rig.truck.wheel_angle > 0,
              "parked rig steers its wheels without turning either vehicle");

        rig = start;
        move(rig, keys(false, false, true, false), 0.2f);
        check(close(rig.trailer.x, start.trailer.x) &&
                  close(rig.trailer.y - start.trailer.y, rig.truck.y - start.truck.y) &&
                  close(rig.trailer.heading, 0),
              "trailer follows straight forward travel");
        check_coupling(rig);

        rig = start;
        for (int i = 0; i < 60; ++i) {
            move(rig, keys(false, true, true, false), 0.01f);
            check_coupling(rig);
            check(inside_yard(rig.trailer), "turning trailer stays inside the yard");
        }
        check(rig.trailer.heading > 0 && rig.trailer.heading < rig.truck.heading,
              "trailer articulates and lags behind the truck through a forward turn");

        rig = start;
        move(rig, keys(false, true, false, false), 0.25f);
        move(rig, keys(false, true, false, true), 0.2f);
        check(rig.truck.heading < 0 && rig.trailer.heading > 0,
              "reversing steers the truck and articulates the trailer naturally");
        check_coupling(rig);

        rig = start;
        check(toggle_coupling(rig) == CouplingResult::released,
              "coupling control releases the trailer");
        const auto parked = rig.trailer;
        move(rig, keys(false, false, true, false), 0.3f);
        check(close(rig.trailer.x, parked.x) && close(rig.trailer.y, parked.y) &&
                  close(rig.trailer.heading, parked.heading) && !rig.trailer.attached &&
                  rig.truck.y < start.truck.y,
              "released trailer stays parked as the truck drives away");
        check(toggle_coupling(rig) == CouplingResult::too_far && !rig.trailer.attached,
              "a distant trailer cannot be reattached remotely");

        rig = start;
        toggle_coupling(rig);
        check(toggle_coupling(rig) == CouplingResult::attached && rig.trailer.attached,
              "aligned nearby hitches can reconnect");
        check_coupling(rig);

        toggle_coupling(rig);
        rig.truck.x += 8.0f;
        check(toggle_coupling(rig) == CouplingResult::attached,
              "a small hitch gap snaps together when reconnecting");
        check_coupling(rig);

        rig = start;
        toggle_coupling(rig);
        rig.truck.heading = 0.8f;
        const auto point = hitch(rig.trailer);
        rig.truck.x = point.x + std::sin(rig.truck.heading) * hitch_offset(type);
        rig.truck.y = point.y - std::cos(rig.truck.heading) * hitch_offset(type);
        check(toggle_coupling(rig) == CouplingResult::misaligned && !rig.trailer.attached,
              "reattaching requires the truck and trailer to face the same way");

        rig = start;
        const auto dimensions = trailer_dimensions(type);
        rig.truck.y = yard_bottom - 4.0f - dimensions.back -
                      dimensions.hitch_to_axle - hitch_offset(type);
        place_hitch(rig.trailer, hitch(rig.truck));
        const auto at_edge = rig;
        move(rig, keys(false, false, false, true), 0.1f);
        check(close(rig.truck.y, at_edge.truck.y) &&
                  close(rig.trailer.y, at_edge.trailer.y) && inside_yard(rig.trailer),
              "an attached trailer stops the rig before leaving the yard");
        check_coupling(rig);
        toggle_coupling(rig);
        rig.truck.y += 8.0f;
        check(toggle_coupling(rig) == CouplingResult::blocked &&
                  !rig.trailer.attached && close(rig.trailer.y, at_edge.trailer.y),
              "reconnecting cannot drag a parked trailer outside the yard");
    }

    auto selection = make_rig();
    toggle_coupling(selection);
    move(selection, keys(false, true, true, false), 0.1f);
    selection = make_rig(VehicleType::semi);
    check(selection.truck.type == VehicleType::semi &&
              selection.trailer.type == VehicleType::semi && selection.trailer.attached &&
              close(selection.truck.heading, 0) && close(selection.trailer.heading, 0),
          "selecting a semitruck resets both vehicles with the matching trailer attached");
    check_coupling(selection);

    auto coarse = make_rig();
    auto fine = coarse;
    move(coarse, keys(false, true, true, false), 0.2f);
    for (int i = 0; i < 20; ++i) {
        move(fine, keys(false, true, true, false), 0.01f);
    }
    check(std::hypot(coarse.trailer.x - fine.trailer.x,
                     coarse.trailer.y - fine.trailer.y) < 0.2f &&
              close(coarse.trailer.heading, fine.trailer.heading),
          "trailer motion stays consistent across frame rates");
}

void check_collision_protection() {
    using namespace truck_game;
    for (const auto type : {VehicleType::truck, VehicleType::semi}) {
        for (const int direction : {-1, 1}) {
            for (const bool reverse : {false, true}) {
                auto rig = make_rig(type);
                rig.truck.y = reverse ? 260.0f : 350.0f;
                place_hitch(rig.trailer, hitch(rig.truck));
                const Input turning = keys(direction < 0, direction > 0, !reverse, reverse);
                MovementBlock blocked = MovementBlock::none;
                for (int i = 0; i < 500 && blocked == MovementBlock::none; ++i) {
                    blocked = move(rig, turning, 0.01f);
                    check(std::abs(articulation(rig)) <= max_articulation + 0.001f &&
                              !bodies_collide(rig.truck, rig.trailer) &&
                              inside_yard(rig.trailer),
                          "turning keeps the coupled rig within safe articulation and body clearance");
                    check_coupling(rig);
                }
                check(blocked == MovementBlock::jackknife ||
                          blocked == MovementBlock::collision,
                      "a sharp turn stops before jackknifing or touching the trailer");
                const auto stopped = rig;
                move(rig, turning, 0.2f);
                check(close(rig.truck.x, stopped.truck.x) &&
                          close(rig.truck.y, stopped.truck.y) &&
                          close(rig.truck.heading, stopped.truck.heading),
                      "continuing into a blocked turn does not move or rotate the truck");
                if (reverse) {
                    const auto reason =
                        move(rig, keys(direction > 0, direction < 0, false, true), 0.01f);
                    check(reason != MovementBlock::none &&
                              std::abs(rig.truck.wheel_angle) <
                                  std::abs(stopped.truck.wheel_angle) &&
                              !bodies_collide(rig.truck, rig.trailer),
                          "wheels animate toward the new direction while reverse is blocked");
                }
                const auto parked = rig;
                move(rig, keys(direction > 0, direction < 0, false, false), 0.2f);
                check(close(rig.truck.x, parked.truck.x) &&
                          close(rig.truck.y, parked.truck.y) &&
                          close(rig.truck.heading, parked.truck.heading) &&
                          direction * rig.truck.wheel_angle < 0,
                      "front wheels can steer while the rig is stopped");
                move(rig, {}, 0.2f);
                move(rig, keys(false, false, true, false), 0.1f);
                check(std::hypot(rig.truck.x - parked.truck.x,
                                 rig.truck.y - parked.truck.y) > 10.0f &&
                          std::abs(articulation(rig)) < std::abs(articulation(parked)),
                      "driving forward with straight wheels recovers from a blocked turn");
            }
        }

        auto rig = make_rig(type);
        check(!bodies_collide(rig.truck, rig.trailer),
              "both coupled rigs start with valid body clearance");
        {
            auto clearance = make_rig(type);
            clearance.truck.y = 350.0f;
            place_hitch(clearance.trailer, hitch(clearance.truck));
            MovementBlock stop = MovementBlock::none;
            for (int i = 0; i < 300 && stop == MovementBlock::none; ++i) {
                stop = move(clearance, keys(true, false, true, false), 0.01f);
            }
            check(std::abs(articulation(clearance)) > 0.9f,
                  "both rigs have room for a sharp turn before their bodies meet");
        }
        check(toggle_coupling(rig) == CouplingResult::released,
              "both rigs can release their trailers");
        const auto parked = rig.trailer;
        move(rig, keys(false, false, true, false), 0.2f);
        move(rig, keys(false, false, false, true), 0.22f);
        check(close(rig.trailer.x, parked.x) && close(rig.trailer.y, parked.y) &&
                  !bodies_collide(rig.truck, rig.trailer),
              "a released trailer stays parked while the truck pulls away and reverses");
        check(toggle_coupling(rig) == CouplingResult::attached,
              "the truck can reconnect after pulling away from a parked trailer");
        check_coupling(rig);

        rig = make_rig(type);
        rig.truck.y = 350.0f;
        rig.truck.heading = pi - 0.05f;
        rig.trailer.heading = -pi + 0.05f;
        place_hitch(rig.trailer, hitch(rig.truck));
        const auto across_wrap = rig;
        check(move(rig, keys(false, false, true, false), 0.05f) == MovementBlock::none &&
                  std::hypot(rig.truck.x - across_wrap.truck.x,
                             rig.truck.y - across_wrap.truck.y) > 10.0f &&
                  !bodies_collide(rig.truck, rig.trailer),
              "heading wrap does not falsely block an aligned rig");

        for (const float angle : {0.0f, pi / 4.0f}) {
            for (const int side : {-1, 1}) {
                rig = make_rig(type);
                toggle_coupling(rig);
                rig.trailer.x = 480.0f;
                rig.trailer.y = 340.0f;
                rig.trailer.heading = angle;
                const auto start = local_point(rig.trailer.x, rig.trailer.y, angle,
                                               side * 120.0f, 0.0f);
                rig.truck.x = start.x;
                rig.truck.y = start.y;
                rig.truck.heading = angle - side * pi / 2.0f;
                const auto stationary_trailer = rig.trailer;
                MovementBlock blocked = MovementBlock::none;
                for (int i = 0; i < 100 && blocked == MovementBlock::none; ++i) {
                    blocked = move(rig, keys(false, false, true, false), 0.01f);
                    check(!bodies_collide(rig.truck, rig.trailer),
                          "truck and parked trailer remain separated on approach");
                }
                check(blocked == MovementBlock::collision &&
                          std::hypot(rig.truck.x - start.x, rig.truck.y - start.y) > 10.0f,
                      "parked trailers stop a truck approaching either side, even when rotated");
                const auto stopped = rig.truck;
                move(rig, keys(false, false, true, false), 0.1f);
                check(close(rig.truck.x, stopped.x) && close(rig.truck.y, stopped.y) &&
                          close(rig.trailer.x, stationary_trailer.x) &&
                          close(rig.trailer.y, stationary_trailer.y) &&
                          close(rig.trailer.heading, stationary_trailer.heading),
                      "contact does not push a parked trailer or let the truck pass through");
                move(rig, keys(false, false, false, true), 0.1f);
                check(std::hypot(rig.truck.x - stopped.x, rig.truck.y - stopped.y) > 10.0f &&
                          !bodies_collide(rig.truck, rig.trailer),
                      "the truck can reverse away from a parked trailer");
            }
        }

        if (type == VehicleType::semi) {
            for (const float angle : {0.0f, pi / 4.0f}) {
                for (const int side : {-1, 1}) {
                    rig = make_rig(type);
                    toggle_coupling(rig);
                    rig.trailer.x = 480.0f;
                    rig.trailer.y = 390.0f;
                    rig.trailer.heading = angle;
                    const auto start = local_point(rig.trailer.x, rig.trailer.y, angle,
                        side * 120.0f, -trailer_dimensions(type).hitch_to_axle);
                    rig.truck.x = start.x;
                    rig.truck.y = start.y;
                    rig.truck.heading = angle + side * pi / 2.0f;
                    MovementBlock blocked = MovementBlock::none;
                    for (int i = 0; i < 100 && blocked == MovementBlock::none; ++i) {
                        blocked = move(rig, keys(false, false, false, true), 0.01f);
                    }
                    const Point offset{rig.truck.x - rig.trailer.x,
                                       rig.truck.y - rig.trailer.y};
                    const Point trailer_side{std::cos(angle), std::sin(angle)};
                    check(blocked == MovementBlock::collision &&
                              side * dot(offset, trailer_side) > 60.0f &&
                              !bodies_collide(rig.truck, rig.trailer),
                          "the semi chassis cannot enter a parked trailer's nose from the side");
                }
            }

            rig = make_rig(type);
            rig.truck.y = 350.0f;
            place_hitch(rig.trailer, hitch(rig.truck));
            MovementBlock blocked = MovementBlock::none;
            for (int i = 0; i < 300 && blocked == MovementBlock::none; ++i) {
                blocked = move(rig, keys(false, true, true, false), 0.01f);
            }
            check((blocked == MovementBlock::collision ||
                   blocked == MovementBlock::jackknife) &&
                      std::abs(articulation(rig)) > 0.9f &&
                      !bodies_collide(rig.truck, rig.trailer),
                  "the longer semitruck turns sharply before stopping clear of its trailer");
            toggle_coupling(rig);
            const auto released = rig;
            move(rig, {}, 0.2f);
            move(rig, keys(false, false, true, false), 0.2f);
            check(std::hypot(rig.truck.x - released.truck.x,
                             rig.truck.y - released.truck.y) > 10.0f &&
                      close(rig.trailer.x, released.trailer.x) &&
                      close(rig.trailer.y, released.trailer.y),
                  "the tractor can pull away after releasing an angled semitrailer");
        }

        rig = make_rig(type);
        toggle_coupling(rig);
        rig.trailer.y = 300.0f;
        rig.truck.x = rig.trailer.x;
        rig.truck.y = 420.0f;
        rig.truck.heading = pi;
        const float initial_y = rig.truck.y;
        MovementBlock blocked = MovementBlock::none;
        for (int i = 0; i < 100 && blocked == MovementBlock::none; ++i) {
            blocked = move(rig, keys(false, false, false, true), 0.01f);
        }
        check(blocked == MovementBlock::collision && rig.truck.y < initial_y - 10.0f &&
                  !bodies_collide(rig.truck, rig.trailer),
              "reversing the rear chassis into a parked trailer stops at its rear");
        const auto stopped = rig.truck;
        move(rig, keys(false, false, true, false), 0.1f);
        check(rig.truck.y > stopped.y + 10.0f,
              "the truck can drive forward away from a rear collision");

        rig = make_rig(type);
        toggle_coupling(rig);
        rig.trailer.y = 400.0f;
        rig.truck.x = rig.trailer.x;
        rig.truck.y = 240.0f;
        blocked = MovementBlock::none;
        for (int i = 0; i < 150 && blocked == MovementBlock::none; ++i) {
            blocked = move(rig, keys(false, false, false, true), 0.01f);
        }
        check(blocked == MovementBlock::collision && rig.truck.y > 250.0f &&
                  !bodies_collide(rig.truck, rig.trailer),
              "reversing toward a parked trailer cannot drive through its front");

        rig = make_rig(type);
        toggle_coupling(rig);
        rig.trailer.y = 340.0f;
        rig.truck.x = rig.trailer.x - 150.0f;
        rig.truck.y = rig.trailer.y;
        rig.truck.heading = pi / 2.0f;
        check(move(rig, keys(false, false, true, false), 2.0f) ==
                  MovementBlock::collision &&
                  rig.truck.x < rig.trailer.x - 50.0f &&
                  !bodies_collide(rig.truck, rig.trailer),
              "a long frame cannot tunnel through a parked trailer");
    }

    auto rig = make_rig();
    toggle_coupling(rig);
    rig.trailer.type = VehicleType::semi;
    const auto point = hitch(rig.truck);
    place_hitch(rig.trailer, {point.x, point.y + 12.0f});
    const auto parked = rig.trailer;
    check(!bodies_collide(rig.truck, rig.trailer) && inside_yard(rig.trailer),
          "the unsnapped trailer starts clear of the truck and yard edge");
    check(toggle_coupling(rig) == CouplingResult::blocked && !rig.trailer.attached &&
              close(rig.trailer.x, parked.x) && close(rig.trailer.y, parked.y),
          "hitching cannot snap a trailer into a vehicle body");
}

void check_full_trailer() {
    using namespace truck_game;
    const auto start = make_rig(VehicleType::full);
    check(start.truck.type == VehicleType::full && start.trailer.type == VehicleType::full &&
              inside_yard(start.trailer) && !bodies_collide(start.truck, start.trailer),
          "full trailer selection starts with a safe matching rig");
    check_coupling(start);
    auto rig = start;
    move(rig, keys(false, true, false, false), 0.25f);
    check(close(rig.trailer.front_heading, 0) && close(rig.trailer.heading, 0) &&
              close(rig.trailer.x, start.trailer.x) && close(rig.trailer.y, start.trailer.y),
          "stationary truck steering does not pivot the full trailer's axles");
    for (const bool reverse : {false, true}) {
        rig = start;
        move(rig, keys(false, false, !reverse, reverse), 0.1f);
        const float distance = (reverse ? reverse_speed : -driving_speed) * 0.1f;
        check(close(rig.trailer.y - start.trailer.y, distance) &&
                  close(rig.trailer.heading, 0) && close(rig.trailer.front_heading, 0),
              "both full trailer axles follow straight forward and reverse travel");
        check_coupling(rig);
    }

    for (const int direction : {-1, 1}) {
        rig = start;
        rig.truck.heading = 0;
        rig.truck.wheel_angle = direction * max_wheel_angle;
        rig.trailer.front_heading = -direction * 1.0f;
        rig.trailer.heading = -direction * 1.4f;
        place_hitch(rig.trailer, hitch(rig.truck));
        check(!jackknifed(rig) && !bodies_collide(rig.truck, rig.trailer) &&
                  inside_yard(rig.trailer),
              "the pictured roughly 80-degree full-trailer turn has body clearance");
        const auto pictured = rig;
        check(move(rig, keys(direction < 0, direction > 0, true, false), 0.05f) ==
                  MovementBlock::none &&
                  std::hypot(rig.truck.x - pictured.truck.x,
                             rig.truck.y - pictured.truck.y) > 10 &&
                  !bodies_collide(rig.truck, rig.trailer) && !jackknifed(rig),
              "the full trailer can continue driving through the pictured turn");
        check_coupling(rig);

        rig = start;
        MovementBlock turning = MovementBlock::none;
        for (int i = 0; i < 120 && turning == MovementBlock::none &&
                        std::abs(articulation(rig)) < 80.0f * pi / 180.0f; ++i) {
            turning = move(rig, keys(direction < 0, direction > 0, true, false), 0.01f);
        }
        check(turning == MovementBlock::none &&
                  std::abs(articulation(rig)) >= 80.0f * pi / 180.0f,
              "the full trailer can reach the pictured turn from its starting position");
        const auto at_target = rig;
        check(move(rig, keys(direction < 0, direction > 0, true, false), 0.15f) ==
                  MovementBlock::none &&
                  std::abs(articulation(rig)) >= 90.0f * pi / 180.0f &&
                  std::hypot(rig.truck.x - at_target.truck.x,
                             rig.truck.y - at_target.truck.y) > 30 &&
                  !jackknifed(rig) && !bodies_collide(rig.truck, rig.trailer),
              "both directions can continue past a right-angle full-trailer turn");
        check_coupling(rig);

        MovementBlock extreme = MovementBlock::none;
        for (int i = 0; i < 100 && extreme == MovementBlock::none; ++i) {
            extreme = move(rig, keys(direction < 0, direction > 0, true, false), 0.01f);
            check(!jackknifed(rig) && !bodies_collide(rig.truck, rig.trailer) &&
                      inside_yard(rig.trailer),
                  "the full trailer stays clear while approaching its turning limit");
            check_coupling(rig);
        }
        check(extreme == MovementBlock::collision || extreme == MovementBlock::jackknife,
              "the full trailer still stops at its safe turning limit");
        const auto limit = rig;
        move(rig, {}, 0.2f);
        move(rig, keys(false, false, true, false), 0.1f);
        check(std::hypot(rig.truck.x - limit.truck.x, rig.truck.y - limit.truck.y) > 10 &&
                  !bodies_collide(rig.truck, rig.trailer) && !jackknifed(rig),
              "the full trailer can pull forward out of its tightest turn");

        for (const bool reverse : {false, true}) {
            rig = start;
            rig.truck.y = reverse ? 230.0f : 320.0f;
            place_hitch(rig.trailer, hitch(rig.truck));
            bool front_turned = false;
            bool body_turned = false;
            for (int i = 0; i < 80; ++i) {
                const auto before = rig.trailer;
                move(rig, keys(direction < 0, direction > 0, !reverse, reverse), 0.01f);
                const auto axle = front_axle(rig.trailer);
                const auto previous_axle = front_axle(before);
                const float midpoint = before.front_heading + std::remainder(
                    rig.trailer.front_heading - before.front_heading, 2 * pi) * 0.5f;
                const float body_midpoint = before.heading + std::remainder(
                    rig.trailer.heading - before.heading, 2 * pi) * 0.5f;
                check(std::abs((axle.x - previous_axle.x) * std::cos(midpoint) +
                               (axle.y - previous_axle.y) * std::sin(midpoint)) < 0.02f &&
                          std::abs((rig.trailer.x - before.x) * std::cos(body_midpoint) +
                                   (rig.trailer.y - before.y) * std::sin(body_midpoint)) < 0.02f,
                      "front and rear full-trailer axles roll along their own wheel headings");
                check(close(std::hypot(axle.x - rig.trailer.x, axle.y - rig.trailer.y),
                            full_wheelbase) && !jackknifed(rig) &&
                          !bodies_collide(rig.truck, rig.trailer) && inside_yard(rig.trailer),
                      "full trailer preserves axle spacing, body clearance and articulation limits");
                check_coupling(rig);
                front_turned = front_turned ||
                    std::abs(rig.trailer.front_heading - rig.trailer.heading) > 0.03f;
                body_turned = body_turned || std::abs(rig.trailer.heading) > 0.01f;
            }
            check(front_turned && body_turned,
                  "full trailer steers its front axle independently while the rear follows");
        }

        for (const bool front_joint : {false, true}) {
            rig = start;
            rig.truck.x = 600;
            rig.truck.y = 270;
            rig.truck.heading = direction * (max_full_articulation - 0.002f);
            rig.trailer.front_heading = front_joint ? 0 : rig.truck.heading;
            rig.trailer.heading = 0;
            place_hitch(rig.trailer, hitch(rig.truck));
            if (front_joint) rig.truck.wheel_angle = -direction * max_wheel_angle;
            const auto reason = move(rig,
                keys(front_joint && direction > 0, front_joint && direction < 0, false, true),
                0.15f);
            check(reason == MovementBlock::jackknife && !jackknifed(rig) &&
                      !bodies_collide(rig.truck, rig.trailer),
                  "reverse protection guards both the hitch and the front turntable");
            move(rig, {}, 0.3f);
            const auto stopped = rig.truck;
            move(rig, keys(false, false, true, false), 0.1f);
            check(std::hypot(rig.truck.x - stopped.x, rig.truck.y - stopped.y) > 10 &&
                      !jackknifed(rig),
                  "full trailer can pull forward out of either articulation limit");
        }
    }

    rig = start;
    move(rig, keys(false, true, true, false), 0.25f);
    toggle_coupling(rig);
    const auto parked = rig.trailer;
    move(rig, keys(false, false, true, false), 0.05f);
    check(close(rig.trailer.x, parked.x) && close(rig.trailer.y, parked.y) &&
              close(rig.trailer.heading, parked.heading) &&
              close(rig.trailer.front_heading, parked.front_heading),
          "released full trailer keeps its body and front axle parked");
    rig.truck.heading = parked.front_heading;
    const auto coupling = hitch(parked);
    const auto truck_position = local_point(coupling.x, coupling.y, rig.truck.heading,
                                            0, -hitch_offset(VehicleType::full));
    rig.truck.x = truck_position.x;
    rig.truck.y = truck_position.y;
    check(toggle_coupling(rig) == CouplingResult::attached,
          "full trailer reconnects to its angled drawbar without straightening the axle");
    check_coupling(rig);
    check(close(rig.trailer.front_heading, parked.front_heading) &&
              close(rig.trailer.heading, parked.heading),
          "reconnection preserves the full trailer's turntable angle");

    rig = start;
    rig.truck.x = 600;
    rig.truck.y = 270;
    rig.truck.heading = 0.6f;
    rig.trailer.front_heading = 0.6f;
    place_hitch(rig.trailer, hitch(rig.truck));
    toggle_coupling(rig);
    check(toggle_coupling(rig) == CouplingResult::attached,
          "full trailer hitch alignment follows the drawbar rather than the body");
    toggle_coupling(rig);
    rig.truck.heading = 0;
    const auto angled_hitch = hitch(rig.trailer);
    rig.truck.x = angled_hitch.x;
    rig.truck.y = angled_hitch.y - hitch_offset(rig.truck.type);
    check(toggle_coupling(rig) == CouplingResult::misaligned,
          "a truck aligned with the body cannot hitch across a turned drawbar");

    rig = start;
    rig.truck.y = yard_bottom - 4 - trailer_dimensions(VehicleType::full).back -
        full_drawbar - full_wheelbase - hitch_offset(VehicleType::full);
    place_hitch(rig.trailer, hitch(rig.truck));
    const auto at_edge = rig;
    check(move(rig, keys(false, false, false, true), 0.1f) == MovementBlock::yard &&
              close(rig.trailer.y, at_edge.trailer.y) && inside_yard(rig.trailer),
          "the full trailer rear stops the whole rig at the yard boundary");
    toggle_coupling(rig);
    rig.truck.y += 8;
    check(toggle_coupling(rig) == CouplingResult::blocked &&
              close(rig.trailer.y, at_edge.trailer.y),
          "coupling cannot snap a full trailer beyond the yard boundary");
    auto turned_at_edge = start.trailer;
    turned_at_edge.x = 90;
    turned_at_edge.y = 360;
    turned_at_edge.front_heading = -1;
    check(!inside_yard(turned_at_edge),
          "the full trailer drawbar cannot swing outside the yard while its body stays inside");

    rig = start;
    toggle_coupling(rig);
    rig.trailer.y = 340;
    rig.truck.x = rig.trailer.x - 150;
    rig.truck.y = rig.trailer.y;
    rig.truck.heading = pi / 2;
    check(move(rig, keys(false, false, true, false), 2) == MovementBlock::collision &&
              !bodies_collide(rig.truck, rig.trailer),
          "a parked full trailer blocks the truck without tunneling");
    const auto stopped = rig.truck;
    move(rig, keys(false, false, false, true), 0.1f);
    check(rig.truck.x < stopped.x - 10,
          "the truck can reverse away from a parked full trailer");

    auto coarse = start;
    auto fine = start;
    move(coarse, keys(false, true, true, false), 0.2f);
    for (int i = 0; i < 20; ++i) move(fine, keys(false, true, true, false), 0.01f);
    check(close(coarse.trailer.heading, fine.trailer.heading) &&
              close(coarse.trailer.front_heading, fine.trailer.front_heading) &&
              std::hypot(coarse.trailer.x - fine.trailer.x,
                         coarse.trailer.y - fine.trailer.y) < 0.2f,
          "full trailer axle following stays consistent across frame rates");
}
}

int main() {
    using namespace truck_game;
    Truck truck;
    move(truck, {}, 1.0f);
    check(close(truck.x, 480) && close(truck.y, 360) && close(truck.heading, 0),
          "idle truck stays still");

    move(truck, keys(false, false, true, false), 0.25f);
    check(close(truck.x, 480) && close(truck.y, 302.5f), "up drives forward (facing up)");
    move(truck, keys(false, false, false, true), 0.25f);
    check(close(truck.x, 480) && close(truck.y, 337.5f), "down reverses more slowly");

    truck = {};
    truck.heading = pi / 2;
    move(truck, keys(false, false, true, false), 0.25f);
    check(close(truck.x, 537.5f) && close(truck.y, 360), "forward follows the heading");
    move(truck, keys(false, false, false, true), 0.25f);
    check(close(truck.x, 502.5f) && close(truck.y, 360), "reverse follows the heading");

    for (int direction = -1; direction <= 1; direction += 2) {
        const bool left = direction < 0;
        const bool right = direction > 0;
        Truck parked;
        move(parked, keys(left, right, false, false), 0.25f);
        check(close(parked.x, 480) && close(parked.y, 360) && close(parked.heading, 0),
              "steering while parked does not move or rotate the truck");
        check(close(parked.wheel_angle, direction * max_wheel_angle),
              "front wheels still steer while parked");

        Truck forward = parked;
        move(forward, keys(left, right, true, false), 0.2f);
        check(forward.heading * direction > 0 &&
                  (forward.x - parked.x) * direction > 0 && forward.y < parked.y,
              "forward driving curves toward the front-wheel angle");

        Truck reverse = parked;
        move(reverse, keys(left, right, false, true), 0.2f);
        check(reverse.heading * direction < 0 &&
                  (reverse.x - parked.x) * direction > 0 && reverse.y > parked.y &&
                  close(reverse.wheel_angle, forward.wheel_angle),
              "reversing changes the body's turn direction without flipping the wheels");

        move(parked, keys(left, right, true, true), 0.25f);
        check(close(parked.x, 480) && close(parked.y, 360) && close(parked.heading, 0),
              "opposing drive keys prevent rotation even while steering");
    }

    Truck changing_direction;
    move(changing_direction, keys(false, true, false, false), 0.25f);
    move(changing_direction, keys(true, false, true, false), 0.025f);
    check(changing_direction.wheel_angle > 0 && changing_direction.heading > 0,
          "body turning follows the animated wheels while they cross back through center");

    const Truck before = truck;
    move(truck, keys(true, true, true, true), 1.0f);
    check(close(truck.x, before.x) && close(truck.y, before.y) &&
              close(truck.heading, before.heading),
          "opposite arrows cancel");
    check(close(truck.wheel_angle, 0), "opposite steering arrows center the front wheels");

    Truck wheels;
    move(wheels, keys(false, true, false, false), 0.025f);
    check(wheels.wheel_angle > 0 && wheels.wheel_angle < max_wheel_angle,
          "front wheels animate toward a right turn rather than snapping");
    move(wheels, keys(false, true, false, false), 1.0f);
    check(close(wheels.wheel_angle, max_wheel_angle), "front wheels stop at the right steering limit");
    move(wheels, keys(true, false, false, false), 0.025f);
    check(wheels.wheel_angle > 0 && wheels.wheel_angle < max_wheel_angle,
          "switching steering direction moves smoothly through center");
    move(wheels, keys(true, false, false, false), 1.0f);
    check(close(wheels.wheel_angle, -max_wheel_angle), "front wheels turn left");
    move(wheels, {}, 0.025f);
    check(wheels.wheel_angle < 0 && wheels.wheel_angle > -max_wheel_angle,
          "front wheels animate back when steering is released");
    move(wheels, {}, 1.0f);
    check(close(wheels.wheel_angle, 0), "released front wheels straighten without overshooting");

    Truck wheel_full_step;
    Truck wheel_split_step;
    move(wheel_full_step, keys(false, true, false, false), 0.1f);
    for (int i = 0; i < 10; ++i) {
        move(wheel_split_step, keys(false, true, false, false), 0.01f);
    }
    check(close(wheel_full_step.wheel_angle, wheel_split_step.wheel_angle),
          "front-wheel animation is independent of frame rate");

    truck = {};
    bool wrapped = false;
    for (int i = 0; i < 250; ++i) {
        const float previous_heading = truck.heading;
        move(truck, keys(false, true, true, false), 0.02f);
        wrapped = wrapped || truck.heading < previous_heading;
        check(truck.heading >= -pi && truck.heading <= pi, "heading stays wrapped while driving");
    }
    check(wrapped, "driving in circles wraps the heading");

    truck = {};
    move(truck, keys(false, false, true, false), 10.0f);
    check(close(truck.y, min_y), "top bound");
    move(truck, keys(false, false, false, true), 10.0f);
    check(close(truck.y, max_y), "bottom bound");
    truck = {};
    truck.heading = pi / 2;
    move(truck, keys(false, false, true, false), 10.0f);
    check(close(truck.x, max_x), "right bound");
    move(truck, keys(false, false, false, true), 10.0f);
    check(close(truck.x, min_x), "left bound");
    const Truck at_edge = truck;
    move(truck, keys(false, true, true, false), -1.0f);
    check(close(truck.x, at_edge.x) && close(truck.heading, at_edge.heading),
          "negative time is ignored");

    truck = {};
    truck.x = max_x;
    truck.y = min_y;
    truck.wheel_angle = max_wheel_angle;
    move(truck, keys(false, true, true, false), 0.05f);
    check(close(truck.x, max_x) && close(truck.y, min_y) && close(truck.heading, 0),
          "forward steering cannot pivot a truck blocked by the yard boundary");
    truck.y = max_y;
    move(truck, keys(false, true, false, true), 0.05f);
    check(close(truck.x, max_x) && close(truck.y, max_y) && close(truck.heading, 0),
          "reverse steering cannot pivot a truck blocked by the yard boundary");

    Truck full_step;
    Truck split_step;
    move(full_step, keys(false, false, true, false), 0.5f);
    for (int i = 0; i < 50; ++i) {
        move(split_step, keys(false, false, true, false), 0.01f);
    }
    check(std::abs(full_step.y - split_step.y) < 0.01f,
          "movement is independent of frame rate");
    Truck coarse_turn;
    Truck fine_turn;
    coarse_turn.wheel_angle = max_wheel_angle;
    fine_turn.wheel_angle = max_wheel_angle;
    for (int i = 0; i < 10; ++i) {
        move(coarse_turn, keys(false, true, true, false), 0.02f);
    }
    for (int i = 0; i < 20; ++i) {
        move(fine_turn, keys(false, true, true, false), 0.01f);
    }
    check(close(coarse_turn.heading, fine_turn.heading) &&
              close(coarse_turn.x, fine_turn.x) && close(coarse_turn.y, fine_turn.y),
          "driving a turn stays consistent across frame rates");
    truck = {};
    check(close(truck.x, 480) && close(truck.y, 360) && close(truck.heading, 0) &&
              close(truck.wheel_angle, 0),
          "reset restores starting position and heading");
    check_trailers();
    check_collision_protection();
    check_full_trailer();
    check_scores();
    std::cout << "All movement, trailer, and collision checks passed.\n";
}
