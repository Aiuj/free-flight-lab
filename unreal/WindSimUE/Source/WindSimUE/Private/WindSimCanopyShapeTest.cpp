#include "Engine/Engine.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "Misc/AutomationTest.h"
#include "ProceduralMeshComponent.h"
#include "WindSimCanopyComponent.h"
#include "WindSimCanopyShape.h"
#include "WindSimEquipmentLibrary.h"
#include "WindSimUE.h"

#if WITH_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
    FWindSimCanopyShapeTest, "WindSim.P3.CanopyShape",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext |
        EAutomationTestFlags::ProductFilter)

bool FWindSimCanopyShapeTest::RunTest(const FString& Parameters)
{
    (void)Parameters;
    using FShape = FWindSimCanopyShape;

    FWindSimEquipmentLibrary Library;
    TestTrue(TEXT("Library loads"), Library.LoadFromDisk());
    const FWindSimGliderVisualSpec* LightWing = Library.FindGliderById(TEXT("light-en-b-24"));
    if (!TestNotNull(TEXT("Light EN-B 24"), LightWing))
    {
        return false;
    }

    // The projected span, root chord and arc must unroll to the published flat span and area.
    FShape Shape;
    Shape.Build(*LightWing);
    const float FlatSpanM = Shape.HalfFlatSpanCm * 0.02f;
    TestTrue(TEXT("Published flat span 11.44 m within 3 %"), FMath::Abs(FlatSpanM / 11.44f - 1.0f) < 0.03f);
    double AreaM2 = 0.0;
    for (int32 I = 0; I + 1 < Shape.Columns.Num(); ++I)
    {
        AreaM2 += 0.5 * (Shape.Columns[I].ChordCm + Shape.Columns[I + 1].ChordCm) * 0.01 *
            (Shape.Columns[I + 1].S - Shape.Columns[I].S) * Shape.HalfFlatSpanCm * 0.01;
    }
    TestTrue(TEXT("Published flat area 23.8 m2 within 3 %"), FMath::Abs(AreaM2 / 23.8 - 1.0) < 0.03);
    for (const TTuple<const TCHAR*, float, float>& Sheet : {MakeTuple(TEXT("generic-en-a-24"), 10.73f, 24.0f), MakeTuple(TEXT("generic-en-c-24"), 12.14f, 23.4f)})
    {
        const FWindSimGliderVisualSpec* Other = Library.FindGliderById(Sheet.Get<0>());
        if (!TestNotNull(Sheet.Get<0>(), Other)) continue;
        FShape Drawn;
        Drawn.Build(*Other);
        double Area = 0.0;
        for (int32 I = 0; I + 1 < Drawn.Columns.Num(); ++I)
        {
            Area += 0.5e-4 * (Drawn.Columns[I].ChordCm + Drawn.Columns[I + 1].ChordCm) * (Drawn.Columns[I + 1].S - Drawn.Columns[I].S) * Drawn.HalfFlatSpanCm;
        }
        TestTrue(FString::Printf(TEXT("%s: flat span and area of its sheet within 3 %%"), Sheet.Get<0>()),
                 FMath::Abs(Drawn.HalfFlatSpanCm * 0.02f / Sheet.Get<1>() - 1.0f) < 0.03f && FMath::Abs(Area / Sheet.Get<2>() - 1.0) < 0.03);
    }
    TestEqual(TEXT("Half span at the tip"), static_cast<float>(Shape.Columns.Last().YCm), 461.0f, 0.5f);

    // The whole set of meshes, as drawn.
    UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
    FWorldContext& Context = GEngine->CreateNewWorldContext(EWorldType::Game);
    Context.SetCurrentWorld(World);
    for (const FWindSimGliderVisualSpec& Spec : Library.GetGliders())
    {
        AActor* Actor = World->SpawnActor<AActor>();
        UWindSimCanopyComponent* Wing = NewObject<UWindSimCanopyComponent>(Actor);
        Actor->SetRootComponent(Wing);
        Wing->RegisterComponent();
        Wing->ApplyGliderSpec(Spec);
        Wing->UpdateVisualState(0.0f, 0.0f, 0.0f, EWindSimFlightPhase::Airborne, 1.0f);
        Shape.Build(Spec);

        UProceduralMeshComponent* Mesh = nullptr;
        TArray<UProceduralMeshComponent*> Meshes;
        Actor->GetComponents(Meshes);
        for (UProceduralMeshComponent* M : Meshes)
        {
            if (M->GetFName() == TEXT("WindSimCanopyMesh")) Mesh = M;
        }
        const FProcMeshSection* Section = Mesh ? Mesh->GetProcMeshSection(0) : nullptr;
        if (!TestNotNull(TEXT("Canopy mesh"), Section))
        {
            continue;
        }
        const auto& V = Section->ProcVertexBuffer;
        const auto& T = Section->ProcIndexBuffer;
        const int32 LowerBase = Shape.Columns.Num() * FShape::ChordSamples;
        const auto At = [&](int32 Surface, int32 Col, int32 Row)
        { return V[Surface * LowerBase + Col * FShape::ChordSamples + Row].Position; };

        // Thickness of the middle cell, between the skins at its two ribs and at its crown.
        const int32 Mid = Spec.Cells / 2 * FShape::ColumnsPerCell;
        const double ChordCm = Spec.CenterChordM * 100.0;
        const double RibCm = At(0, Mid, 10).Z - At(1, Mid, 11).Z;
        const double CrownCm = At(0, Mid + 2, 10).Z - At(1, Mid + 2, 11).Z;
        TestTrue(FString::Printf(TEXT("%s: section 16 to 20 %% thick (%.1f cm)"), *Spec.Id, RibCm),
                 RibCm > 0.16 * ChordCm && RibCm < 0.20 * ChordCm);
        TestTrue(TEXT("Cells balloon by 4 to 10 cm"), CrownCm - RibCm > 4.0 && CrownCm - RibCm < 10.0);
        const double NoseCm = At(0, Mid + 2, 0).X - At(0, Mid, 0).X;
        TestTrue(TEXT("Cells also balloon at the leading edge"), NoseCm > 1.0);

        // Every triangle faces the same way as its normals, or the light is inverted. Skins only turn
        // degenerate at the trailing edge.
        int32 Wrong = 0, Counted = 0;
        for (int32 K = 0; K + 2 < T.Num(); K += 3)
        {
            const FProcMeshVertex& A = V[T[K]];
            const FProcMeshVertex& B = V[T[K + 1]];
            const FProcMeshVertex& C = V[T[K + 2]];
            const FVector Face = FVector::CrossProduct(C.Position - A.Position, B.Position - A.Position);
            if (Face.Size() > 1.0)
            {
                ++Counted;
                Wrong += FVector::DotProduct(Face, A.Normal + B.Normal + C.Normal) <= 0.0;
            }
        }
        TestTrue(TEXT("Triangles checked"), Counted > 10000);
        TestTrue(FString::Printf(TEXT("%s: %d of %d triangles face backwards"), *Spec.Id, Wrong, Counted),
                 Wrong < Counted / 200);

        // Air intakes are holes: no lower-skin triangle crosses the mouth of an open cell.
        TSet<int32> Covered;
        for (int32 K = 0; K + 2 < T.Num(); K += 3)
        {
            bool bMouth = true;
            int32 Lowest = FShape::ChordSamples, Highest = -1;
            for (int32 N = 0; N < 3; ++N)
            {
                const int32 I = static_cast<int32>(T[K + N]) - LowerBase;
                bMouth &= I >= 0 && I < LowerBase;
                Lowest = FMath::Min(Lowest, I % FShape::ChordSamples);
                Highest = FMath::Max(Highest, I % FShape::ChordSamples);
            }
            if (bMouth && Lowest >= FShape::IntakeFirstRow && Highest <= FShape::IntakeLastRow)
            {
                Covered.Add((static_cast<int32>(T[K]) - LowerBase) / (FShape::ChordSamples * FShape::ColumnsPerCell));
            }
        }
        int32 Open = 0;
        for (int32 Cell = 0; Cell < Spec.Cells; ++Cell)
        {
            Open += Shape.OpenCells[Cell];
            TestEqual(TEXT("Mouth covered only on closed cells"), Covered.Contains(Cell), !Shape.OpenCells[Cell]);
        }
        TestTrue(TEXT("Most cells are open, the tips are closed"), Open > Spec.Cells / 2 && Open < Spec.Cells);

        // Big ears: both tips lie under the wing, inside the fold, and clear of the lower skin.
        Wing->SetManoeuvreState(1.0f, 0.0f, 0.0f);
        Wing->UpdateVisualState(0.0f, 0.0f, 0.0f, EWindSimFlightPhase::Airborne, 1.0f);
        const int32 LastCol = Shape.Columns.Num() - 1;
        double FoldY = 0.0;
        for (int32 Col = LastCol / 2; Col <= LastCol; ++Col) FoldY = FMath::Max(FoldY, At(1, Col, 10).Y);
        const double TipY = At(1, LastCol, 10).Y;
        TestTrue(FString::Printf(TEXT("%s: tips folded in under the wing (%.0f of %.0f cm)"), *Spec.Id, TipY, FoldY),
                 TipY < FoldY - 0.6 * (1.0 - 0.72) * Shape.HalfFlatSpanCm && TipY > 0.0);
        double WorstGapCm = 1000.0;
        for (int32 Col = LastCol; Col > LastCol / 2; --Col)
        {
            // Lower skin of the flying part above this folded point, at the same chord row.
            if (Shape.Columns[Col].S < 0.86f) break;
            const FVector Tip = At(1, Col, 10);
            for (int32 Main = LastCol / 2; Shape.Columns[Main].S < 0.70f; ++Main)
            {
                if (FMath::Abs(At(1, Main, 10).Y - Tip.Y) < 8.0) WorstGapCm = FMath::Min(WorstGapCm, At(1, Main, 10).Z - Tip.Z);
            }
        }
        TestTrue(FString::Printf(TEXT("%s: folded tip %.1f cm below the lower skin"), *Spec.Id, WorstGapCm),
                 WorstGapCm > 0.0 && WorstGapCm < 90.0);
        Wing->SetManoeuvreState(0.0f, 0.0f, 0.0f);

        // End of the flight: the whole wing lies on the ground behind the pilot.
        for (const EWindSimFlightPhase End : {EWindSimFlightPhase::Landed, EWindSimFlightPhase::Crashed})
        {
            // On a field that rises by 10 % behind the pilot.
            TArray<float> Rise;
            for (int32 I = 0; I < UWindSimCanopyComponent::GroundRows * UWindSimCanopyComponent::GroundColumns; ++I)
            {
                Rise.Add(-0.10f * UWindSimCanopyComponent::GroundPointCm(I / UWindSimCanopyComponent::GroundColumns, 0).X);
            }
            Wing->SetGroundCm(165.0f, Rise);
            Wing->UpdateVisualState(0.0f, 0.0f, 0.0f, End, 0.0f);
            double Low = 1e9, Top = -1e9, Front = -1e9;
            for (int32 I = 0; I < 2 * LowerBase; ++I)
            {
                const double AboveCm = V[I].Position.Z + 165.0 + 0.10 * V[I].Position.X;
                Low = FMath::Min(Low, AboveCm);
                Top = FMath::Max(Top, AboveCm);
                Front = FMath::Max(Front, V[I].Position.X);
            }
            TestTrue(FString::Printf(TEXT("%s: wing on the ground (%.0f to %.0f cm, front %.0f)"), *Spec.Id, Low, Top, Front),
                     Low > 0.0 && Top < 95.0 && Front < -150.0);
        }

        // Cost of a full rebuild, as in a turn. Reported, not a target.
        const double Start = FPlatformTime::Seconds();
        for (int32 N = 0; N < 100; ++N)
        {
            Wing->UpdateVisualState((N % 2) ? 0.3f : 0.6f, 0.1f, 0.0f, EWindSimFlightPhase::Airborne, 1.0f);
        }
        UE_LOG(LogWindSimUE, Display, TEXT("Canopy %s: %d vertices, %d triangles, %.2f ms per rebuild (CPU)"),
               *Spec.Id, V.Num(), T.Num() / 3, (FPlatformTime::Seconds() - Start) * 10.0);
        for (const FProcMeshVertex& P : V)
        {
            if (P.Position.ContainsNaN() || P.Normal.ContainsNaN())
            {
                AddError(TEXT("Not a number in the canopy mesh"));
                break;
            }
        }
        Actor->Destroy();
    }
    GEngine->DestroyWorldContext(World);
    World->DestroyWorld(false);
    return true;
}

#endif
