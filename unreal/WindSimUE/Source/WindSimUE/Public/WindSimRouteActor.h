#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "WindSimSessionAdapter.h"
#include "WindSimRouteActor.generated.h"

class UProceduralMeshComponent;

/**
 * Turnpoint cylinders of the selected route: rings and uprights, the next one brighter and wider.
 * Strictly visual: never changes the simulation or its replay hash.
 */
UCLASS()
class WINDSIMUE_API AWindSimRouteActor : public AActor
{
    GENERATED_BODY()

public:
    AWindSimRouteActor();

    virtual void BeginPlay() override;

    /** Rebuilds only when the route or its next turnpoint changes. Null removes the cylinders. */
    void ShowRoute(const FWindSimRoute* Route, int32 Next);
    int32 GetCylinderCount() const { return CylinderCount; }

private:
    UPROPERTY(VisibleAnywhere, Category = "WindSim|Route")
    TObjectPtr<UProceduralMeshComponent> Mesh = nullptr;

    FString ShownId;
    int32 ShownNext = INDEX_NONE;
    int32 CylinderCount = 0;
};
