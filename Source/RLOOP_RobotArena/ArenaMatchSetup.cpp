#include "ArenaMatchSetup.h"

namespace
{
bool IsRoleValid(ERloopRobotType Role)
{
    return Role == ERloopRobotType::Tank || Role == ERloopRobotType::Scout ||
        Role == ERloopRobotType::Ranged;
}

ERloopControllerType TeacherFor(ERloopRobotType Role)
{
    switch (Role)
    {
        case ERloopRobotType::Tank: return ERloopControllerType::TankTeacher;
        case ERloopRobotType::Scout: return ERloopControllerType::ScoutTeacher;
        case ERloopRobotType::Ranged: return ERloopControllerType::RangedTeacher;
    }
    checkNoEntry();
    return ERloopControllerType::Keyboard;
}
}

bool FArenaMatchSetup::Validate(FString& Error) const
{
    Error.Reset();
    if (Mode != ERloopMatchMode::PvP && Mode != ERloopMatchMode::PvC && Mode != ERloopMatchMode::CvC)
        Error = TEXT("Invalid match mode");
    else if (!IsRoleValid(Player0Role) || !IsRoleValid(Player1Role))
        Error = TEXT("Invalid robot role");
    else if (Player0Role == Player1Role)
        Error = TEXT("Select two different robot roles");
    return Error.IsEmpty();
}

bool FArenaMatchSetup::Resolve(const FArenaMapConfig& BaseMap, FArenaMapConfig& Out, FString& Error) const
{
    if (!Validate(Error)) return false;
    Out = BaseMap;
    Out.Player0.RobotType = Player0Role;
    Out.Player1.RobotType = Player1Role;
    Out.Player0.ControllerType = Mode == ERloopMatchMode::CvC
        ? TeacherFor(Player0Role) : ERloopControllerType::Keyboard;
    Out.Player1.ControllerType = Mode == ERloopMatchMode::PvP
        ? ERloopControllerType::Keyboard : TeacherFor(Player1Role);
    return true;
}
