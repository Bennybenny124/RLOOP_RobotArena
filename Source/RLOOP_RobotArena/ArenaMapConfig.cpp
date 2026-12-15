#include "ArenaMapConfig.h"
#include <utility>

FArenaMapConfig::FArenaMapConfig()
{
    const rloop::MapConfig Defaults;
    WidthCm = Defaults.width;
    HeightCm = Defaults.height;
    RandomBoxCount = Defaults.randomBoxCount;
    Player0.RobotType = static_cast<ERloopRobotType>(Defaults.robots[0].type);
    Player0.Position = FVector2D(Defaults.robots[0].spawn.x, Defaults.robots[0].spawn.y);
    Player1.RobotType = static_cast<ERloopRobotType>(Defaults.robots[1].type);
    Player1.Position = FVector2D(Defaults.robots[1].spawn.x, Defaults.robots[1].spawn.y);

    // Controller selection belongs to UE; the Core stores robot roles only.
    Player0.ControllerType = ERloopControllerType::RangedTeacher;
    Player1.ControllerType = ERloopControllerType::ScoutTeacher;

    // Use the same default layout as headless C++ and Python.
    Obstacles.Reserve(static_cast<int32>(Defaults.obstacles.size()));
    for (const auto& Obstacle : Defaults.obstacles)
    {
        FArenaMapObstacle Entry;
        Entry.Id = static_cast<int32>(Obstacle.id);
        Entry.bMovable = Obstacle.type == rloop::ObstacleType::Movable;
        Entry.Center = FVector2D(Obstacle.center.x, Obstacle.center.y);
        Entry.HalfExtent = FVector2D(Obstacle.halfExtent.x, Obstacle.halfExtent.y);
        Obstacles.Add(Entry);
    }
}

bool FArenaMapConfig::ToCore(rloop::MapConfig& Out, FString& Error) const
{
    rloop::MapConfig Converted;
    Converted.width = WidthCm;
    Converted.height = HeightCm;
    const FArenaRobotSpawn* Spawns[] = {&Player0, &Player1};
    for (std::size_t Index=0; Index<2; ++Index)
    {
        const auto Controller = Spawns[Index]->ControllerType;
        if (Controller != ERloopControllerType::Keyboard && Controller != ERloopControllerType::TankTeacher &&
            Controller != ERloopControllerType::ScoutTeacher &&
            Controller != ERloopControllerType::RangedTeacher && Controller != ERloopControllerType::AI)
        {
            Error = TEXT("Invalid controller selection");
            return false;
        }
        const auto Role = Controller == ERloopControllerType::TankTeacher
            ? rloop::RobotType::Tank : Controller == ERloopControllerType::ScoutTeacher
            ? rloop::RobotType::Scout : Controller == ERloopControllerType::RangedTeacher
            ? rloop::RobotType::Ranged : static_cast<rloop::RobotType>(Spawns[Index]->RobotType);
        Converted.robots[Index] = {{Spawns[Index]->Position.X, Spawns[Index]->Position.Y}, Role};
    }
    if (RandomBoxCount < 0 || RandomBoxCount > 256 || Obstacles.Num() > 256 - RandomBoxCount)
    {
        Error = TEXT("RandomBoxCount must be non-negative; at most 256 total obstacles are supported");
        return false;
    }
    // The editor array replaces the Core defaults, including an empty array.
    Converted.randomBoxCount = RandomBoxCount;
    Converted.obstacles.clear();
    Converted.obstacles.reserve(Obstacles.Num());
    for (const FArenaMapObstacle& Obstacle : Obstacles)
    {
        if (Obstacle.Id < 0)
        {
            Error = TEXT("Obstacle IDs must be non-negative");
            return false;
        }
        Converted.obstacles.push_back({
            static_cast<std::uint32_t>(Obstacle.Id),
            Obstacle.bMovable ? rloop::ObstacleType::Movable : rloop::ObstacleType::Fixed,
            {Obstacle.Center.X, Obstacle.Center.Y},
            {Obstacle.HalfExtent.X, Obstacle.HalfExtent.Y}
        });
    }
    // Core validates geometry, IDs, role selections and spawn intersections.
    Out = std::move(Converted);
    return true;
}
