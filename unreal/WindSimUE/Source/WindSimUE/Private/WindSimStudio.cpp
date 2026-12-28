#include "WindSimStudio.h"

#include "Components/PointLightComponent.h"
#include "Components/SceneCaptureComponent2D.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/Texture2D.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "ProceduralMeshComponent.h"
#include "UObject/ConstructorHelpers.h"
#include "WindSimCanopyComponent.h"
#include "WindSimGearMesh.h"
#include "WindSimHarnessComponent.h"

namespace
{
    constexpr float FovDeg = 28.0f;
    constexpr int32 PictureHeight = 1200;
    /** Controllers are drawn this much larger than life, to share the lights of the wing. */
    constexpr double ControllerScale = 40.0;

    // --- Quest 3 controller, left hand (the right one is its mirror image): origin in the middle of the
    // round face, x to the front, y to the right, z up, in cm. The places of the controls were compared
    // with the Touch model of the engine, which still has the ring of the Quest 2.
    constexpr double TouchSideCm = 4.9;
    const FVector TouchMiddle(-1.3, 0.0, -4.2);
    const FVector TouchStick(0.55, -0.95, 0.0), TouchHigh(0.45, 1.05, 0.0), TouchLow(-0.85, 0.65, 0.0), TouchMenu(-1.25, -0.75, 0.0);
    const FVector TouchTrigger(2.75, 0.0, -1.55), TouchGrip(-0.75, 1.65, -3.6);
    constexpr double TouchStickUp = 1.15, TouchButtonUp = 0.27;

    // --- Gamepad, x to the front, y to the right, z up, in cm. A generic shape, no brand.
    struct FPadSlice
    {
        double Front, Back, Half; // Outline along x, half thickness
    };

    FPadSlice PadSlice(double Y)
    {
        // Side, front edge, back edge, half thickness
        static const double Keys[][4] = {{0.0, 3.30, -2.50, 1.55}, {2.0, 3.40, -2.60, 1.62}, {3.4, 3.45, -3.30, 1.75},
                                         {4.6, 3.35, -5.30, 1.85}, {5.6, 3.00, -6.60, 1.85}, {6.6, 2.10, -6.90, 1.70},
                                         {7.4, 0.60, -6.30, 1.30}, {7.9, -1.60, -4.90, 0.55}, {8.0, -2.90, -3.70, 0.05}};
        constexpr int32 Last = UE_ARRAY_COUNT(Keys) - 1;
        Y = FMath::Clamp(FMath::Abs(Y), 0.0, 8.0);
        int32 I = 0;
        while (I + 1 < Last && Y > Keys[I + 1][0]) ++I;
        const auto Tangent = [&](int32 K, int32 C)
        {
            const int32 A = FMath::Max(K - 1, 0), B = FMath::Min(K + 1, Last);
            return K == 0 ? 0.0 : (Keys[B][C] - Keys[A][C]) / (Keys[B][0] - Keys[A][0]);
        };
        const double Span = Keys[I + 1][0] - Keys[I][0], T = (Y - Keys[I][0]) / Span;
        const auto At = [&](int32 C) { return FMath::CubicInterp(Keys[I][C], Tangent(I, C) * Span, Keys[I + 1][C], Tangent(I + 1, C) * Span, T); };
        return {At(1), At(2), FMath::Max(At(3), 0.02)};
    }

    /** The grips bend down towards the player. */
    double PadBend(double X) { return -0.045 * FMath::Square(FMath::Max(0.0, 0.5 - X)); }
    constexpr double PadPower = 0.62;

    double PadTop(double X, double Y)
    {
        const FPadSlice S = PadSlice(Y);
        const double Along = FMath::Min(1.0, FMath::Abs(X - 0.5 * (S.Front + S.Back)) / (0.5 * (S.Front - S.Back)));
        return PadBend(X) + S.Half * FMath::Pow(1.0 - FMath::Pow(Along, 2.0 / PadPower), 0.5 * PadPower);
    }

    FVector OnPad(double X, double Y, double Above = 0.0) { return FVector(X, Y, PadTop(X, Y) + Above); }

    // Places of the controls on the gamepad
    constexpr double StickLift = 1.25;
    const FVector2D PadStick[2] = {{1.0, -4.7}, {-1.35, 2.35}};
    const FVector2D PadCross(-1.35, -2.35);
    const FVector2D PadFace(1.0, 4.7);
    constexpr double FaceStep = 1.12;

    void AddLathe(WindSimGear::FMeshBuf& Buf, const FVector& At, const TArray<FVector2D>& Profile, const FColor& Col)
    {
        constexpr int32 Sides = 40;
        Buf.AddGrid(
            Profile.Num(), Sides + 1,
            [&](int32 R, int32 K)
            {
                const double A = UE_DOUBLE_TWO_PI * (K % Sides) / Sides;
                return At + FVector(FMath::Cos(A) * Profile[R].X, FMath::Sin(A) * Profile[R].X, Profile[R].Y);
            },
            [&](int32 R) { return At + FVector(0.0, 0.0, Profile[R].Y - (R > 0 && R + 1 == Profile.Num() ? 0.5 : 0.0)); },
            [&](int32, int32) { return Col; }, true);
    }
}

AWindSimStudio::AWindSimStudio()
{
    PrimaryActorTick.bCanEverTick = false;
    SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("Studio")));

    PilotFrame = CreateDefaultSubobject<USceneComponent>(TEXT("PilotFrame"));
    PilotFrame->SetupAttachment(RootComponent);
    Canopy = CreateDefaultSubobject<UWindSimCanopyComponent>(TEXT("StudioCanopy"));
    Canopy->SetupAttachment(PilotFrame);
    Harness = CreateDefaultSubobject<UWindSimHarnessComponent>(TEXT("StudioHarness"));
    Harness->SetupAttachment(PilotFrame);

    for (int32 I = 0; I < 2; ++I)
    {
        TouchPivot[I] = CreateDefaultSubobject<USceneComponent>(I == 0 ? TEXT("LeftTouchPivot") : TEXT("RightTouchPivot"));
        TouchPivot[I]->SetupAttachment(RootComponent);
        TouchPivot[I]->SetRelativeLocation(FVector(0.0, (I == 0 ? -1.0 : 1.0) * TouchSideCm * ControllerScale, 0.0));
        TouchPivot[I]->SetRelativeScale3D(FVector(ControllerScale));
        TouchMesh[I] = CreateDefaultSubobject<UProceduralMeshComponent>(I == 0 ? TEXT("LeftTouch") : TEXT("RightTouch"));
        TouchMesh[I]->SetupAttachment(TouchPivot[I]);
        TouchMesh[I]->SetRelativeLocation(-TouchMiddle);
    }
    GamepadMesh = CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("Gamepad"));
    GamepadMesh->SetupAttachment(RootComponent);
    GamepadMesh->SetRelativeScale3D(FVector(ControllerScale * 1.12));

    Camera = CreateDefaultSubobject<USceneCaptureComponent2D>(TEXT("StudioCamera"));
    Camera->SetupAttachment(RootComponent);
    Camera->FOVAngle = FovDeg;
    Camera->bCaptureEveryFrame = false;
    Camera->bCaptureOnMovement = false;
    Camera->bAlwaysPersistRenderingState = true;
    Camera->CaptureSource = SCS_FinalColorHDR; // No tone curve: the backdrop keeps the colour of the page
    Camera->PrimitiveRenderMode = ESceneCapturePrimitiveRenderMode::PRM_UseShowOnlyList;
    // Same picture whatever the hour and the sky of the site.
    Camera->ShowFlags.SetAtmosphere(false);
    Camera->ShowFlags.SetFog(false);
    Camera->ShowFlags.SetVolumetricFog(false);
    Camera->ShowFlags.SetCloud(false);
    Camera->ShowFlags.SetSkyLighting(false);
    Camera->ShowFlags.SetMotionBlur(false);
    Camera->ShowFlags.SetBloom(false);
    Camera->ShowFlags.SetEyeAdaptation(true);
    Camera->PostProcessBlendWeight = 1.0f;
    FPostProcessSettings& Look = Camera->PostProcessSettings;
    Look.bOverride_AutoExposureMethod = true;
    Look.AutoExposureMethod = AEM_Manual;
    Look.bOverride_AutoExposureApplyPhysicalCameraExposure = true;
    Look.AutoExposureApplyPhysicalCameraExposure = false;
    Look.bOverride_AutoExposureBias = true;
    Look.AutoExposureBias = 0.0f;
    Look.bOverride_VignetteIntensity = true;
    Look.VignetteIntensity = 0.0f;
    Look.bOverride_FilmGrainIntensity = true;
    Look.FilmGrainIntensity = 0.0f;

    static ConstructorHelpers::FObjectFinderOptional<UStaticMesh> Plane(TEXT("/Engine/BasicShapes/Plane.Plane"));
    Backdrop = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Backdrop"));
    Backdrop->SetupAttachment(Camera);
    Backdrop->SetStaticMesh(Plane.Get());
    Backdrop->SetRelativeRotation(FRotator(90.0, 0.0, 0.0));

    // Key, fill and rim, on their own lighting channel: the sun of the site does not reach the studio.
    struct FLamp { const TCHAR* Name; FVector At; float Power; FLinearColor Color; };
    const FLamp Lamps[] = {{TEXT("Key"), FVector(-1500.0, -1100.0, 1500.0), 4.4f, FLinearColor(1.0f, 0.95f, 0.88f)},
                           {TEXT("Fill"), FVector(-1600.0, 1500.0, 100.0), 2.0f, FLinearColor(0.75f, 0.87f, 1.0f)},
                           {TEXT("Rim"), FVector(1500.0, 500.0, 1300.0), 3.0f, FLinearColor(0.82f, 0.92f, 1.0f)},
                           {TEXT("Under"), FVector(-500.0, 0.0, -1500.0), 1.2f, FLinearColor(0.8f, 0.9f, 1.0f)}};
    for (const FLamp& Lamp : Lamps)
    {
        auto* Light = CreateDefaultSubobject<UPointLightComponent>(Lamp.Name);
        Light->SetupAttachment(RootComponent);
        Light->SetRelativeLocation(Lamp.At);
        Light->bUseInverseSquaredFalloff = false;
        Light->LightFalloffExponent = 0.01f;
        Light->AttenuationRadius = 20000.0f;
        Light->Intensity = Lamp.Power;
        Light->SetLightColor(Lamp.Color);
        Light->SetCastShadows(false);
        Light->SetLightingChannels(false, true, false);
    }
}

void AWindSimStudio::Show(EWindSimStudioSubject NewSubject)
{
    if (Subject == NewSubject) return;
    Subject = NewSubject;
    bJump = true;
    SinceTurnedS = 1000.0f;
    AgeS = 0.0f;
    const bool bTouch = Subject == EWindSimStudioSubject::Touch, bPad = Subject == EWindSimStudioSubject::Gamepad;
    if (bPad && GamepadMesh->GetNumSections() == 0) BuildGamepad();
    if (bTouch && TouchMesh[0]->GetNumSections() == 0) BuildTouch();
    Canopy->SetCanopyVisible(Subject == EWindSimStudioSubject::Pilot);
    Harness->SetHarnessVisible(Subject == EWindSimStudioSubject::Pilot);
    for (UProceduralMeshComponent* Mesh : TouchMesh) Mesh->SetVisibility(bTouch);
    GamepadMesh->SetVisibility(bPad);
    if (Subject == EWindSimStudioSubject::None) return;

    if (Backdrop->GetMaterial(0) == nullptr || !Backdrop->GetMaterial(0)->IsA<UMaterialInstanceDynamic>())
    {
        if (UMaterialInterface* Unlit = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Generated/Equipment/M_VarioScreen.M_VarioScreen")))
        {
            // Lighter in the middle, close to the colour of the panels at the edge.
            constexpr int32 N = 128;
            UTexture2D* Glow = UTexture2D::CreateTransient(N, N, PF_B8G8R8A8);
            Glow->SRGB = true;
            FTexture2DMipMap& Mip = Glow->GetPlatformData()->Mips[0];
            auto* Pixels = static_cast<FColor*>(Mip.BulkData.Lock(LOCK_READ_WRITE));
            for (int32 I = 0; I < N * N; ++I)
            {
                const FVector2D At((I % N + 0.5) / N - 0.5, (I / N + 0.5) / N - 0.5);
                const float Middle = FMath::Square(FMath::Clamp(1.0f - 1.9f * static_cast<float>(At.Size()), 0.0f, 1.0f));
                Pixels[I] = FMath::Lerp(FLinearColor(FColor(28, 40, 51)), FLinearColor(FColor(92, 122, 146)), Middle).ToFColor(true);
            }
            Mip.BulkData.Unlock();
            Glow->UpdateResource();
            auto* Sheet = UMaterialInstanceDynamic::Create(Unlit, this);
            Sheet->SetTextureParameterValue(TEXT("ScreenTexture"), Glow);
            Sheet->SetScalarParameterValue(TEXT("Brightness"), 1.0f);
            Backdrop->SetMaterial(0, Sheet);
        }
    }
    DressForStudio();
}

void AWindSimStudio::DressForStudio()
{
    Camera->ShowOnlyComponents.Reset();
    TInlineComponentArray<UPrimitiveComponent*> Parts(this);
    for (UPrimitiveComponent* Part : Parts)
    {
        Part->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        Part->SetLightingChannels(false, true, false);
        Part->SetVisibleInSceneCaptureOnly(true);
        Part->SetCastShadow(false);
        Camera->ShowOnlyComponents.Add(Part);
    }
}

void AWindSimStudio::SetEquipment(const FWindSimGliderVisualSpec& Wing, const FWindSimHarnessSpec& HarnessSpec, EWindSimPilotGender Gender)
{
    if (WingId == Wing.Id && HarnessId == HarnessSpec.Id && GenderShown == static_cast<int32>(Gender)) return;
    if (WingId != Wing.Id) Canopy->ApplyGliderSpec(Wing);
    if (HarnessId != HarnessSpec.Id) Harness->ApplyHarnessSpec(HarnessSpec);
    if (GenderShown != static_cast<int32>(Gender)) Harness->SetPilotGender(Gender);
    WingId = Wing.Id;
    HarnessId = HarnessSpec.Id;
    GenderShown = static_cast<int32>(Gender);
    // In flight, hands on the brakes, seen from outside.
    Canopy->UpdateVisualState(0.16f, 0.16f, 0.0f, EWindSimFlightPhase::Airborne, 1.0f);
    Harness->UpdateHarnessState(100.0f, 0.0f, 0.0f, EWindSimFlightPhase::Airborne, Canopy->GetBrakeTogglePosition(-1.0),
                                Canopy->GetBrakeTogglePosition(1.0), true);
    DressForStudio(); // Another pilot can bring new parts
}

void AWindSimStudio::SetAspect(float NewAspect)
{
    NewAspect = FMath::Clamp(NewAspect, 0.3f, 3.0f);
    if (Picture != nullptr && FMath::Abs(NewAspect - Aspect) < 0.01f) return;
    Aspect = NewAspect;
    if (Picture == nullptr)
    {
        Picture = NewObject<UTextureRenderTarget2D>(this);
        Picture->RenderTargetFormat = RTF_RGBA16f;
        Picture->ClearColor = FLinearColor::Black;
        Picture->InitAutoFormat(FMath::RoundToInt32(PictureHeight * Aspect), PictureHeight);
        Camera->TextureTarget = Picture;
    }
    else
    {
        Picture->ResizeTarget(FMath::RoundToInt32(PictureHeight * Aspect), PictureHeight);
    }
    bJump = true;
}

void AWindSimStudio::Turn(float Yaw, float Pitch)
{
    YawDeg += Yaw;
    PitchDeg = FMath::Clamp(PitchDeg + Pitch, -45.0f, 45.0f);
    SinceTurnedS = 0.0f;
}

void AWindSimStudio::Advance(float DeltaSeconds)
{
    // -WindSimTurn=yaw,pitch holds the model still for a review shot.
    FString Held, HeldYaw, HeldPitch;
    if (FParse::Value(FCommandLine::Get(), TEXT("WindSimTurn="), Held, false) && Held.Split(TEXT(","), &HeldYaw, &HeldPitch))
    {
        YawDeg = FCString::Atof(*HeldYaw);
        PitchDeg = FCString::Atof(*HeldPitch);
        SinceTurnedS = 0.0f;
    }
    AgeS += DeltaSeconds;
    SinceTurnedS += DeltaSeconds;
    const float Ease = bJump ? 1.0f : 1.0f - FMath::Exp(-DeltaSeconds / 0.35f);
    const bool bPilot = Subject == EWindSimStudioSubject::Pilot;
    if (SinceTurnedS > 4.0f)
    {
        if (bPilot)
        {
            YawDeg = bJump ? 215.0f : YawDeg + 9.0f * DeltaSeconds; // Seen from the front quarter
            PitchDeg *= 1.0f - Ease;
        }
        else
        {
            // The controllers only sway, so that the labels stay easy to follow.
            const float Slow = bJump ? 1.0f : 1.0f - FMath::Exp(-DeltaSeconds / 1.2f);
            YawDeg = FMath::Lerp(FMath::UnwindDegrees(YawDeg), 7.0f * FMath::Sin(0.5f * AgeS), Slow);
            PitchDeg = FMath::Lerp(PitchDeg, 3.0f * FMath::Sin(0.37f * AgeS), Slow);
        }
    }

    // Height of the middle of the picture, and what it must show.
    double WantedUp = 0.0, High = 0.0, Wide = 0.0;
    double LookDown = 4.0;
    if (bPilot)
    {
        switch (Focus)
        {
            case EWindSimStudioFocus::Wing: WantedUp = 560.0; High = 420.0; Wide = 880.0; LookDown = -10.0; break;
            case EWindSimStudioFocus::Pilot: WantedUp = -35.0; High = 215.0; Wide = 300.0; break;
            default: WantedUp = 330.0; High = 980.0; Wide = 900.0; break;
        }
        PilotFrame->SetRelativeRotation(FRotator(0.0, YawDeg, 0.0));
    }
    else
    {
        LookDown = 64.0;
        High = 14.5 * ControllerScale;
        Wide = Subject == EWindSimStudioSubject::Touch ? 18.0 * ControllerScale : 21.0 * ControllerScale;
        const FRotator Hand(PitchDeg, YawDeg, 0.0);
        for (USceneComponent* Pivot : TouchPivot) Pivot->SetRelativeRotation(Hand);
        GamepadMesh->SetRelativeRotation(Hand);
        GamepadMesh->SetRelativeLocation(Hand.RotateVector(FVector(1.7, 0.0, 0.0) * GamepadMesh->GetRelativeScale3D()));
    }
    FocusUpCm = FMath::Lerp(FocusUpCm, WantedUp, static_cast<double>(Ease));
    SizeCm = FMath::Lerp(SizeCm, FMath::Max(Wide, High * Aspect), static_cast<double>(Ease)); // Width of the view at the model
    bJump = false;

    const double DistanceCm = 0.5 * SizeCm / FMath::Tan(FMath::DegreesToRadians(0.5 * FovDeg));
    const FRotator Look(-LookDown + (bPilot ? PitchDeg : 0.0), 0.0, 0.0);
    Camera->SetRelativeLocationAndRotation(FVector(0.0, 0.0, FocusUpCm) - Look.Vector() * DistanceCm, Look);
    const double BehindCm = DistanceCm + 1500.0;
    const double SheetCm = 2.0 * BehindCm * FMath::Tan(FMath::DegreesToRadians(0.5 * FovDeg));
    Backdrop->SetRelativeLocation(FVector(BehindCm, 0.0, 0.0));
    Backdrop->SetRelativeScale3D(FVector(1.04 * SheetCm / FMath::Min(1.0f, Aspect) / 100.0, 1.04 * SheetCm / FMath::Min(1.0f, Aspect) / 100.0, 1.0));
}

void AWindSimStudio::Film()
{
    if (Picture != nullptr && Subject != EWindSimStudioSubject::None) Camera->CaptureScene();
}

FVector2D AWindSimStudio::ToPicture(const FVector& WorldCm) const
{
    const FVector At = Camera->GetComponentTransform().InverseTransformPositionNoScale(WorldCm);
    const double Tan = FMath::Tan(FMath::DegreesToRadians(0.5 * FovDeg));
    const double Depth = FMath::Max(1.0, At.X);
    return FVector2D(0.5 + 0.5 * At.Y / (Depth * Tan), 0.5 - 0.5 * At.Z * Aspect / (Depth * Tan));
}

TArray<FVector> AWindSimStudio::GetTouchPointsCm()
{
    // On the left model: trigger, high button, stick (tilt, then click), low button, grip, menu.
    // The right one is its mirror image, without the menu button.
    const FVector Up(0.0, 0.0, 1.0);
    const FVector Left[] = {TouchTrigger + FVector(0.75, 0.0, 0.60), TouchHigh + FVector(0.0, -0.47, 0.15), TouchStick + FVector(0.55, 0.0, TouchStickUp),
                            TouchStick + TouchStickUp * Up, TouchLow + FVector(0.0, -0.47, 0.15), TouchGrip + FVector(0.0, 0.35, 0.0), TouchMenu + 0.12 * Up};
    TArray<FVector> Out(Left, UE_ARRAY_COUNT(Left));
    for (int32 I = 0; I < 6; ++I) Out.Add(Left[I] * FVector(1.0, -1.0, 1.0));
    return Out;
}

TArray<FVector> AWindSimStudio::GetGamepadPointsCm()
{
    // Beside the letters, not on them
    const FVector High = OnPad(PadFace.X + FaceStep, PadFace.Y, 0.2) + FVector(0.0, 0.5, 0.0), Low = OnPad(PadFace.X - FaceStep, PadFace.Y, 0.2) + FVector(0.0, 0.5, 0.0);
    const FVector Look = OnPad(PadStick[1].X, PadStick[1].Y, StickLift);
    return {FVector(4.55, -5.1, 0.1), FVector(3.3, -5.7, 1.1), OnPad(PadStick[0].X, PadStick[0].Y, StickLift), OnPad(PadCross.X, PadCross.Y, 0.35), OnPad(1.0, -1.25, 0.1),
            FVector(4.55, 5.1, 0.1), FVector(3.3, 5.7, 1.1), High, Low, Look + FVector(0.0, 0.6, 0.0), Look - FVector(0.5, 0.0, 0.0)};
}

TArray<FVector2D> AWindSimStudio::GetControlPoints() const
{
    TArray<FVector2D> Out;
    if (Subject == EWindSimStudioSubject::Touch)
    {
        const TArray<FVector> Points = GetTouchPointsCm();
        for (int32 I = 0; I < Points.Num(); ++I) Out.Add(ToPicture(TouchMesh[I < 7 ? 0 : 1]->GetComponentTransform().TransformPosition(Points[I])));
    }
    else if (Subject == EWindSimStudioSubject::Gamepad)
    {
        for (const FVector& Point : GetGamepadPointsCm()) Out.Add(ToPicture(GamepadMesh->GetComponentTransform().TransformPosition(Point)));
    }
    return Out;
}

TArray<TPair<FString, FVector2D>> AWindSimStudio::GetButtonNames() const
{
    TArray<TPair<FString, FVector2D>> Out;
    if (Subject == EWindSimStudioSubject::Touch)
    {
        const TCHAR* Names[2][2] = {{TEXT("Y"), TEXT("X")}, {TEXT("B"), TEXT("A")}};
        for (int32 Hand = 0; Hand < 2; ++Hand)
        {
            for (int32 Low = 0; Low < 2; ++Low)
            {
                const FVector At = (Low == 0 ? TouchHigh : TouchLow) * FVector(1.0, Hand == 0 ? 1.0 : -1.0, 1.0) + FVector(0.0, 0.0, TouchButtonUp);
                Out.Add({Names[Hand][Low], ToPicture(TouchMesh[Hand]->GetComponentTransform().TransformPosition(At))});
            }
        }
    }
    if (Subject != EWindSimStudioSubject::Gamepad) return Out;
    const auto Add = [&](const TCHAR* Name, const FVector& At) { Out.Add({Name, ToPicture(GamepadMesh->GetComponentTransform().TransformPosition(At))}); };
    Add(TEXT("Y"), OnPad(PadFace.X + FaceStep, PadFace.Y, 0.35));
    Add(TEXT("A"), OnPad(PadFace.X - FaceStep, PadFace.Y, 0.35));
    Add(TEXT("X"), OnPad(PadFace.X, PadFace.Y - FaceStep, 0.35));
    Add(TEXT("B"), OnPad(PadFace.X, PadFace.Y + FaceStep, 0.35));
    Add(TEXT("LB"), FVector(3.5, -4.4, 1.25));
    Add(TEXT("RB"), FVector(3.5, 4.4, 1.25));
    return Out;
}

void AWindSimStudio::BuildGamepad()
{
    using WindSimGear::Linear;
    const FColor Body = Linear(FColor(176, 184, 196)), Dark = Linear(FColor(62, 68, 78)), Grey = Linear(FColor(112, 120, 134));
    WindSimGear::FMeshBuf Shell, Parts;

    // The body: a rounded section for each y, with the grips bent down.
    constexpr int32 Rows = 81, Sides = 48;
    const auto SideOf = [](int32 R) { return 8.0 * FMath::Sin(UE_DOUBLE_HALF_PI * (2.0 * R / (Rows - 1) - 1.0)); };
    Shell.AddGrid(
        Rows, Sides + 1,
        [&](int32 R, int32 K)
        {
            const double Y = SideOf(R), A = UE_DOUBLE_TWO_PI * (K % Sides) / Sides;
            const FPadSlice S = PadSlice(Y);
            const auto Shape = [](double V) { return FMath::Sign(V) * FMath::Pow(FMath::Abs(V), PadPower); };
            const double X = 0.5 * (S.Front + S.Back) + 0.5 * (S.Front - S.Back) * Shape(FMath::Cos(A));
            return FVector(X, Y, PadBend(X) + S.Half * Shape(FMath::Sin(A)));
        },
        [&](int32 R)
        {
            const FPadSlice S = PadSlice(SideOf(R));
            const double X = 0.5 * (S.Front + S.Back);
            return FVector(X, SideOf(R), PadBend(X));
        },
        [&](int32, int32) { return Body; }, true);

    for (const FVector2D& At : PadStick)
    {
        const FVector Foot = OnPad(At.X, At.Y);
        AddLathe(Parts, Foot, {{1.55, -0.5}, {1.55, 0.10}, {1.45, 0.20}, {1.25, 0.14}, {1.10, -0.05}, {0.01, -0.10}}, Dark);
        AddLathe(Parts, Foot, {{0.55, -0.1}, {0.50, 0.75}, {0.95, 0.90}, {1.06, 1.02}, {1.04, 1.20}, {0.92, 1.28}, {0.75, 1.20}, {0.01, 1.14}}, Grey);
    }
    // Cross
    AddLathe(Parts, OnPad(PadCross.X, PadCross.Y), {{1.40, -0.5}, {1.40, 0.05}, {1.30, 0.10}, {0.01, 0.04}}, Dark);
    Parts.AddRounded(OnPad(PadCross.X, PadCross.Y, 0.12), FVector(1.12, 0.36, 0.24), FQuat::Identity, 0.3f, Grey);
    Parts.AddRounded(OnPad(PadCross.X, PadCross.Y, 0.12), FVector(0.36, 1.12, 0.24), FQuat::Identity, 0.3f, Grey);
    // A, B, X, Y in the usual colours
    const struct { FVector2D Step; FColor Col; } Face[] = {{{-1.0, 0.0}, FColor(52, 150, 78)}, {{0.0, 1.0}, FColor(190, 58, 52)},
                                                          {{0.0, -1.0}, FColor(44, 104, 190)}, {{1.0, 0.0}, FColor(206, 158, 40)}};
    for (const auto& B : Face)
    {
        const FVector2D At = PadFace + B.Step * FaceStep;
        AddLathe(Parts, OnPad(At.X, At.Y), {{0.50, -0.4}, {0.50, 0.20}, {0.44, 0.30}, {0.25, 0.35}, {0.01, 0.36}}, Linear(B.Col));
    }
    for (const double Side : {-1.0, 1.0})
    {
        AddLathe(Parts, OnPad(1.0, 1.25 * Side), {{0.36, -0.3}, {0.36, 0.08}, {0.28, 0.14}, {0.01, 0.15}}, Grey);
        // Bumper on the edge, trigger ahead of it
        Parts.AddRounded(FVector(2.95, 4.4 * Side, 0.78), FVector(0.85, 1.75, 0.50), FQuat(FVector::UpVector, 0.10 * Side), 0.45f, Grey);
        Parts.AddRounded(FVector(3.65, 4.7 * Side, -0.35), FVector(1.15, 1.05, 0.85), FQuat(FVector::UpVector, 0.10 * Side), 0.55f, Dark);
    }
    AddLathe(Parts, OnPad(2.35, 0.0), {{0.62, -0.3}, {0.62, 0.06}, {0.54, 0.12}, {0.01, 0.14}}, Linear(FColor(150, 200, 215)));

    Moulded(GamepadMesh, {&Shell, &Parts});
}

void AWindSimStudio::BuildTouch()
{
    using WindSimGear::Linear;
    const FColor White = Linear(FColor(226, 228, 230)), Black = Linear(FColor(44, 47, 53)), Grey = Linear(FColor(92, 98, 108));
    // The body from the rim of the face down to the end of the handle: middle, then half length and half width.
    struct FRing { FVector At; double Long, Wide; };
    static const FRing Rings[] = {{{0.00, 0.00, 0.00}, 2.30, 2.30},    {{-0.02, 0.00, -0.35}, 2.52, 2.50}, {{-0.12, -0.03, -1.10}, 2.50, 2.42},
                                  {{-0.45, -0.12, -2.20}, 2.10, 2.05}, {{-1.05, -0.25, -3.60}, 1.75, 1.62}, {{-1.85, -0.38, -5.40}, 1.62, 1.45},
                                  {{-2.70, -0.45, -7.30}, 1.62, 1.45}, {{-3.35, -0.48, -8.80}, 1.42, 1.28}, {{-3.68, -0.50, -9.60}, 0.85, 0.75},
                                  {{-3.75, -0.50, -9.78}, 0.02, 0.02}};
    TArray<FVector> Middles, Sizes;
    for (const FRing& Ring : Rings)
    {
        Middles.Add(Ring.At);
        Sizes.Add(FVector(Ring.Long, Ring.Wide, 0.0));
    }
    constexpr int32 PerSpan = 6, Sides = 48;
    for (int32 Hand = 0; Hand < 2; ++Hand)
    {
        const FVector Mirror(1.0, Hand == 0 ? 1.0 : -1.0, 1.0);
        WindSimGear::FMeshBuf Shell, Parts;
        const auto Middle = [&](int32 R) { return WindSimGear::SplineAt(Middles, static_cast<float>(R) / PerSpan); };
        Shell.AddGrid(
            (Middles.Num() - 1) * PerSpan + 1, Sides + 1,
            [&](int32 R, int32 K)
            {
                const double A = UE_DOUBLE_TWO_PI * (K % Sides) / Sides;
                const FVector Size = WindSimGear::SplineAt(Sizes, static_cast<float>(R) / PerSpan);
                // The sections lean with the handle further down.
                const double Lean = FMath::DegreesToRadians(24.0) * FMath::SmoothStep(0.8, 4.0, -Middle(R).Z);
                const FVector Front(FMath::Cos(Lean), 0.0, -FMath::Sin(Lean));
                return (Middle(R) + Front * (FMath::Max(Size.X, 0.02) * FMath::Cos(A)) + FVector(0.0, FMath::Max(Size.Y, 0.02) * FMath::Sin(A), 0.0)) * Mirror;
            },
            [&](int32 R) { return Middle(R) * Mirror + FVector(0.0, 0.0, R == 0 ? -0.5 : R + 1 == (Middles.Num() - 1) * PerSpan + 1 ? 0.5 : 0.0); },
            [&](int32, int32) { return White; }, true);

        AddLathe(Parts, FVector::ZeroVector, {{2.31, -0.10}, {2.26, 0.03}, {2.15, 0.06}, {0.01, 0.06}}, Black);
        const FVector Stick = TouchStick * Mirror;
        AddLathe(Parts, Stick, {{1.02, 0.0}, {1.02, 0.11}, {0.94, 0.14}, {0.80, 0.08}, {0.01, 0.07}}, Grey);
        AddLathe(Parts, Stick, {{0.42, 0.0}, {0.38, 0.62}, {0.70, 0.78}, {0.80, 0.90}, {0.78, 1.08}, {0.68, TouchStickUp}, {0.52, 1.07}, {0.01, 1.02}}, Grey);
        for (const FVector& Button : {TouchHigh, TouchLow})
        {
            AddLathe(Parts, Button * Mirror, {{0.47, 0.0}, {0.47, 0.17}, {0.41, 0.25}, {0.25, TouchButtonUp}, {0.01, TouchButtonUp}}, Grey);
        }
        // Menu on the left, the button of the system on the right
        AddLathe(Parts, TouchMenu * Mirror, {{0.27, 0.0}, {0.27, 0.10}, {0.21, 0.13}, {0.01, 0.13}}, Grey);
        Parts.AddRounded(TouchTrigger * Mirror, FVector(1.00, 0.92, 1.05), FQuat(FVector::RightVector, -0.35), 0.6f, Black);
        Parts.AddRounded(TouchGrip * Mirror, FVector(0.95, 0.42, 0.72), FQuat(FVector::RightVector, 0.42), 0.55f, Black);
        Moulded(TouchMesh[Hand], {&Shell, &Parts});
    }
}

void AWindSimStudio::Moulded(UProceduralMeshComponent* Mesh, TConstArrayView<WindSimGear::FMeshBuf*> Bufs)
{
    UMaterialInterface* Base = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Generated/Equipment/M_HarnessFabric.M_HarnessFabric"));
    int32 Section = 0;
    for (WindSimGear::FMeshBuf* Buf : Bufs)
    {
        Mesh->CreateMeshSection(Section, Buf->V, Buf->T, Buf->N, Buf->UV, Buf->C, Buf->Tangents(), false);
        if (Base != nullptr)
        {
            auto* Plastic = UMaterialInstanceDynamic::Create(Base, this);
            Plastic->SetScalarParameterValue(TEXT("Metallic"), 0.0f);
            Plastic->SetScalarParameterValue(TEXT("Roughness"), Section == 0 ? 0.52f : 0.38f);
            Plastic->SetScalarParameterValue(TEXT("Specular"), 0.45f);
            Plastic->SetScalarParameterValue(TEXT("Weave"), 0.0f);
            Plastic->SetScalarParameterValue(TEXT("Wrinkles"), 0.0f);
            Mesh->SetMaterial(Section, Plastic);
        }
        ++Section;
    }
}
