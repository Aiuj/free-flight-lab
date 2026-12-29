#pragma once

#include "CoreMinimal.h"
#include "GameFramework/HUD.h"
#include "WindSimHUD.generated.h"

class AActor;
class AWindSimFlightPawn;
class UTextRenderComponent;

UCLASS()
class WINDSIMUE_API AWindSimHUD : public AHUD
{
    GENERATED_BODY()

public:
    virtual void DrawHUD() override;

    /** Sharp text on the scaled canvas. Hides AHUD::DrawText. */
    void DrawText(const FString& Text, const FLinearColor& Color, float X, float Y, UFont* Font = nullptr, float Scale = 1.0f);

    void RequestRepositionVrPanel();
    void ToggleTelemetryHud() { bShowTelemetryHud = !bShowTelemetryHud; }
    void HandleMenuClick(AWindSimFlightPawn* FlightPawn, float MouseX, float MouseY);

private:
    void DrawP1FlightHud(const AWindSimFlightPawn* FlightPawn, float Fps, const FString& GpuName, const FString& RhiName);
    /** Main menu, page of the site or controllers (WindSimPages). */
    void DrawPage(AWindSimFlightPawn* FlightPawn);
    /** Names above the pins of the map: the sites, or the launches of the selected one. */
    void DrawMapLabels(const struct FWindSimPainter& P, AWindSimFlightPawn* FlightPawn);
    void DrawRotorAlert(const AWindSimFlightPawn* FlightPawn);
    /** What the colours in the air mean, for what is shown now. */
    void DrawLegend(const AWindSimFlightPawn* FlightPawn, float BottomY);
    /** One line, shrunk to fit MaxW. */
    void DrawFit(const FString& Text, const FLinearColor& Color, float X, float Y, float MaxW, float SizePx);
    bool GetUiMouse(float& X, float& Y) const;
    void DrawInteractiveMenu(AWindSimFlightPawn* FlightPawn);
    void DrawP0SmokeHud(float Fps, const FString& GpuName, const FString& RhiName);
    void UpdateVrWorldPanel(const FString& PanelText);

    // Cached layout metrics for desktop menu & intro page mouse click hit-testing
    float MenuBoxX = 0.0f;
    float MenuBoxY = 0.0f;
    float MenuBoxW = 0.0f;
    float MenuRowsStartY = 0.0f;
    float MenuRowH = 34.0f;
    // The pages are laid out for a screen 1080 px high, and scaled to the real one.
    float UiScale = 1.0f;

    float SmoothedFrameTimeMs = 11.1f;
    bool bShowTelemetryHud = true;

    UPROPERTY(Transient)
    TObjectPtr<AActor> VrPanelActor = nullptr;

    UPROPERTY(Transient)
    TObjectPtr<UTextRenderComponent> VrTextComp = nullptr;

    bool bVrPanelPlaced = false;
};
