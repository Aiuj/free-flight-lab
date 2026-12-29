#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "WindSimGuide.h"
#include "WindSimSessionAdapter.h"
#include "WindSimGuidePathActor.generated.h"

class UProceduralMeshComponent;

/**
 * The way to fly, as a line of arrows in the air: the guided flight, or the legs of the selected route.
 * Shown whenever one of them is on, with the air or without it (P4-B10). It stays in place while the pilot follows it, and is drawn again from the
 * pilot when they leave it. Strictly visual: never changes the simulation or its replay hash.
 */
UCLASS()
class WINDSIMUE_API AWindSimGuidePathActor : public AActor
{
    GENERATED_BODY()

public:
    /** Farther from the drawn way than this, it is drawn again from the pilot. */
    static constexpr double OffPathM = 80.0;

    AWindSimGuidePathActor();

    virtual void BeginPlay() override;

    /** The guided flight comes first, since its orders are on the screen. Without either there is no path. */
    void ShowPath(const FWindSimGuide& Guide, const FWindSimRoute* Route, int32 Next, const FWindSimSessionAdapter& Session);
    void Clear();
    int32 GetArrowCount() const { return ArrowCount; }
    const TArray<FWindSimPathPoint>& GetPath() const { return Path; }

    /** Legs of a route from the pilot through the turnpoints left, above the ground all the way. */
    static TArray<FWindSimPathPoint> PlanRoute(const FWindSimRoute& Route, int32 Next, const FWindSimSessionAdapter& Session);

private:
    void Rebuild(const FWindSimTelemetry& T);

    UPROPERTY(VisibleAnywhere, Category = "WindSim|Guide")
    TObjectPtr<UProceduralMeshComponent> Mesh = nullptr;

    TArray<FWindSimPathPoint> Path;
    FString ShownKey;
    double PlannedS = 0.0;
    double DrawnS = 0.0;
    int32 DrawnVertices = 0;
    int32 ArrowCount = 0;
};
