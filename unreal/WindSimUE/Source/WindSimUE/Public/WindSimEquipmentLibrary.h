#pragma once

#include "CoreMinimal.h"

/**
 * Visual specification for a paraglider canopy + riser/line cascade loaded from the
 * equipment/paragliding/ library JSON files.
 *
 * Adding a new glider to the library only requires adding a JSON wing sheet and
 * registering it in equipment/paragliding/catalog.json — no C++ edits needed.
 */
struct WINDSIMUE_API FWindSimGliderVisualSpec
{
    FString Id = TEXT("generic-en-b-24");
    FString DisplayName = TEXT("Voile EN-B 24 — Lagon");
    FString Manufacturer = TEXT("Generic");
    FString Model = TEXT("EN-B");
    FString Size = TEXT("24");
    FString ColorScheme = TEXT("Lagon");
    FString WingClass = TEXT("EN-B");
    FString LiveryPattern = TEXT("banded_classic");
    FString EquipmentFilePath;

    // Geometry (metres / dimensionless ratios)
    int32 Cells = 55;
    float OpenCellsRatio = 0.84f;
    float ProjectedSpanM = 9.22f;
    float CenterChordM = 2.56f;
    float TipChordM = 0.68f;
    float MeanAnhedralDeg = 32.0f;
    float TipAnhedralDeg = 75.0f;
    float ChordAlignmentFraction = 0.70f; // chord fraction that stays on a straight line across the span
    float TipWashinDeg = 4.0f;
    float CanopyHeightM = 6.85f;
    float MaxThicknessRatio = 0.18f;
    float CamberRatio = 0.0208f;
    float CellBallooningM = 0.044f;
    float SharknoseIntakeStart = 0.025f;
    float SharknoseIntakeEnd = 0.075f;

    // Lines & risers
    float RiserLengthM = 0.50f;
    float MidCascadeFraction = 0.58f;
    float UpperCascadeFraction = 0.84f;
    FColor ARiserColor = FColor(224, 42, 74, 255);
    FColor BRiserColor = FColor(42, 44, 50, 255);
    FColor CRiserColor = FColor(36, 38, 44, 255);
    FColor MainALineColor = FColor(210, 62, 72, 255);
    FColor MainBCLineColor = FColor(168, 170, 165, 255);
    FColor UpperGalleryColor = FColor(218, 220, 214, 255);
    FColor BrakeLineColor = FColor(242, 198, 28, 255);
    FColor ToggleColor = FColor(228, 34, 104, 255);

    // Livery palette
    FColor UpperBaseColor = FColor(18, 132, 158, 255);
    FColor LowerBaseColor = FColor(42, 164, 184, 255);
    FColor AccentPrimaryColor = FColor(238, 120, 40, 255);
    FColor AccentSecondaryColor = FColor(245, 247, 250, 255);
    FColor LeadingEdgeColor = FColor(238, 120, 40, 255);
    FColor TipColor = FColor(12, 62, 104, 255);
    FColor IntakeInteriorColor = FColor(10, 36, 48, 255);
    float RibSeamDarken = 0.24f;
    float SubsurfaceStrength = 0.62f;
    float Roughness = 0.36f;

    static FWindSimGliderVisualSpec MakeEnB24Default();
    static FWindSimGliderVisualSpec MakeGenericEnBP0Default();
};

/**
 * Visual specification for a paragliding harness loaded from equipment/paragliding/harnesses/*.json.
 */
struct WINDSIMUE_API FWindSimHarnessSpec
{
    FString Id = TEXT("light-pod-xc");
    FString DisplayName = TEXT("Light Pod XC");
    FString Style = TEXT("pod"); // "pod" or "open"
    FString HarnessFilePath;

    float PodLengthM = 1.32f;
    float PodWidthM = 0.44f;
    float BackFairingLengthM = 0.54f;
    float SeatDepthBelowEyeM = 0.72f;
    float CockpitForwardM = 0.44f;
    float CockpitBelowEyeM = 0.44f;
    float CarabinerWidthM = 0.76f;

    FColor ShellPrimaryColor = FColor(28, 30, 36, 255);
    FColor ShellSecondaryColor = FColor(46, 50, 58, 255);
    FColor AccentStripeColor = FColor(242, 92, 38, 255);
    FColor AccentPipingColor = FColor(228, 28, 106, 255);
    FColor WebbingColor = FColor(38, 40, 46, 255);
    FColor ReserveHandleColor = FColor(232, 38, 28, 255);
    FColor CarbonColor = FColor(26, 28, 32, 255);
    FColor HardwareColor = FColor(196, 202, 212, 255);
    FColor InstrumentBezelColor = FColor(24, 26, 30, 255);
    FColor InstrumentScreenColor = FColor(24, 46, 58, 255);

    static FWindSimHarnessSpec MakeLightPodXcDefault();
    static FWindSimHarnessSpec MakeOpenProgressionDefault();
};

/**
 * Runtime loader for the extensible equipment/paragliding/ Glider & Harness Library.
 * Purely data-driven; reads catalog.json and individual glider/harness JSON definitions.
 */
class WINDSIMUE_API FWindSimEquipmentLibrary
{
public:
    bool LoadFromDisk();

    const TArray<FWindSimGliderVisualSpec>& GetGliders() const { return Gliders; }
    const TArray<FWindSimHarnessSpec>& GetHarnesses() const { return Harnesses; }

    int32 GetDefaultGliderIndex() const { return DefaultGliderIndex; }
    int32 GetDefaultHarnessIndex() const { return DefaultHarnessIndex; }

    const FWindSimGliderVisualSpec* FindGliderById(const FString& GliderId) const;
    const FWindSimHarnessSpec* FindHarnessById(const FString& HarnessId) const;

    static bool LoadGliderSpecFromFile(const FString& FilePath, FWindSimGliderVisualSpec& OutSpec);
    static bool LoadHarnessSpecFromFile(const FString& FilePath, FWindSimHarnessSpec& OutSpec);

private:
    TArray<FWindSimGliderVisualSpec> Gliders;
    TArray<FWindSimHarnessSpec> Harnesses;
    int32 DefaultGliderIndex = 0;
    int32 DefaultHarnessIndex = 0;
};
