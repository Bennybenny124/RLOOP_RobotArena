#include <fstream>
// pybind11 module `rloop_native`: thin bindings over the headless Core. No gameplay rules,
// no observation code and no RNG live here.
#include "vec_arena.h"
#include <pybind11/numpy.h>
#include <pybind11/pybind11.h>
#include <pybind11/stl.h>
#include <pybind11/stl_bind.h>
#include <array>
#include <cstring>

namespace py = pybind11;
using namespace rloop;

// Containers with reference semantics, so `config.map.obstacles.append(...)` and
// `config.map.robots[0].type = ...` modify the config instead of a temporary copy.
PYBIND11_MAKE_OPAQUE(std::vector<ObstacleStateV1>)
PYBIND11_MAKE_OPAQUE(std::array<RobotConfig, 2>)
PYBIND11_MAKE_OPAQUE(std::array<RobotTypeConfig, 3>)

namespace {

template <class T, std::size_t N>
void bindFixedArray(py::module_& m, const char* name) {
    using A = std::array<T, N>;
    auto index = [](py::ssize_t i) {
        if (i < 0) i += static_cast<py::ssize_t>(N);
        if (i < 0 || i >= static_cast<py::ssize_t>(N)) throw py::index_error("index out of range");
        return static_cast<std::size_t>(i);
    };
    py::class_<A>(m, name)
        .def("__len__", [](const A&) { return N; })
        .def("__getitem__", [index](A& a, py::ssize_t i) -> T& { return a[index(i)]; }, py::return_value_policy::reference_internal)
        .def("__setitem__", [index](A& a, py::ssize_t i, const T& v) { a[index(i)] = v; })
        .def("__iter__", [](A& a) { return py::make_iterator(a.begin(), a.end()); }, py::keep_alive<0, 1>());
}

template <class T, std::size_t N>
void assignArray(std::array<T, N>& target, const py::iterable& items, const char* what) {
    std::vector<T> values;
    for (const py::handle item : items) values.push_back(item.cast<T>());
    if (values.size() != N) throw py::value_error(std::string(what) + " must contain exactly " + std::to_string(N) + " entries");
    std::copy(values.begin(), values.end(), target.begin());
}

template <class C, class T, std::size_t N>
void defArrayProperty(py::class_<C>& cls, const char* name, std::array<T, N> C::*member) {
    cls.def_property(
        name, [member](C& c) -> std::array<T, N>& { return c.*member; },
        [member, name](C& c, const py::iterable& items) { assignArray(c.*member, items, name); },
        py::return_value_policy::reference_internal);
}

// Read-only numpy view over a shared native buffer; `owner` keeps the buffers alive.
template <class T>
py::array view(const std::shared_ptr<VecBuffers>& owner, const std::vector<T>& data, std::vector<py::ssize_t> shape,
               const py::dtype& dtype = py::dtype::of<T>()) {
    py::capsule base(new std::shared_ptr<VecBuffers>(owner),
                     [](void* p) { delete static_cast<std::shared_ptr<VecBuffers>*>(p); });
    py::array a(dtype, shape, std::vector<py::ssize_t>(), data.data(), base);
    a.attr("setflags")(py::arg("write") = false);
    return a;
}

// The object returned by VecArena.step/reset_envs: the same read-only views on every call.
struct VecOutputs {
    py::array probe, vec, done, result, status, ticks, damage_dealt, damage_taken, healed, attack_counts;
};

// None -> every player External; otherwise one [player0, player1] pair per index, each None
// (External) or "teacher". Parsed fully before VecArena sees it, so a bad entry changes nothing.
std::vector<EnvControllers> parseControllers(const py::object& obj, std::size_t count) {
    std::vector<EnvControllers> out;
    if (obj.is_none()) return out;
    const auto isList = [](const py::handle& h) { return py::isinstance<py::sequence>(h) && !py::isinstance<py::str>(h); };
    if (!isList(obj)) throw py::value_error("controllers must be None or a list with one [player0, player1] pair per index");
    const auto seq = obj.cast<py::sequence>();
    if (seq.size() != count)
        throw py::value_error("controllers must have one entry per index (" + std::to_string(count) + "), got " + std::to_string(seq.size()));
    for (std::size_t k = 0; k < count; ++k) {
        const py::object item = seq[k];
        if (!isList(item) || py::len(item) != 2)
            throw py::value_error("controllers[" + std::to_string(k) + "] must be a [player0, player1] pair");
        const auto pair = item.cast<py::sequence>();
        EnvControllers kinds{ControllerKind::External, ControllerKind::External};
        for (std::size_t p = 0; p < 2; ++p) {
            const py::object v = pair[p];
            if (v.is_none()) continue;
            if (py::isinstance<py::str>(v) && v.cast<std::string>() == "teacher") { kinds[p] = ControllerKind::Teacher; continue; }
            throw py::value_error("controllers[" + std::to_string(k) + "][" + std::to_string(p) + "] must be None or 'teacher', got " +
                                  py::repr(v).cast<std::string>());
        }
        out.push_back(kinds);
    }
    return out;
}

struct PyTeacher {
    std::unique_ptr<Controller> controller;
    std::size_t player;
};

struct PyVecArena {
    PyVecArena(std::size_t n, std::size_t threads) : arena(n, threads) {
        const auto b = arena.sharedBuffers();
        const py::ssize_t N = static_cast<py::ssize_t>(n);
        outputs.probe = view(b, b->probe, {N, 2, 2, 25, 25}, py::dtype("bool"));
        outputs.vec = view(b, b->vec, {N, 2, 16});
        outputs.done = view(b, b->done, {N}, py::dtype("bool"));
        outputs.result = view(b, b->result, {N});
        outputs.status = view(b, b->status, {N});
        outputs.ticks = view(b, b->ticks, {N});
        outputs.damage_dealt = view(b, b->damageDealt, {N, 2});
        outputs.damage_taken = view(b, b->damageTaken, {N, 2});
        outputs.healed = view(b, b->healed, {N, 2});
        outputs.attack_counts = view(b, b->attackCounts, {N, 2, static_cast<py::ssize_t>(attackResultCount)});
    }
    VecArena arena;
    VecOutputs outputs;
};

py::dict observationSpecDict() {
    const ObservationSpecV1 s = observationSpec();
    py::dict d;
    d["schema_version"] = s.schemaVersion;
    d["probe_shape"] = py::make_tuple(s.probeChannels, s.probeSide, s.probeSide);
    d["probe_dtype"] = "bool";
    d["probe_layout"] = "[channel, row, col]; channel 0 = movable cover, 1 = fixed cover or outside arena; row = +Y, col = +X";
    d["probe_spacing_cm"] = s.probeSpacingCm;
    d["vec_shape"] = py::make_tuple(s.vecSize);
    d["vec_dtype"] = "float32";
    py::list names;
    for (const char* n : s.vecNames) names.append(n);
    d["vec_names"] = py::tuple(names);
    d["fingerprint"] = s.fingerprint;
    return d;
}

py::dict actionSpecDict() {
    py::dict d;
    d["schema_version"] = ActionV2::schemaVersion;
    d["num_actions"] = 18;
    d["dtype"] = "int";
    d["encoding"] = "action = move_id * 2 + attack";
    d["move_names"] = py::make_tuple("stop", "N", "NE", "E", "SE", "S", "SW", "W", "NW");
    d["north"] = "+Y";
    return d;
}

} // namespace

PYBIND11_MODULE(rloop_native, m) {
    m.doc() = "Native bindings for the RLOOP Robot Arena headless Core";
    m.attr("HP_SCALE") = static_cast<std::int64_t>(hpScale);
    m.attr("NUM_ACTIONS") = 18;
    m.attr("STATE_SCHEMA_VERSION") = WorldStateV3::schemaVersion;

    py::enum_<ObstacleType>(m, "ObstacleType").value("Fixed", ObstacleType::Fixed).value("Movable", ObstacleType::Movable);
    py::enum_<RobotType>(m, "RobotType").value("Tank", RobotType::Tank).value("Scout", RobotType::Scout).value("Ranged", RobotType::Ranged);
    py::enum_<MatchResult>(m, "MatchResult")
        .value("NotStarted", MatchResult::NotStarted).value("Running", MatchResult::Running)
        .value("Player0Win", MatchResult::Player0Win).value("Player1Win", MatchResult::Player1Win).value("Draw", MatchResult::Draw);
    py::enum_<StepStatus>(m, "StepStatus")
        .value("Advanced", StepStatus::Advanced).value("NotInitialized", StepStatus::NotInitialized)
        .value("InvalidAction", StepStatus::InvalidAction).value("Terminal", StepStatus::Terminal);
    py::enum_<AttackResult>(m, "AttackResult")
        .value("None_", AttackResult::None).value("OnCooldown", AttackResult::OnCooldown).value("OutOfRange", AttackResult::OutOfRange)
        .value("Blocked", AttackResult::Blocked).value("Reduced", AttackResult::Reduced).value("Hit", AttackResult::Hit);
    py::enum_<EventKind>(m, "EventKind")
        .value("Moved", EventKind::Moved).value("MatchEnded", EventKind::MatchEnded).value("ObstacleMoved", EventKind::ObstacleMoved)
        .value("Attack", EventKind::Attack).value("Healed", EventKind::Healed).value("MovementLimited", EventKind::MovementLimited);

    py::class_<Vec2>(m, "Vec2")
        .def(py::init([](double x, double y) { return Vec2{x, y}; }), py::arg("x") = 0.0, py::arg("y") = 0.0)
        .def_readwrite("x", &Vec2::x).def_readwrite("y", &Vec2::y)
        .def("__repr__", [](const Vec2& v) { return "Vec2(" + std::to_string(v.x) + ", " + std::to_string(v.y) + ")"; });

    py::class_<ObstacleStateV1>(m, "Obstacle")
        .def(py::init([](std::uint32_t id, ObstacleType type, Vec2 center, Vec2 half_extent) {
                 ObstacleStateV1 o; o.id = id; o.type = type; o.center = center; o.halfExtent = half_extent; return o;
             }),
             py::arg("id") = 0, py::arg("type") = ObstacleType::Fixed, py::arg("center") = Vec2{}, py::arg("half_extent") = Vec2{})
        .def_readwrite("id", &ObstacleStateV1::id).def_readwrite("type", &ObstacleStateV1::type)
        .def_readwrite("center", &ObstacleStateV1::center).def_readwrite("half_extent", &ObstacleStateV1::halfExtent);
    py::bind_vector<std::vector<ObstacleStateV1>>(m, "ObstacleList");

    py::class_<RobotTypeConfig>(m, "RobotTypeConfig")
        .def(py::init<>())
        .def_readwrite("max_hp", &RobotTypeConfig::maxHp).def_readwrite("attack_damage", &RobotTypeConfig::attackDamage)
        .def_readwrite("cooldown_ms", &RobotTypeConfig::cooldownMs).def_readwrite("attack_range", &RobotTypeConfig::attackRange)
        .def_readwrite("move_speed", &RobotTypeConfig::moveSpeed).def_readwrite("regen_per_second", &RobotTypeConfig::regenPerSecond)
        .def_readwrite("half_extent", &RobotTypeConfig::halfExtent);
    bindFixedArray<RobotTypeConfig, 3>(m, "RobotTypeConfigArray");

    py::class_<RobotConfig>(m, "RobotConfig")
        .def(py::init([](Vec2 spawn, RobotType type) { return RobotConfig{spawn, type}; }), py::arg("spawn") = Vec2{}, py::arg("type") = RobotType::Tank)
        .def_readwrite("spawn", &RobotConfig::spawn).def_readwrite("type", &RobotConfig::type);
    bindFixedArray<RobotConfig, 2>(m, "RobotConfigArray");

    auto mapConfig = py::class_<MapConfig>(m, "MapConfig");
    mapConfig.def(py::init<>()).def(py::init<const MapConfig&>())
        .def_readwrite("width", &MapConfig::width).def_readwrite("height", &MapConfig::height)
        .def_readwrite("random_box_count", &MapConfig::randomBoxCount)
        .def("__copy__", [](const MapConfig& c) { return c; })
        .def("__deepcopy__", [](const MapConfig& c, py::dict) { return c; }, py::arg("memo"));
    defArrayProperty(mapConfig, "robots", &MapConfig::robots);
    mapConfig.def_property(
        "obstacles", [](MapConfig& c) -> std::vector<ObstacleStateV1>& { return c.obstacles; },
        [](MapConfig& c, const py::iterable& items) {
            std::vector<ObstacleStateV1> values;
            for (const py::handle item : items) values.push_back(item.cast<ObstacleStateV1>());
            c.obstacles = std::move(values);
        },
        py::return_value_policy::reference_internal);

    auto arenaConfig = py::class_<ArenaConfig>(m, "ArenaConfig");
    arenaConfig.def(py::init<>()).def(py::init<const ArenaConfig&>())
        .def_readwrite("map", &ArenaConfig::map).def_readwrite("tick_rate_hz", &ArenaConfig::tickRateHz)
        .def_readwrite("max_ticks", &ArenaConfig::maxTicks).def_readwrite("push_speed_multiplier", &ArenaConfig::pushSpeedMultiplier)
        .def_readwrite("box_speed_cap", &ArenaConfig::boxSpeedCap).def_readwrite("out_of_combat_delay_ms", &ArenaConfig::outOfCombatDelayMs)
        .def("__copy__", [](const ArenaConfig& c) { return c; })
        .def("__deepcopy__", [](const ArenaConfig& c, py::dict) { return c; }, py::arg("memo"));
    defArrayProperty(arenaConfig, "robot_types", &ArenaConfig::robotTypes);

    py::class_<RobotStateV3>(m, "RobotState")
        .def_readonly("position", &RobotStateV3::position).def_readonly("velocity", &RobotStateV3::velocity)
        .def_readonly("type", &RobotStateV3::type).def_readonly("hp", &RobotStateV3::hp).def_readonly("max_hp", &RobotStateV3::maxHp)
        .def_readonly("half_extent", &RobotStateV3::halfExtent).def_readonly("cooldown_ticks", &RobotStateV3::cooldownTicks)
        .def_readonly("quiet_ticks", &RobotStateV3::quietTicks).def_readonly("regen_remainder", &RobotStateV3::regenRemainder);
    py::class_<WorldStateV3>(m, "WorldState")
        .def_readonly("seed", &WorldStateV3::seed).def_readonly("tick", &WorldStateV3::tick)
        .def_readonly("tick_rate_hz", &WorldStateV3::tickRateHz).def_readonly("max_ticks", &WorldStateV3::maxTicks)
        .def_readonly("width", &WorldStateV3::width).def_readonly("height", &WorldStateV3::height)
        .def_property_readonly("robots", [](const WorldStateV3& s) { return py::make_tuple(s.robots[0], s.robots[1]); })
        .def_readonly("obstacles", &WorldStateV3::obstacles).def_readonly("result", &WorldStateV3::result);
    py::class_<EventV2>(m, "Event")
        .def_readonly("kind", &EventV2::kind).def_readonly("player", &EventV2::player)
        .def_readonly("from_pos", &EventV2::from).def_readonly("to_pos", &EventV2::to).def_readonly("result", &EventV2::result)
        .def_readonly("result_code", &EventV2::resultCode).def_readonly("actual_damage", &EventV2::actualDamage)
        .def_readonly("healed", &EventV2::healed).def_readonly("obstacle_id", &EventV2::obstacleId);
    py::class_<StepResultV3>(m, "StepResult")
        .def_readonly("status", &StepResultV3::status).def_readonly("state", &StepResultV3::state)
        .def_readonly("events", &StepResultV3::events);

    py::class_<CoreArena>(m, "Arena", "A single match. Same Core, same observation path as VecArena.")
        .def(py::init<>())
        .def("reset", [](CoreArena& a, std::uint64_t seed, const ArenaConfig& config) {
            if (a.reset(seed, config) != ResetStatus::Ready) throw py::value_error("invalid config: " + a.lastError());
        }, py::arg("seed"), py::arg("config"))
        .def("step", [](CoreArena& a, int a0, int a1) { return a.step({{{a0}, {a1}}}); }, py::arg("action0"), py::arg("action1"))
        .def("state", &CoreArena::state)
        .def("is_terminal", &CoreArena::isTerminal)
        .def_property_readonly("last_error", &CoreArena::lastError)
        .def("observe", [](const CoreArena& a, std::size_t player) {
            ObservationV1 o;
            if (!a.observe(player, o)) throw py::value_error("cannot observe: arena not started or player is not 0 or 1");
            py::array_t<bool> probe({py::ssize_t(2), py::ssize_t(25), py::ssize_t(25)});
            std::memcpy(probe.mutable_data(), o.probe.data(), o.probe.size());
            py::array_t<float> vec(static_cast<py::ssize_t>(o.vec.size()));
            std::memcpy(vec.mutable_data(), o.vec.data(), o.vec.size() * sizeof(float));
            return py::make_tuple(probe, vec);
        }, py::arg("player"), "Returns copies (probe bool [2,25,25], vec float32 [16]).");

    py::class_<PyTeacher>(m, "Teacher",
                          "The rule-based teacher of the role of `player` in `config` (the same controller VecArena uses).\n"
                          "Call action(state) once per tick with the pre-tick state of an Arena reset with the same config.")
        .def(py::init([](const ArenaConfig& config, std::size_t player) { return PyTeacher{makeTeacher(config, player), player}; }),
             py::arg("config"), py::arg("player"))
        .def_property_readonly("player", [](const PyTeacher& t) { return t.player; })
        .def("action", [](PyTeacher& t, const WorldStateV3& state) { return t.controller->action(state, t.player).value; },
             py::arg("state"));

    py::class_<VecOutputs>(m, "VecOutputs",
                           "Read-only numpy views onto native buffers. The same arrays are returned by every call and are\n"
                           "overwritten by the next reset_envs/step call (copy them to keep a value).")
        .def_readonly("probe", &VecOutputs::probe).def_readonly("vec", &VecOutputs::vec).def_readonly("done", &VecOutputs::done)
        .def_readonly("result", &VecOutputs::result).def_readonly("status", &VecOutputs::status).def_readonly("ticks", &VecOutputs::ticks)
        .def_readonly("damage_dealt", &VecOutputs::damage_dealt).def_readonly("damage_taken", &VecOutputs::damage_taken)
        .def_readonly("healed", &VecOutputs::healed).def_readonly("attack_counts", &VecOutputs::attack_counts);

    py::class_<PyVecArena>(m, "VecArena", "Many independent matches stepped together; no auto-reset.")
        .def(py::init([](std::size_t n_envs, std::size_t num_threads) { return std::make_unique<PyVecArena>(n_envs, num_threads); }),
             py::arg("n_envs"), py::arg("num_threads") = 1)
        .def_property_readonly("n_envs", [](const PyVecArena& v) { return v.arena.envCount(); })
        .def_property_readonly("num_threads", [](const PyVecArena& v) { return v.arena.numThreads(); })
        .def_property_readonly("outputs", [](const PyVecArena& v) -> const VecOutputs& { return v.outputs; }, py::return_value_policy::reference_internal)
        .def("reset_envs", [](PyVecArena& v, const std::vector<std::int64_t>& indices, const std::vector<std::uint64_t>& seeds,
                              const std::vector<ArenaConfig>& configs, const py::object& controllers) -> const VecOutputs& {
            std::vector<std::size_t> idx;
            for (const std::int64_t i : indices) {
                if (i < 0) throw py::value_error("env index " + std::to_string(i) + " is negative");
                idx.push_back(static_cast<std::size_t>(i));
            }
            v.arena.resetEnvs(idx, seeds, configs, parseControllers(controllers, indices.size()));
            return v.outputs;
        }, py::arg("indices"), py::arg("seeds"), py::arg("configs"), py::arg("controllers") = py::none(),
           "controllers: None, or one [player0, player1] pair per index with None (actions from step) or\n"
           "'teacher' (the rule-based teacher of that player's role decides every tick; its step actions are ignored).",
           py::return_value_policy::reference_internal)
        .def("begin_replay", [](PyVecArena& v, std::size_t index, const std::string& mapId,
                                const MapConfig& map, const std::array<std::array<std::string,3>,2>& metadata) {
            std::array<ReplayControllerV1,2> controllers{};
            for(std::size_t i=0;i<2;++i) controllers[i]={metadata[i][0],metadata[i][1],metadata[i][2]};
            py::gil_scoped_release release;
            v.arena.beginReplay(index,mapId,map,controllers);
        }, py::arg("index"), py::arg("map_id"), py::arg("map"), py::arg("controllers"))
        .def("save_completed_replay", [](PyVecArena& v, std::size_t index, const std::string& directory,
                                         const std::string& source, const std::string& mapId, const MapConfig& map) {
            ReplayFileSource kind;
            if(source=="training") kind=ReplayFileSource::Training;
            else if(source=="evaluation") kind=ReplayFileSource::Evaluation;
            else if(source=="game") kind=ReplayFileSource::Game;
            else throw py::value_error("Unknown replay source");
            std::string path;
            { py::gil_scoped_release release; path=v.arena.saveCompletedReplay(index,directory,kind,mapId,map); }
            return path;
        }, py::arg("index"), py::arg("directory"), py::arg("source"), py::arg("map_id"), py::arg("map"))
        .def("step", [](PyVecArena& v, const py::object& actions, int repeat) -> const VecOutputs& {
            py::array raw = py::array::ensure(actions);
            if (!raw) throw py::value_error("actions must be an integer array of shape [n_envs, 2]");
            const char kind = raw.dtype().kind();
            if (kind != 'i' && kind != 'u') throw py::value_error("actions must have an integer dtype");
            if (raw.ndim() != 2 || raw.shape(0) != static_cast<py::ssize_t>(v.arena.envCount()) || raw.shape(1) != 2)
                throw py::value_error("actions must have shape [" + std::to_string(v.arena.envCount()) + ", 2]");
            auto a = py::array_t<std::int64_t, py::array::c_style | py::array::forcecast>::ensure(raw);
            if (!a) throw py::value_error("actions cannot be converted to int64");
            const std::int64_t* data = a.data();
            const std::size_t count = static_cast<std::size_t>(a.size());
            {
                py::gil_scoped_release release;
                v.arena.step(data, count, repeat);
            }
            return v.outputs;
        }, py::arg("actions"), py::arg("repeat") = 1, py::return_value_policy::reference_internal);

    m.def("verify_replay_file", [](const std::string& path,const std::string& mapId,const MapConfig& map) {
        py::gil_scoped_release release;
        std::ifstream in(std::filesystem::u8path(path),std::ios::binary);
        if(!in) throw std::runtime_error("Cannot open replay");
        ReplayV1 replay;
        std::string error;
        if(!readReplay(in,replay,error)||!verifyReplay(replay,mapId,map,error))
            throw std::runtime_error("Replay verification: "+error);
    }, py::arg("path"), py::arg("map_id"), py::arg("map"));
    m.def("observation_spec", &observationSpecDict, "Observation v1: version, shapes, field names and fingerprint.");
    m.def("action_spec", &actionSpecDict, "Action v2: action count and encoding.");
}
