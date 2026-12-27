#include "WindSimRouteActor.h"

#include "Materials/MaterialInterface.h"
#include "ProceduralMeshComponent.h"
#include "WindSimCoord.h"

AWindSimRouteActor::AWindSimRouteActor()
{
    PrimaryActorTick.bCanEverTick = false;
    Mesh = CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("RouteMesh"));
    SetRootComponent(Mesh);
    Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    Mesh->SetCastShadow(false);
    Mesh->bUseAsyncCooking = false;
}

void AWindSimRouteActor::BeginPlay()
{
    Super::BeginPlay();
    if (UMaterialInterface* Material = LoadObject<UMaterialInterface>(
            nullptr, TEXT("/Game/Generated/Romaniere/M_ProvenceVertexColor.M_ProvenceVertexColor")))
    {
        Mesh->SetMaterial(0, Material);
    }
}

void AWindSimRouteActor::ShowRoute(const FWindSimRoute* Route, int32 Next)
{
    const FString Id = Route != nullptr ? Route->Id : FString();
    if (Id == ShownId && (Route == nullptr || Next == ShownNext))
    {
        return;
    }
    ShownId = Id;
    ShownNext = Next;
    CylinderCount = 0;
    Mesh->ClearAllMeshSections();
    if (Route == nullptr)
    {
        return;
    }

    TArray<FVector> Vertices, Normals;
    TArray<FVector2D> UV;
    TArray<FColor> Colors;
    TArray<int32> Indices;
    // A flat strip seen from both sides.
    const auto Quad = [&](const FVector& A, const FVector& B, const FVector& C, const FVector& D, const FVector& Out,
                          const FColor& Color)
    {
        const int32 I = Vertices.Num();
        for (const FVector& P : {A, B, C, D})
        {
            Vertices.Add(WindSimCoord::EnuMetersToUeCm(P.X, P.Y, P.Z));
            Normals.Add(WindSimCoord::EnuVectorToUe(Out.X, Out.Y, Out.Z));
            UV.Add(FVector2D::ZeroVector);
            Colors.Add(Color);
        }
        Indices.Append({I, I + 1, I + 2, I, I + 2, I + 3, I, I + 2, I + 1, I, I + 3, I + 2});
    };

    constexpr int32 Segments = 48;
    constexpr int32 Uprights = 12;
    constexpr double RingStepM = 150.0;
    constexpr double HeightM = 900.0;
    for (int32 K = 0; K < Route->Turnpoints.Num(); ++K)
    {
        if (K < Next) continue; // Done: out of the way
        const FWindSimTurnpoint& P = Route->Turnpoints[K];
        const bool bNext = K == Next;
        const FColor Color = bNext ? FColor(255, 214, 30) : P.bGoal ? FColor(60, 230, 110) : FColor(70, 170, 235);
        // Grows with the cylinder: a small one is seen from inside, at the launch.
        const double Band = FMath::Clamp(P.RadiusM * 0.015, 0.6, 5.0) * (bNext ? 1.0 : 0.6);
        const auto At = [&](double Angle, double Up)
        {
            return P.CenterEnuM + FVector(P.RadiusM * FMath::Cos(Angle), P.RadiusM * FMath::Sin(Angle), Up);
        };
        for (double Up = 20.0; Up <= HeightM; Up += RingStepM)
        {
            for (int32 J = 0; J < Segments; ++J)
            {
                const double A = UE_DOUBLE_TWO_PI * J / Segments;
                const double B = UE_DOUBLE_TWO_PI * (J + 1) / Segments;
                Quad(At(A, Up), At(B, Up), At(B, Up + Band), At(A, Up + Band), FVector(FMath::Cos(A), FMath::Sin(A), 0.0), Color);
            }
        }
        // Thin uprights: the pilot must see the ground and the air through the cylinder.
        const double Half = 0.5 * Band / FMath::Max(P.RadiusM, 1.0) * 0.5;
        for (int32 J = 0; J < Uprights; ++J)
        {
            const double A = UE_DOUBLE_TWO_PI * J / Uprights;
            Quad(At(A - Half, -20.0), At(A + Half, -20.0), At(A + Half, HeightM), At(A - Half, HeightM),
                 FVector(FMath::Cos(A), FMath::Sin(A), 0.0), Color);
        }
        ++CylinderCount;
    }
    if (!Vertices.IsEmpty())
    {
        Mesh->CreateMeshSection(0, Vertices, Indices, Normals, UV, Colors, TArray<FProcMeshTangent>(), false);
    }
}
