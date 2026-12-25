#include "SpeedworldGameMode.h"
#include "SpeedworldVehiclePawn.h"

ASpeedworldGameMode::ASpeedworldGameMode()
{
    DefaultPawnClass = ASpeedworldVehiclePawn::StaticClass();
}
