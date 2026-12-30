#include "WindSimGuide.h"

#include "WindSimLanguage.h"
#include "WindSimRouteActor.h"

namespace
{
    constexpr double HoldDistanceM = 170.0;
    // Glide counted on over the ground: about 9 in still air, less the wind and the turns (estimates).
    constexpr double PlannedGlide = 6.0;
    constexpr double AirspeedMs = 9.8;
    constexpr double SinkMs = 1.35;
    constexpr double IntoWindBelowM = 22.0;
    constexpr double ClearanceM = 30.0;
    constexpr double RaiseByWindMs = 3.5; // Less than this does not raise the wing without a run (estimate)

    double CourseDeg(const FVector2D& D) { return FMath::RadiansToDegrees(FMath::Atan2(D.X, D.Y)); }
    FVector2D Along(double Deg) { return FVector2D(FMath::Sin(FMath::DegreesToRadians(Deg)), FMath::Cos(FMath::DegreesToRadians(Deg))); }

    /** Height lost on a straight line over the ground in this wind. */
    double DropM(const FVector2D& Way, const FVector2D& WindTo)
    {
        return Way.Size() * SinkMs / FMath::Max(3.0, AirspeedMs + FVector2D::DotProduct(WindTo, Way.GetSafeNormal()));
    }

    FString TurnText(double Deg)
    {
        const double A = FMath::Abs(Deg);
        if (A < 12.0) return FString(WsTr(TEXT("tout droit"), TEXT("straight on")));
        const FString Side = WS_PRINTF(TEXT("%s a %s"), TEXT("%s %s"), A < 45.0 ? WsTr(TEXT("un peu"), TEXT("slightly")) : WsTr(TEXT("tournez"), TEXT("turn")), Deg > 0.0 ? WsTr(TEXT("DROITE"), TEXT("RIGHT")) : WsTr(TEXT("GAUCHE"), TEXT("LEFT")));
        // The side reads at a glance
        const TCHAR* Mark = Deg > 0.0 ? (A < 45.0 ? TEXT(" >") : TEXT(" >>")) : (A < 45.0 ? TEXT("< ") : TEXT("<< "));
        return Deg > 0.0 ? Side + Mark : Mark + Side;
    }

    /** Over the ground all the way in a straight line, counting on a modest glide. */
    bool HasClearGlide(const FWindSimSessionAdapter& Session, const FWindSimPlace& Launch, const FVector2D& To)
    {
        const FVector2D From(Launch.EastM, Launch.NorthM);
        const double Length = FVector2D::Distance(From, To);
        for (double D = 200.0; D < Length; D += 50.0)
        {
            const FVector2D Q = FMath::Lerp(From, To, D / Length);
            double Ground = 0.0;
            if (!Session.QueryTerrainElevationM(Q.X, Q.Y, Ground) || Launch.UpM - D / PlannedGlide < Ground + ClearanceM) return false;
        }
        return true;
    }
}

double FWindSimGuide::HeadingDeg(const FWindSimTelemetry& T)
{
    // Unreal X is east and Y is south.
    const FVector Forward = T.AttitudeUe.GetForwardVector();
    return CourseDeg(FVector2D(Forward.X, -Forward.Y));
}

void FWindSimGuide::Start(const FWindSimSiteOption& Site, const FWindSimPlace& Launch, const FWindSimSessionAdapter& Session)
{
    *this = FWindSimGuide();
    if (Site.Landings.IsEmpty()) return;
    // The main launch goes to the main landing, the others to the nearest one.
    const bool bMain = !Site.Launches.IsEmpty() && Site.Launches[0].Name == Launch.Name;
    const int32 Nearest = Site.FindNearestLanding(Launch.EastM, Launch.NorthM);
    Landing = Site.Landings[!bMain && Site.Landings.IsValidIndex(Nearest) ? Nearest : 0];
    const FVector2D Field(Landing.EastM, Landing.NorthM);
    double Best = TNumericLimits<double>::Max();
    for (const double Side : {0.0, 30.0, -30.0, 60.0, -60.0, 90.0, -90.0, 120.0, -120.0, 150.0, -150.0, 180.0})
    {
        const FVector2D P = Field + Along(Launch.WindFromDeg + 180.0 + Side) * HoldDistanceM;
        double Highest = Landing.UpM;
        for (int32 I = 0; I < 8; ++I)
        {
            const FVector2D Q = P + Along(45.0 * I) * 1.5 * TurnRadiusM;
            double Ground = 0.0;
            if (Session.QueryTerrainElevationM(Q.X, Q.Y, Ground)) Highest = FMath::Max(Highest, Ground);
        }
        const double Cost = (Highest - Landing.UpM) + 0.1 * FMath::Abs(Side);
        if (Cost < Best && HasClearGlide(Session, Launch, P))
        {
            Best = Cost;
            HoldM = P;
        }
    }
    if (!Site.Launches.IsEmpty()) MainLaunch = Site.Launches[0].Name;
    Step = Best < TNumericLimits<double>::Max() ? EWindSimGuideStep::Inflate : EWindSimGuideStep::OutOfReach;
}

void FWindSimGuide::SteerTo(const FWindSimTelemetry& T, double Course)
{
    TurnDeg = FMath::FindDeltaAngleDegrees(HeadingDeg(T), Course);
}

void FWindSimGuide::Update(const FWindSimTelemetry& T)
{
    if (Step == EWindSimGuideStep::Off || Step == EWindSimGuideStep::OutOfReach || !T.bValid || T.SportMode != EWindSimSportMode::Paragliding) return;
    TurnDeg = Brake = 0.0;
    const FVector2D P(T.EastM, T.NorthM);
    const FVector2D Field(Landing.EastM, Landing.NorthM);
    DistanceM = FVector2D::Distance(P, Field);
    HeightM = T.UpM - Landing.UpM;
    switch (T.FlightPhase)
    {
        case EWindSimFlightPhase::PreLaunch:
        case EWindSimFlightPhase::Inflating:
            Step = EWindSimGuideStep::Inflate;
            bLightWind = FMath::Square(T.AmbientWindEastMs) + FMath::Square(T.AmbientWindNorthMs) < FMath::Square(RaiseByWindMs);
            LiftoffS = -1.0;
            return;
        case EWindSimFlightPhase::GroundHandling:
        case EWindSimFlightPhase::LaunchRun:
            Step = EWindSimGuideStep::Run;
            LiftoffS = -1.0; // The feet can touch again after the first metres
            return;
        case EWindSimFlightPhase::LandingRun:
            Step = EWindSimGuideStep::Stop;
            Brake = 1.0;
            return;
        case EWindSimFlightPhase::Crashed:
            Step = EWindSimGuideStep::Crashed;
            return;
        case EWindSimFlightPhase::Landed:
            Step = DistanceM <= FieldRadiusM ? EWindSimGuideStep::Done : EWindSimGuideStep::Elsewhere;
            return;
        default:
            break;
    }
    if (LiftoffS < 0.0) LiftoffS = T.SimTimeS;
    if (T.SimTimeS - LiftoffS < 6.0)
    {
        Step = EWindSimGuideStep::Settle;
        return;
    }
    const double WindMs = FMath::Sqrt(FMath::Square(T.AmbientWindEastMs) + FMath::Square(T.AmbientWindNorthMs));
    if (T.AltitudeAglM < 6.0 && T.SimTimeS - LiftoffS > 20.0)
    {
        // Slow down first, then everything just above the ground.
        Step = EWindSimGuideStep::Flare;
        Brake = T.AltitudeAglM > 1.4 ? 0.15 : 1.0;
        return;
    }
    // Aim before the field, for the last metres into the wind. A headwind on the way takes more height.
    const FVector2D WindTo(T.AmbientWindEastMs, T.AmbientWindNorthMs);
    const FVector2D Aim = Field + (WindMs > 0.8 ? WindTo / WindMs * 60.0 : FVector2D::ZeroVector);
    const FVector2D ToAim = Aim - P;
    const double Along = FVector2D::DotProduct(WindTo, ToAim.GetSafeNormal());
    FinalHeightM = IntoWindBelowM + ToAim.Size() * SinkMs / FMath::Max(3.0, AirspeedMs + Along);
    if (Step == EWindSimGuideStep::Final || ((HeightM < FinalHeightM || T.AltitudeAglM < 20.0) && DistanceM < 500.0))
    {
        // To the field, then into the wind for the last metres.
        Step = EWindSimGuideStep::Final;
        const double IntoWind = CourseDeg(-WindTo);
        const bool bLow = HeightM < IntoWindBelowM || ToAim.Size() < 25.0;
        SteerTo(T, bLow && WindMs > 0.8 ? IntoWind : CourseDeg(ToAim));
        if (bLow) TurnDeg = FMath::Clamp(TurnDeg, -45.0, 45.0); // No steep turn near the ground
        return;
    }
    const FVector2D ToHold = HoldM - P;
    if (Step != EWindSimGuideStep::LoseHeight && ToHold.Size() > 1.8 * TurnRadiusM)
    {
        Step = EWindSimGuideStep::FlyToField;
        SteerTo(T, CourseDeg(ToHold));
        return;
    }
    // Circles around the hold point, always on the same side.
    Step = EWindSimGuideStep::LoseHeight;
    if (!bTurnSideSet)
    {
        bTurnSideSet = true;
        TurnSide = FMath::FindDeltaAngleDegrees(HeadingDeg(T), CourseDeg(ToHold)) >= 0.0 ? 1.0 : -1.0;
    }
    const double Off = FMath::Clamp((ToHold.Size() - TurnRadiusM) / TurnRadiusM, -1.0, 1.0);
    SteerTo(T, CourseDeg(ToHold) - TurnSide * (90.0 - 60.0 * Off));
}

void FWindSimGuide::AddLeg(TArray<FWindSimPathPoint>& Out, const FVector& From, const FVector& To, EWindSimPathLeg Leg,
                           const FWindSimSessionAdapter& Session, double OverGroundM, double OpenEndM)
{
    const double Length = FVector::Dist2D(From, To);
    const int32 Steps = FMath::Clamp(FMath::CeilToInt32(Length / 25.0), 1, 4000);
    for (int32 I = Out.IsEmpty() ? 0 : 1; I <= Steps; ++I)
    {
        const double Part = static_cast<double>(I) / Steps;
        FVector P = FMath::Lerp(From, To, Part);
        double Ground = 0.0;
        // Rises gently from the start, which can be a launch, and comes down again in the open end.
        double Over = FMath::Min(OverGroundM, 2.0 + 0.25 * Part * Length);
        if (OpenEndM > 0.0) Over = FMath::Min(Over, 2.0 + OverGroundM * (1.0 - Part) * Length / OpenEndM);
        if (Session.QueryTerrainElevationM(P.X, P.Y, Ground)) P.Z = FMath::Max(P.Z, Ground + Over);
        Out.Add({P, Leg});
    }
}

TArray<FWindSimPathPoint> FWindSimGuide::PlanPath(const FWindSimSessionAdapter& Session) const
{
    TArray<FWindSimPathPoint> Out;
    const FWindSimTelemetry& T = Session.GetTelemetry();
    if (!IsActive() || IsOver() || !T.bValid) return Out;
    FVector2D P(T.EastM, T.NorthM);
    double Up = T.UpM;
    const FVector2D Field(Landing.EastM, Landing.NorthM);
    const FVector2D WindTo(T.AmbientWindEastMs, T.AmbientWindNorthMs);
    const double WindMs = WindTo.Size();
    const FVector2D Aim = Field + (WindMs > 0.8 ? WindTo / WindMs * 60.0 : FVector2D::ZeroVector); // As in Update
    const auto FinalUp = [&](const FVector2D& From) { return Landing.UpM + IntoWindBelowM + DropM(Aim - From, WindTo); };
    const auto Fly = [&](const FVector2D& To, double ToUp, EWindSimPathLeg Leg, double Clearance)
    {
        AddLeg(Out, FVector(P, Up), FVector(To, ToUp), Leg, Session, Clearance);
        P = To;
        Up = ToUp;
    };

    if (GetPathStage() < 2)
    {
        const double Side = bTurnSideSet ? TurnSide : 1.0;
        const FVector2D FromHold = P - HoldM;
        const double Distance = FromHold.Size();
        double Angle = Distance > 1.0 ? CourseDeg(FromHold) : 0.0;
        // Onto the circle along its tangent, on the side that turns the right way.
        if (Distance > TurnRadiusM) Angle += Side * FMath::RadiansToDegrees(FMath::Acos(TurnRadiusM / Distance));
        const FVector2D On = HoldM + Along(Angle) * TurnRadiusM;
        Fly(On, Up - DropM(On - P, WindTo), EWindSimPathLeg::ToField, 15.0);
        constexpr double StepDeg = 15.0;
        const double StepDropM = UE_DOUBLE_TWO_PI * TurnRadiusM * StepDeg / 360.0 * SinkMs / AirspeedMs;
        for (int32 I = 0; I < 1200 && Up > FinalUp(P); ++I)
        {
            Angle += Side * StepDeg;
            Fly(HoldM + Along(Angle) * TurnRadiusM, Up - StepDropM, EWindSimPathLeg::Turns, 5.0);
        }
    }
    const FVector2D ToAim = Aim - P;
    const FVector2D Last = WindMs > 0.8 ? -WindTo / WindMs : ToAim.IsNearlyZero(1.0) ? Along(HeadingDeg(T)) : ToAim.GetSafeNormal();
    Fly(Aim, FMath::Max(Up - DropM(ToAim, WindTo), Landing.UpM + 2.0), EWindSimPathLeg::Final, 2.0);
    // Down to the ground, into the wind.
    const double RunM = FMath::Max(20.0, (Up - Landing.UpM) / SinkMs * FMath::Max(3.0, AirspeedMs - WindMs));
    Fly(Aim + Last * RunM, Landing.UpM + 1.0, EWindSimPathLeg::Final, 1.0);
    return Out;
}

FString FWindSimGuide::GetRouteOrder(const FWindSimRoute& Route, const FWindSimRouteProgress& Progress, const FWindSimTelemetry& T)
{
    if (!T.bValid || T.FlightPhase != EWindSimFlightPhase::Airborne || Progress.bFinished || !Route.Turnpoints.IsValidIndex(Progress.Next)) return FString();
    const int32 K = AWindSimRouteActor::FirstTurnpoint(Route, Progress.Next, T);
    const FWindSimTurnpoint& P = Route.Turnpoints[K];
    const FVector2D To(P.CenterEnuM.X - T.EastM, P.CenterEnuM.Y - T.NorthM);
    const double EdgeM = FMath::Max(0.0, To.Size() - P.RadiusM);
    // Too low for a usual glide in this wind: the arrows show the way, not the climb it needs.
    const FVector2D WindTo(T.AmbientWindEastMs, T.AmbientWindNorthMs);
    const bool bLow = EdgeM > 100.0 && T.UpM - DropM(To.GetSafeNormal() * EdgeM, WindTo) < P.CenterEnuM.Z + ClearanceM;
    return WS_PRINTF(TEXT("%d/%d %s, %s : %s%s"), TEXT("%d/%d %s, %s: %s%s"), K + 1, Route.Turnpoints.Num(), *WsName(P.Name), *FWindSimSign::Distance(EdgeM),
                     *TurnText(FMath::FindDeltaAngleDegrees(HeadingDeg(T), CourseDeg(To))),
                     bLow ? WsTr(TEXT(" - trop bas, montez"), TEXT(" - too low, climb")) : TEXT(""));
}

FString FWindSimGuide::GetText(bool bVr) const
{
    const auto Turn = [this]() { return TurnText(TurnDeg); };
    switch (Step)
    {
        case EWindSimGuideStep::OutOfReach:
            return WS_PRINTF(TEXT("Pas de vol guide d'ici : partez de %s"), TEXT("No guided flight from here: start from %s"), *MainLaunch);
        case EWindSimGuideStep::Inflate:
            if (bLightWind) return bVr ? WsTr(TEXT("1. Tenez les 2 Grips, stick en avant : courez, la voile monte"), TEXT("1. Hold both Grips, stick forward: run, the wing rises")) : WsTr(TEXT("1. Tenez [I] et [Espace] : courez, la voile monte"), TEXT("1. Hold [I] and [Space]: run, the wing rises"));
            return bVr ? WsTr(TEXT("1. Tenez les 2 Grips : la voile monte"), TEXT("1. Hold both Grips: the wing rises")) : WsTr(TEXT("1. Tenez [I] : la voile monte au-dessus de vous"), TEXT("1. Hold [I]: the wing rises above you"));
        case EWindSimGuideStep::Run:
            return bVr ? WsTr(TEXT("2. Stick en avant : courez vers la pente"), TEXT("2. Stick forward: run down the slope")) : WsTr(TEXT("2. Gardez [I] et tenez [Espace] : courez vers la pente"), TEXT("2. Keep [I] and hold [Space]: run down the slope"));
        case EWindSimGuideStep::Settle:
            return WsTr(TEXT("3. Vous volez ! Mains hautes, laissez avancer"), TEXT("3. You are flying! Hands up, let it glide"));
        case EWindSimGuideStep::FlyToField:
            return WS_PRINTF(TEXT("4. Vers %s, %.0f m : %s%s"), TEXT("4. To %s, %.0f m: %s%s"), *Landing.Name, FMath::GridSnap(DistanceM, 10.0), *Turn(),
                                   bVr ? TEXT("") : WsTr(TEXT("  ([Q]/[E] ou fleches)"), TEXT("  ([Q]/[E] or arrows)")));
        case EWindSimGuideStep::LoseHeight:
            return WS_PRINTF(TEXT("5. Perdez %.0f m en tournant : %s"), TEXT("5. Lose %.0f m in turns: %s"), FMath::Max(10.0, FMath::GridSnap(HeightM - FinalHeightM, 10.0)), *Turn());
        case EWindSimGuideStep::Final:
            return WS_PRINTF(TEXT("6. Finale, %.0f m de haut : %s"), TEXT("6. Final, %.0f m high: %s"), FMath::Max(0.0, HeightM), *Turn());
        case EWindSimGuideStep::Flare:
            return Brake < 0.9 ? FString(WsTr(TEXT("7. Freinez a peine, preparez l'arrondi"), TEXT("7. Brake lightly, get ready to flare")))
                : bVr ? FString(WsTr(TEXT("7. FREINS A FOND, des deux mains"), TEXT("7. FULL BRAKES, both hands"))) : FString(WsTr(TEXT("7. FREINS A FOND : [Q] + [E]"), TEXT("7. FULL BRAKES: [Q] + [E]")));
        case EWindSimGuideStep::Stop:
            return WsTr(TEXT("8. Courez, freins a fond"), TEXT("8. Run, full brakes"));
        case EWindSimGuideStep::Done:
            return WS_PRINTF(TEXT("Bravo, pose a %s ! Vol guide termine"), TEXT("Well done, landed at %s! Guided flight complete"), *Landing.Name);
        case EWindSimGuideStep::Elsewhere:
            return WS_PRINTF(TEXT("Pose a %.0f m de %s. Menu : redecoller"), TEXT("Landed %.0f m from %s. Menu: take off again"), DistanceM, *Landing.Name);
        case EWindSimGuideStep::Crashed:
            return WsTr(TEXT("Trop vite au sol. Menu : redecoller"), TEXT("Too fast at the ground. Menu: take off again"));
        default:
            return FString();
    }
}
