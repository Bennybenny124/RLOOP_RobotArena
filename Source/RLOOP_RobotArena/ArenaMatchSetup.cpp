#include "ArenaMatchSetup.h"
#include "RloopModelCatalog.h"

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
    if (!Error.IsEmpty()) return false;
    const ERloopRobotType Roles[] = {Player0Role, Player1Role};
    const ERloopComputerSource Sources[] = {Player0Computer, Player1Computer};
    const FString* Ids[] = {&Player0ModelId, &Player1ModelId};
    for (int32 Slot = 0; Slot < 2; ++Slot)
    {
        const bool bComputer = Slot == 0 ? Mode == ERloopMatchMode::CvC : Mode != ERloopMatchMode::PvP;
        if (!bComputer) continue;
        if (Sources[Slot] != ERloopComputerSource::Teacher && Sources[Slot] != ERloopComputerSource::AI)
        {
            Error = TEXT("Invalid computer source");
            return false;
        }
        if (Sources[Slot] == ERloopComputerSource::AI)
        {
            FRloopModelRelease Release;
            if (!RloopModelCatalog::Resolve(Roles[Slot], Roles[1 - Slot], *Ids[Slot], Release, Error))
            {
                Error = FString::Printf(TEXT("Player %d: %s"), Slot, *Error);
                return false;
            }
        }
    }
    return true;
}

bool FArenaMatchSetup::Resolve(const FArenaMapConfig& BaseMap, FArenaMapConfig& Out, FString& Error) const
{
    if (!Validate(Error)) return false;
    Out = BaseMap;
    Out.Player0.RobotType = Player0Role;
    Out.Player1.RobotType = Player1Role;
    Out.Player0.ControllerType = Mode == ERloopMatchMode::CvC
        ? (Player0Computer == ERloopComputerSource::AI ? ERloopControllerType::AI : TeacherFor(Player0Role))
        : ERloopControllerType::Keyboard;
    Out.Player1.ControllerType = Mode == ERloopMatchMode::PvP
        ? ERloopControllerType::Keyboard
        : (Player1Computer == ERloopComputerSource::AI ? ERloopControllerType::AI : TeacherFor(Player1Role));
    Out.Player0.ModelId = Out.Player0.ControllerType == ERloopControllerType::AI ? Player0ModelId : FString{};
    Out.Player1.ModelId = Out.Player1.ControllerType == ERloopControllerType::AI ? Player1ModelId : FString{};
    return true;
}
