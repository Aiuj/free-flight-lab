#include "WindSimPages.h"

#include "CanvasItem.h"
#include "CanvasTypes.h"
#include "Engine/Canvas.h"
#include "Engine/Font.h"
#include "WindSimFlightPawn.h"
#include "WindSimLanguage.h"

namespace
{
    const FLinearColor Panel(0.010f, 0.020f, 0.038f, 0.86f);
    const FLinearColor White(1.0f, 1.0f, 1.0f, 1.0f);
    const FLinearColor Cyan(0.32f, 0.90f, 1.0f, 1.0f);
    const FLinearColor Orange(1.0f, 0.46f, 0.12f, 1.0f);
    const FLinearColor Green(0.28f, 0.96f, 0.52f, 1.0f);
    const FLinearColor Amber(0.98f, 0.84f, 0.34f, 1.0f);
    const FLinearColor Red(1.0f, 0.42f, 0.28f, 1.0f);
    const FLinearColor Pale(0.78f, 0.87f, 0.95f, 1.0f);
    const FLinearColor Dim(0.55f, 0.66f, 0.76f, 1.0f);
    constexpr float Margin = 28.0f;
    constexpr float HeaderH = 84.0f;
    constexpr float FooterH = 46.0f;
    using P4 = AWindSimFlightPawn;

    void DrawHeader(const FWindSimPainter& P, const FString& Title, const FString& Sub, float X)
    {
        P.Box(0.0f, 0.0f, P.Size.X, HeaderH - 2.0f, FLinearColor(0.008f, 0.016f, 0.030f, 0.88f));
        P.Box(0.0f, HeaderH - 2.0f, P.Size.X, 2.0f, Cyan);
        P.Text(Title, X, 9.0f, P.Size.X * 0.55f, 40.0f, White);
        P.Text(Sub, X, 52.0f, P.Size.X * 0.55f, 20.0f, Pale);
    }

    void DrawFooter(const FWindSimPainter& P, const FString& Left, const FString& Right = FString())
    {
        const float Y = P.Size.Y - FooterH;
        P.Box(0.0f, Y, P.Size.X, FooterH, FLinearColor(0.008f, 0.016f, 0.030f, 0.88f));
        P.Text(Left, Margin, Y + 13.0f, P.Size.X * (Right.IsEmpty() ? 0.95f : 0.66f), 20.0f, Pale);
        P.Text(Right, P.Size.X * 0.70f, Y + 15.0f, P.Size.X * 0.30f - Margin, 16.0f, Dim, 1);
    }

    /** A line of a page: a button, or a setting with its two arrows. */
    void DrawRow(const FWindSimPainter& P, const P4& Pawn, int32 Row, float X, float Y, float W, float H)
    {
        const bool bGo = Row == P4::RowIntroContinue || Row == P4::RowIntroTakeOff;
        const bool bHover = P.Hit(X, Y, W, H, EWindSimHit::Row, Row);
        const bool bSelected = Row == Pawn.GetMenuSelectedIndex();
        P.Box(X, Y, W, H, bGo ? (bSelected || bHover ? FLinearColor(0.08f, 0.52f, 0.27f, 1.0f) : FLinearColor(0.04f, 0.34f, 0.18f, 1.0f))
                          : bSelected ? FLinearColor(0.08f, 0.28f, 0.44f, 0.98f)
                                      : FLinearColor(0.026f, 0.048f, 0.080f, 0.90f));
        if (bSelected) P.Box(X, Y, 5.0f, H, bGo ? White : Cyan);
        const float TextH = bGo ? 27.0f : 21.0f;
        const float TextY = Y + 0.5f * (H - TextH);
        FString Value = Pawn.GetMenuItemValue(Row);
        if (!P4::IsIntroRowSetting(Row))
        {
            const float LabelW = Value.IsEmpty() ? W - 32.0f : 0.58f * W;
            P.Text(Pawn.GetMenuItemLabel(Row), X + 18.0f, TextY, LabelW - 18.0f, TextH, White);
            P.Text(Value, X + LabelW + 8.0f, Y + 0.5f * (H - 19.0f), W - LabelW - 26.0f, 19.0f, bGo ? FLinearColor(0.92f, 1.0f, 0.72f) : Cyan, 1);
            return;
        }
        Value.RemoveFromStart(TEXT("< "));
        Value.RemoveFromEnd(TEXT(" >"));
        const float LabelW = 0.36f * W;
        P.Text(Pawn.GetMenuItemLabel(Row), X + 18.0f, TextY, LabelW - 22.0f, TextH, bSelected ? White : Pale);
        const float ValueX = X + LabelW;
        const float ArrowW = 38.0f;
        const auto Arrow = [&](float Ax, const TCHAR* Sign, EWindSimHit Kind)
        {
            const bool bOver = P.Hit(Ax, Y, ArrowW, H, Kind, Row);
            P.Box(Ax + 2.0f, Y + 4.0f, ArrowW - 4.0f, H - 8.0f, bOver ? FLinearColor(0.16f, 0.46f, 0.66f, 1.0f) : FLinearColor(0.05f, 0.10f, 0.16f, 1.0f));
            P.Text(Sign, Ax, Y + 0.5f * (H - 24.0f), ArrowW, 24.0f, White, 0);
        };
        Arrow(ValueX, TEXT("<"), EWindSimHit::RowLess);
        Arrow(X + W - ArrowW - 4.0f, TEXT(">"), EWindSimHit::RowMore);
        const bool bDanger = Pawn.IsMenuValueDanger(Row);
        P.Text(Value, ValueX + ArrowW + 8.0f, Y + 0.5f * (H - 20.0f), W - LabelW - 2.0f * ArrowW - 20.0f, 20.0f, bDanger ? Red : Cyan, 0);
    }

    /** Rows under their headings. Returns the y below. */
    float DrawRows(const FWindSimPainter& P, const P4& Pawn, float X, float Y, float W, float MaxH)
    {
        const TArray<int32> Rows = Pawn.GetIntroRows();
        float Units = 0.0f;
        for (const int32 Row : Rows)
        {
            Units += (Row == P4::RowIntroContinue || Row == P4::RowIntroTakeOff ? 1.5f : 1.0f) +
                (P4::GetIntroRowHeading(Row).IsEmpty() ? 0.0f : 0.85f);
        }
        const float Unit = FMath::Min(44.0f, (MaxH - 20.0f) / Units);
        P.Box(X, Y, W, Units * Unit + 20.0f, Panel);
        Y += 10.0f;
        for (const int32 Row : Rows)
        {
            const FString Heading = P4::GetIntroRowHeading(Row);
            if (!Heading.IsEmpty())
            {
                P.Text(Heading, X + 14.0f, Y + 0.30f * Unit, W - 28.0f, 0.48f * Unit, Amber);
                Y += 0.85f * Unit;
            }
            const float H = (Row == P4::RowIntroContinue || Row == P4::RowIntroTakeOff ? 1.5f : 1.0f) * Unit;
            DrawRow(P, Pawn, Row, X + 8.0f, Y, W - 16.0f, H - 4.0f);
            Y += H;
        }
        return Y + 10.0f;
    }

    void DrawHelpLine(const FWindSimPainter& P, const P4& Pawn, float X, float Y, float W)
    {
        const FString Help = P4::GetIntroRowHelp(Pawn.GetMenuSelectedIndex());
        if (Help.IsEmpty()) return;
        P.Box(X, Y, W, 82.0f, Panel);
        P.Box(X, Y, 4.0f, 82.0f, Amber);
        P.Paragraph(Help, X + 18.0f, Y + 10.0f, W - 34.0f, 19.0f, White);
    }

    void DrawCompass(const FWindSimPainter& P, float X, float Y, float R, float WindFromDeg, float LaunchWindDeg, const FLinearColor& WindColor)
    {
        P.Disc(X, Y, R + 3.0f, FLinearColor(0.20f, 0.32f, 0.44f, 1.0f));
        P.Disc(X, Y, R, FLinearColor(0.020f, 0.040f, 0.066f, 1.0f));
        const auto At = [&](float Deg, float Radius)
        {
            const float A = FMath::DegreesToRadians(Deg);
            return FVector2D(X + Radius * FMath::Sin(A), Y - Radius * FMath::Cos(A));
        };
        // Winds that suit the launch: 45 degrees on both sides.
        for (float D = -45.0f; D < 45.0f; D += 5.0f)
        {
            const FVector2D A = At(LaunchWindDeg + D, R - 6.0f), B = At(LaunchWindDeg + D + 5.0f, R - 6.0f);
            P.Line(A.X, A.Y, B.X, B.Y, 9.0f, Green);
        }
        const TCHAR* Names[4] = {TEXT("N"), TEXT("E"), TEXT("S"), WsTr(TEXT("O"), TEXT("W"))};
        for (int32 I = 0; I < 4; ++I)
        {
            const FVector2D C = At(90.0f * I, R - 24.0f);
            P.Text(Names[I], C.X - 12.0f, C.Y - 9.0f, 24.0f, 18.0f, I == 0 ? White : Dim, 0);
        }
        // The arrow blows across the disc, from where the wind comes.
        const FVector2D From = At(WindFromDeg, R - 38.0f), To = At(WindFromDeg + 180.0f, R - 46.0f);
        P.Line(From.X, From.Y, To.X, To.Y, 6.0f, WindColor);
        for (const float Side : {-24.0f, 24.0f})
        {
            const float A = FMath::DegreesToRadians(WindFromDeg + Side);
            P.Line(To.X, To.Y, To.X + 28.0f * FMath::Sin(A), To.Y - 28.0f * FMath::Cos(A), 6.0f, WindColor);
        }
    }

    float DrawBriefing(const FWindSimPainter& P, const P4& Pawn, float X, float Y, float W)
    {
        const FWindSimSiteOption& Site = Pawn.GetSelectedSite();
        const FWindSimPlace& Launch = Pawn.GetSelectedLaunch();
        const FWindSimAerologySettings& Air = Pawn.GetAerologySettings();
        const float WindKmh = Air.BreezeSpeedMs * 3.6f;
        const float Off = FMath::Abs(FMath::FindDeltaAngleDegrees(Air.BreezeFromDeg, Launch.WindFromDeg));
        const bool bTail = Off >= 120.0f && WindKmh >= 8.0f, bStrong = WindKmh >= 24.0f, bCross = Off > 45.0f;
        const FLinearColor Color = bTail || bStrong ? Red : bCross ? Amber : Green;
        P.Box(X, Y, W, 452.0f, Panel);
        P.Text(WsTr(TEXT("LE DECOLLAGE"), TEXT("THE LAUNCH")), X + 18.0f, Y + 14.0f, W - 36.0f, 20.0f, Amber);
        P.Text(FString::Printf(TEXT("%s, %.0f m"), *Launch.Name, Launch.UpM), X + 18.0f, Y + 42.0f, W - 36.0f, 27.0f, White);
        const int32 Nearest = Site.Launches.Num() > 0 && Launch.Name != Site.Launches[0].Name ? Site.FindNearestLanding(Launch.EastM, Launch.NorthM) : 0;
        if (Site.Landings.IsValidIndex(Nearest))
        {
            const FWindSimPlace& Field = Site.Landings[Nearest];
            P.Text(WS_PRINTF(TEXT("Attero %s : %.0f m plus bas, a %.1f km"), TEXT("Landing %s: %.0f m lower, %.1f km away"), *Field.Name, Launch.UpM - Field.UpM,
                                   FVector2D::Distance(FVector2D(Launch.EastM, Launch.NorthM), FVector2D(Field.EastM, Field.NorthM)) / 1000.0),
                   X + 18.0f, Y + 76.0f, W - 36.0f, 20.0f, Pale);
        }
        const float R = 100.0f;
        DrawCompass(P, X + 28.0f + R, Y + 220.0f, R, Air.BreezeFromDeg, Launch.WindFromDeg, WindKmh < 2.0f ? Dim : Color);
        const float Tx = X + 2.0f * R + 56.0f, Tw = W - (2.0f * R + 56.0f) - 18.0f;
        P.Text(FString::Printf(TEXT("%.0f km/h"), WindKmh), Tx, Y + 132.0f, Tw, 44.0f, White);
        P.Paragraph(bTail ? WsTr(TEXT("Vent arriere : impossible de decoller"), TEXT("Tailwind: no take-off possible")) : bStrong ? WsTr(TEXT("Vent fort : pilotes experimentes"), TEXT("Strong wind: experienced pilots"))
                        : bCross ? WsTr(TEXT("Vent de travers : decollage delicat"), TEXT("Crosswind: difficult take-off")) : WsTr(TEXT("Vent favorable au decollage"), TEXT("Good wind for the launch")),
                    Tx, Y + 186.0f, Tw, 21.0f, Color);
        P.Paragraph(WsTr(TEXT("En vert : les vents qui conviennent"), TEXT("In green: the winds that suit")), Tx, Y + 254.0f, Tw, 17.0f, Dim);
        // The simulation has rotors from about 15 km/h in smooth air, 6 km/h otherwise, and strong ones from 23 km/h (ADR-0024).
        const bool bNoRotor = !Air.bRotors || WindKmh < 6.0f ||
            (Air.ThermalMode != EWindSimThermalMode::Free && Air.TurbulenceMode == 0 && WindKmh < 14.4f);
        P.Text(WsTr(TEXT("Derriere le relief :"), TEXT("Behind the relief:")), X + 18.0f, Y + 346.0f, W - 36.0f, 19.0f, Pale);
        P.Text(bNoRotor ? WsTr(TEXT("pas de rouleaux avec ces reglages"), TEXT("no rotors with these settings")) : WindKmh >= 23.0f
                   ? WsTr(TEXT("ROULEAUX FORTS, fermetures graves probables"), TEXT("STRONG ROTORS, bad collapses likely")) : WsTr(TEXT("rouleaux, fermetures possibles"), TEXT("rotors, collapses possible")),
               X + 18.0f, Y + 370.0f, W - 36.0f, 21.0f, bNoRotor ? Green : WindKmh >= 23.0f ? Red : Amber);
        P.Text(WsTr(TEXT("Simulation : ne remplace pas une analyse du site"), TEXT("Simulation: does not replace a real site assessment")), X + 18.0f, Y + 418.0f, W - 36.0f, 16.0f, Dim);
        return Y + 452.0f;
    }

    /** Label with a line to the button it explains. */
    void DrawCallout(const FWindSimPainter& P, const FWindSimControlHelp& C, float X, float Y, float W, FVector2D To, bool bLeft)
    {
        constexpr float H = 78.0f;
        const float Edge = bLeft ? X + W : X;
        P.Line(Edge, Y + 0.5f * H, To.X, To.Y, 2.0f, FLinearColor(0.32f, 0.90f, 1.0f, 0.65f));
        P.Disc(To.X, To.Y, 5.0f, Cyan);
        P.Box(X, Y, W, H, FLinearColor(0.026f, 0.050f, 0.084f, 1.0f));
        P.Box(bLeft ? X + W - 4.0f : X, Y, 4.0f, H, Cyan);
        P.Text(C.Button, X + 14.0f, Y + 6.0f, W - 28.0f, 18.0f, Cyan);
        P.Text(C.Flight, X + 14.0f, Y + 27.0f, W - 28.0f, 21.0f, White);
        if (!C.Ground.IsEmpty()) P.Text(WsTr(TEXT("Au sol : "), TEXT("On the ground: ")) + C.Ground, X + 14.0f, Y + 52.0f, W - 28.0f, 18.0f, Amber);
    }

    const FLinearColor Shell(0.10f, 0.13f, 0.17f, 1.0f);
    const FLinearColor ShellLight(0.17f, 0.21f, 0.27f, 1.0f);
    const FLinearColor Key(0.34f, 0.40f, 0.48f, 1.0f);

    void DrawButton(const FWindSimPainter& P, FVector2D At, float R, const TCHAR* Name)
    {
        P.Disc(At.X, At.Y, R, Key);
        P.Text(Name, At.X - R, At.Y - 10.0f, 2.0f * R, 20.0f, White, 0);
    }

    void DrawStick(const FWindSimPainter& P, FVector2D At, float R)
    {
        P.Disc(At.X, At.Y, R + 8.0f, FLinearColor(0.03f, 0.04f, 0.06f, 1.0f));
        P.Disc(At.X, At.Y, R, Key);
        P.Disc(At.X, At.Y, R - 9.0f, ShellLight);
    }

    /** A Touch controller seen from above. The controls are those of GetControls, in the same order. */
    void DrawTouch(const FWindSimPainter& P, const TArray<FWindSimControlHelp>& All, int32 First, float X, float Y, bool bLeft)
    {
        const float S = bLeft ? 1.0f : -1.0f; // The right controller is the mirror image
        const auto At = [&](float Dx, float Dy) { return FVector2D(X + S * Dx, Y + Dy); };
        const FVector2D Trigger = At(-20.0f, -132.0f), Grip = At(-88.0f, 40.0f);
        P.Line(Trigger.X - 34.0f, Trigger.Y, Trigger.X + 34.0f, Trigger.Y, 34.0f, Key);
        P.Line(Grip.X, Grip.Y - 40.0f, Grip.X, Grip.Y + 40.0f, 30.0f, Key);
        P.Line(X, Y + 30.0f, X - S * 26.0f, Y + 250.0f, 104.0f, Shell);
        P.Disc(X - S * 26.0f, Y + 250.0f, 52.0f, Shell);
        P.Disc(X, Y, 112.0f, Shell);
        P.Disc(X, Y, 100.0f, ShellLight);
        const FVector2D Stick = At(-34.0f, -18.0f), Low = At(40.0f, 26.0f), High = At(52.0f, -34.0f), Menu = At(4.0f, 66.0f);
        DrawStick(P, Stick, 34.0f);
        DrawButton(P, Low, 19.0f, bLeft ? TEXT("X") : TEXT("A"));
        DrawButton(P, High, 19.0f, bLeft ? TEXT("Y") : TEXT("B"));
        P.Disc(Menu.X, Menu.Y, 10.0f, Key);
        const float W = 0.25f * P.Size.X;
        const float Lx = bLeft ? Margin : P.Size.X - Margin - W;
        const FVector2D Targets[] = {Trigger, High, Stick, At(-34.0f, -4.0f), Low, Grip, Menu};
        for (int32 I = 0; I < 7 && All.IsValidIndex(First + I); ++I)
        {
            if (!All[First + I].Button.IsEmpty()) DrawCallout(P, All[First + I], Lx, 176.0f + 86.0f * I, W, Targets[I], bLeft);
        }
    }

    void DrawGamepad(const FWindSimPainter& P, const TArray<FWindSimControlHelp>& All)
    {
        const float X = 0.5f * P.Size.X, Y = 420.0f;
        for (const float S : {-1.0f, 1.0f})
        {
            P.Line(X + S * 120.0f, Y - 118.0f, X + S * 200.0f, Y - 118.0f, 40.0f, Key); // Triggers
            P.Line(X + S * 100.0f, Y - 88.0f, X + S * 214.0f, Y - 88.0f, 22.0f, ShellLight);
            P.Line(X + S * 160.0f, Y, X + S * 232.0f, Y + 170.0f, 110.0f, Shell);
            P.Disc(X + S * 232.0f, Y + 170.0f, 55.0f, Shell);
            P.Disc(X + S * 160.0f, Y, 100.0f, Shell);
        }
        P.Box(X - 160.0f, Y - 84.0f, 320.0f, 176.0f, Shell);
        const FVector2D LeftStick(X - 170.0f, Y - 20.0f), RightStick(X + 76.0f, Y + 58.0f), Pad(X - 78.0f, Y + 58.0f), Face(X + 168.0f, Y - 20.0f);
        DrawStick(P, LeftStick, 34.0f);
        DrawStick(P, RightStick, 34.0f);
        P.Box(Pad.X - 34.0f, Pad.Y - 11.0f, 68.0f, 22.0f, Key);
        P.Box(Pad.X - 11.0f, Pad.Y - 34.0f, 22.0f, 68.0f, Key);
        DrawButton(P, Face + FVector2D(0.0, 36.0), 17.0f, TEXT("A"));
        DrawButton(P, Face + FVector2D(36.0, 0.0), 17.0f, TEXT("B"));
        DrawButton(P, Face + FVector2D(-36.0, 0.0), 17.0f, TEXT("X"));
        DrawButton(P, Face + FVector2D(0.0, -36.0), 17.0f, TEXT("Y"));
        P.Disc(X - 34.0f, Y - 24.0f, 9.0f, Key);
        P.Disc(X + 34.0f, Y - 24.0f, 9.0f, Key);
        const FVector2D Targets[] = {{X - 160.0f, Y - 118.0f}, {X - 157.0f, Y - 88.0f}, LeftStick, Pad, {X - 34.0f, Y - 24.0f},
                                     {X + 160.0f, Y - 118.0f}, {X + 157.0f, Y - 88.0f}, Face + FVector2D(0.0, -36.0), Face + FVector2D(0.0, 36.0), RightStick};
        const float W = 0.25f * P.Size.X;
        for (int32 I = 0; I < 10 && All.IsValidIndex(I); ++I)
        {
            const bool bLeft = I < 5;
            DrawCallout(P, All[I], bLeft ? Margin : P.Size.X - Margin - W, 196.0f + 96.0f * (I % 5), W, Targets[I], bLeft);
        }
        if (All.IsValidIndex(10)) DrawCallout(P, All[10], X - 0.5f * W, 700.0f, W, RightStick, true);
    }

    void DrawKeyboard(const FWindSimPainter& P, const TArray<FWindSimControlHelp>& All)
    {
        const int32 PerColumn = FMath::DivideAndRoundUp(All.Num(), 2);
        const float W = 0.5f * (P.Size.X - 3.0f * Margin);
        for (int32 I = 0; I < All.Num(); ++I)
        {
            const float X = Margin + (I / PerColumn) * (W + Margin), Y = 176.0f + 66.0f * (I % PerColumn);
            P.Box(X, Y, W, 60.0f, FLinearColor(0.026f, 0.050f, 0.084f, 1.0f));
            P.Box(X + 8.0f, Y + 9.0f, 0.34f * W, 42.0f, ShellLight);
            P.Text(All[I].Button, X + 14.0f, Y + 20.0f, 0.34f * W - 12.0f, 20.0f, White, 0);
            const float Tx = X + 0.34f * W + 24.0f, Tw = 0.66f * W - 36.0f;
            const bool bGround = !All[I].Ground.IsEmpty();
            P.Text(All[I].Flight, Tx, Y + (bGround ? 7.0f : 20.0f), Tw, 21.0f, White);
            if (bGround) P.Text(WsTr(TEXT("Au sol : "), TEXT("On the ground: ")) + All[I].Ground, Tx, Y + 33.0f, Tw, 18.0f, Amber);
        }
    }
}

void FWindSimPainter::Box(float X, float Y, float W, float H, const FLinearColor& Color) const
{
    FCanvasTileItem Tile(FVector2D(X, Y) * Scale, FVector2D(W, H) * Scale, Color);
    Tile.BlendMode = SE_BLEND_Translucent;
    Canvas->DrawItem(Tile);
}

void FWindSimPainter::Disc(float X, float Y, float Radius, const FLinearColor& Color) const
{
    TArray<FCanvasUVTri> Triangles;
    constexpr int32 Sides = 40;
    const FVector2D C = FVector2D(X, Y) * Scale;
    for (int32 I = 0; I < Sides; ++I)
    {
        FCanvasUVTri T;
        const auto At = [&](int32 J)
        {
            const double A = UE_DOUBLE_TWO_PI * J / Sides;
            return C + FVector2D(FMath::Cos(A), FMath::Sin(A)) * Radius * Scale;
        };
        T.V0_Pos = C;
        T.V1_Pos = At(I);
        T.V2_Pos = At(I + 1);
        T.V0_Color = T.V1_Color = T.V2_Color = Color;
        Triangles.Add(T);
    }
    FCanvasTriangleItem Item(Triangles, GWhiteTexture);
    Item.BlendMode = SE_BLEND_Translucent;
    Canvas->DrawItem(Item);
}

void FWindSimPainter::Line(float X0, float Y0, float X1, float Y1, float Thickness, const FLinearColor& Color) const
{
    const FVector2D A = FVector2D(X0, Y0) * Scale, B = FVector2D(X1, Y1) * Scale;
    const FVector2D Along = (B - A).GetSafeNormal();
    const FVector2D Side = FVector2D(-Along.Y, Along.X) * 0.5 * Thickness * Scale;
    TArray<FCanvasUVTri> Triangles;
    Triangles.SetNum(2);
    Triangles[0].V0_Pos = A - Side; Triangles[0].V1_Pos = A + Side; Triangles[0].V2_Pos = B + Side;
    Triangles[1].V0_Pos = A - Side; Triangles[1].V1_Pos = B + Side; Triangles[1].V2_Pos = B - Side;
    for (FCanvasUVTri& T : Triangles) T.V0_Color = T.V1_Color = T.V2_Color = Color;
    FCanvasTriangleItem Item(Triangles, GWhiteTexture);
    Item.BlendMode = SE_BLEND_Translucent;
    Canvas->DrawItem(Item);
}

float FWindSimPainter::Width(const FString& Text, float H) const
{
    float Tw = 0.0f, Th = 0.0f;
    Canvas->StrLen(Font, Text, Tw, Th);
    return Th > 0.0f ? Tw * H / Th : 0.0f;
}

void FWindSimPainter::Text(const FString& Text, float X, float Y, float MaxW, float H, const FLinearColor& Color, int32 Align) const
{
    float Tw = 0.0f, Th = 0.0f;
    if (Text.IsEmpty() || Font == nullptr) return;
    Canvas->StrLen(Font, Text, Tw, Th);
    if (Tw <= 0.0f || Th <= 0.0f) return;
    const float Zoom = FMath::Min(H / Th, MaxW / Tw); // Page units
    const float Free = MaxW - Tw * Zoom;
    const FVector2D At(X + (Align < 0 ? 0.0f : Align == 0 ? 0.5f * Free : Free), Y + 0.5f * (H - Th * Zoom));
    FCanvasTextItem Item(At * Scale, FText::FromString(Text), Font, Color);
    Item.Scale = FVector2D(Zoom, Zoom) * Scale;
    Item.BlendMode = SE_BLEND_Translucent;
    Canvas->DrawItem(Item);
}

float FWindSimPainter::Paragraph(const FString& Text, float X, float Y, float MaxW, float H, const FLinearColor& Color) const
{
    TArray<FString> Words;
    Text.ParseIntoArray(Words, TEXT(" "));
    FString Now;
    for (const FString& Word : Words)
    {
        const FString Next = Now.IsEmpty() ? Word : Now + TEXT(" ") + Word;
        if (!Now.IsEmpty() && Width(Next, H) > MaxW)
        {
            this->Text(Now, X, Y, MaxW, H, Color);
            Y += 1.28f * H;
            Now = Word;
        }
        else
        {
            Now = Next;
        }
    }
    this->Text(Now, X, Y, MaxW, H, Color);
    return Y + 1.28f * H;
}

bool FWindSimPainter::Hit(float X, float Y, float W, float H, EWindSimHit Kind, int32 Index) const
{
    if (Hits != nullptr) Hits->Add({FBox2D(FVector2D(X, Y) / Size, FVector2D(X + W, Y + H) / Size), Kind, Index});
    return Pointer.X >= X && Pointer.X <= X + W && Pointer.Y >= Y && Pointer.Y <= Y + H;
}

void WindSimPages::DrawHome(const FWindSimPainter& P, const AWindSimFlightPawn& Pawn)
{
    DrawHeader(P, TEXT("FREE FLIGHT LAB"), WsTr(TEXT("Simulateur de parapente sur de vrais sites"), TEXT("Paragliding simulator over real sites")), Margin);
    P.Text(Pawn.IsOpeningSite() ? WsTr(TEXT("CHARGEMENT DU SITE..."), TEXT("LOADING THE SITE...")) : Pawn.HasLaunchedOnce() ? WsTr(TEXT("VOL EN PAUSE"), TEXT("FLIGHT PAUSED")) : TEXT(""),
           P.Size.X - 400.0f - Margin, 28.0f, 400.0f, 26.0f, Amber, 1);

    // Welcome
    constexpr float LeftW = 470.0f;
    float Y = HeaderH + 20.0f;
    P.Box(Margin, Y, LeftW, 262.0f, Panel);
    P.Text(WsTr(TEXT("BIENVENUE"), TEXT("WELCOME")), Margin + 18.0f, Y + 14.0f, LeftW - 36.0f, 22.0f, Amber);
    float Ty = P.Paragraph(WsTr(TEXT("Decollez de vrais sites, avec leur relief, leur vent et leurs thermiques. Un vol guide vous accompagne jusqu'a l'atterrissage."), TEXT("Take off from real sites, with their relief, wind and thermals. A guided flight takes you down to the landing.")),
                           Margin + 18.0f, Y + 46.0f, LeftW - 36.0f, 20.0f, White) + 8.0f;
    const TCHAR* Steps[] = {P.bVr ? WsTr(TEXT("Choisissez un site : visez son epingle"), TEXT("Choose a site: point at its pin")) : WsTr(TEXT("Choisissez un site, puis un decollage"), TEXT("Choose a site, then a launch")),
                            WsTr(TEXT("Choisissez le pilote et la voile"), TEXT("Choose the pilot and the wing")), WsTr(TEXT("Preparez le vol : vent, guide, manettes"), TEXT("Prepare the flight: wind, guide, controls"))};
    for (int32 I = 0; I < 3; ++I)
    {
        P.Disc(Margin + 32.0f, Ty + 14.0f, 14.0f, Orange);
        P.Text(FString::FromInt(I + 1), Margin + 18.0f, Ty + 4.0f, 28.0f, 20.0f, White, 0);
        P.Text(Steps[I], Margin + 56.0f, Ty + 4.0f, LeftW - 74.0f, 20.0f, White);
        Ty += 35.0f;
    }
    Y += 276.0f;

    // Sites, with the launches of the chosen one
    const TArray<FWindSimSiteOption>& Sites = Pawn.GetAvailableSites();
    const int32 Shown = FMath::Min(Sites.Num(), 6);
    const FWindSimSiteOption& Selected = Pawn.GetSelectedSite();
    const int32 Launches = !Pawn.IsWholeMapShown() ? FMath::Min(Selected.Launches.Num(), 6) : 0;
    P.Box(Margin, Y, LeftW, 48.0f + 58.0f * Shown + 38.0f * Launches, Panel);
    P.Text(TEXT("SITES"), Margin + 18.0f, Y + 12.0f, 200.0f, 22.0f, Amber);
    if (!Pawn.IsWholeMapShown())
    {
        const bool bOver = P.Hit(Margin + LeftW - 188.0f, Y + 6.0f, 180.0f, 34.0f, EWindSimHit::WholeMap, 0);
        P.Box(Margin + LeftW - 188.0f, Y + 6.0f, 180.0f, 34.0f, bOver ? FLinearColor(0.16f, 0.46f, 0.66f, 1.0f) : FLinearColor(0.05f, 0.10f, 0.16f, 1.0f));
        P.Text(WsTr(TEXT("Toute la carte"), TEXT("Whole map")), Margin + LeftW - 182.0f, Y + 14.0f, 168.0f, 18.0f, White, 0);
    }
    Y += 44.0f;
    for (int32 I = 0; I < Shown; ++I)
    {
        const bool bOn = I == Pawn.GetSelectedSiteIndex();
        const bool bOver = P.Hit(Margin + 8.0f, Y, LeftW - 16.0f, 54.0f, EWindSimHit::Site, I);
        P.Box(Margin + 8.0f, Y, LeftW - 16.0f, 54.0f, bOver ? FLinearColor(0.05f, 0.17f, 0.27f, 0.95f)
                                                 : bOn ? FLinearColor(0.20f, 0.065f, 0.010f, 0.96f) : FLinearColor(0.022f, 0.042f, 0.072f, 0.90f));
        if (bOn) P.Box(Margin + 8.0f, Y, 5.0f, 54.0f, Orange);
        P.Text(Sites[I].DisplayName, Margin + 24.0f, Y + 6.0f, LeftW - 44.0f, 22.0f, White);
        P.Text(WS_PRINTF(TEXT("%s  -  %d decollage%s"), TEXT("%s  -  %d launch%s"), *Sites[I].RegionLabel, Sites[I].Launches.Num(), Sites[I].Launches.Num() > 1 ? WsTr(TEXT("s"), TEXT("es")) : TEXT("")),
               Margin + 24.0f, Y + 31.0f, LeftW - 44.0f, 17.0f, Pale);
        Y += 58.0f;
        for (int32 J = 0; bOn && J < Launches; ++J)
        {
            const bool bChosen = J == Pawn.GetSelectedLaunchIndex() && Pawn.GetSelectedStart() == EWindSimStartKind::Launch;
            const bool bOverLaunch = P.Hit(Margin + 32.0f, Y, LeftW - 40.0f, 34.0f, EWindSimHit::Launch, J);
            P.Box(Margin + 32.0f, Y, LeftW - 40.0f, 34.0f, bOverLaunch ? FLinearColor(0.08f, 0.46f, 0.25f, 1.0f)
                                                          : bChosen ? FLinearColor(0.04f, 0.26f, 0.15f, 1.0f) : FLinearColor(0.022f, 0.042f, 0.072f, 0.90f));
            P.Text(Selected.Launches[J].Name, Margin + 46.0f, Y + 7.0f, 236.0f, 20.0f, White);
            P.Text(FString::Printf(TEXT("%.0f m"), Selected.Launches[J].UpM), Margin + LeftW - 130.0f, Y + 8.0f, 108.0f, 18.0f, Pale, 1);
            Y += 38.0f;
        }
    }

    const float RightW = P.bVr ? P.Size.X - LeftW - 3.0f * Margin : 610.0f;
    const float RightX = P.Size.X - Margin - RightW;
    const float Bottom = DrawRows(P, Pawn, RightX, HeaderH + 20.0f, RightW, P.Size.Y - HeaderH - FooterH - 130.0f);
    DrawHelpLine(P, Pawn, RightX, Bottom + 10.0f, RightW);
    DrawFooter(P, P.bVr ? WsTr(TEXT("Viser + Gachette D : choisir   |   Stick : ligne et reglage   |   A : valider   |   B : retour"), TEXT("Point + right trigger: choose   |   Stick: row and setting   |   A: select   |   B: back"))
                        : WsTr(TEXT("Clic : choisir   |   Fleches : ligne et reglage   |   [Entree] Valider   |   [Esc] Retour   |   [F] Plein ecran"), TEXT("Click: choose   |   Arrows: row and setting   |   [Enter] Select   |   [Esc] Back   |   [F] Full screen")),
               WsTr(TEXT("Carte : IGN - RGE ALTI, BD ORTHO. Relief x2,5"), TEXT("Map: IGN - RGE ALTI, BD ORTHO. Relief x2.5")));
}

void WindSimPages::DrawSite(const FWindSimPainter& P, const AWindSimFlightPawn& Pawn)
{
    const FWindSimSiteOption& Site = Pawn.GetSelectedSite();
    DrawHeader(P, Site.DisplayName, Site.RegionLabel, 250.0f);
    const bool bOver = P.Hit(Margin, 18.0f, 190.0f, 48.0f, EWindSimHit::Row, AWindSimFlightPawn::RowIntroMap);
    P.Box(Margin, 18.0f, 190.0f, 48.0f, bOver ? FLinearColor(0.16f, 0.46f, 0.66f, 1.0f) : FLinearColor(0.05f, 0.12f, 0.19f, 1.0f));
    P.Text(WsTr(TEXT("< Menu principal"), TEXT("< Main menu")), Margin + 10.0f, 32.0f, 170.0f, 21.0f, White, 0);
    if (Pawn.HasLaunchedOnce()) P.Text(WsTr(TEXT("VOL EN PAUSE"), TEXT("FLIGHT PAUSED")), P.Size.X - 400.0f - Margin, 28.0f, 400.0f, 26.0f, Amber, 1);

    const float LeftW = P.bVr ? 0.56f * P.Size.X : 720.0f;
    DrawRows(P, Pawn, Margin, HeaderH + 20.0f, LeftW, P.Size.Y - HeaderH - FooterH - 40.0f);
    const float RightW = P.bVr ? P.Size.X - LeftW - 3.0f * Margin : 540.0f;
    const float RightX = P.Size.X - Margin - RightW;
    const float Bottom = DrawBriefing(P, Pawn, RightX, HeaderH + 20.0f, RightW);
    DrawHelpLine(P, Pawn, RightX, Bottom + 14.0f, RightW);
    DrawFooter(P, P.bVr ? WsTr(TEXT("Viser + Gachette D : choisir   |   Stick : ligne et reglage   |   A : valider   |   B : menu principal"), TEXT("Point + right trigger: choose   |   Stick: row and setting   |   A: select   |   B: main menu"))
                        : WsTr(TEXT("Clic : choisir   |   Fleches : ligne et reglage   |   [Entree] Valider   |   [Espace] Decoller   |   [Esc] Menu principal"), TEXT("Click: choose   |   Arrows: row and setting   |   [Enter] Select   |   [Space] Take off   |   [Esc] Main menu")));
}

void WindSimPages::DrawControls(const FWindSimPainter& P, const AWindSimFlightPawn& Pawn)
{
    P.Box(0.0f, 0.0f, P.Size.X, P.Size.Y, FLinearColor(0.010f, 0.018f, 0.032f, 0.97f));
    P.Text(WsTr(TEXT("MANETTES ET COMMANDES"), TEXT("CONTROLLERS AND CONTROLS")), Margin, 24.0f, 0.40f * P.Size.X, 34.0f, White);
    const TCHAR* Names[] = {TEXT("Quest 3"), WsTr(TEXT("Manette"), TEXT("Gamepad")), WsTr(TEXT("Clavier"), TEXT("Keyboard"))};
    for (int32 I = 0; I < 3; ++I)
    {
        const float X = P.Size.X - Margin - 200.0f - 190.0f * (3 - I);
        const bool bOn = I == static_cast<int32>(Pawn.GetControlsTab());
        const bool bOver = P.Hit(X, 20.0f, 180.0f, 46.0f, EWindSimHit::ControlsTab, I);
        P.Box(X, 20.0f, 180.0f, 46.0f, bOn ? FLinearColor(0.10f, 0.40f, 0.58f, 1.0f) : bOver ? FLinearColor(0.07f, 0.22f, 0.34f, 1.0f) : FLinearColor(0.05f, 0.10f, 0.16f, 1.0f));
        P.Text(Names[I], X + 8.0f, 32.0f, 164.0f, 22.0f, bOn ? White : Pale, 0);
    }
    const bool bOverClose = P.Hit(P.Size.X - Margin - 180.0f, 20.0f, 180.0f, 46.0f, EWindSimHit::Close, 0);
    P.Box(P.Size.X - Margin - 180.0f, 20.0f, 180.0f, 46.0f, bOverClose ? FLinearColor(0.70f, 0.26f, 0.05f, 1.0f) : FLinearColor(0.42f, 0.15f, 0.03f, 1.0f));
    P.Text(WsTr(TEXT("Fermer"), TEXT("Close")), P.Size.X - Margin - 172.0f, 32.0f, 164.0f, 22.0f, White, 0);
    P.Box(0.0f, HeaderH - 2.0f, P.Size.X, 2.0f, Cyan);

    const EWindSimVrBrakeMode Mode = Pawn.GetComfortSettings().VrBrakeMode;
    const TArray<FWindSimControlHelp> All = GetControls(Pawn.GetControlsTab(), Mode);
    const float X = 0.5f * P.Size.X;
    const TCHAR* Ears = WsTr(TEXT("[Pg Suiv]"), TEXT("[Page Down]"));
    const TCHAR* Bar = WsTr(TEXT("[Espace]"), TEXT("[Space]"));
    const TCHAR* Lean = WsTr(TEXT("[Fleches G/D]"), TEXT("[Left/Right arrows]"));
    const TCHAR* Start = WsTr(TEXT("tenir [I], puis [Espace] pour courir"), TEXT("hold [I], then [Space] to run"));
    switch (Pawn.GetControlsTab())
    {
        case EWindSimControlsTab::Quest:
            P.Text(WS_PRINTF(TEXT("Mode de freinage : %s. %s"), TEXT("Brake mode: %s. %s"), *FWindSimVrControls::GetVrBrakeModeLabel(Mode), *FWindSimVrControls::GetVrBrakeModeHint(Mode)),
                   Margin, 100.0f, P.Size.X - 2.0f * Margin, 21.0f, Pale, 0);
            P.Text(WsTr(TEXT("MAIN GAUCHE"), TEXT("LEFT HAND")), Margin, 142.0f, 0.25f * P.Size.X, 21.0f, Amber);
            P.Text(WsTr(TEXT("MAIN DROITE"), TEXT("RIGHT HAND")), P.Size.X - Margin - 0.25f * P.Size.X, 142.0f, 0.25f * P.Size.X, 21.0f, Amber, 1);
            DrawTouch(P, All, 0, X - 0.105f * P.Size.X, 390.0f, true);
            DrawTouch(P, All, 7, X + 0.105f * P.Size.X, 390.0f, false);
            Ears = WsTr(TEXT("appui bref sur A"), TEXT("short press on A"));
            Bar = WsTr(TEXT("stick en avant"), TEXT("stick forward"));
            Lean = WsTr(TEXT("stick de cote"), TEXT("stick sideways"));
            Start = WsTr(TEXT("tenir les 2 Grips, puis stick en avant"), TEXT("hold both Grips, then stick forward"));
            break;
        case EWindSimControlsTab::Gamepad:
            DrawGamepad(P, All);
            Ears = WsTr(TEXT("appui bref sur LB"), TEXT("short press on LB"));
            Bar = WsTr(TEXT("stick G en avant"), TEXT("left stick forward"));
            Lean = WsTr(TEXT("stick G de cote"), TEXT("left stick sideways"));
            Start = WsTr(TEXT("tenir X, puis stick G en avant"), TEXT("hold X, then left stick forward"));
            break;
        default:
            DrawKeyboard(P, All);
            break;
    }

    // Two recipes: what the buttons do together.
    const float Y = P.Size.Y - FooterH - 184.0f, W = 0.5f * (P.Size.X - 3.0f * Margin);
    P.Box(Margin, Y, W, 170.0f, FLinearColor(0.03f, 0.14f, 0.09f, 1.0f));
    P.Text(WsTr(TEXT("DECOLLER ET SE POSER"), TEXT("TAKING OFF AND LANDING")), Margin + 16.0f, Y + 12.0f, W - 32.0f, 21.0f, Green);
    P.Text(WS_PRINTF(TEXT("1. Decollage : %s"), TEXT("1. Take-off: %s"), Start), Margin + 16.0f, Y + 46.0f, W - 32.0f, 20.0f, White);
    P.Text(WsTr(TEXT("2. En vol : frein du cote ou l'on veut tourner, avec la sellette"), TEXT("2. In flight: brake on the side you want to turn to, and lean")), Margin + 16.0f, Y + 76.0f, W - 32.0f, 20.0f, White);
    P.Text(WsTr(TEXT("3. Atterrissage : face au vent, 2 freins a fond juste au-dessus du sol"), TEXT("3. Landing: face the wind, both brakes fully just above the ground")), Margin + 16.0f, Y + 106.0f, W - 32.0f, 20.0f, White);
    P.Text(WsTr(TEXT("Secours : seulement si la voile ne revole plus"), TEXT("Reserve: only if the wing does not fly again")), Margin + 16.0f, Y + 138.0f, W - 32.0f, 18.0f, Pale);
    const float Rx = 2.0f * Margin + W;
    P.Box(Rx, Y, W, 170.0f, FLinearColor(0.15f, 0.10f, 0.02f, 1.0f));
    P.Text(WsTr(TEXT("DESCENDRE VITE : OREILLES + ACCELERATEUR + SELLETTE"), TEXT("GOING DOWN FAST: EARS + SPEED BAR + HARNESS")), Rx + 16.0f, Y + 12.0f, W - 32.0f, 21.0f, Amber);
    P.Text(WS_PRINTF(TEXT("1. Oreilles : %s, elles restent fermees"), TEXT("1. Ears: %s, they stay folded"), Ears), Rx + 16.0f, Y + 46.0f, W - 32.0f, 20.0f, White);
    P.Text(WS_PRINTF(TEXT("2. Accelerateur : %s, en plus"), TEXT("2. Speed bar: %s, as well"), Bar), Rx + 16.0f, Y + 76.0f, W - 32.0f, 20.0f, White);
    P.Text(WS_PRINTF(TEXT("3. Se diriger : %s, en meme temps (les freins agissent peu)"), TEXT("3. Steer: %s, at the same time (the brakes do little)"), Lean), Rx + 16.0f, Y + 106.0f, W - 32.0f, 20.0f, White);
    P.Text(WsTr(TEXT("Rouvrir : encore un appui bref. Appui long : fermees tant que l'on tient"), TEXT("Open: another short press. Long press: folded while you hold")), Rx + 16.0f, Y + 138.0f, W - 32.0f, 18.0f, Pale);
    DrawFooter(P, P.bVr ? WsTr(TEXT("Stick G/D : autre appareil   |   A ou B : fermer"), TEXT("Stick left/right: other device   |   A or B: close"))
                        : WsTr(TEXT("[Gauche/Droite] Autre appareil   |   [Entree] ou [Esc] Fermer"), TEXT("[Left/Right] Other device   |   [Enter] or [Esc] Close")));
}

TArray<FWindSimControlHelp> WindSimPages::GetControls(EWindSimControlsTab Tab, EWindSimVrBrakeMode BrakeMode)
{
    if (Tab == EWindSimControlsTab::Gamepad)
    {
        // Left side from top to bottom, right side, then what takes both sticks.
        return {{WsTr(TEXT("Gachette gauche (LT)"), TEXT("Left trigger (LT)")), WsTr(TEXT("Frein gauche"), TEXT("Left brake")), TEXT("")},
                {TEXT("LB"), WsTr(TEXT("Oreilles (bref : elles restent)"), TEXT("Ears (short press: they stay)")), TEXT("")},
                {WsTr(TEXT("Stick gauche"), TEXT("Left stick")), WsTr(TEXT("Cote : sellette. Avant : accelerer"), TEXT("Side: lean. Forward: speed bar")), WsTr(TEXT("avant = courir"), TEXT("forward = run"))},
                {WsTr(TEXT("Croix"), TEXT("D-pad")), WsTr(TEXT("Se deplacer dans les menus"), TEXT("Move in the menus")), TEXT("")},
                {WsTr(TEXT("Back ou Start"), TEXT("Back or Start")), WsTr(TEXT("Menu de vol"), TEXT("Flight menu")), TEXT("")},
                {WsTr(TEXT("Gachette droite (RT)"), TEXT("Right trigger (RT)")), WsTr(TEXT("Frein droit"), TEXT("Right brake")), TEXT("")},
                {TEXT("RB"), WsTr(TEXT("B-stall, tant que l'on tient"), TEXT("B-stall, while you hold")), TEXT("")},
                {WsTr(TEXT("Y et X"), TEXT("Y and X")), WsTr(TEXT("Y : vue pilote ou drone"), TEXT("Y: pilot or drone view")), WsTr(TEXT("tenir X pour lever la voile"), TEXT("hold X to raise the wing"))},
                {WsTr(TEXT("A et B"), TEXT("A and B")), WsTr(TEXT("Menus : valider, retour"), TEXT("Menus: select, back")), TEXT("")},
                {WsTr(TEXT("Stick droit"), TEXT("Right stick")), WsTr(TEXT("Regarder autour"), TEXT("Look around")), TEXT("")},
                {WsTr(TEXT("Clic des 2 sticks, 1 s"), TEXT("Click both sticks, 1 s")), WsTr(TEXT("Parachute de secours"), TEXT("Reserve parachute")), TEXT("")}};
    }
    if (Tab == EWindSimControlsTab::Keyboard)
    {
        return {{TEXT("Q / E"), WsTr(TEXT("Frein gauche / droit"), TEXT("Left / right brake")), TEXT("")},
                {TEXT("S"), WsTr(TEXT("Les 2 freins ensemble"), TEXT("Both brakes together")), TEXT("")},
                {WsTr(TEXT("Gauche / Droite"), TEXT("Left / Right")), WsTr(TEXT("Sellette : se pencher"), TEXT("Harness: lean")), WsTr(TEXT("tourner"), TEXT("turn"))},
                {WsTr(TEXT("Espace"), TEXT("Space")), WsTr(TEXT("Accelerateur"), TEXT("Speed bar")), WsTr(TEXT("courir"), TEXT("run"))},
                {TEXT("I"), WsTr(TEXT("Decollage : elevateurs avant"), TEXT("Take-off: front risers")), WsTr(TEXT("tenir pour lever la voile"), TEXT("hold to raise the wing"))},
                {WsTr(TEXT("Pg Suiv"), TEXT("Page Down")), WsTr(TEXT("Oreilles (bref : elles restent)"), TEXT("Ears (short press: they stay)")), TEXT("")},
                {WsTr(TEXT("Fin"), TEXT("End")), WsTr(TEXT("B-stall, tant que l'on tient"), TEXT("B-stall, while you hold")), TEXT("")},
                {WsTr(TEXT("Suppr, 1 s"), TEXT("Delete, 1 s")), WsTr(TEXT("Parachute de secours"), TEXT("Reserve parachute")), TEXT("")},
                {TEXT("Tab"), WsTr(TEXT("Menu de vol"), TEXT("Flight menu")), TEXT("")},
                {TEXT("R"), WsTr(TEXT("Retour au decollage"), TEXT("Back to the launch")), TEXT("")},
                {TEXT("X"), WsTr(TEXT("Vue pilote ou drone"), TEXT("Pilot or drone view")), TEXT("")},
                {WsTr(TEXT("Souris"), TEXT("Mouse")), WsTr(TEXT("Regarder autour"), TEXT("Look around")), TEXT("")},
                {TEXT("Y"), WsTr(TEXT("Voir l'air : thermiques, vent, rouleaux"), TEXT("See the air: thermals, wind, rotors")), TEXT("")},
                {TEXT("O"), WsTr(TEXT("Trajectoires et aerologie"), TEXT("Tracks and air")), TEXT("")},
                {TEXT("F3 / H"), WsTr(TEXT("Vario : zoom / cacher"), TEXT("Vario: zoom / hide")), TEXT("")},
                {TEXT("M / F"), WsTr(TEXT("Son du vario / plein ecran"), TEXT("Vario sound / full screen")), TEXT("")}};
    }
    const auto Trigger = [BrakeMode](const TCHAR* Side)
    {
        switch (BrakeMode)
        {
            case EWindSimVrBrakeMode::GrabToggles: return WS_PRINTF(TEXT("Saisir la poignee %s, puis tirer"), TEXT("Grab the %s toggle, then pull"), Side);
            case EWindSimVrBrakeMode::DirectHands: return FString(WsTr(TEXT("Rien : baisser la main freine"), TEXT("Nothing: lowering the hand brakes")));
            default: return WS_PRINTF(TEXT("Frein %s"), TEXT("Brake, %s"), Side);
        }
    };
    const FString Grip = BrakeMode == EWindSimVrBrakeMode::ButtonsOnly ? WsTr(TEXT("Frein, ou elevateur main haute"), TEXT("Brake, or riser with the hand up"))
        : BrakeMode == EWindSimVrBrakeMode::DirectHands ? WsTr(TEXT("Elevateur, main haute"), TEXT("Riser, hand up")) : WsTr(TEXT("Poignee de frein, ou elevateur"), TEXT("Brake toggle, or riser"));
    return {{WsTr(TEXT("Gachette"), TEXT("Trigger")), Trigger(WsTr(TEXT("gauche"), TEXT("left"))), TEXT("")},
            {TEXT("Y"), WsTr(TEXT("Recentrer la vue"), TEXT("Recentre the view")), TEXT("")},
            {TEXT("Stick"), WsTr(TEXT("Cote : sellette. Avant : accelerer"), TEXT("Side: lean. Forward: speed bar")), WsTr(TEXT("avant = courir"), TEXT("forward = run"))},
            {WsTr(TEXT("Clic du stick"), TEXT("Stick click")), WsTr(TEXT("Agrandir le vario"), TEXT("Enlarge the vario")), TEXT("")},
            {TEXT("X"), WsTr(TEXT("Trajectoires et aerologie"), TEXT("Tracks and air")), TEXT("")},
            {WsTr(TEXT("Grip (cote)"), TEXT("Grip (side)")), Grip, WsTr(TEXT("les 2 Grips levent la voile"), TEXT("both Grips raise the wing"))},
            {TEXT("Menu"), WsTr(TEXT("Menu de vol"), TEXT("Flight menu")), TEXT("")},
            {WsTr(TEXT("Gachette"), TEXT("Trigger")), Trigger(WsTr(TEXT("droite"), TEXT("right"))).Replace(TEXT("Frein droite"), WsTr(TEXT("Frein droit"), TEXT("Right brake"))), TEXT("")},
            {TEXT("B"), WsTr(TEXT("Menu de vol, retour"), TEXT("Flight menu, back")), TEXT("")},
            {TEXT("Stick"), WsTr(TEXT("Comme le gauche. Drone : tourner"), TEXT("Like the left one. Drone: turn")), WsTr(TEXT("avant = courir"), TEXT("forward = run"))},
            {WsTr(TEXT("Clic du stick"), TEXT("Stick click")), WsTr(TEXT("Vue pilote ou drone"), TEXT("Pilot or drone view")), TEXT("")},
            {TEXT("A"), WsTr(TEXT("Oreilles (bref : elles restent)"), TEXT("Ears (short press: they stay)")), TEXT("")},
            {WsTr(TEXT("Grip (cote)"), TEXT("Grip (side)")), Grip + WsTr(TEXT(", secours"), TEXT(", reserve")), WsTr(TEXT("les 2 Grips levent la voile"), TEXT("both Grips raise the wing"))}};
}
