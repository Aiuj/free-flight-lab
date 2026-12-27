#include "WindSimRotorAlert.h"

#include "WindSimLanguage.h"

#include "WindSimSessionAdapter.h"

EWindSimRotorDanger FWindSimRotorAlert::Classify(double Here, double Ahead, double Collapse)
{
    if (Here >= InsideIntensity)
    {
        return Here >= SevereIntensity || Collapse >= 0.15 ? EWindSimRotorDanger::Severe : EWindSimRotorDanger::Inside;
    }
    return Ahead >= InsideIntensity ? EWindSimRotorDanger::Ahead : EWindSimRotorDanger::None;
}

FWindSimRotorAlert FWindSimRotorAlert::Compute(const FWindSimTelemetry& T, const FWindSimSessionAdapter& Session)
{
    FWindSimRotorAlert Out;
    if (!T.bValid || T.FlightPhase != EWindSimFlightPhase::Airborne || T.SportMode != EWindSimSportMode::Paragliding)
    {
        return Out;
    }
    const double Here = T.TurbulenceZone == EWindSimTurbulenceZone::TerrainRotor ? T.TurbulenceIntensity : 0.0;
    double Strongest = 0.0;
    if (Here < InsideIntensity)
    {
        const FVector Heading = T.AttitudeUe.GetForwardVector();
        // Over the ground: the way through the air plus the wind.
        const FVector2D Air = FVector2D(Heading.X, -Heading.Y).GetSafeNormal() * T.AirspeedMs;
        const FVector2D Track = Air + FVector2D(T.AmbientWindEastMs, T.AmbientWindNorthMs);
        for (const double S : {2.0, 4.0, 6.0, 8.0, 10.0})
        {
            const double E = T.EastM + Track.X * S, N = T.NorthM + Track.Y * S, Up = T.AltitudeMslM + FMath::Min(T.VarioMs, 0.0) * S;
            FWindSimLeeRotor R;
            if (Session.QueryLeeRotor(E, N, R) && R.Intensity >= InsideIntensity && Up < R.TopM)
            {
                if (Strongest == 0.0) Out.AheadS = static_cast<float>(S);
                Strongest = FMath::Max(Strongest, R.Intensity);
            }
        }
    }
    Out.Intensity = static_cast<float>(FMath::Max(Here, Strongest));
    Out.Danger = Classify(Here, Strongest, FMath::Max(T.CollapseLeft, T.CollapseRight));
    return Out;
}

FString FWindSimRotorAlert::GetText() const
{
    const int32 Percent = FMath::RoundToInt32(Intensity * 100.0f);
    switch (Danger)
    {
        case EWindSimRotorDanger::Ahead:
            return WS_PRINTF(TEXT("ROULEAUX DEVANT dans %.0f s (%d%%) - ecartez-vous du cote sous le vent"), TEXT("ROTORS AHEAD in %.0f s (%d%%) - turn away from the lee side"), AheadS, Percent);
        case EWindSimRotorDanger::Inside:
            return WS_PRINTF(TEXT("ROULEAUX SOUS LE VENT DU RELIEF (%d%%) - pilotez activement et sortez de la zone"), TEXT("LEE ROTORS BEHIND THE RELIEF (%d%%) - fly actively and leave the area"), Percent);
        case EWindSimRotorDanger::Severe:
            return WS_PRINTF(TEXT("DANGER : ROULEAUX FORTS (%d%%) - fermetures et fortes descentes"), TEXT("DANGER: STRONG ROTORS (%d%%) - collapses and heavy sink"), Percent);
        case EWindSimRotorDanger::None:
        default:
            return FString();
    }
}
