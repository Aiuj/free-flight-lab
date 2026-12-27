#pragma once

#include "CoreMinimal.h"
#include "ProceduralMeshComponent.h"

/** Smooth shapes for the harness, risers and brake handles. Units are cm, UVs are cm along the cloth. */
namespace WindSimGear
{
    /** The equipment sheets give sRGB colours, but the material reads vertex colours as linear. */
    inline FColor Linear(const FColor& Srgb)
    {
        return FLinearColor(Srgb).ToFColor(false);
    }

    /** Catmull-Rom curve through the keys, at position T in [0, Keys - 1]. */
    inline FVector SplineAt(TConstArrayView<FVector> Keys, float T)
    {
        const int32 Last = Keys.Num() - 1;
        const int32 I = FMath::Clamp(FMath::FloorToInt32(T), 0, FMath::Max(Last - 1, 0));
        const auto Tangent = [&Keys, Last](int32 K) {
            return (Keys[FMath::Min(K + 1, Last)] - Keys[FMath::Max(K - 1, 0)]) * 0.5;
        };
        const int32 J = FMath::Min(I + 1, Last);
        return FMath::CubicInterp(Keys[I], Tangent(I), Keys[J], Tangent(J), FMath::Clamp(T - I, 0.0f, 1.0f));
    }

    inline TArray<FVector> Spline(TConstArrayView<FVector> Keys, int32 PerSpan)
    {
        TArray<FVector> Out;
        const int32 Count = (Keys.Num() - 1) * PerSpan;
        Out.Reserve(Count + 1);
        for (int32 I = 0; I <= Count; ++I)
        {
            Out.Add(SplineAt(Keys, static_cast<float>(I) / PerSpan));
        }
        return Out;
    }

    /** Closed rounded rectangle around Centre. Power 1 gives an ellipse, small values square corners. */
    inline TArray<FVector> Loop(const FVector& Centre, const FVector& HalfA, const FVector& HalfB, float Power, int32 Count)
    {
        TArray<FVector> Out;
        Out.Reserve(Count + 1);
        for (int32 I = 0; I <= Count; ++I)
        {
            float S, C;
            FMath::SinCos(&S, &C, UE_TWO_PI * (I % Count) / Count);
            Out.Add(Centre + HalfA * (FMath::Sign(C) * FMath::Pow(FMath::Abs(C), Power)) +
                    HalfB * (FMath::Sign(S) * FMath::Pow(FMath::Abs(S), Power)));
        }
        return Out;
    }

    struct FMeshBuf
    {
        TArray<FVector> V;
        TArray<int32> T;
        TArray<FVector> N;
        TArray<FVector2D> UV;
        TArray<FColor> C;
        TArray<FProcMeshTangent> G;

        /** Tangents for every vertex. Shapes without a cloth direction get the default one. */
        const TArray<FProcMeshTangent>& Tangents()
        {
            G.SetNum(V.Num());
            return G;
        }

        /**
         * Smooth surface through Rows x Cols points. Inside gives a point behind the surface for each
         * row, which decides where the normals point. A closed surface repeats its first column last.
         */
        void AddGrid(int32 Rows, int32 Cols, TFunctionRef<FVector(int32, int32)> Point,
                     TFunctionRef<FVector(int32)> Inside, TFunctionRef<FColor(int32, int32)> Colour, bool bClosed)
        {
            TArray<FVector> P;
            P.SetNumUninitialized(Rows * Cols);
            for (int32 R = 0; R < Rows; ++R)
            {
                for (int32 K = 0; K < Cols; ++K)
                {
                    P[R * Cols + K] = Point(R, K);
                }
            }
            Tangents();
            const int32 Base = V.Num();
            const int32 Middle = Cols / 2;
            double Along = 0.0;
            for (int32 R = 0; R < Rows; ++R)
            {
                const FVector* Row = &P[R * Cols];
                const FVector* Next = &P[FMath::Min(R + 1, Rows - 1) * Cols];
                const FVector* Prev = &P[FMath::Max(R - 1, 0) * Cols];
                if (R > 0)
                {
                    Along += FVector::Dist(Row[Middle], Prev[Middle]);
                }
                const FVector Behind = Inside(R);
                double Across = 0.0;
                for (int32 K = 0; K < Cols; ++K)
                {
                    const int32 Right = K + 1 < Cols ? K + 1 : (bClosed ? 1 : K);
                    const int32 Left = K > 0 ? K - 1 : (bClosed ? Cols - 2 : K);
                    const FVector Du = Row[Right] - Row[Left];
                    const FVector Out = Row[K] - Behind;
                    FVector Normal = FVector::CrossProduct(Du, Next[K] - Prev[K]).GetSafeNormal();
                    if (Normal.IsNearlyZero())
                    {
                        Normal = Out.GetSafeNormal(UE_SMALL_NUMBER, FVector::UpVector);
                    }
                    else if (FVector::DotProduct(Normal, Out) < 0.0)
                    {
                        Normal = -Normal;
                    }
                    if (K > 0)
                    {
                        Across += FVector::Dist(Row[K], Row[K - 1]);
                    }
                    V.Add(Row[K]);
                    N.Add(Normal);
                    UV.Add(FVector2D(Across, Along));
                    C.Add(Colour(R, K));
                    G.Add(FProcMeshTangent(Du.GetSafeNormal(UE_SMALL_NUMBER, FVector::ForwardVector), false));
                }
            }
            for (int32 R = 0; R + 1 < Rows; ++R)
            {
                for (int32 K = 0; K + 1 < Cols; ++K)
                {
                    const int32 A = Base + R * Cols + K;
                    const FVector Diagonal = V[A + Cols + 1] - V[A];
                    const FVector Face = FVector::CrossProduct(V[A + Cols] - V[A + 1], Diagonal);
                    const FVector Normal = N[A] + N[A + 1] + N[A + Cols] + N[A + Cols + 1];
                    // Same number of triangles whatever the shape, so that the GPU buffers can be reused.
                    if (FVector::DotProduct(Face, Normal) >= 0.0)
                    {
                        T.Append({A, A + Cols + 1, A + 1, A, A + Cols, A + Cols + 1});
                    }
                    else
                    {
                        T.Append({A, A + 1, A + Cols + 1, A, A + Cols + 1, A + Cols});
                    }
                }
            }
        }

        /** Band swept along a path. The section is HalfA wide (along WidthHint) and HalfB thick. */
        void AddSweep(const TArray<FVector>& Path, const FVector& WidthHint, float HalfA, float HalfB, float Power,
                      int32 Sides, const FColor& Col, bool bLoop = false)
        {
            const int32 Count = Path.Num();
            if (Count < 2)
            {
                return;
            }
            // Open ends get one more ring with almost no size, which closes them.
            const int32 Cap = bLoop ? 0 : 1;
            TArray<FVector> Wide, Thin;
            Wide.Reserve(Count);
            Thin.Reserve(Count);
            FVector Reference = WidthHint;
            for (int32 I = 0; I < Count; ++I)
            {
                const FVector After = Path[I + 1 < Count ? I + 1 : (bLoop ? 1 : I)];
                const FVector Before = Path[I > 0 ? I - 1 : (bLoop ? Count - 2 : I)];
                const FVector Dir = (After - Before).GetSafeNormal(UE_SMALL_NUMBER, FVector::UpVector);
                FVector W = FVector::VectorPlaneProject(Reference, Dir);
                if (!W.Normalize(1e-3))
                {
                    W = FVector::VectorPlaneProject(FVector(0.31, 0.83, 0.47), Dir).GetSafeNormal();
                }
                Reference = WidthHint.IsNearlyZero() ? W : WidthHint;
                Wide.Add(W);
                Thin.Add(FVector::CrossProduct(Dir, W));
            }
            // The section is the same all along, so work it out once.
            TArray<FVector2D, TInlineAllocator<32>> Section;
            for (int32 K = 0; K <= Sides; ++K)
            {
                float S, Co;
                FMath::SinCos(&S, &Co, UE_TWO_PI * (K % Sides) / Sides);
                Section.Add(FVector2D(HalfA * FMath::Sign(Co) * FMath::Pow(FMath::Abs(Co), Power),
                                      HalfB * FMath::Sign(S) * FMath::Pow(FMath::Abs(S), Power)));
            }
            const auto Station = [Cap, Count](int32 R) { return FMath::Clamp(R - Cap, 0, Count - 1); };
            AddGrid(
                Count + 2 * Cap, Sides + 1,
                [&](int32 R, int32 K) {
                    const int32 I = Station(R);
                    const float Size = (Cap > 0 && (R == 0 || R == Count + 1)) ? 0.02f : 1.0f;
                    return Path[I] + Wide[I] * (Size * Section[K].X) + Thin[I] * (Size * Section[K].Y);
                },
                [&](int32 R) { return Path[Station(R)]; }, [&Col](int32, int32) { return Col; }, true);
        }

        void AddCord(const TArray<FVector>& Path, float Radius, const FColor& Col, int32 Sides = 8, bool bLoop = false)
        {
            AddSweep(Path, FVector::ZeroVector, Radius, Radius, 1.0f, Sides, Col, bLoop);
        }

        /** Woven strap with soft edges. */
        void AddWebbing(const TArray<FVector>& Path, const FVector& WidthHint, float Width, float Thick, const FColor& Col)
        {
            AddSweep(Path, WidthHint, Width * 0.5f, Thick * 0.5f, 0.55f, 12, Col);
        }

        /** Box with rounded edges. Power 1 gives an ellipsoid, small values a sharper box. */
        void AddRounded(const FVector& Centre, const FVector& Half, const FQuat& Rot, float Power, const FColor& Col,
                        int32 Rows = 13, int32 Sides = 28)
        {
            const auto Shape = [Power](float X) { return FMath::Sign(X) * FMath::Pow(FMath::Abs(X), Power); };
            TArray<FVector2D, TInlineAllocator<64>> Side, Level;
            float S, Co;
            for (int32 K = 0; K <= Sides; ++K)
            {
                FMath::SinCos(&S, &Co, UE_TWO_PI * (K % Sides) / Sides);
                Side.Add(FVector2D(Shape(Co), Shape(S)));
            }
            for (int32 R = 0; R < Rows; ++R)
            {
                FMath::SinCos(&S, &Co, -UE_HALF_PI + UE_PI * R / (Rows - 1));
                Level.Add(FVector2D(Shape(FMath::Max(Co, 0.0f)), Shape(S)));
            }
            AddGrid(
                Rows, Sides + 1,
                [&](int32 R, int32 K) {
                    return Centre + Rot.RotateVector(Half * FVector(Level[R].X * Side[K].X, Level[R].X * Side[K].Y, Level[R].Y));
                },
                [&Centre](int32) { return Centre; }, [&Col](int32, int32) { return Col; }, true);
        }
    };
}
