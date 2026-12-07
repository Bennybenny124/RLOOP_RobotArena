// Replays the committed episode (RL/tests/golden/episode_v1.txt) on the C++ Core and checks
// the observations and event totals against the committed golden file. The Python binding
// test checks the same golden file, so both sides are tied to one set of expected values.
// Usage: test_observation_golden <episode> <golden> [--update]   (--update rewrites the golden file)
#include "CoreArena.h"
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>
using namespace rloop;
#define REQUIRE(x) do { if(!(x)) { std::cerr << __LINE__ << ": " << #x << '\n'; std::exit(1); } } while(false)

struct Episode {
    std::uint64_t seed = 0;
    int repeat = 1, checkpointEvery = 1;
    ArenaConfig config;
    std::vector<std::array<int, 2>> actions;
};

RobotType parseRole(const std::string& s) {
    if (s == "tank") return RobotType::Tank;
    if (s == "scout") return RobotType::Scout;
    REQUIRE(s == "ranged");
    return RobotType::Ranged;
}

Episode loadEpisode(const std::string& path) {
    std::ifstream in(path); REQUIRE(in.good());
    Episode e; std::string line;
    e.config.map.randomBoxCount = 0; // Historical golden fixture has explicit obstacles.
    e.config.map.obstacles.clear();
    while (std::getline(in, line)) {
        if (line.empty() || line[0] == '#') continue;
        std::istringstream s(line); std::string key; s >> key;
        if (key == "seed") s >> e.seed;
        else if (key == "repeat") s >> e.repeat;
        else if (key == "tick_rate") s >> e.config.tickRateHz;
        else if (key == "max_ticks") s >> e.config.maxTicks;
        else if (key == "map") s >> e.config.map.width >> e.config.map.height;
        else if (key == "checkpoint_every") s >> e.checkpointEvery;
        else if (key == "role") {
            std::string role;
            Hp hp, damage, regen;
            RobotTypeConfig r;
            s >> role >> hp >> damage >> r.cooldownMs >> r.attackRange >> r.moveSpeed >> regen >> r.halfExtent;
            r.maxHp = hp * hpScale;
            r.attackDamage = damage * hpScale;
            r.regenPerSecond = regen * hpScale;
            e.config.robotTypes[static_cast<std::size_t>(parseRole(role))] = r;
        }
        else if (key == "robot") { std::size_t p; std::string role; double x, y; s >> p >> role >> x >> y; REQUIRE(p < 2); e.config.map.robots[p] = {{x, y}, parseRole(role)}; }
        else if (key == "obstacle") {
            ObstacleStateV1 o; std::string type; s >> o.id >> type >> o.center.x >> o.center.y >> o.halfExtent.x >> o.halfExtent.y;
            o.type = type == "movable" ? ObstacleType::Movable : ObstacleType::Fixed; e.config.map.obstacles.push_back(o);
        } else if (key == "a") { std::array<int, 2> a{}; s >> a[0] >> a[1]; e.actions.push_back(a); }
        else REQUIRE(false);
        REQUIRE(!s.fail());
    }
    return e;
}

struct Totals {
    std::int64_t dealt[2]{}, taken[2]{}, healed[2]{}, counts[2][6]{};
};

// Set probe cells as inclusive index ranges ("a-b" or "a"), e.g. "625-649 650".
std::string rangeProbe(const ObservationV1& o) {
    std::string out;
    for (std::size_t i = 0; i < o.probe.size();) {
        if (!o.probe[i]) { ++i; continue; }
        std::size_t j = i;
        while (j + 1 < o.probe.size() && o.probe[j + 1]) ++j;
        if (!out.empty()) out += ' ';
        out += std::to_string(i); if (j > i) out += "-" + std::to_string(j);
        i = j + 1;
    }
    return out;
}
std::string hexVec(const ObservationV1& o) {
    std::string out; char buf[16];
    for (float f : o.vec) { std::uint32_t bits; std::memcpy(&bits, &f, 4); std::snprintf(buf, sizeof buf, "%08x", bits); if (!out.empty()) out += ' '; out += buf; }
    return out;
}

// One checkpoint = the text block the golden file holds for it.
std::string checkpointText(std::size_t step, const CoreArena& arena, const Totals& t) {
    const WorldStateV3 s = arena.state();
    std::ostringstream out;
    out << "checkpoint " << step << " ticks " << s.tick << " result " << static_cast<int>(s.result) << '\n';
    out << "dealt " << t.dealt[0] << ' ' << t.dealt[1] << " taken " << t.taken[0] << ' ' << t.taken[1] << " healed " << t.healed[0] << ' ' << t.healed[1] << '\n';
    for (int p = 0; p < 2; ++p) {
        out << "counts" << p; for (int c = 0; c < 6; ++c) out << ' ' << t.counts[p][c]; out << '\n';
    }
    for (std::size_t p = 0; p < 2; ++p) {
        ObservationV1 o; REQUIRE(arena.observe(p, o));
        out << "p" << p << " probe " << rangeProbe(o) << '\n' << "p" << p << " vec " << hexVec(o) << '\n';
    }
    return out.str();
}

std::vector<std::string> playEpisode(const Episode& e, Totals& finalTotals) {
    CoreArena arena; REQUIRE(arena.reset(e.seed, e.config) == ResetStatus::Ready);
    Totals t; std::vector<std::string> blocks;
    blocks.push_back(checkpointText(0, arena, t));
    for (std::size_t step = 0; step < e.actions.size(); ++step) {
        for (int tick = 0; tick < e.repeat; ++tick) {
            const StepResultV3 r = arena.step({{{e.actions[step][0]}, {e.actions[step][1]}}});
            if (r.status != StepStatus::Advanced) break;
            for (const EventV2& ev : r.events) {
                if (ev.kind == EventKind::Attack) { ++t.counts[ev.player][static_cast<int>(ev.resultCode)]; t.dealt[ev.player] += ev.actualDamage; t.taken[1 - ev.player] += ev.actualDamage; }
                if (ev.kind == EventKind::Healed) t.healed[ev.player] += ev.healed;
            }
            if (r.state.result != MatchResult::Running) break;
        }
        const std::size_t done = step + 1;
        if (done % e.checkpointEvery == 0 || done == e.actions.size()) blocks.push_back(checkpointText(done, arena, t));
    }
    finalTotals = t;
    return blocks;
}

bool floatsClose(const std::string& a, const std::string& b) {
    std::istringstream sa(a), sb(b); std::string wa, wb;
    while (sa >> wa) {
        if (!(sb >> wb)) return false;
        if (wa == wb) continue;
        if (wa.size() != 8 || wb.size() != 8) return false;
        std::uint32_t ba = static_cast<std::uint32_t>(std::stoul(wa, nullptr, 16)), bb = static_cast<std::uint32_t>(std::stoul(wb, nullptr, 16));
        float fa, fb; std::memcpy(&fa, &ba, 4); std::memcpy(&fb, &bb, 4);
        if (!(std::fabs(fa - fb) <= 1e-6f * std::fmax(1.0f, std::fabs(fb)))) return false;
    }
    return !(sb >> wb);
}

int main(int argc, char** argv) {
    REQUIRE(argc >= 3);
    const Episode episode = loadEpisode(argv[1]);
    Totals totals; const std::vector<std::string> blocks = playEpisode(episode, totals);
    const ObservationSpecV1 spec = observationSpec();
    std::ostringstream header;
    header << "# Observation golden values (schema " << spec.schemaVersion << ", fingerprint " << std::hex << spec.fingerprint << std::dec
           << "). Regenerate with test_observation_golden <episode> <golden> --update after an intentional format change.\n";
    if (argc >= 4 && std::string(argv[3]) == "--update") {
        std::ofstream out(argv[2], std::ios::binary); REQUIRE(out.good());
        out << header.str(); for (const auto& b : blocks) out << b;
        std::cout << "golden updated: " << blocks.size() << " checkpoints\n";
        return 0;
    }
    std::ifstream in(argv[2]); REQUIRE(in.good());
    std::string line, expected; std::vector<std::string> expectedBlocks;
    std::getline(in, line); REQUIRE(line == header.str().substr(0, header.str().size() - 1)); // schema/fingerprint tied to the file
    while (std::getline(in, line)) {
        if (line.rfind("checkpoint ", 0) == 0 && !expected.empty()) { expectedBlocks.push_back(expected); expected.clear(); }
        expected += line + '\n';
    }
    if (!expected.empty()) expectedBlocks.push_back(expected);
    REQUIRE(expectedBlocks.size() == blocks.size());
    for (std::size_t k = 0; k < blocks.size(); ++k) {
        std::istringstream a(blocks[k]), b(expectedBlocks[k]); std::string la, lb;
        while (std::getline(a, la)) {
            REQUIRE(static_cast<bool>(std::getline(b, lb)));
            const bool isVec = la.find(" vec ") != std::string::npos;
            if (!(isVec ? floatsClose(la, lb) : la == lb)) { std::cerr << "checkpoint block " << k << " differs:\n  got      " << la << "\n  expected " << lb << '\n'; return 1; }
        }
    }
    // The episode must exercise the interesting paths, otherwise the golden values prove little.
    REQUIRE(totals.dealt[0] + totals.dealt[1] > 0 && totals.healed[0] + totals.healed[1] > 0);
    std::cout << "observation_golden passed\n";
    return 0;
}
