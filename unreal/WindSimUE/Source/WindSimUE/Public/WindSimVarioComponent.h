#pragma once

#include "Components/ActorComponent.h"
#include "CoreMinimal.h"
#include "WindSimSessionAdapter.h"
#include "WindSimVarioComponent.generated.h"

class UCanvas;
class UCanvasRenderTarget2D;
class UTexture2D;

/** Single recorded GPS breadcrumb point for the vario moving map. */
struct FWindSimGpsTrackPoint
{
    double EastM = 0.0;
    double NorthM = 0.0;
    double AltitudeMslM = 0.0;
    float VarioMs = 0.0f;
    double SimTimeS = 0.0;
};

/**
 * Modern large-screen XC GPS-Vario flight computer (inspired by Oudie N / Skytraxx 5 / XCTrack).
 *
 * Purely visual: never mutates simulation state or replay hashes.
 * Renders at 15-20 Hz into a single 1024x640 UCanvasRenderTarget2D that drives BOTH:
 * - The 3D cockpit instrument mounted in front of the pilot on UWindSimHarnessComponent
 * - The desktop corner vario HUD in AWindSimHUD (replacing the old debug text wall)
 *
 * Displays:
 * - Analog climb/sink ladder (-4..+4 m/s), digital instant vario, 20s integrated average vario
 * - Altitude MSL, Altitude AGL (with low-AGL warning), Groundspeed (GS), Airspeed (TAS), Glide Ratio (L/D)
 * - Compass & live wind vector dial + headwind/crosswind
 * - Topographic moving map (cached from libwindsim real IGN terrain with hillshade + 20m contours)
 *   with color-coded live GPS track, Takeoff (TO) and Landing (LZ) waypoints, distance & required L/D
 * - Live forward terrain elevation cross-section profile with projected glide-slope line
 */
UCLASS(ClassGroup = (WindSim), meta = (BlueprintSpawnableComponent))
class WINDSIMUE_API UWindSimVarioComponent : public UActorComponent
{
    GENERATED_BODY()

public:
    static constexpr int32 ScreenWidth = 1024;
    static constexpr int32 ScreenHeight = 640;

    UWindSimVarioComponent();

    /** Initialize the offscreen 1024x640 canvas render target. Safe to call in headless tests. */
    void InitializeRenderTarget();

    /** Rebuild cached topographic terrain elevation grid & shaded relief texture from the active session. */
    void RebuildTerrainCache(const FWindSimSessionAdapter& SessionAdapter);

    /** Rolling air behind the relief around the pilot, shaded red on the moving map. */
    void UpdateLeeZones(const FWindSimSessionAdapter& SessionAdapter);
    int32 GetLeeZoneCount() const { return LeeZones.Num(); }

    /** Clear GPS track and rolling vario statistics (call on session restart). */
    void ResetFlightTrack();

    /** Feed live telemetry and redraw the vario screen at up to 20 Hz. */
    void UpdateVario(float DeltaSeconds,
                     const FWindSimTelemetry& Telemetry,
                     bool bAudioMuted,
                     const FString& TrackingWarningText,
                     float Fps);

    /** Route to draw on the map, with the next turnpoint. Null for none. */
    void SetRoute(const FWindSimRoute* InRoute, const FWindSimRouteProgress& InProgress);
    /** The two lines of the route box, empty without a route. */
    const FString& GetRouteLine1() const { return RouteLine1; }
    const FString& GetRouteLine2() const { return RouteLine2; }

    /** Lookup cached terrain elevation (metres MSL) at world ENU (EastM, NorthM). */
    bool SampleCachedTerrainM(double EastM, double NorthM, float& OutHeightM) const;

    /** Cycle GPS moving-map zoom level: 0 (1x site), 1 (2.5x local), 2 (5x detail), and 3 (12 km across)
     *  on sites with a far area. */
    void CycleMapZoom();
    void SetMapZoomLevel(int32 NewLevel);
    int32 GetMapZoomLevel() const { return MapZoomLevel; }
    float GetMapZoomFactor() const;
    FString GetMapZoomLabel() const;

    UCanvasRenderTarget2D* GetRenderTarget() const { return VarioRenderTarget; }
    bool IsTerrainCacheReady() const { return bTerrainCacheValid; }
    int32 GetGpsTrackPointCount() const { return GpsTrack.Num(); }
    float GetIndicatedVarioMs() const { return LastTelemetry.VarioMs; }
    const FString& GetIncidentText() const { return IncidentText; }
    float GetAverageVarioMs() const { return IntegratedVarioMs; }
    float GetCurrentGlideRatio() const { return CurrentGlideRatio; }

private:
    UFUNCTION()
    void HandleCanvasUpdate(UCanvas* Canvas, int32 Width, int32 Height);

    void DrawTopBar(UCanvas* Canvas, int32 Width) const;
    void DrawLeftInstruments(UCanvas* Canvas) const;
    void DrawMovingMap(UCanvas* Canvas) const;
    void DrawTerrainProfile(UCanvas* Canvas) const;

    static FLinearColor ColorForVario(float VarioMs);
    static FString CardinalFromDegrees(float DegClockwiseFromNorth);

    UPROPERTY(Transient)
    TObjectPtr<UCanvasRenderTarget2D> VarioRenderTarget = nullptr;

    UPROPERTY(Transient)
    TObjectPtr<UTexture2D> TerrainMapTexture = nullptr;

    // GridSize * GridSize heights of the site's map square, from its north-west corner
    TArray<float> CachedTerrainHeightsM;
    int32 GridSize = 0;
    FBox2D MapM = FBox2D(ForceInit);
    FString CachedSiteId; // Of a site with a far area, whose map takes longer to build
    bool bTerrainCacheValid = false;

    // Live flight state snapshot for canvas rendering
    FWindSimTelemetry LastTelemetry;
    bool bLastAudioMuted = false;
    FString LastTrackingWarning;
    FString IncidentText;
    double IncidentUntilS = -1;
    double FilterTimeS = -1;
    double SmoothedRate = 0;
    float PeakLeft = 0;
    float PeakRight = 0;
    float LastFps = 0.0f;

    // Rolling 20-second integrated vario buffer
    struct FVarioSample
    {
        double SimTimeS = 0.0;
        float VarioMs = 0.0f;
    };
    TArray<FVarioSample> VarioWindow;
    float IntegratedVarioMs = 0.0f;
    float PeakClimbMs = 0.0f;
    float PeakClimbDecayTimer = 0.0f;
    float CurrentGlideRatio = 0.0f;

    // Cells of LeeCellM: centre east and north, and intensity
    TArray<FVector> LeeZones;
    double LeeCellM = 0.0;

    // Live GPS track breadcrumbs
    static constexpr int32 MaxTrackPoints = 1200;
    TArray<FWindSimGpsTrackPoint> GpsTrack;
    double LastTrackRecordTimeS = -10.0;
    double LastTrackEastM = 0.0;
    double LastTrackNorthM = 0.0;

    FWindSimRoute Route;
    int32 RouteNext = INDEX_NONE; // INDEX_NONE without a route
    FString RouteLine1;
    FString RouteLine2;

    // GPS moving-map zoom level (0=1.0x, 1=2.5x, 2=5.0x)
    int32 MapZoomLevel = 0;

    // Redraw cadence (20 Hz)
    float RedrawAccumS = 0.0f;
    bool bDirtyCanvas = true;
};
