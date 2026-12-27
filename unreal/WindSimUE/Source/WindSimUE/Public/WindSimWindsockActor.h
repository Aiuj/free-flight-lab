#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "WindSimWindsockActor.generated.h"

class FWindSimSessionAdapter;
class UProceduralMeshComponent;

/**
 * A windsock that follows the simulated wind at its mast. A swivel turns the hoop into the wind. The
 * cloth behind it is a chain with weight and drag: it hangs limp in calm air, fills and rises with the
 * wind, and lags and flutters in gusts. Strictly visual: reads the wind and never changes the simulation.
 */
UCLASS()
class WINDSIMUE_API AWindSimWindsockActor : public AActor
{
    GENERATED_BODY()

public:
    AWindSimWindsockActor();

    virtual void BeginPlay() override;

    /** Foot of the mast in site metres. The ground height comes from the session. */
    void Place(const FWindSimSessionAdapter& Session, double EastM, double NorthM);
    /** Follows simulation time, so it stands still while the flight is paused. */
    void UpdateFromSession(const FWindSimSessionAdapter& Session);

    /** Unit vector from the hoop to the free end, world ENU. */
    FVector GetSockDirectionEnu() const { return SockDirection; }

    static constexpr double MastM = 5.0;
    /** Wind that holds the sock level (m/s), about 15 knots as for airfield windsocks. */
    static constexpr double FullWindMs = 7.7;

private:
    static constexpr int32 Links = 12;

    void BuildMast(const FWindSimSessionAdapter& Session);
    void BuildSwivel();
    void ResetCloth();
    void StepCloth(double Dt);
    void DrawSock();
    FVector AlongEnu() const { return FVector(FMath::Cos(HoopYaw), FMath::Sin(HoopYaw), 0.0); }

    /** Mast, guy lines and pegs. Vertices are relative to the foot. */
    UPROPERTY(VisibleAnywhere, Category = "WindSim|Windsock")
    TObjectPtr<UProceduralMeshComponent> Mesh = nullptr;
    /** Sleeve, struts and hoop. Turns with the wind. */
    UPROPERTY(VisibleAnywhere, Category = "WindSim|Windsock")
    TObjectPtr<UProceduralMeshComponent> Swivel = nullptr;
    UPROPERTY(VisibleAnywhere, Category = "WindSim|Windsock")
    TObjectPtr<UProceduralMeshComponent> Sock = nullptr;

    FVector FootEnuM = FVector::ZeroVector;
    FVector Wind = FVector::ZeroVector;
    FVector SockDirection = FVector(0.0, 0.0, -1.0);
    // Cloth nodes in ENU metres from the top of the mast. The first one is the centre of the hoop.
    FVector Node[Links + 1];
    FVector NodeVelocity[Links + 1];
    double HoopYaw = 0.0; // Angle of the downwind side from east towards north
    double HoopYawRate = 0.0;
    double FlutterPhase = 0.0;
    double Fill = 0.0; // [0, 1] how far the wind opens the cloth
    double LastTimeS = -1.0;
    bool bPlaced = false;
    bool bSockCreated = false;
};
