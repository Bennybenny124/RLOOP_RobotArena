#pragma once
#include "CoreMinimal.h"
#include "CoreController.h"
#include "RloopModelCatalog.h"
#include <memory>

// Independent native ORT session, buffers and repeat state per slot; no UAsset.
std::unique_ptr<rloop::Controller> CreateRloopOrtController(
    const FRloopModelRelease& Release, const rloop::ArenaConfig& Config, FString& Error);
