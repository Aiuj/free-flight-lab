#include "WindSimCanopyShape.h"

#include "WindSimEquipmentLibrary.h"

#include "Algo/BinarySearch.h"

namespace
{
    constexpr int32 ArcSteps = 256;

    // NACA 240 mean line (design lift coefficient 0.3), scaled so that its peak is 1.
    float UnitCamber(float T)
    {
        constexpr float R = 0.29f;
        constexpr float K = 6.643f / 6.0f;
        constexpr float Peak = 0.0208f;
        const float Z = (T < R) ? K * (T * T * T - 3.0f * R * T * T + R * R * (3.0f - R) * T)
                                : K * R * R * R * (1.0f - T);
        return Z / Peak;
    }

    // NACA four and five digit thickness with a closed trailing edge, half thickness for a unit ratio.
    float UnitHalfThickness(float T)
    {
        return 5.0f * (0.2969f * FMath::Sqrt(T) - 0.1260f * T - 0.3516f * T * T + 0.2843f * T * T * T -
                       0.1036f * T * T * T * T);
    }
}

float FWindSimCanopyShape::SkinHeight(const FWindSimGliderVisualSpec& Spec, float T, bool bUpper)
{
    T = FMath::Clamp(T, 0.0f, 1.0f);
    const float Mean = Spec.CamberRatio * UnitCamber(T);
    const float Half = Spec.MaxThicknessRatio * UnitHalfThickness(T);
    if (bUpper)
    {
        return Mean + Half;
    }
    // Sharknose: the lower skin is slightly hollow around the air intake.
    const float U = FMath::Clamp((T - Spec.SharknoseIntakeStart) /
                                 (Spec.SharknoseIntakeEnd + 0.05f - Spec.SharknoseIntakeStart), 0.0f, 1.0f);
    return Mean - Half + 0.010f * FMath::Square(FMath::Sin(PI * U));
}

bool FWindSimCanopyShape::IsOpenCell(const FWindSimGliderVisualSpec& Spec, int32 Cell, int32 NumCells)
{
    return FMath::Abs((2.0f * Cell + 1.0f) / NumCells - 1.0f) <= Spec.OpenCellsRatio;
}

void FWindSimCanopyShape::EvalArc(float AbsS, float& OutYCm, float& OutDropCm, float& OutSlopeRad) const
{
    const float Target = FMath::Clamp(AbsS, 0.0f, 1.0f) * HalfFlatSpanCm;
    const int32 Hi = FMath::Clamp(Algo::LowerBound(ArcLengthCm, Target), 1, ArcSteps);
    const float Part = (Target - ArcLengthCm[Hi - 1]) / FMath::Max(ArcLengthCm[Hi] - ArcLengthCm[Hi - 1], 1e-4f);
    const float Param = ArcParamMax * (Hi - 1 + Part) / ArcSteps;
    OutYCm = ArcA * FMath::Sin(Param);
    OutDropCm = ArcB * (1.0f - FMath::Cos(Param));
    OutSlopeRad = FMath::Atan2(ArcB * FMath::Sin(Param), ArcA * FMath::Cos(Param));
}

void FWindSimCanopyShape::Build(const FWindSimGliderVisualSpec& Spec)
{
    Cells = FMath::Clamp(Spec.Cells, 18, 95);
    OpenCells.SetNum(Cells);
    for (int32 Cell = 0; Cell < Cells; ++Cell)
    {
        OpenCells[Cell] = IsOpenCell(Spec, Cell, Cells);
    }

    // Ellipse whose chord to the tip slopes by the mean anhedral and whose end slopes by the tip anhedral.
    const float HalfSpanCm = Spec.ProjectedSpanM * 50.0f;
    const float TanMean = FMath::Tan(FMath::DegreesToRadians(FMath::Clamp(Spec.MeanAnhedralDeg, 5.0f, 40.0f)));
    const float TanTip = FMath::Tan(FMath::DegreesToRadians(
        FMath::Clamp(Spec.TipAnhedralDeg, 2.0f * Spec.MeanAnhedralDeg + 1.0f, 88.0f)));
    const float CosMax = (TanMean / TanTip) / (1.0f - TanMean / TanTip);
    ArcParamMax = FMath::Acos(CosMax);
    ArcA = HalfSpanCm / FMath::Sin(ArcParamMax);
    ArcB = HalfSpanCm * TanMean / (1.0f - CosMax);
    ArcLengthCm.SetNum(ArcSteps + 1);
    ArcLengthCm[0] = 0.0f;
    for (int32 I = 1; I <= ArcSteps; ++I)
    {
        const float Mid = ArcParamMax * (I - 0.5f) / ArcSteps;
        ArcLengthCm[I] = ArcLengthCm[I - 1] + FVector2f(ArcA * FMath::Cos(Mid), ArcB * FMath::Sin(Mid)).Size() *
            ArcParamMax / ArcSteps;
    }
    HalfFlatSpanCm = ArcLengthCm[ArcSteps];

    const float RootCm = Spec.CenterChordM * 100.0f;
    const float Taper = 1.0f - FMath::Square(Spec.TipChordM / Spec.CenterChordM);
    Columns.SetNum(Cells * ColumnsPerCell);
    for (int32 Cell = 0; Cell < Cells; ++Cell)
    {
        for (int32 K = 0; K < ColumnsPerCell; ++K)
        {
            FColumn& Col = Columns[Cell * ColumnsPerCell + K];
            const float InCell = static_cast<float>(K) / (ColumnsPerCell - 1);
            Col.S = -1.0f + 2.0f * (Cell + InCell) / Cells;
            Col.Crown = 4.0f * InCell * (1.0f - InCell);
            const float AbsS = FMath::Abs(Col.S);
            Col.ChordCm = RootCm * FMath::Sqrt(FMath::Max(0.0f, 1.0f - Taper * AbsS * AbsS));
            Col.LeadingEdgeXCm = 0.34f * RootCm - Spec.ChordAlignmentFraction * (RootCm - Col.ChordCm);
            float Slope = 0.0f;
            EvalArc(AbsS, Col.YCm, Col.DropCm, Slope);
            const float Side = (Col.S < 0.0f) ? -1.0f : 1.0f;
            Col.YCm *= Side;
            Col.Normal = FVector(0.0, Side * FMath::Sin(Slope), FMath::Cos(Slope));
            Col.ThicknessScale = 1.0f - 0.60f * FMath::SmoothStep(0.90f, 1.0f, AbsS);
            Col.WashinRad = FMath::DegreesToRadians(Spec.TipWashinDeg) * AbsS;
        }
    }

    const float In0 = Spec.SharknoseIntakeStart;
    const float In1 = Spec.SharknoseIntakeEnd;
    const float Fractions[2][ChordSamples] = {
        {0.0f, 0.0015f, 0.006f, 0.014f, 0.028f, 0.050f, 0.080f, 0.12f, 0.17f, 0.23f,
         0.31f, 0.40f, 0.50f, 0.60f, 0.70f, 0.79f, 0.87f, 0.94f, 1.0f},
        {0.0f, 0.0015f, 0.006f, 0.014f, In0, 0.5f * (In0 + In1), In1, 0.11f, 0.16f, 0.22f,
         0.28f, ChordB, 0.46f, 0.59f, 0.70f, 0.79f, 0.87f, 0.94f, 1.0f}};
    for (int32 Surface = 0; Surface < 2; ++Surface)
    {
        const bool bUpper = Surface == 0;
        for (int32 J = 0; J < ChordSamples; ++J)
        {
            FSkinRow& Row = Rows[Surface][J];
            const float T = Fractions[Surface][J];
            Row.ChordFraction = T;
            Row.Point = FVector2D(-T, SkinHeight(Spec, T, bUpper));
            if (J == 0)
            {
                Row.Outward = FVector2D(1.0, 0.0);
            }
            else
            {
                const float D = FMath::Min(0.004f, 0.5f * T);
                const float T1 = FMath::Min(1.0f, T + D);
                const float Slope = (SkinHeight(Spec, T1, bUpper) - SkinHeight(Spec, T - D, bUpper)) / (T1 - T + D);
                Row.Outward = (bUpper ? FVector2D(Slope, 1.0) : FVector2D(-Slope, -1.0)).GetSafeNormal();
            }
            // Full behind the shaped nose, flat at the trailing edge. The lower skin balloons less.
            Row.Balloon = FMath::Lerp(0.50f, 1.0f, FMath::SmoothStep(0.0f, 0.12f, T)) *
                (1.0f - FMath::SmoothStep(0.45f, 1.0f, T)) *
                (bUpper ? 1.0f : FMath::Lerp(1.0f, 0.60f, FMath::SmoothStep(0.0f, 0.05f, T)));
        }
    }
}
