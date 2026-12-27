#include "WindSimWindsockActor.h"

#include "Materials/MaterialInstanceDynamic.h"
#include "ProceduralMeshComponent.h"
#include "WindSimCoord.h"
#include "WindSimGearMesh.h"
#include "WindSimSessionAdapter.h"

namespace
{
    constexpr int32 Sides = 24;
    constexpr int32 Bands = 5; // Orange at both ends, as on airfields
    constexpr double SockLengthM = 2.4;
    constexpr double MouthRadiusM = 0.28;
    constexpr double TailRadiusM = 0.15;
    constexpr double HoopReachM = 0.45; // Mast to hoop
    constexpr double Gravity = 9.81;
    // Drag of the cloth against its weight at FullWindMs: about 7 degrees below level (estimate).
    constexpr double DragOverWeight = 8.0;
    constexpr double StepS = 1.0 / 120.0;

    // Rows of one band. The narrow ones at its ends are the darker sewn hems.
    constexpr double BandRows[] = {0.0, 0.035, 0.12, 0.24, 0.37, 0.5, 0.63, 0.76, 0.88, 0.965, 1.0};
    constexpr int32 RowsPerBand = UE_ARRAY_COUNT(BandRows);

    FVector ToUe(const FVector& Enu)
    {
        return WindSimCoord::EnuMetersToUeCm(Enu.X, Enu.Y, Enu.Z);
    }

    void SetSection(UProceduralMeshComponent& Mesh, WindSimGear::FMeshBuf& M)
    {
        Mesh.CreateMeshSection(0, M.V, M.T, M.N, M.UV, M.C, M.Tangents(), false);
    }

    UMaterialInterface* MakeMaterial(UObject* Outer, const TCHAR* Path, float Roughness, float Metallic)
    {
        if (UMaterialInterface* Base = LoadObject<UMaterialInterface>(nullptr, Path))
        {
            UMaterialInstanceDynamic* Made = UMaterialInstanceDynamic::Create(Base, Outer);
            Made->SetScalarParameterValue(TEXT("Roughness"), Roughness);
            Made->SetScalarParameterValue(TEXT("Specular"), 0.3f);
            Made->SetScalarParameterValue(TEXT("Metallic"), Metallic);
            Made->SetScalarParameterValue(TEXT("SubsurfaceStrength"), 0.4f);
            return Made;
        }
        return LoadObject<UMaterialInterface>(
            nullptr, TEXT("/Game/Generated/Romaniere/M_ProvenceVertexColor.M_ProvenceVertexColor"));
    }
}

AWindSimWindsockActor::AWindSimWindsockActor()
{
    PrimaryActorTick.bCanEverTick = false;
    Mesh = CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("WindsockMesh"));
    SetRootComponent(Mesh);
    Swivel = CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("WindsockSwivel"));
    Swivel->SetupAttachment(Mesh);
    Sock = CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("WindsockCloth"));
    Sock->SetupAttachment(Mesh);
    for (UProceduralMeshComponent* Part : {Mesh.Get(), Swivel.Get(), Sock.Get()})
    {
        Part->SetMobility(EComponentMobility::Movable);
        Part->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        Part->SetCastShadow(true);
        Part->bUseAsyncCooking = false;
    }
    // Vertices are relative to the top of the mast.
    Swivel->SetRelativeLocation(FVector(0.0, 0.0, 100.0 * MastM));
    Sock->SetRelativeLocation(FVector(0.0, 0.0, 100.0 * MastM));
}

void AWindSimWindsockActor::BeginPlay()
{
    Super::BeginPlay();
    UMaterialInterface* Metal =
        MakeMaterial(this, TEXT("/Game/Generated/Equipment/M_HarnessFabric.M_HarnessFabric"), 0.45f, 0.35f);
    Mesh->SetMaterial(0, Metal);
    Swivel->SetMaterial(0, Metal);
    Sock->SetMaterial(
        0, MakeMaterial(this, TEXT("/Game/Generated/Equipment/M_ParagliderFabric.M_ParagliderFabric"), 0.7f, 0.0f));
}

void AWindSimWindsockActor::Place(const FWindSimSessionAdapter& Session, double EastM, double NorthM)
{
    double GroundM = 0.0;
    bPlaced = Session.QueryTerrainElevationM(EastM, NorthM, GroundM);
    FootEnuM = FVector(EastM, NorthM, GroundM);
    SetActorLocation(ToUe(FootEnuM));
    LastTimeS = -1.0;
    for (UProceduralMeshComponent* Part : {Mesh.Get(), Swivel.Get(), Sock.Get()}) Part->ClearAllMeshSections();
    bSockCreated = false;
    if (bPlaced)
    {
        BuildMast(Session);
        BuildSwivel();
        UpdateFromSession(Session);
    }
}

void AWindSimWindsockActor::UpdateFromSession(const FWindSimSessionAdapter& Session)
{
    const double Now = Session.GetTelemetry().SimTimeS;
    const double Dt = Now - LastTimeS;
    // After a restart or a long gap the cloth starts settled instead of catching up.
    const bool bRestart = LastTimeS < 0.0 || Dt < 0.0 || Dt > 2.0;
    if (!bPlaced || (!bRestart && Dt < 1.0 / 90.0) ||
        !Session.QueryWindEnuMs(FootEnuM.X, FootEnuM.Y, FootEnuM.Z + MastM, Wind))
    {
        return;
    }
    LastTimeS = Now;
    if (bRestart)
    {
        ResetCloth();
    }
    const double Span = bRestart ? 3.0 : Dt;
    const int32 Steps = FMath::Max(1, FMath::CeilToInt32(Span / StepS));
    for (int32 I = 0; I < Steps; ++I) StepCloth(Span / Steps);
    Swivel->SetRelativeRotation(
        FRotator(0.0, FMath::RadiansToDegrees(-HoopYaw), 0.0)); // Unreal turns the other way
    DrawSock();
}

void AWindSimWindsockActor::BuildMast(const FWindSimSessionAdapter& Session)
{
    const FColor Steel = WindSimGear::Linear(FColor(168, 172, 174));
    const FColor Dark = WindSimGear::Linear(FColor(70, 72, 74));
    WindSimGear::FMeshBuf M;
    // Two tubes, the upper one sliding into the lower one.
    M.AddCord({FVector(0, 0, -50), FVector(0, 0, 260)}, 3.0f, Steel, 14);
    M.AddCord({FVector(0, 0, 255), FVector(0, 0, 100.0 * MastM + 32.0)}, 2.2f, Steel, 14);
    M.AddCord({FVector(0, 0, 252), FVector(0, 0, 262)}, 3.6f, Dark, 14);
    M.AddRounded(FVector(0, 0, 100.0 * MastM + 33.0), FVector(3.0), FQuat::Identity, 1.0f, Dark, 7, 12);
    // Three guy lines to pegs in the ground around it.
    for (int32 I = 0; I < 3; ++I)
    {
        const double A = UE_DOUBLE_TWO_PI * I / 3.0 + 0.4;
        const FVector2D Out(1.7 * FMath::Cos(A), 1.7 * FMath::Sin(A));
        double GroundM = FootEnuM.Z;
        Session.QueryTerrainElevationM(FootEnuM.X + Out.X, FootEnuM.Y + Out.Y, GroundM);
        const FVector Peg = ToUe(FVector(Out.X, Out.Y, GroundM - FootEnuM.Z));
        M.AddCord({FVector(0, 0, 250), Peg + FVector(0, 0, 6)}, 0.3f, Dark, 5);
        M.AddCord({Peg - FVector(0, 0, 15), Peg + FVector(0, 0, 9)}, 0.8f, Steel, 6);
    }
    SetSection(*Mesh, M);
}

// Points downwind along +X, around the top of the mast.
void AWindSimWindsockActor::BuildSwivel()
{
    const FColor Steel = WindSimGear::Linear(FColor(150, 154, 156));
    const FColor Dark = WindSimGear::Linear(FColor(60, 62, 64));
    constexpr double Reach = 100.0 * HoopReachM;
    constexpr double Radius = 100.0 * MouthRadiusM;
    WindSimGear::FMeshBuf M;
    M.AddCord({FVector(0, 0, -30), FVector(0, 0, 30)}, 3.1f, Dark, 14);
    M.AddCord(WindSimGear::Loop(FVector(Reach, 0, 0), FVector(0, Radius, 0), FVector(0, 0, Radius), 1.0f, 36), 0.7f,
              Steel, 8, true);
    M.AddCord({FVector(2, 0, 26), FVector(Reach, 0, Radius)}, 0.7f, Steel);
    M.AddCord({FVector(2, 0, -26), FVector(Reach, 0, -Radius)}, 0.7f, Steel);
    M.AddCord({FVector(0, 2, 0), FVector(Reach, Radius, 0)}, 0.6f, Steel);
    M.AddCord({FVector(0, -2, 0), FVector(Reach, -Radius, 0)}, 0.6f, Steel);
    SetSection(*Swivel, M);
}

void AWindSimWindsockActor::ResetCloth()
{
    const double Speed = Wind.Size2D();
    HoopYaw = Speed > 0.05 ? FMath::Atan2(Wind.Y, Wind.X) : UE_DOUBLE_HALF_PI;
    HoopYawRate = 0.0;
    FlutterPhase = 0.0;
    Fill = FMath::Clamp(Speed / FullWindMs, 0.0, 1.0);
    const FVector Direction = (AlongEnu() * (DragOverWeight * Fill * Fill) - FVector::UpVector).GetSafeNormal();
    for (int32 I = 0; I <= Links; ++I)
    {
        Node[I] = AlongEnu() * HoopReachM + Direction * (SockLengthM * I / Links);
        NodeVelocity[I] = FVector::ZeroVector;
    }
}

void AWindSimWindsockActor::StepCloth(double Dt)
{
    const double Speed = Wind.Size2D();
    // The hoop swings into the wind like a vane: slowly in light air.
    const double Error = Speed > 0.05 ? FMath::FindDeltaAngleRadians(HoopYaw, FMath::Atan2(Wind.Y, Wind.X)) : 0.0;
    const double Pull = 0.9 * Speed * Speed;
    HoopYawRate = (HoopYawRate + Dt * Pull * Error) / (1.0 + Dt * (1.0 + 1.3 * Speed));
    HoopYaw = FMath::UnwindRadians(HoopYaw + Dt * HoopYawRate);

    Fill += (FMath::Clamp(Speed / FullWindMs, 0.0, 1.0) - Fill) * (1.0 - FMath::Exp(-Dt / 0.4));
    FlutterPhase += Dt * UE_DOUBLE_TWO_PI * (0.25 + 0.24 * Speed);

    const FVector Root = AlongEnu() * HoopReachM;
    FVector Before[Links + 1];
    for (int32 I = 0; I <= Links; ++I) Before[I] = Node[I];
    Node[0] = Root;
    for (int32 I = 1; I <= Links; ++I)
    {
        // The far end stays folded in light wind, so it catches less air and hangs more.
        const double Open = 1.0 - 0.6 * (1.0 - Fill) * I / Links;
        const double Drag = Open * DragOverWeight * Gravity / (FullWindMs * FullWindMs) *
                            (Wind - NodeVelocity[I]).Size() + 0.5;
        // Implicit in the velocity: stable in any wind.
        NodeVelocity[I] =
            (NodeVelocity[I] + Dt * (Drag * Wind - Gravity * FVector::UpVector)) / (1.0 + Dt * Drag);
        Node[I] += Dt * NodeVelocity[I];
    }
    constexpr double LinkM = SockLengthM / Links;
    for (int32 Pass = 0; Pass < 12; ++Pass)
    {
        for (int32 I = 1; I <= Links; ++I)
        {
            const FVector Gap = Node[I] - Node[I - 1];
            const double Length = Gap.Size();
            if (Length < UE_KINDA_SMALL_NUMBER) continue;
            const FVector Fix = Gap * ((Length - LinkM) / Length);
            if (I > 1)
            {
                Node[I - 1] += 0.5 * Fix;
                Node[I] -= 0.5 * Fix;
            }
            else
            {
                Node[I] -= Fix;
            }
        }
    }
    // The hoop and the width of the tube keep the cloth from bending sharply.
    const double Bend = FMath::DegreesToRadians(27.0);
    FVector Last = AlongEnu();
    for (int32 I = 1; I <= Links; ++I)
    {
        FVector Direction = (Node[I] - Node[I - 1]).GetSafeNormal(UE_SMALL_NUMBER, Last);
        const double Angle = FMath::Acos(FMath::Clamp(FVector::DotProduct(Last, Direction), -1.0, 1.0));
        if (Angle > Bend)
        {
            const FVector Off = (Direction - Last * FVector::DotProduct(Last, Direction))
                                    .GetSafeNormal(UE_SMALL_NUMBER, -FVector::UpVector);
            Direction = Last * FMath::Cos(Bend) + Off * FMath::Sin(Bend);
            Node[I] = Node[I - 1] + Direction * LinkM;
        }
        Last = Direction;
    }
    for (int32 I = 1; I <= Links; ++I) NodeVelocity[I] = (Node[I] - Before[I]) / Dt;
    SockDirection = (Node[Links] - Node[0]).GetSafeNormal();
}

// A tapered tube of sewn bands around the chain. Where the wind does not fill it, it falls flat and folds.
void AWindSimWindsockActor::DrawSock()
{
    static const FColor Orange = WindSimGear::Linear(FColor(238, 84, 16));
    static const FColor White = WindSimGear::Linear(FColor(226, 223, 214));
    constexpr int32 Rows = Bands * RowsPerBand;

    const FVector Along = AlongEnu();
    const FVector Across(-Along.Y, Along.X, 0.0);
    const auto Part = [](int32 R) { return (R / RowsPerBand + BandRows[R % RowsPerBand]) / Bands; };
    // Waves that run down the cloth and grow towards the free end.
    const double Strength = FMath::Clamp(Wind.Size() / FullWindMs, 0.0, 1.5);
    const auto Centre = [&](double S) {
        const double T = S * Links;
        const int32 I = FMath::Clamp(FMath::FloorToInt32(T), 0, Links - 1);
        const FVector In = I == 0 ? Along * (SockLengthM / Links) : (Node[I + 1] - Node[I - 1]) * 0.5;
        const FVector Out = I + 1 == Links ? Node[Links] - Node[Links - 1] : (Node[I + 2] - Node[I]) * 0.5;
        const double Size = Strength * S * FMath::Sqrt(S);
        const double Slow = 0.75 + 0.25 * FMath::Sin(0.31 * FlutterPhase);
        return FMath::CubicInterp(Node[I], In, Node[I + 1], Out, T - I) +
               Across * (Size * Slow * (0.055 * FMath::Sin(FlutterPhase - 4.2 * S) + 0.025 * FMath::Sin(1.73 * FlutterPhase - 7.0 * S))) +
               FVector::UpVector * (Size * (0.03 * FMath::Sin(1.31 * FlutterPhase - 5.1 * S)));
    };

    TArray<FVector, TInlineAllocator<Rows>> Middle, Side, Top;
    FVector Reference = Across;
    for (int32 R = 0; R < Rows; ++R)
    {
        const double S = Part(R);
        const FVector Direction = S < 1.0e-6 ? Along
            : (Centre(FMath::Min(S + 0.01, 1.0)) - Centre(FMath::Max(S - 0.01, 0.0))).GetSafeNormal();
        Reference = (Reference - Direction * FVector::DotProduct(Reference, Direction)).GetSafeNormal(1.0e-6, Across);
        Middle.Add(Centre(S));
        Side.Add(Reference);
        Top.Add(FVector::CrossProduct(Direction, Reference));
    }

    WindSimGear::FMeshBuf M;
    const auto Point = [&](int32 R, int32 K) {
        const double S = Part(R);
        const double A = UE_DOUBLE_TWO_PI * (K % Sides) / Sides;
        const double Radius = FMath::Lerp(MouthRadiusM, TailRadiusM, S);
        // The wind fills the sock from the mouth. The hoop keeps the first centimetres open.
        const double Filled = FMath::Clamp(1.9 * Fill - 0.9 * S * (1.0 - Fill), 0.0, 1.0);
        const double Open = FMath::Lerp(1.0, Filled, FMath::SmoothStep(0.0, 0.3, S));
        const double Thin = FMath::Lerp(0.24, 1.0, Open);
        const double Wide = FMath::Sqrt(2.0 - Thin * Thin); // Same length of cloth around
        const double Folds = 0.11 * (1.0 - Open) * FMath::Sin(5.0 * A + 3.0 * S) +
                             0.05 * (1.0 - Open) * FMath::Sin(9.0 * A - 5.0 * S);
        const double Ripple = 0.035 * Strength * S * FMath::Sin(3.0 * A + 14.0 * S - 2.3 * FlutterPhase);
        // The hems are tighter than the cloth between them.
        const double Billow = 0.035 * FMath::Sin(UE_DOUBLE_PI * BandRows[R % RowsPerBand]);
        const double Out = Radius * (1.0 + Folds + Ripple + Billow);
        return ToUe(Middle[R] + Side[R] * (Out * Wide * FMath::Cos(A)) + Top[R] * (Out * Thin * FMath::Sin(A)));
    };
    const auto Colour = [&](int32 R, int32) {
        const FColor Cloth = (R / RowsPerBand) % 2 == 0 ? Orange : White;
        const int32 Row = R % RowsPerBand;
        const bool bHem = Row == 0 || Row == RowsPerBand - 1;
        return bHem ? FColor(Cloth.R * 0.6, Cloth.G * 0.6, Cloth.B * 0.6) : Cloth;
    };
    M.AddGrid(Rows, Sides + 1, Point, [&](int32 R) { return ToUe(Middle[R]); }, Colour, true);

    if (bSockCreated)
    {
        Sock->UpdateMeshSection(0, M.V, M.N, M.UV, M.C, M.Tangents());
        return;
    }
    SetSection(*Sock, M);
    bSockCreated = true;
}
