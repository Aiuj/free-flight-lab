#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "WindSimSign.h"
#include "WindSimRouteActor.generated.h"

class FWindSimGuide;
class FWindSimSessionAdapter;
class UProceduralMeshComponent;
struct FWindSimRoute;
struct FWindSimTelemetry;

/** A place to reach, for the guided flight or a route. */
struct FWindSimTarget
{
    FString Label;
    FVector GroundEnuM = FVector::ZeroVector;
    double RadiusM = 0.0;
    bool bNext = true;   // The one to fly to now. The other one is only shown ahead of time
    bool bGate = false;  // To cross at any height: a hoop at the height of the pilot shows it

    bool operator==(const FWindSimTarget& O) const
    {
        return Label == O.Label && GroundEnuM.Equals(O.GroundEnuM, 0.5) && RadiusM == O.RadiusM && bNext == O.bNext && bGate == O.bGate;
    }
};

/**
 * Where to go: the next place and the one after it, each with a ring on the ground, a thin mast and a sign
 * with its name and distance (P4-B10). Magenta, which no part of the air uses. Strictly visual: never
 * changes the simulation or its replay hash.
 */
UCLASS()
class WINDSIMUE_API AWindSimRouteActor : public AActor
{
    GENERATED_BODY()

public:
    AWindSimRouteActor();

    /** The guided flight comes first, like its arrows. Empty when there is nothing to reach. */
    static TArray<FWindSimTarget> FindTargets(const FWindSimGuide& Guide, const FWindSimRoute* Route, int32 Next,
                                              const FWindSimSessionAdapter& Session);
    /** Turnpoint to fly to. Inside the start cylinder it is already the first beacon. */
    static int32 FirstTurnpoint(const FWindSimRoute& Route, int32 Next, const FWindSimTelemetry& T);

    /** Builds only what changed, then sizes and turns the signs for the eye. */
    void ShowTargets(const TArray<FWindSimTarget>& InTargets, const FWindSimSessionAdapter& Session, const FVector& EyeUeCm);
    const TArray<FWindSimTarget>& GetTargets() const { return Targets; }
    FString GetSignText(int32 Index) const { return Signs.IsValidIndex(Index) ? Signs[Index].GetText() : FString(); }

private:
    void Build(const FWindSimSessionAdapter& Session);

    UPROPERTY(VisibleAnywhere, Category = "WindSim|Route")
    TObjectPtr<UProceduralMeshComponent> Rings = nullptr;
    /** One metre wide and high, scaled for the eye. */
    UPROPERTY(Transient)
    TArray<TObjectPtr<UProceduralMeshComponent>> Masts;
    /** The edge of the place to cross, at the height of the pilot. */
    UPROPERTY(VisibleAnywhere, Category = "WindSim|Route")
    TObjectPtr<UProceduralMeshComponent> Hoop = nullptr;
    UPROPERTY(Transient)
    TArray<FWindSimSign> Signs;

    TArray<FWindSimTarget> Targets;
};
