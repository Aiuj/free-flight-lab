#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"
#include "WindSimGameMode.generated.h"

UCLASS()
class WINDSIMUE_API AWindSimGameMode : public AGameModeBase
{
    GENERATED_BODY()

public:
    AWindSimGameMode();
    virtual void InitGame(const FString& MapName, const FString& Options, FString& ErrorMessage) override;

    virtual UClass* GetDefaultPawnClassForController_Implementation(AController* InController) override;
};
