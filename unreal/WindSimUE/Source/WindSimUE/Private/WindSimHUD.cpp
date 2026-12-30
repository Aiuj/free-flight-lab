#include "WindSimHUD.h"

#include "CanvasItem.h"
#include "CanvasTypes.h"
#include "Camera/CameraActor.h"
#include "Components/TextRenderComponent.h"
#include "Engine/Canvas.h"
#include "Engine/CanvasRenderTarget2D.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "HeadMountedDisplayFunctionLibrary.h"
#include "RHI.h"
#include "WindSimFlightPawn.h"
#include "WindSimRouteActor.h"
#include "WindSimLanguage.h"
#include "WindSimRegionMap.h"
#include "WindSimVarioComponent.h"

#if WINDSIM_WITH_LIBWINDSIM
#include "windsim/capi/windsim.h"
#endif

void AWindSimHUD::RequestRepositionVrPanel()
{
    bVrPanelPlaced = false;
}

void AWindSimHUD::UpdateVrWorldPanel(const FString& PanelText)
{
    UWorld* World = GetWorld();
    if (World == nullptr)
    {
        return;
    }

    if (VrPanelActor == nullptr || !IsValid(VrPanelActor))
    {
        FActorSpawnParameters SpawnParams;
        SpawnParams.ObjectFlags |= RF_Transient;
        SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
        VrPanelActor = World->SpawnActor<AActor>(AActor::StaticClass(), FTransform::Identity, SpawnParams);
        if (VrPanelActor == nullptr)
        {
            return;
        }

        VrTextComp = NewObject<UTextRenderComponent>(VrPanelActor, TEXT("WindSimVrHudText"));
        VrTextComp->SetHorizontalAlignment(EHTA_Center);
        VrTextComp->SetVerticalAlignment(EVRTA_TextCenter);
        VrTextComp->SetWorldSize(7.5f);
        VrTextComp->SetTextRenderColor(FColor(235, 245, 255, 255));
        VrTextComp->SetCastShadow(false);
        VrTextComp->SetMobility(EComponentMobility::Movable);
        VrPanelActor->SetRootComponent(VrTextComp);
        VrTextComp->RegisterComponent();
        bVrPanelPlaced = false;
    }

    if (!bVrPanelPlaced)
    {
        FVector CamLoc = FVector::ZeroVector;
        FRotator CamRot = FRotator::ZeroRotator;
        if (APlayerController* PC = GetOwningPlayerController())
        {
            PC->GetPlayerViewPoint(CamLoc, CamRot);
        }

        FVector ForwardFlat = CamRot.Vector();
        ForwardFlat.Z = 0.0f;
        if (!ForwardFlat.Normalize())
        {
            ForwardFlat = FVector::ForwardVector;
        }

        const FVector PanelLoc = CamLoc + ForwardFlat * 350.0f + FVector(0.0f, 0.0f, -15.0f);
        const FRotator PanelRot = (-ForwardFlat).Rotation();
        VrPanelActor->SetActorLocationAndRotation(PanelLoc, PanelRot);
        bVrPanelPlaced = true;
    }

    if (VrTextComp != nullptr)
    {
        VrTextComp->SetText(FText::FromString(PanelText));
    }
}

void AWindSimHUD::DrawHUD()
{
    Super::DrawHUD();

    if (Canvas == nullptr || GEngine == nullptr)
    {
        return;
    }

    const float DeltaSec = FMath::Max(RenderDelta, 1e-4f);
    const float InstantMs = DeltaSec * 1000.0f;
    SmoothedFrameTimeMs = FMath::Lerp(SmoothedFrameTimeMs, InstantMs, 0.1f);
    const float Fps = (SmoothedFrameTimeMs > 1e-3f) ? (1000.0f / SmoothedFrameTimeMs) : 0.0f;

    const FString RhiName = (GDynamicRHI != nullptr) ? FString(GDynamicRHI->GetName()) : TEXT("UnknownRHI");
    const FString GpuName = GRHIAdapterName.IsEmpty() ? TEXT("Unknown GPU") : GRHIAdapterName;

    if (const APlayerController* PC = GetOwningPlayerController())
    {
        if (AWindSimFlightPawn* FlightPawn = Cast<AWindSimFlightPawn>(PC->GetPawn()))
        {
            const bool bHmdActive = UHeadMountedDisplayFunctionLibrary::IsHeadMountedDisplayEnabled();
            const int32 RealX = Canvas->SizeX, RealY = Canvas->SizeY;
            const bool bIntro = !bHmdActive && (FlightPawn->IsIntroPageOpen() || FlightPawn->IsMenuHelpPageOpen());
            // Same size to the eye on every screen. In flight small windows keep the plain size.
            UiScale = FMath::Max(RealY / 1080.0f, bIntro ? 0.3f : 1.0f);
            Canvas->SizeX = FMath::RoundToInt32(RealX / UiScale);
            Canvas->SizeY = FMath::RoundToInt32(RealY / UiScale);
            Canvas->Canvas->PushRelativeTransform(FScaleMatrix(UiScale));
            ON_SCOPE_EXIT
            {
                Canvas->Canvas->PopTransform();
                Canvas->SizeX = RealX;
                Canvas->SizeY = RealY;
            };
            if (!bHmdActive && FlightPawn->IsPainterPageOpen())
            {
                DrawPage(FlightPawn);
                return;
            }
            if (!bHmdActive) DrawRotorAlert(FlightPawn);
            DrawP1FlightHud(FlightPawn, Fps, GpuName, RhiName);
            if (!bHmdActive && FlightPawn->IsMenuOpen())
            {
                DrawInteractiveMenu(FlightPawn);
            }
            if (!bHmdActive && FlightPawn->IsHeadsetLinkLost() && FlightPawn->IsSimulationPausedForUi())
            {
                DrawRect(FLinearColor(0.62f, 0.08f, 0.08f, 0.95f), 20.0f, 18.0f, Canvas->SizeX - 40.0f, 40.0f);
                DrawText(WS_PRINTF(
                             TEXT("LIAISON CASQUE PERDUE - vol en pause. Reconnectez Quest Link. Fermeture dans %.0f s ([Entree] : reprendre a l'ecran)."), TEXT("HEADSET LINK LOST - flight paused. Reconnect Quest Link. Closing in %.0f s ([Enter]: resume on the screen)."),
                             FlightPawn->GetHeadsetExitCountdownS()),
                         FLinearColor::White, 32.0f, 28.0f, GEngine->GetMediumFont(), 0.95f);
            }
            return;
        }
    }

    DrawP0SmokeHud(Fps, GpuName, RhiName);
}

void AWindSimHUD::DrawP1FlightHud(const AWindSimFlightPawn* FlightPawn, float Fps,
                                  const FString& GpuName, const FString& RhiName)
{
    (void)Fps;
    (void)GpuName;
    (void)RhiName;

    // In stereo VR (OpenXR / Quest 3), the pilot reads the live 3D GPS-vario mounted directly
    // on the cockpit in front of them (and may toggle the optional stereo layer via L-thumbstick).
    if (UHeadMountedDisplayFunctionLibrary::IsHeadMountedDisplayEnabled())
    {
        return;
    }

    const FWindSimTelemetry& T = FlightPawn->GetTelemetry();
    UFont* Font = GEngine->GetMediumFont();
    if (Font == nullptr)
    {
        Font = GEngine->GetSmallFont();
    }

    // --- 0. Subtle Menu Hint Pill (Top-Left, Desktop) ---
    if (!FlightPawn->IsMenuOpen())
    {
        DrawRect(FLinearColor(0.03f, 0.05f, 0.09f, 0.78f), 18.0f, 18.0f, 168.0f, 28.0f);
        DrawText(WsTr(TEXT("[Tab / F1] Menu & Aide"), TEXT("[Tab / F1] Menu & Help")), FLinearColor(0.75f, 0.90f, 1.0f, 0.95f),
                 26.0f, 24.0f, GEngine->GetSmallFont(), 0.92f);
    }

    // --- 1. Modern Large-Screen GPS-Vario Bezel (Bottom-Right, toggleable with [H]) ---
    if (!bShowTelemetryHud)
    {
        UFont* SmallFont = GEngine->GetSmallFont();
        DrawText(WsTr(TEXT("[H] Afficher le vario"), TEXT("[H] Show Vario")), FLinearColor(0.8f, 0.85f, 0.9f, 0.85f), 20.0f, 20.0f, SmallFont, 1.0f);
    }
    else if (const UWindSimVarioComponent* Vario = FlightPawn->GetVarioComponent())
    {
        if (UCanvasRenderTarget2D* VarioRT = Vario->GetRenderTarget(); VarioRT != nullptr && VarioRT->GetResource() != nullptr)
        {
            const bool bZoomed = (FlightPawn->GetVarioZoomMode() != EWindSimVarioZoomMode::CockpitOnly);
            const float ScreenW = bZoomed
                ? FMath::Clamp(Canvas->SizeX * 0.64f, 640.0f, 960.0f)
                : FMath::Clamp(Canvas->SizeX * 0.36f, 360.0f, 520.0f);
            const float ScreenH = ScreenW * (static_cast<float>(UWindSimVarioComponent::ScreenHeight) /
                                             static_cast<float>(UWindSimVarioComponent::ScreenWidth));
            const float BezelPad = bZoomed ? 14.0f : 10.0f;
            const float BoxW = ScreenW + BezelPad * 2.0f;
            const float BoxH = ScreenH + BezelPad * 2.0f + 22.0f;
            const float BoxX = bZoomed ? ((Canvas->SizeX - BoxW) * 0.5f) : (Canvas->SizeX - BoxW - 20.0f);
            const float BoxY = bZoomed ? FMath::Max(60.0f, (Canvas->SizeY - BoxH) * 0.52f) : (Canvas->SizeY - BoxH - 44.0f);

            // Ruggedized matte-black GPS-vario instrument casing
            DrawRect(FLinearColor(0.04f, 0.045f, 0.055f, 0.96f), BoxX, BoxY, BoxW, BoxH);
            const FLinearColor BorderCol = bZoomed ? FLinearColor(0.30f, 0.88f, 1.0f, 0.95f) : FLinearColor(0.18f, 0.22f, 0.28f, 0.90f);
            DrawRect(BorderCol, BoxX, BoxY, BoxW, 2.0f);
            DrawRect(BorderCol, BoxX, BoxY + BoxH - 2.0f, BoxW, 2.0f);
            DrawRect(BorderCol, BoxX, BoxY, 2.0f, BoxH);
            DrawRect(BorderCol, BoxX + BoxW - 2.0f, BoxY, 2.0f, BoxH);

            // Live 1024x640 vario display texture
            FCanvasTileItem ScreenTile(
                FVector2D(BoxX + BezelPad, BoxY + BezelPad),
                VarioRT->GetResource(),
                FVector2D(ScreenW, ScreenH),
                FLinearColor::White);
            ScreenTile.BlendMode = SE_BLEND_Opaque;
            Canvas->DrawItem(ScreenTile);

            // Subtle equipment, zoom & camera caption along bottom bezel lip
            const FString BezelCaption = FString::Printf(
                TEXT("XC-VARIO [%s]  |  %s  |  [F3] Zoom  [%s]"),
                *FlightPawn->GetVarioZoomLabel(),
                *WsName(FlightPawn->GetActiveGliderDisplayName()),
                FlightPawn->IsExternalCameraActive() ? TEXT("DRONE") : WsTr(TEXT("PILOTE"), TEXT("PILOT")));
            DrawFit(BezelCaption, FLinearColor(0.68f, 0.78f, 0.88f, 0.95f),
                    BoxX + BezelPad + 2.0f, BoxY + BezelPad + ScreenH + 5.0f, ScreenW - 4.0f, 18.0f);
        }
    }

    // --- 2. Phase Action Banner (Top-Center, Desktop Guidance when not Airborne) ---
    {
        FString ActionPrompt;
        FLinearColor PromptBg(0.03f, 0.08f, 0.14f, 0.86f);
        FLinearColor PromptFg(0.95f, 0.96f, 0.72f, 1.0f);

        switch (T.FlightPhase)
        {
            case EWindSimFlightPhase::PreLaunch:
                ActionPrompt = WsTr(TEXT("DECOLLAGE : tenez [I] + [Espace] pour gonfler et courir  |  [N] : partir en vol"), TEXT("PRE-LAUNCH: Hold [I] + [Space] to inflate & run for takeoff  |  Press [N] to start Airborne"));
                break;
            case EWindSimFlightPhase::Inflating:
                ActionPrompt = WS_PRINTF(
                    TEXT("GONFLAGE (%.0f%%) : gardez [I] jusqu'a la voile au-dessus de vous, puis tenez [Espace] pour courir"), TEXT("INFLATING (%.0f%%): Keep holding [I] to bring wing overhead, then hold [Space] to run"),
                    T.InflationProgress * 100.0f);
                break;
            case EWindSimFlightPhase::GroundHandling:
                ActionPrompt = WsTr(TEXT("VOILE LEVEE : freinez si elle vous depasse ([S]), puis tenez [Espace] pour courir vers la pente  |  [Gauche/Droite] Tourner"), TEXT("WING OVERHEAD: Brake if it shoots ahead ([S]), then hold [Space] to run downslope  |  [Left/Right] Turn"));
                PromptFg = FLinearColor(0.45f, 0.98f, 0.55f, 1.0f);
                break;
            case EWindSimFlightPhase::LaunchRun:
                ActionPrompt = WsTr(TEXT("COURSE : gardez [Espace] meme si vos pieds retouchent, jusqu'a voler loin de la pente"), TEXT("LAUNCH RUN: Keep holding [Space], even if your feet touch again, until you fly clear of the slope"));
                PromptFg = FLinearColor(0.45f, 0.98f, 0.55f, 1.0f);
                break;
            case EWindSimFlightPhase::LandingRun:
                ActionPrompt = WsTr(TEXT("POSE : courez, puis freins a fond [Q]+[E] pour coucher la voile"), TEXT("LANDED: run, then full brakes [Q]+[E] to lay the wing down"));
                PromptFg = FLinearColor(0.45f, 0.98f, 0.55f, 1.0f);
                break;
            case EWindSimFlightPhase::Landed:
            case EWindSimFlightPhase::Crashed:
            {
                const FString End = FlightPawn->GetFlightEndText();
                ActionPrompt = (End.IsEmpty() ? AWindSimFlightPawn::DescribeLanding(T) : End) + WsTr(TEXT("  |  [R] Redecoller"), TEXT("  |  [R] Take off again"));
                if (FlightPawn->HasCrashed())
                {
                    PromptBg = FLinearColor(0.62f, 0.05f, 0.04f, 0.94f);
                    PromptFg = FLinearColor(1.0f, 0.94f, 0.88f, 1.0f);
                }
                else
                {
                    PromptBg = FLinearColor(0.04f, 0.30f, 0.16f, 0.92f);
                    PromptFg = FLinearColor(0.88f, 1.0f, 0.90f, 1.0f);
                }
                break;
            }
            case EWindSimFlightPhase::Airborne:
            default:
                if (FlightPawn->GetVarioComponent() && !FlightPawn->GetVarioComponent()->GetIncidentText().IsEmpty())
                {
                    ActionPrompt = FlightPawn->GetVarioComponent()->GetIncidentText();
                    PromptBg = FLinearColor(0.62f, 0.08f, 0.08f, 0.92f);
                    PromptFg = FLinearColor(1.0f, 0.94f, 0.45f, 1.0f);
                }
                else if (const FWindSimRotorAlert& Rotor = FlightPawn->GetRotorAlert(); Rotor.Danger != EWindSimRotorDanger::None)
                {
                    ActionPrompt = Rotor.GetText();
                    const bool bAhead = Rotor.Danger == EWindSimRotorDanger::Ahead;
                    PromptBg = bAhead ? FLinearColor(0.50f, 0.25f, 0.02f, 0.92f) : FLinearColor(0.62f, 0.03f, 0.05f, 0.94f);
                    PromptFg = FLinearColor(1.0f, 0.95f, 0.80f, 1.0f);
                }
                else if (T.CanopySurgeDeg >= 14.0f)
                {
                    ActionPrompt = WS_PRINTF(
                        TEXT("ABATTEE (+%.0f deg) ! Temporisez aux freins pour eviter la fermeture !"), TEXT("SURGE (+%.0f deg)! Check it with the brakes to avoid a collapse!"),
                        T.CanopySurgeDeg);
                    PromptBg = FLinearColor(0.54f, 0.24f, 0.04f, 0.90f);
                    PromptFg = FLinearColor(1.0f, 0.92f, 0.48f, 1.0f);
                }
                else if (T.TurbulenceIntensity >= 0.25f)
                {
                    const int32 TurbPct = FMath::RoundToInt(T.TurbulenceIntensity * 100.0f);
                    if (T.TurbulenceZone == EWindSimTurbulenceZone::TerrainRotor)
                    {
                        ActionPrompt = WS_PRINTF(
                            TEXT("ZONE TURBULENTE : ROULEAU DERRIERE LE RELIEF (%d%%) — Danger d'abattees & fermetures !"), TEXT("TURBULENT AREA: ROTOR BEHIND THE RELIEF (%d%%) — risk of surges & collapses!"),
                            TurbPct);
                        PromptBg = FLinearColor(0.55f, 0.06f, 0.18f, 0.88f);
                        PromptFg = FLinearColor(1.0f, 0.82f, 0.86f, 1.0f);
                    }
                    else if (T.TurbulenceZone == EWindSimTurbulenceZone::ThermalLee)
                    {
                        ActionPrompt = WS_PRINTF(
                            TEXT("ZONE TURBULENTE : SOUS LE VENT D'UN THERMIQUE (%d%%) — Pilotez activement !"), TEXT("TURBULENT AREA: IN THE LEE OF A THERMAL (%d%%) — fly actively!"),
                            TurbPct);
                        PromptBg = FLinearColor(0.50f, 0.20f, 0.04f, 0.88f);
                        PromptFg = FLinearColor(1.0f, 0.90f, 0.65f, 1.0f);
                    }
                    else if (T.TurbulenceZone == EWindSimTurbulenceZone::ThermalShear)
                    {
                        ActionPrompt = WS_PRINTF(
                            TEXT("CISAILLEMENT BORD DE THERMIQUE (%d%%) — Gardez du contact aux freins"), TEXT("SHEAR AT THE THERMAL EDGE (%d%%) — keep some brake pressure"),
                            TurbPct);
                        PromptBg = FLinearColor(0.38f, 0.28f, 0.04f, 0.86f);
                        PromptFg = FLinearColor(1.0f, 0.95f, 0.62f, 1.0f);
                    }
                }
                else if (!FlightPawn->GetDescentText(false).IsEmpty())
                {
                    ActionPrompt = FlightPawn->GetDescentText(false);
                }
                else if (FlightPawn->IsRouteJustFinished())
                {
                    ActionPrompt = FlightPawn->GetRouteText();
                    PromptBg = FLinearColor(0.04f, 0.30f, 0.16f, 0.92f);
                    PromptFg = FLinearColor(0.88f, 1.0f, 0.90f, 1.0f);
                }
                break;
        }

        const FString Guidance = FlightPawn->GetGuidanceText(false);
        const bool bEnded = T.FlightPhase == EWindSimFlightPhase::Landed || T.FlightPhase == EWindSimFlightPhase::Crashed;
        if (!Guidance.IsEmpty() && (T.FlightPhase != EWindSimFlightPhase::Airborne || ActionPrompt.IsEmpty() ||
                                    FlightPawn->IsReplaying()))
        {
            // Dangers in the air come first, except in a replay.
            ActionPrompt = bEnded ? Guidance + TEXT("  |  ") + ActionPrompt : Guidance;
            if (!bEnded)
            {
                PromptBg = FLinearColor(0.02f, 0.13f, 0.26f, 0.92f);
                PromptFg = FLinearColor(0.90f, 0.98f, 1.0f, 1.0f);
            }
        }
        if (!ActionPrompt.IsEmpty())
        {
            const float MaxW = Canvas->SizeX - 40.0f;
            float TextW = 0.0f;
            float TextH = 0.0f;
            GetTextSize(ActionPrompt, TextW, TextH, Font, 0.92f);
            const float Scale = 0.92f * FMath::Min(1.0f, (MaxW - 24.0f) / FMath::Max(TextW, 1.0f));
            if (Scale > 0.6f)
            {
                const float BannerW = TextW * Scale / 0.92f + 24.0f;
                const float BannerX = (Canvas->SizeX - BannerW) * 0.5f;
                const float BannerY = 18.0f;
                const float BannerH = 34.0f;
                DrawRect(PromptBg, BannerX, BannerY, BannerW, BannerH);
                DrawText(ActionPrompt, PromptFg, BannerX + 12.0f, BannerY + 8.0f, Font, Scale);
            }
        }
    }

    // --- 3. Keybind Strip (Bottom) ---
    const float StripY = Canvas->SizeY - 32.0f;
    if (!FlightPawn->IsMenuOpen()) DrawLegend(FlightPawn, StripY - 6.0f);
    DrawRect(FLinearColor(0.02f, 0.04f, 0.07f, 0.72f), 20.0f, StripY, Canvas->SizeX - 40.0f, 24.0f);
    DrawFit(WsTr(TEXT("[Tab/F1] Menu et manettes | [F3] Zoom Vario | [Q/E] Freins | [Fleches] Sellette | [I] Gonfler | [Espace] Courir/Accel | [Pg Suiv] Oreilles (bref : gardees) | [Fin] B-stall | [Suppr 1s] Secours | [Y] Aerologie | [O] Traces + Aerologie | [W] Vent | [X/F2] Vue drone | [R] Deco | [H] Vario"), TEXT("[Tab/F1] Menu and controls | [F3] Vario zoom | [Q/E] Brakes | [Arrows] Lean | [I] Inflate | [Space] Run/Speed bar | [Page Down] Ears (short: kept) | [End] B-stall | [Delete 1s] Reserve | [Y] Air | [O] Tracks + Air | [W] Wind | [X/F2] Drone view | [R] Launch | [H] Vario")),
            FLinearColor(0.84f, 0.90f, 0.96f, 1.0f), 28.0f, StripY + 3.0f, Canvas->SizeX - 56.0f, 17.0f);
}

void AWindSimHUD::DrawLegend(const AWindSimFlightPawn* FlightPawn, float BottomY)
{
    struct FEntry
    {
        FString Text;
        FLinearColor Color;
    };
    // One row for the way and one for the air, on the left: the tablet stands on the right.
    TArray<FEntry> WayRow, AirRow;
    const AWindSimRouteActor* Way = FlightPawn->GetTargetActor();
    if (IsValid(Way) && !Way->IsHidden() && !Way->GetTargets().IsEmpty())
    {
        WayRow.Add({WsTr(TEXT("Chemin et but"), TEXT("Way and goal")), FLinearColor(1.0f, 0.0f, 0.35f)});
        if (FlightPawn->GetGuide().IsActive() && !FlightPawn->GetGuide().IsOver())
        {
            WayRow.Add({WsTr(TEXT("Perdre de la hauteur"), TEXT("Lose height")), FLinearColor(0.35f, 0.05f, 1.0f)});
            WayRow.Add({WsTr(TEXT("Finale"), TEXT("Final")), FLinearColor::White});
        }
    }
    if (FlightPawn->IsAerologyVisible())
    {
        AirRow.Add({WsTr(TEXT("Vent"), TEXT("Wind")), FLinearColor(0.30f, 0.75f, 0.95f)});
        AirRow.Add({WsTr(TEXT("Monte le long du relief"), TEXT("Slope lift")), FLinearColor(0.05f, 0.90f, 0.12f)});
        AirRow.Add({WsTr(TEXT("Thermique"), TEXT("Thermal")), FLinearColor(1.0f, 0.42f, 0.0f)});
        AirRow.Add({WsTr(TEXT("Descend"), TEXT("Sink")), FLinearColor(0.12f, 0.22f, 1.0f)});
        AirRow.Add({WsTr(TEXT("Rouleaux"), TEXT("Rotors")), FLinearColor(0.90f, 0.02f, 0.01f)});
    }
    UFont* Font = GEngine->GetMediumFont() ? GEngine->GetMediumFont() : GEngine->GetSmallFont();
    constexpr float RowH = 24.0f, Letter = 17.0f, Swatch = 12.0f;
    for (const TArray<FEntry>* Row : {&AirRow, &WayRow})
    {
        if (Row->IsEmpty()) continue;
        TArray<float> Widths;
        float Total = 16.0f;
        for (const FEntry& E : *Row)
        {
            float W = 0.0f, H = 0.0f;
            GetTextSize(E.Text, W, H, Font, 1.0f);
            Widths.Add(H > 0.0f ? W * Letter / H : 0.0f);
            Total += Widths.Last() + Swatch + 24.0f;
        }
        float X = 20.0f;
        DrawRect(FLinearColor(0.02f, 0.04f, 0.07f, 0.72f), X, BottomY - RowH, Total, RowH);
        X += 16.0f;
        for (int32 I = 0; I < Row->Num(); ++I)
        {
            DrawRect((*Row)[I].Color, X, BottomY - 0.5f * (RowH + Swatch), Swatch, Swatch);
            DrawFit((*Row)[I].Text, FLinearColor(0.90f, 0.95f, 1.0f), X + Swatch + 6.0f, BottomY - RowH + 3.0f, Widths[I] + 1.0f, Letter);
            X += Widths[I] + Swatch + 24.0f;
        }
        BottomY -= RowH + 4.0f;
    }
}

void AWindSimHUD::DrawText(const FString& Text, const FLinearColor& Color, float X, float Y, UFont* Font, float Scale)
{
    // Letters are drawn at their final size instead of being stretched.
    Canvas->Canvas->PushAbsoluteTransform(FMatrix::Identity);
    Super::DrawText(Text, Color, X * UiScale, Y * UiScale, Font, Scale * UiScale);
    Canvas->Canvas->PopTransform();
}

void AWindSimHUD::DrawFit(const FString& Text, const FLinearColor& Color, float X, float Y, float MaxW, float SizePx)
{
    UFont* Font = GEngine->GetMediumFont() ? GEngine->GetMediumFont() : GEngine->GetSmallFont();
    float W = 0.0f, H = 0.0f;
    GetTextSize(Text, W, H, Font, 1.0f);
    if (W <= 0.0f || H <= 0.0f) return;
    DrawText(Text, Color, X, Y, Font, FMath::Min(SizePx / H, MaxW / W));
}

bool AWindSimHUD::GetUiMouse(float& X, float& Y) const
{
    const APlayerController* PC = GetOwningPlayerController();
    if (PC == nullptr || !PC->GetMousePosition(X, Y)) return false;
    X /= UiScale;
    Y /= UiScale;
    return true;
}

namespace
{
    const FLinearColor PanelColor(0.010f, 0.020f, 0.038f, 0.80f);
    const FLinearColor Cyan(0.32f, 0.90f, 1.0f, 1.0f);
    const FLinearColor Orange(1.0f, 0.46f, 0.12f, 1.0f);
    const FLinearColor Amber(0.98f, 0.84f, 0.34f, 1.0f);
}

void AWindSimHUD::DrawRotorAlert(const AWindSimFlightPawn* FlightPawn)
{
    const float Glow = FlightPawn->GetRotorAlert().Glow;
    if (Glow < 0.02f || FlightPawn->IsMenuOpen())
    {
        return;
    }
    // Red screen edge that breathes: seen without reading anything.
    const float Beat = 0.80f + 0.20f * FMath::Sin(5.0f * static_cast<float>(FlightPawn->GetTelemetry().SimTimeS));
    const float W = Canvas->SizeX, H = Canvas->SizeY;
    constexpr int32 Steps = 14;
    const float Band = 0.085f * H / Steps;
    for (int32 I = 0; I < Steps; ++I)
    {
        const float A = 0.75f * Glow * Beat * FMath::Square(1.0f - static_cast<float>(I) / Steps);
        const FLinearColor Red(0.85f, 0.02f, 0.01f, A);
        const float O = I * Band;
        DrawRect(Red, O, O, W - 2.0f * O, Band);
        DrawRect(Red, O, H - O - Band, W - 2.0f * O, Band);
        DrawRect(Red, O, O + Band, Band, H - 2.0f * (O + Band));
        DrawRect(Red, W - O - Band, O + Band, Band, H - 2.0f * (O + Band));
    }
}

void AWindSimHUD::DrawPage(AWindSimFlightPawn* FlightPawn)
{
    if (GEngine == nullptr) return;
    // The page is laid out in points, and drawn at its real size to stay sharp.
    Canvas->Canvas->PushAbsoluteTransform(FMatrix::Identity);
    ON_SCOPE_EXIT { Canvas->Canvas->PopTransform(); };
    FWindSimPainter P;
    P.Canvas = Canvas;
    P.Font = GEngine->GetMediumFont() ? GEngine->GetMediumFont() : GEngine->GetSmallFont();
    P.Size = FVector2D(Canvas->SizeX, Canvas->SizeY);
    P.Scale = UiScale;
    P.Hits = &FlightPawn->GetPageHits();
    P.bVr = FlightPawn->IsVrPageReview();
    float Mx = -1.0f, My = -1.0f;
    if (GetUiMouse(Mx, My))
    {
        P.Pointer = FVector2D(Mx, My);
        FlightPawn->HoverPageAt(P.Pointer / P.Size); // Against the boxes of the last frame
    }
    P.Hits->Reset();
    if (FlightPawn->IsMenuHelpPageOpen())
    {
        WindSimPages::DrawControls(P, *FlightPawn);
        return;
    }
    if (FlightPawn->IsSitePageOpen())
    {
        WindSimPages::DrawSite(P, *FlightPawn);
        return;
    }
    const AWindSimRegionMap* Map = FlightPawn->GetRegionMap();
    if (Map != nullptr && Map->HasRelief())
    {
        DrawMapLabels(P, FlightPawn);
    }
    else
    {
        // Without the relief map (scripts/unreal.ps1 generate-region): a plain night sky.
        constexpr int32 Bands = 18;
        for (int32 I = 0; I < Bands; ++I)
        {
            P.Box(0.0f, I * P.Size.Y / Bands, P.Size.X, P.Size.Y / Bands + 1.0f,
                  FMath::Lerp(FLinearColor(0.016f, 0.028f, 0.056f, 1.0f), FLinearColor(0.045f, 0.088f, 0.135f, 1.0f), I / (Bands - 1.0f)));
        }
    }
    WindSimPages::DrawHome(P, *FlightPawn);
}

void AWindSimHUD::DrawMapLabels(const FWindSimPainter& P, AWindSimFlightPawn* FlightPawn)
{
    const AWindSimRegionMap* Map = FlightPawn->GetRegionMap();
    const APlayerController* PC = GetOwningPlayerController();
    if (PC == nullptr || Map->GetMapCamera() == nullptr || PC->GetViewTarget() != Map->GetMapCamera()) return;
    const TArray<FWindSimSiteOption>& Sites = FlightPawn->GetAvailableSites();
    const bool bWhole = FlightPawn->IsWholeMapShown();
    const int32 Selected = bWhole ? FWindSimSiteOption::PlaceHead(Sites, FlightPawn->GetSelectedSiteIndex())
                                  : FlightPawn->GetSelectedLaunchIndex();
    const TArray<FWindSimPlace>& Launches = FlightPawn->GetSelectedSite().Launches;
    const int32 Count = bWhole ? Sites.Num() : Launches.Num();
    TArray<int32> Order = {Selected}; // The selected one first, so that its label stays above its pin
    for (int32 I = 0; I < Count; ++I) Order.AddUnique(I);
    TArray<FBox2D> Taken;
    for (const int32 I : Order)
    {
        if (I < 0 || I >= Count) continue;
        if (bWhole && FWindSimSiteOption::PlaceHead(Sites, I) != I) continue;
        const FVector S = Canvas->Project(bWhole ? Map->GetPinTopCm(I) : Map->GetLaunchCm(I) + FVector(0.0, 0.0, 26.0));
        const FVector2D At(S.X / UiScale, S.Y / UiScale);
        if (S.Z <= 0.0 || At.X < 0.0 || At.X > P.Size.X || At.Y < 0.0 || At.Y > P.Size.Y) continue;
        const float W = bWhole ? 250.0f : 230.0f, H = 56.0f;
        FBox2D Box(FVector2D(At.X - 0.5f * W, At.Y - H - 18.0f), FVector2D(At.X + 0.5f * W, At.Y - 18.0f));
        for (int32 Try = 0; Try < 8 && Taken.ContainsByPredicate([&](const FBox2D& B) { return B.Intersect(Box); }); ++Try)
        {
            Box = Box.ShiftBy(FVector2D(0.0, -(H + 8.0)));
        }
        Taken.Add(Box);
        const EWindSimHit Kind = bWhole ? EWindSimHit::Site : EWindSimHit::Launch;
        const bool bOnPin = P.Hit(At.X - 20.0f, At.Y - 14.0f, 40.0f, 48.0f, Kind, I);
        const bool bHover = P.Hit(Box.Min.X, Box.Min.Y, W, H, Kind, I) || bOnPin;
        const bool bOn = I == Selected;
        P.Line(At.X, Box.Max.Y, At.X, At.Y, 2.0f, FLinearColor(1.0f, 1.0f, 1.0f, 0.6f));
        P.Round(Box.Min.X, Box.Min.Y, W, H, 8.0f, bHover ? FLinearColor(0.06f, 0.42f, 0.24f, 0.97f) : bOn ? FLinearColor(0.30f, 0.09f, 0.01f, 0.94f) : PanelColor);
        P.Box(Box.Min.X + 8.0f, Box.Max.Y - 3.0f, W - 16.0f, 3.0f, bOn ? Orange : Cyan);
        const int32 N = bWhole ? Sites[I].Launches.Num() : 0;
        P.Text(bWhole ? Sites[I].MenuName() : Launches[I].Name, Box.Min.X + 10.0f, Box.Min.Y + 5.0f, W - 20.0f, 22.0f, FLinearColor::White);
        const FString Download = bWhole ? FlightPawn->GetSiteDownloadText(Sites[I]) : FString();
        P.Text(!Download.IsEmpty() ? Download : bWhole ? WS_PRINTF(TEXT("%d decollage%s"), TEXT("%d launch%s"), N, N > 1 ? WsTr(TEXT("s"), TEXT("es")) : TEXT(""))
                      : WS_PRINTF(TEXT("%.0f m"), TEXT("%.0f m"), Launches[I].UpM),
               Box.Min.X + 10.0f, Box.Min.Y + 30.0f, W - 20.0f, 17.0f, Amber);
    }
}

void AWindSimHUD::DrawInteractiveMenu(AWindSimFlightPawn* FlightPawn)
{
    if (FlightPawn == nullptr || Canvas == nullptr || GEngine == nullptr)
    {
        return;
    }

    UFont* Font = GEngine->GetMediumFont() ? GEngine->GetMediumFont() : GEngine->GetSmallFont();
    UFont* SmallFont = GEngine->GetSmallFont() ? GEngine->GetSmallFont() : Font;

    const bool bForm = FlightPawn->IsMenuFeedbackPageOpen();
    const bool bAero = FlightPawn->IsMenuAerologyPageOpen() || bForm; // Same page: left and right change the rows
    const int32 ItemCount = FlightPawn->GetCurrentMenuItemCount();
    MenuBoxW = bAero ? FMath::Min(680.0f, Canvas->SizeX - 60.0f)
                        : FMath::Min(580.0f, Canvas->SizeX - 60.0f);
    const FString RouteText = bAero || FlightPawn->GetFlightEndText().IsEmpty() ? FString() : FlightPawn->GetRouteText();
    const float RouteH = RouteText.IsEmpty() ? 0.0f : 24.0f;
    MenuRowH = FMath::Clamp((Canvas->SizeY - 140.0f - RouteH) / static_cast<float>(ItemCount), 22.0f, bAero ? 32.0f : 31.0f);
    const float MenuBoxH = 92.0f + RouteH + ItemCount * MenuRowH;
    MenuBoxX = (Canvas->SizeX - MenuBoxW) * 0.5f;
    MenuBoxY = FMath::Max(24.0f, (Canvas->SizeY - MenuBoxH) * 0.45f);
    MenuRowsStartY = MenuBoxY + 54.0f + RouteH;

    // Translucent backdrop + crisp modern card
    DrawRect(FLinearColor(0.01f, 0.015f, 0.025f, 0.52f), 0.0f, 0.0f, Canvas->SizeX, Canvas->SizeY);
    DrawRect(FLinearColor(0.035f, 0.052f, 0.078f, 0.96f), MenuBoxX, MenuBoxY, MenuBoxW, MenuBoxH);
    DrawRect(FLinearColor(0.28f, 0.86f, 1.0f, 0.90f), MenuBoxX, MenuBoxY, MenuBoxW, 3.0f);
    DrawRect(FLinearColor(0.18f, 0.25f, 0.34f, 0.90f), MenuBoxX, MenuBoxY + MenuBoxH - 2.0f, MenuBoxW, 2.0f);
    DrawRect(FLinearColor(0.18f, 0.25f, 0.34f, 0.90f), MenuBoxX, MenuBoxY, 2.0f, MenuBoxH);
    DrawRect(FLinearColor(0.18f, 0.25f, 0.34f, 0.90f), MenuBoxX + MenuBoxW - 2.0f, MenuBoxY, 2.0f, MenuBoxH);

    const FString EndText = bAero ? FString() : FlightPawn->GetFlightEndText();
    if (!EndText.IsEmpty())
    {
        float TextW = 0.0f, TextH = 0.0f;
        GetTextSize(EndText, TextW, TextH, Font, 1.0f);
        DrawText(EndText, FlightPawn->HasCrashed() ? FLinearColor(1.0f, 0.42f, 0.30f, 1.0f) : FLinearColor(0.45f, 0.98f, 0.55f, 1.0f),
                 MenuBoxX + 20.0f, MenuBoxY + 14.0f, Font, FMath::Min(1.15f, (MenuBoxW - 40.0f) / FMath::Max(TextW, 1.0f)));
    }
    else
    {
        DrawText(bForm ? WsTr(TEXT("VOTRE AVIS SUR CE VOL"), TEXT("YOUR OPINION OF THIS FLIGHT")) : bAero ? WsTr(TEXT("CONDITIONS AEROLOGIQUES & METEO"), TEXT("AIR & WEATHER")) : WsTr(TEXT("MENU DE VOL"), TEXT("FLIGHT MENU")),
                 FLinearColor(0.32f, 0.88f, 1.0f, 1.0f), MenuBoxX + 20.0f, MenuBoxY + 14.0f, Font, 1.15f);
    }
    if (!RouteText.IsEmpty())
    {
        float TextW = 0.0f, TextH = 0.0f;
        GetTextSize(RouteText, TextW, TextH, SmallFont, 1.0f);
        DrawText(RouteText, FLinearColor(0.98f, 0.84f, 0.34f, 1.0f), MenuBoxX + 20.0f, MenuBoxY + 44.0f, SmallFont,
                 FMath::Min(1.0f, (MenuBoxW - 40.0f) / FMath::Max(TextW, 1.0f)));
    }
    DrawRect(FLinearColor(0.18f, 0.25f, 0.34f, 0.85f), MenuBoxX + 16.0f, MenuBoxY + 44.0f + RouteH, MenuBoxW - 32.0f, 1.5f);

    // Update hovered row from mouse cursor on Desktop
    {
        float Mx = 0.0f, My = 0.0f;
        if (GetUiMouse(Mx, My) && Mx >= MenuBoxX && Mx <= MenuBoxX + MenuBoxW)
        {
            const int32 HoverIdx = FMath::FloorToInt((My - MenuRowsStartY) / MenuRowH);
            if (HoverIdx >= 0 && HoverIdx < ItemCount)
            {
                FlightPawn->SetMenuSelectedIndex(HoverIdx);
            }
        }
    }

    const int32 Sel = FlightPawn->GetMenuSelectedIndex();
    for (int32 i = 0; i < ItemCount; ++i)
    {
        const float RowY = MenuRowsStartY + static_cast<float>(i) * MenuRowH;
        const bool bSelected = (i == Sel);
        if (bSelected)
        {
            DrawRect(FLinearColor(0.14f, 0.36f, 0.52f, 0.88f), MenuBoxX + 12.0f, RowY, MenuBoxW - 24.0f, MenuRowH - 4.0f);
        }
        else if ((i % 2) == 1)
        {
            DrawRect(FLinearColor(0.05f, 0.075f, 0.11f, 0.55f), MenuBoxX + 12.0f, RowY, MenuBoxW - 24.0f, MenuRowH - 4.0f);
        }

        const FString Label = FlightPawn->GetMenuItemLabel(i);
        const FString Value = FlightPawn->GetMenuItemValue(i);
        const float TextPadY = FMath::Clamp((MenuRowH - 17.0f) * 0.5f, 2.0f, 7.0f);
        DrawText(Label, bSelected ? FLinearColor::White : FLinearColor(0.86f, 0.91f, 0.96f, 1.0f),
                 MenuBoxX + 24.0f, RowY + TextPadY, SmallFont, 0.96f);

        if (!Value.IsEmpty())
        {
            const bool bOn = Value.Contains(WsTr(TEXT("OUI"), TEXT("YES"))) || Value == TEXT("ON");
            const bool bDanger = FlightPawn->IsMenuValueDanger(i);
            const FLinearColor ValCol = (bDanger || FlightPawn->IsMenuConfirmPending(i)) ? FLinearColor(1.0f, 0.52f, 0.36f, 1.0f)
                : (bOn ? FLinearColor(0.28f, 0.96f, 0.48f, 1.0f) : FLinearColor(0.42f, 0.88f, 1.0f, 1.0f));
            float Tw = 0.0f, Th = 0.0f;
            GetTextSize(Value, Tw, Th, SmallFont, 0.94f);
            DrawText(Value, ValCol, MenuBoxX + MenuBoxW - Tw - 24.0f, RowY + TextPadY, SmallFont, 0.94f);
        }
    }

    DrawText(bAero
                 ? WsTr(TEXT("[Haut/Bas] Ligne   [Gauche/Droite ou Clic G/D] Regler   [Entree] Valider   [Esc] Retour"), TEXT("[Up/Down] Row   [Left/Right or click left/right] Adjust   [Enter] Select   [Esc] Back"))
                 : WsTr(TEXT("[Haut/Bas] Naviguer   [Entree / Clic] Selectionner   [Tab / F1 / Esc] Fermer"), TEXT("[Up/Down] Move   [Enter / Click] Select   [Tab / F1 / Esc] Close")),
             FLinearColor(0.62f, 0.74f, 0.86f, 0.95f), MenuBoxX + 20.0f, MenuBoxY + MenuBoxH - 26.0f, SmallFont, 0.86f);
}

void AWindSimHUD::HandleMenuClick(AWindSimFlightPawn* FlightPawn, float MouseX, float MouseY)
{
    if (FlightPawn == nullptr || !FlightPawn->IsMenuOpen())
    {
        return;
    }

    if (FlightPawn->IsPainterPageOpen())
    {
        int32 X = 0, Y = 0;
        if (const APlayerController* PC = GetOwningPlayerController()) PC->GetViewportSize(X, Y);
        if (X > 0 && Y > 0) FlightPawn->PressPageAt(FVector2D(MouseX / X, MouseY / Y));
        return;
    }
    MouseX /= UiScale;
    MouseY /= UiScale;

    const int32 ItemCount = FlightPawn->GetCurrentMenuItemCount();
    if (MouseX >= MenuBoxX && MouseX <= MenuBoxX + MenuBoxW)
    {
        const int32 ClickedIdx = FMath::FloorToInt((MouseY - MenuRowsStartY) / MenuRowH);
        if (ClickedIdx >= 0 && ClickedIdx < ItemCount)
        {
            FlightPawn->SetMenuSelectedIndex(ClickedIdx);
            if ((FlightPawn->IsMenuAerologyPageOpen() && ClickedIdx <= AWindSimFlightPawn::RowAeroLakeBreeze) ||
                     (FlightPawn->IsMenuFeedbackPageOpen() && ClickedIdx <= AWindSimFlightPawn::RowFeedbackTrace))
            {
                // Click on left half of the value zone decreases (-1); right half increases (+1)
                const float MidValueX = MenuBoxX + MenuBoxW * 0.70f;
                FlightPawn->ActionMenuAdjust(MouseX < MidValueX ? -1 : 1);
            }
            else
            {
                FlightPawn->ActionMenuActivate();
            }
        }
    }
}

void AWindSimHUD::DrawP0SmokeHud(float Fps, const FString& GpuName, const FString& RhiName)
{
    FString CApiVersionStr = TEXT("not linked");
#if WINDSIM_WITH_LIBWINDSIM
    uint32_t Major = 0;
    uint32_t Minor = 0;
    uint32_t Patch = 0;
    ws_api_version(&Major, &Minor, &Patch);
    CApiVersionStr = FString::Printf(TEXT("v%u.%u.%u"), Major, Minor, Patch);
#endif

    const bool bHmdActive = UHeadMountedDisplayFunctionLibrary::IsHeadMountedDisplayEnabled();
    const FString HmdStatus = bHmdActive
        ? FString::Printf(TEXT("Active (%s)"), *UHeadMountedDisplayFunctionLibrary::GetHMDDeviceName().ToString())
        : TEXT("Inactive (Desktop)");

    if (bHmdActive)
    {
        const FString VrText = FString::Printf(
            TEXT("Free Flight Lab - Phase 0 VR Check\nlibwindsim C API: %s\nFrame: %.1f FPS (%.2f ms)\nGPU: %s (%s)\nOpenXR: %s\n[Esc] Quit  |  [R] Recenter VR & Panel  |  [WASD] Move"),
            *CApiVersionStr, Fps, SmoothedFrameTimeMs, *GpuName, *RhiName, *HmdStatus);
        UpdateVrWorldPanel(VrText);
        return;
    }

    const float BoxX = 24.0f;
    const float BoxY = 24.0f;
    const float BoxW = 620.0f;
    const float BoxH = 156.0f;
    DrawRect(FLinearColor(0.04f, 0.06f, 0.10f, 0.78f), BoxX, BoxY, BoxW, BoxH);

    UFont* Font = GEngine->GetMediumFont();
    if (Font == nullptr)
    {
        Font = GEngine->GetSmallFont();
    }

    const float TextX = BoxX + 16.0f;
    float TextY = BoxY + 14.0f;
    const float LineStep = 22.0f;

    DrawText(TEXT("Free Flight Lab - Phase 0 Smoke & VR Check"),
             FLinearColor(0.35f, 0.85f, 1.0f, 1.0f), TextX, TextY, Font, 1.15f);
    TextY += LineStep + 4.0f;

    DrawText(FString::Printf(TEXT("libwindsim C API: %s"), *CApiVersionStr),
             FLinearColor::White, TextX, TextY, Font, 1.0f);
    TextY += LineStep;

    DrawText(FString::Printf(TEXT("Frame: %.1f FPS (%.2f ms)"), Fps, SmoothedFrameTimeMs),
             FLinearColor::White, TextX, TextY, Font, 1.0f);
    TextY += LineStep;

    DrawText(FString::Printf(TEXT("GPU / RHI: %s (%s)"), *GpuName, *RhiName),
             FLinearColor::White, TextX, TextY, Font, 1.0f);
    TextY += LineStep;

    DrawText(FString::Printf(TEXT("OpenXR HMD: %s"), *HmdStatus),
             FLinearColor(1.0f, 0.85f, 0.35f, 1.0f),
             TextX, TextY, Font, 1.0f);
    TextY += LineStep;

    DrawText(TEXT("[Esc] Quit  |  [R] Recenter VR  |  [F] Fullscreen  |  [WASD + Mouse] Move"),
             FLinearColor(0.82f, 0.88f, 0.96f, 1.0f), TextX, TextY, Font, 0.95f);
}
