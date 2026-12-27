#pragma once

#include "CoreMinimal.h"

struct FWindSimTelemetry;
class FWindSimSessionAdapter;

enum class EWindSimRotorDanger : uint8
{
    None,
    Ahead,  // The flight path enters a rotor within a few seconds
    Inside, // In the rolling air behind the relief
    Severe  // In a strong rotor, or in a rotor with a folded wing
};

/**
 * How dangerous the air behind the relief is for the pilot, from what the simulation already knows.
 * Display only: it never changes the flight. A real pilot has no such instrument.
 */
struct WINDSIMUE_API FWindSimRotorAlert
{
    static constexpr double InsideIntensity = 0.10;
    static constexpr double SevereIntensity = 0.40;

    EWindSimRotorDanger Danger = EWindSimRotorDanger::None;
    float Intensity = 0.0f; // [0, 1] here, or the strongest ahead
    float AheadS = 0.0f;    // Seconds to the rotor for Ahead
    float Glow = 0.0f;      // [0, 1] smoothed, for the red screen edge

    static FWindSimRotorAlert Compute(const FWindSimTelemetry& T, const FWindSimSessionAdapter& Session);
    static EWindSimRotorDanger Classify(double Here, double Ahead, double Collapse);
    FString GetText() const;
};
