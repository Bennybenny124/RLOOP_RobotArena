#pragma once
#include "CoreMinimal.h"
#include "CoreController.h"
#include "RloopModelCatalog.h"
#include <memory>

// Independent policy, model instance, buffers and repeat state per slot.
std::unique_ptr<rloop::Controller> CreateRloopOrtController(
    const FRloopModelRelease& Release, const rloop::ArenaConfig& Config, FString& Error);
