#pragma once

#include "CoreMinimal.h"
#include "WindSimSessionAdapter.h"

enum class EWindSimGuideStep : uint8
{
    Off,
    OutOfReach, // Relief or distance: no straight glide from this launch
    Inflate,
    Run,
    Settle,     // Just off the ground
    FlyToField,
    LoseHeight, // Turns beside the landing
    Final,      // Into the wind
    Flare,
    Stop,       // Feet on the ground
    Done,       // Landed at the field
    Elsewhere,  // Landed away from it
    Crashed
};

/** What a stretch of the way to fly is for. */
enum class EWindSimPathLeg : uint8
{
    ToField,
    Turns,
    Final,
    NextLeg,  // Of a route
    LaterLeg
};

struct FWindSimPathPoint
{
    FVector EnuM = FVector::ZeroVector;
    EWindSimPathLeg Leg = EWindSimPathLeg::ToField;
};

/**
 * Guided flight from the launch to its landing (P4-B3): one short order at a time, from the telemetry.
 * It only reads the flight. A training aid for the simulator, not advice for real flying.
 */
class WINDSIMUE_API FWindSimGuide
{
public:
    static constexpr double FieldRadiusM = 150.0;
    /** Of the circles that lose height. */
    static constexpr double TurnRadiusM = 70.0;

    /**
     * Chooses where to lose height: beside the field, downwind, over the lowest ground. Without a clear
     * glide to it the step is OutOfReach, which says from where the guided flight starts.
     */
    void Start(const FWindSimSiteOption& Site, const FWindSimPlace& Launch, const FWindSimSessionAdapter& Session);
    void Stop() { Step = EWindSimGuideStep::Off; }
    void Update(const FWindSimTelemetry& T);

    EWindSimGuideStep GetStep() const { return Step; }
    bool IsActive() const { return Step != EWindSimGuideStep::Off; }
    bool IsOver() const { return Step >= EWindSimGuideStep::Done || Step == EWindSimGuideStep::OutOfReach; }
    /** Turn to make, degrees, + to the right. 0 while the order is not to turn. */
    double GetTurnDeg() const { return TurnDeg; }
    double GetBrake() const { return Brake; } // [0, 1] that the order asks for
    /** The pilot should be running: always under the wing, and already to raise it in a light wind. */
    bool ShouldRun() const { return Step == EWindSimGuideStep::Run || (Step == EWindSimGuideStep::Inflate && bLightWind); }
    const FWindSimPlace& GetLanding() const { return Landing; }
    /** East and north of the centre of the circles that lose height. */
    FVector2D GetHoldM() const { return HoldM; }

    /** The order, with the keys of the desktop or the controllers. */
    FString GetText(bool bVr) const;
    /** The same for a route: the next beacon, how far it is and where to turn. Empty out of the air. */
    static FString GetRouteOrder(const FWindSimRoute& Route, const FWindSimRouteProgress& Progress, const FWindSimTelemetry& T);

    /**
     * The way the orders lead from here, for the 3D arrows (P4-A20): to the turning place, turns down to the
     * height of the final, then into the wind. With the glide in this wind, so an estimate like the orders.
     */
    TArray<FWindSimPathPoint> PlanPath(const FWindSimSessionAdapter& Session) const;
    /** Changes when the way must be drawn again: before the turns, in the turns, final. */
    int32 GetPathStage() const { return Step < EWindSimGuideStep::LoseHeight ? 0 : Step == EWindSimGuideStep::LoseHeight ? 1 : 2; }
    /** A straight leg every 25 m, at least OverGroundM over the ground except in its last OpenEndM. */
    static void AddLeg(TArray<FWindSimPathPoint>& Out, const FVector& From, const FVector& To, EWindSimPathLeg Leg,
                       const FWindSimSessionAdapter& Session, double OverGroundM, double OpenEndM = 0.0);

    static double HeadingDeg(const FWindSimTelemetry& T);

private:
    void SteerTo(const FWindSimTelemetry& T, double CourseDeg);

    EWindSimGuideStep Step = EWindSimGuideStep::Off;
    FWindSimPlace Landing;
    FString MainLaunch;
    FVector2D HoldM = FVector2D::ZeroVector;
    double TurnSide = 1.0;
    bool bTurnSideSet = false;
    double LiftoffS = -1.0;
    bool bLightWind = false;
    double TurnDeg = 0.0;
    double Brake = 0.0;
    double DistanceM = 0.0;
    double FinalHeightM = 0.0; // Height to leave the turns, for the distance and the wind now
    double HeightM = 0.0; // Above the landing

};
