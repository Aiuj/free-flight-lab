#pragma once

#include "CoreMinimal.h"

struct FWindSimGliderVisualSpec;

/**
 * Rest shape of a ram-air canopy: rib section, planform, arc and cell layout. Visual only.
 *
 * Section: NACA 24018 (thickness and camber scale with the wing sheet) with a sharknose dent on the lower skin.
 * Planform: elliptical chord aligned at a fixed chord fraction. Arc: ellipse set by its mean and tip anhedral.
 * This is the parametrisation of a wing model in glidersim (P. Heatwole, MIT licence), an estimate for
 * other wings. Sources are listed in docs/setup/flight-handling.md.
 */
struct WINDSIMUE_API FWindSimCanopyShape
{
    /** Each cell owns its columns, so the seam at a rib keeps a crease. */
    static constexpr int32 ColumnsPerCell = 5;
    static constexpr int32 ChordSamples = 19;

    // Rows of the lower skin with a role.
    static constexpr int32 IntakeFirstRow = 4;
    static constexpr int32 IntakeLastRow = 6;
    static constexpr int32 RowA = 7;       // 11 % chord (line plan of the glidersim model)
    static constexpr int32 RowStabilo = 10;
    static constexpr int32 RowB = 11;      // 34 % chord (estimate)
    static constexpr int32 RowC = 13;      // 59 % chord (Hook 3 line plan)
    static constexpr float ChordB = 0.34f;

    struct FColumn
    {
        float S = 0.0f;             // position along the arc, -1 left tip to 1 right tip
        float Crown = 0.0f;         // 0 on a rib, 1 in the middle of the cell
        float ChordCm = 0.0f;
        float LeadingEdgeXCm = 0.0f;
        float YCm = 0.0f;
        float DropCm = 0.0f;        // below the centre of the wing
        FVector Normal = FVector::UpVector; // out of the upper surface, in the plane of the arc
        float ThicknessScale = 1.0f;
        float WashinRad = 0.0f;
    };

    struct FSkinRow
    {
        float ChordFraction = 0.0f;
        FVector2D Point = FVector2D::ZeroVector;   // X forward from the leading edge (negative), Y up, in chords
        FVector2D Outward = FVector2D::ZeroVector; // unit normal of the skin
        float Balloon = 0.0f;                      // share of the cell ballooning at this row
    };

    int32 Cells = 0;
    TArray<FColumn> Columns;
    FSkinRow Rows[2][ChordSamples]; // 0 upper, 1 lower
    TArray<bool> OpenCells;
    float HalfFlatSpanCm = 0.0f;

    void Build(const FWindSimGliderVisualSpec& Spec);

    /** Position, drop and slope of the arc at S in [0, 1]. */
    void EvalArc(float AbsS, float& OutYCm, float& OutDropCm, float& OutSlopeRad) const;

    static bool IsOpenCell(const FWindSimGliderVisualSpec& Spec, int32 Cell, int32 NumCells);

    /** Height of a skin above the chord line at chord fraction T, in chords. */
    static float SkinHeight(const FWindSimGliderVisualSpec& Spec, float T, bool bUpper);

private:
    float ArcA = 0.0f;
    float ArcB = 0.0f;
    TArray<float> ArcLengthCm; // cumulative length at equal steps of the ellipse parameter
    float ArcParamMax = 0.0f;
};
