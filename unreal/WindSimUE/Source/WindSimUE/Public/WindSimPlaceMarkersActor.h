#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "WindSimSign.h"
#include "WindSimPlaceMarkersActor.generated.h"

class FWindSimSessionAdapter;
class UProceduralMeshComponent;

/**
 * Shows where to take off and where to land, with the wind and the thermals. A launch has a blue ring
 * and arrows along its run, a landing has a green target. Above each stand a pole and a name with the
 * distance, which keep their size to the eye. Strictly visual: never changes the simulation.
 */
UCLASS()
class WINDSIMUE_API AWindSimPlaceMarkersActor : public AActor
{
    GENERATED_BODY()

public:
    AWindSimPlaceMarkersActor();

    /** Builds the markers of the active site once. The ground height comes from the session. */
    void Build(const FWindSimSessionAdapter& Session);
    /** Turns and sizes the poles and names for the eye, and measures from the pilot. Guided names a landing that the guided flight already shows. */
    void UpdateView(const FVector& EyeUeCm, double PilotEastM, double PilotNorthM, const FString& Guided = FString());

    int32 GetMarkerCount() const { return Markers.Num(); }
    FString GetLabelText(int32 Index) const;
    /** Index of the landing nearest to the pilot, after the launches. */
    int32 GetNearestLandingMarker() const { return NearestLanding; }

private:
    struct FMarker
    {
        FString Name;
        FVector EnuM = FVector::ZeroVector;
        bool bLanding = false;
    };

    /** Rings, targets and arrows laid on the ground. */
    UPROPERTY(VisibleAnywhere, Category = "WindSim|Places")
    TObjectPtr<UProceduralMeshComponent> Ground = nullptr;
    UPROPERTY(Transient)
    TArray<TObjectPtr<UProceduralMeshComponent>> Poles;
    UPROPERTY(Transient)
    TArray<FWindSimSign> Signs;

    TArray<FMarker> Markers;
    FString BuiltSite;
    int32 NearestLanding = INDEX_NONE;
};
