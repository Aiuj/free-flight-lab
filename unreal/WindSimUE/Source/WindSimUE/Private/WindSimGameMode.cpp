#include "WindSimGameMode.h"

#include "Engine/World.h"
#include "GameFramework/SpectatorPawn.h"
#include "WindSimFlightPawn.h"
#include "WindSimHUD.h"
#include "WindSimPlayerController.h"
#include "WindSimSite.h"

AWindSimGameMode::AWindSimGameMode()
{
    DefaultPawnClass = AWindSimFlightPawn::StaticClass();
    PlayerControllerClass = AWindSimPlayerController::StaticClass();
    HUDClass = AWindSimHUD::StaticClass();
}

void AWindSimGameMode::InitGame(const FString& MapName, const FString& Options, FString& ErrorMessage)
{
    // Before any actor begins play, because scenarios and places come from the site.
    FWindSimSiteOption::SetActiveForMap(UWorld::RemovePIEPrefix(GetWorld()->GetMapName()));
    Super::InitGame(MapName, Options, ErrorMessage);
}

UClass* AWindSimGameMode::GetDefaultPawnClassForController_Implementation(AController* InController)
{
    if (const UWorld* World = GetWorld())
    {
        const FString MapName = World->GetMapName();
        if (MapName.Contains(TEXT("P0_SmokeTest")))
        {
            return ASpectatorPawn::StaticClass();
        }
    }
    return Super::GetDefaultPawnClassForController_Implementation(InController);
}
