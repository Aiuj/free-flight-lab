#pragma once

#include "CoreMinimal.h"

class AWindSimFlightPawn;
class UCanvas;
class UFont;
class UTexture;
enum class EWindSimVrBrakeMode : uint8;

/** Something on a page that the mouse or the VR pointer can press. */
enum class EWindSimHit : uint8
{
    Row,         // Activate the row
    RowLess,     // Previous value
    RowMore,     // Next value
    Site,        // Pin of a site on the map
    Launch,      // Launch of the selected site on the map
    WholeMap,
    ControlsTab,
    Close,       // Leave the controller page
    Model        // 3D model: hold to turn it
};

struct FWindSimHit
{
    FBox2D Box; // [0, 1] across the page, so that the screen and the headset share it
    EWindSimHit Kind = EWindSimHit::Row;
    int32 Index = 0;
};

/** Device shown on the controller page. */
enum class EWindSimControlsTab : uint8
{
    Quest,
    Gamepad,
    Keyboard,
    Count
};

/** One button of a controller and what it does. */
struct FWindSimControlHelp
{
    FString Button;
    FString Flight; // In the air
    FString Ground; // Before the lift-off. Empty: the same, or nothing
};

/** Draws in page units, whatever the size of the canvas behind. */
struct FWindSimPainter
{
    UCanvas* Canvas = nullptr;
    UFont* Font = nullptr;
    FVector2D Size = FVector2D(1920.0, 1080.0); // Page units
    float Scale = 1.0f;                         // Page units to pixels
    bool bVr = false;
    FVector2D Pointer = FVector2D(-1.0, -1.0);  // Page units
    TArray<FWindSimHit>* Hits = nullptr;

    void Box(float X, float Y, float W, float H, const FLinearColor& Color) const;
    /** Box with round corners. */
    void Round(float X, float Y, float W, float H, float Radius, const FLinearColor& Color) const;
    void Picture(const UTexture* Texture, float X, float Y, float W, float H) const;
    void Disc(float X, float Y, float Radius, const FLinearColor& Color) const;
    void Line(float X0, float Y0, float X1, float Y1, float Thickness, const FLinearColor& Color) const;
    /** One line, H high, shrunk to fit MaxW. Align: -1 left, 0 centre, 1 right. */
    void Text(const FString& Text, float X, float Y, float MaxW, float H, const FLinearColor& Color, int32 Align = -1) const;
    /** Several lines broken at spaces. Returns the y below the last one. */
    float Paragraph(const FString& Text, float X, float Y, float MaxW, float H, const FLinearColor& Color) const;
    /** True when the pointer is over it. */
    bool Hit(float X, float Y, float W, float H, EWindSimHit Kind, int32 Index) const;

private:
    float Width(const FString& Text, float H) const;
};

/** The pages shown before a flight and the controller page, for the screen and the headset. */
namespace WindSimPages
{
    /** The part of the screen that the panels of the main menu leave to the map, in [-1, 1] with y up. */
    FBox2D GetFreeMap(double PageWidth);
    /** Around the map: the pilot and wing in 3D, and the sites or the flight from the chosen one. */
    void DrawHome(const FWindSimPainter& P, const AWindSimFlightPawn& Pawn);
    /** Everything about the flight from the chosen launch. */
    void DrawSite(const FWindSimPainter& P, const AWindSimFlightPawn& Pawn);
    /** 3D models of the controllers with the action of each button. */
    void DrawControls(const FWindSimPainter& P, const AWindSimFlightPawn& Pawn);

    /** Every control of a device, left hand first. BrakeMode changes the triggers and grips of the Quest. */
    TArray<FWindSimControlHelp> GetControls(EWindSimControlsTab Tab, EWindSimVrBrakeMode BrakeMode);
}
