#include "WindSimPages.h"

#include "CanvasItem.h"
#include "CanvasTypes.h"
#include "Engine/Canvas.h"
#include "Engine/Font.h"
#include "Engine/TextureRenderTarget2D.h"
#include "WindSimFlightPawn.h"
#include "WindSimLanguage.h"
#include "WindSimStudio.h"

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
    constexpr float HomeLeftW = 440.0f;
    constexpr float HomeRightW = 540.0f;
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
        const bool bGo = Row == P4::RowIntroTakeOff || (Row == P4::RowIntroContinue && Pawn.IsWholeMapShown());
        const bool bHover = P.Hit(X, Y, W, H, EWindSimHit::Row, Row);
        const bool bSelected = Row == Pawn.GetMenuSelectedIndex();
        P.Round(X, Y, W, H, 7.0f, bGo ? (bSelected || bHover ? FLinearColor(0.08f, 0.52f, 0.27f, 1.0f) : FLinearColor(0.04f, 0.34f, 0.18f, 1.0f))
                          : bSelected ? FLinearColor(0.08f, 0.28f, 0.44f, 0.98f)
                                      : FLinearColor(0.026f, 0.048f, 0.080f, 0.90f));
        if (bSelected) P.Box(X, Y + 6.0f, 4.0f, H - 12.0f, bGo ? White : Cyan);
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
            P.Round(Ax + 2.0f, Y + 4.0f, ArrowW - 4.0f, H - 8.0f, 6.0f, bOver ? FLinearColor(0.16f, 0.46f, 0.66f, 1.0f) : FLinearColor(0.05f, 0.10f, 0.16f, 1.0f));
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
        P.Round(X, Y, W, Units * Unit + 20.0f, 12.0f, Panel);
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

    /** The wind at the launch: good, difficult or not possible. */
    struct FLaunchWind
    {
        FString Text;
        FLinearColor Color;
        float Kmh;
    };

    FLaunchWind GetLaunchWind(const P4& Pawn)
    {
        const FWindSimAerologySettings& Air = Pawn.GetAerologySettings();
        const float Kmh = Air.BreezeSpeedMs * 3.6f;
        const float Off = FMath::Abs(FMath::FindDeltaAngleDegrees(Air.BreezeFromDeg, Pawn.GetSelectedLaunch().WindFromDeg));
        const bool bTail = Off >= 120.0f && Kmh >= 8.0f, bStrong = Kmh >= 24.0f, bCross = Off > 45.0f;
        return {bTail ? WsTr(TEXT("Vent arriere : impossible de decoller"), TEXT("Tailwind: no take-off possible")) : bStrong ? WsTr(TEXT("Vent fort : pilotes experimentes"), TEXT("Strong wind: experienced pilots"))
                    : bCross ? WsTr(TEXT("Vent de travers : decollage delicat"), TEXT("Crosswind: difficult take-off")) : WsTr(TEXT("Vent favorable au decollage"), TEXT("Good wind for the launch")),
                bTail || bStrong ? Red : bCross ? Amber : Green, Kmh};
    }

    /** The site chosen on the map: its launches, the air and the way to the launch. */
    void DrawFlight(const FWindSimPainter& P, const P4& Pawn, float X, float Y, float W, float H)
    {
        const FWindSimSiteOption& Site = Pawn.GetSelectedSite();
        const FWindSimPlace& Launch = Pawn.GetSelectedLaunch();
        P.Round(X, Y, W, H, 12.0f, Panel);
        P.Text(Site.MenuName(), X + 18.0f, Y + 12.0f, W - 196.0f, 28.0f, White);
        P.Text(Site.RegionLabel, X + 18.0f, Y + 44.0f, W - 196.0f, 17.0f, Pale);
        const bool bOver = P.Hit(X + W - 168.0f, Y + 14.0f, 158.0f, 40.0f, EWindSimHit::WholeMap, 0);
        P.Round(X + W - 168.0f, Y + 14.0f, 158.0f, 40.0f, 8.0f, bOver ? FLinearColor(0.16f, 0.46f, 0.66f, 1.0f) : FLinearColor(0.05f, 0.12f, 0.19f, 1.0f));
        P.Text(WsTr(TEXT("< Toute la carte"), TEXT("< Whole map")), X + W - 162.0f, Y + 25.0f, 146.0f, 18.0f, White, 0);

        // Launch and wind at a glance
        constexpr float R = 74.0f;
        const float WindY = Y + 74.0f, Tx = X + 2.0f * R + 48.0f, Tw = W - 2.0f * R - 64.0f;
        const FLaunchWind Wind = GetLaunchWind(Pawn);
        DrawCompass(P, X + 24.0f + R, WindY + R + 6.0f, R, Pawn.GetAerologySettings().BreezeFromDeg, Launch.WindFromDeg, Wind.Kmh < 2.0f ? Dim : Wind.Color);
        P.Text(FString::Printf(TEXT("%s, %.0f m"), *Launch.Name, Launch.UpM), Tx, WindY + 6.0f, Tw, 24.0f, White);
        P.Text(FString::Printf(TEXT("%.0f km/h"), Wind.Kmh), Tx, WindY + 36.0f, Tw, 36.0f, White);
        const float Below = P.Paragraph(Wind.Text, Tx, WindY + 82.0f, Tw, 20.0f, Wind.Color);
        P.Paragraph(WsTr(TEXT("En vert : les vents qui conviennent"), TEXT("In green: the winds that suit")), Tx, Below + 4.0f, Tw, 16.0f, Dim);

        // The rows between the wind and the two buttons
        const float ButtonsY = Y + H - 124.0f, RowsY = WindY + 2.0f * R + 20.0f;
        TArray<int32> Rows;
        float Units = 0.0f;
        for (const int32 Row : Pawn.GetIntroRows())
        {
            if (!P4::IsFlightPanelRow(Row)) continue;
            Rows.Add(Row);
            Units += P4::GetIntroRowHeading(Row).IsEmpty() ? 1.0f : 1.75f;
        }
        const float Unit = FMath::Min(46.0f, (ButtonsY - RowsY - 8.0f) / Units);
        float RowY = RowsY;
        for (const int32 Row : Rows)
        {
            const FString Heading = P4::GetIntroRowHeading(Row);
            if (!Heading.IsEmpty())
            {
                P.Text(Heading, X + 18.0f, RowY + 0.22f * Unit, W - 36.0f, 0.44f * Unit, Amber);
                RowY += 0.75f * Unit;
            }
            DrawRow(P, Pawn, Row, X + 10.0f, RowY, W - 20.0f, Unit - 4.0f);
            RowY += Unit;
        }
        DrawRow(P, Pawn, P4::RowIntroTakeOff, X + 10.0f, ButtonsY, W - 20.0f, 64.0f);
        const bool bPaused = Pawn.HasLaunchedOnce();
        const float Half = bPaused ? 0.5f * (W - 26.0f) : W - 20.0f;
        DrawRow(P, Pawn, P4::RowIntroContinue, X + 10.0f, ButtonsY + 70.0f, Half, 44.0f);
        if (bPaused) DrawRow(P, Pawn, P4::RowIntroResume, X + 16.0f + Half, ButtonsY + 70.0f, Half, 44.0f);
    }

    float DrawBriefing(const FWindSimPainter& P, const P4& Pawn, float X, float Y, float W)
    {
        const FWindSimSiteOption& Site = Pawn.GetSelectedSite();
        const FWindSimPlace& Launch = Pawn.GetSelectedLaunch();
        const FWindSimAerologySettings& Air = Pawn.GetAerologySettings();
        const FLaunchWind Wind = GetLaunchWind(Pawn);
        const float WindKmh = Wind.Kmh;
        const FLinearColor Color = Wind.Color;
        P.Round(X, Y, W, 452.0f, 12.0f, Panel);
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
        P.Paragraph(Wind.Text, Tx, Y + 186.0f, Tw, 21.0f, Color);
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

    /** Settings of the game, on the right of the header. */
    void DrawToolbar(const FWindSimPainter& P, const P4& Pawn)
    {
        const int32 Rows[] = {P4::RowIntroControls, P4::RowIntroLanguage, P4::RowIntroNextStart, P4::RowIntroDefaults, P4::RowIntroQuit};
        const float X0 = P.bVr ? 520.0f : 620.0f, W = (P.Size.X - Margin - X0) / 5.0f;
        for (int32 I = 0; I < 5; ++I)
        {
            const float X = X0 + I * W;
            const bool bOver = P.Hit(X, 13.0f, W - 8.0f, 56.0f, EWindSimHit::Row, Rows[I]) || Rows[I] == Pawn.GetMenuSelectedIndex();
            const bool bControls = Rows[I] == P4::RowIntroControls;
            P.Round(X, 13.0f, W - 8.0f, 56.0f, 8.0f, bOver ? FLinearColor(0.10f, 0.34f, 0.52f, 1.0f) : bControls ? FLinearColor(0.05f, 0.18f, 0.28f, 1.0f) : FLinearColor(0.035f, 0.065f, 0.105f, 1.0f));
            FString Value = P4::IsIntroRowSetting(Rows[I]) ? Pawn.GetMenuItemValue(Rows[I]) : FString();
            Value.RemoveFromStart(TEXT("< "));
            Value.RemoveFromEnd(TEXT(" >"));
            P.Text(Pawn.GetMenuItemLabel(Rows[I]), X + 10.0f, Value.IsEmpty() ? 31.0f : 20.0f, W - 28.0f, Value.IsEmpty() ? 20.0f : 17.0f, Value.IsEmpty() ? White : Pale, 0);
            P.Text(Value, X + 10.0f, 42.0f, W - 28.0f, 19.0f, Cyan, 0);
        }
    }

    /** The chosen wing, harness and pilot in 3D, with the rows that change them. */
    void DrawEquipment(const FWindSimPainter& P, const P4& Pawn, float X, float Y, float W, float H)
    {
        constexpr float RowH = 46.0f, HelpH = 84.0f;
        P.Round(X, Y, W, H, 12.0f, Panel);
        P.Text(P4::GetIntroRowHeading(P4::RowIntroPilot), X + 16.0f, Y + 12.0f, W - 32.0f, 21.0f, Amber);
        const float ModelY = Y + 42.0f, ModelH = H - 42.0f - 3.0f * RowH - HelpH - 24.0f;
        if (AWindSimStudio* Studio = Pawn.GetStudio())
        {
            Studio->SetAspect((W - 16.0f) / ModelH);
            P.Hit(X + 8.0f, ModelY, W - 16.0f, ModelH, EWindSimHit::Model, 0);
            P.Picture(Studio->GetPicture(), X + 8.0f, ModelY, W - 16.0f, ModelH);
        }
        P.Text(P.bVr ? WsTr(TEXT("Viser et tenir la gachette pour tourner"), TEXT("Point and hold the trigger to turn")) : WsTr(TEXT("Glisser pour tourner"), TEXT("Drag to turn")),
               X + 16.0f, ModelY + ModelH - 24.0f, W - 32.0f, 16.0f, Dim, 0);
        float RowY = ModelY + ModelH + 8.0f;
        for (const int32 Row : {P4::RowIntroGlider, P4::RowIntroHarness, P4::RowIntroPilot})
        {
            DrawRow(P, Pawn, Row, X + 8.0f, RowY, W - 16.0f, RowH - 4.0f);
            RowY += RowH;
        }
        const FString Help = P4::GetIntroRowHelp(Pawn.GetMenuSelectedIndex());
        P.Box(X + 14.0f, RowY + 10.0f, 3.0f, HelpH - 18.0f, Amber);
        P.Paragraph(Help, X + 28.0f, RowY + 10.0f, W - 44.0f, 17.5f, Pale);
    }

    /** Nothing chosen on the map yet: where to fly. */
    void DrawSites(const FWindSimPainter& P, const P4& Pawn, float X, float Y, float W)
    {
        const TArray<FWindSimSiteOption>& Sites = Pawn.GetAvailableSites();
        TArray<int32> Places; // One row for each place, even when it has several levels
        for (int32 I = 0; I < Sites.Num(); ++I)
        {
            if (FWindSimSiteOption::PlaceHead(Sites, I) == I) Places.Add(I);
        }
        const int32 Shown = FMath::Min(Places.Num(), 7);
        const bool bPaused = Pawn.HasLaunchedOnce();
        P.Round(X, Y, W, 132.0f + 68.0f * Shown + (bPaused ? 48.0f : 0.0f) + 78.0f, 12.0f, Panel);
        P.Text(WsTr(TEXT("OU VOLER ?"), TEXT("WHERE TO FLY?")), X + 18.0f, Y + 14.0f, W - 36.0f, 28.0f, White);
        P.Paragraph(P.bVr ? WsTr(TEXT("Visez l'epingle d'un site sur la carte devant vous, ou un nom ci-dessous. Ses reglages s'ouvrent ici."), TEXT("Point at the pin of a site on the map in front of you, or at a name below. Its settings open here."))
                          : WsTr(TEXT("Cliquez un site sur la carte, ou son nom ci-dessous. Ses reglages s'ouvrent ici."), TEXT("Click a site on the map, or its name below. Its settings open here.")),
                    X + 18.0f, Y + 52.0f, W - 36.0f, 20.0f, Pale);
        Y += 116.0f;
        for (int32 Row = 0; Row < Shown; ++Row)
        {
            const int32 I = Places[Row];
            const bool bOn = I == FWindSimSiteOption::PlaceHead(Sites, Pawn.GetSelectedSiteIndex());
            const bool bOver = P.Hit(X + 10.0f, Y, W - 20.0f, 62.0f, EWindSimHit::Site, I);
            P.Round(X + 10.0f, Y, W - 20.0f, 62.0f, 8.0f, bOver ? FLinearColor(0.05f, 0.24f, 0.38f, 1.0f) : bOn ? FLinearColor(0.20f, 0.065f, 0.010f, 0.96f) : FLinearColor(0.026f, 0.048f, 0.080f, 0.92f));
            if (bOn) P.Box(X + 10.0f, Y + 8.0f, 5.0f, 46.0f, Orange);
            P.Text(Sites[I].MenuName(), X + 28.0f, Y + 9.0f, W - 76.0f, 23.0f, White);
            const FString Download = Pawn.GetSiteDownloadText(Sites[I]);
            P.Text(!Download.IsEmpty() ? Download : WS_PRINTF(TEXT("%s  -  %d decollage%s"), TEXT("%s  -  %d launch%s"), *Sites[I].RegionLabel, Sites[I].Launches.Num(), Sites[I].Launches.Num() > 1 ? WsTr(TEXT("s"), TEXT("es")) : TEXT("")),
                   X + 28.0f, Y + 36.0f, W - 76.0f, 17.0f, Download.IsEmpty() ? Pale : Cyan);
            P.Text(TEXT(">"), X + W - 44.0f, Y + 18.0f, 24.0f, 26.0f, bOver ? White : Dim, 0);
            Y += 68.0f;
        }
        Y += 8.0f;
        if (bPaused)
        {
            DrawRow(P, Pawn, P4::RowIntroResume, X + 10.0f, Y, W - 20.0f, 42.0f);
            Y += 48.0f;
        }
        DrawRow(P, Pawn, P4::RowIntroContinue, X + 10.0f, Y, W - 20.0f, 62.0f);
    }

    /** Label with a line to the button it explains. The button lights up under the pointer. */
    void DrawCallout(const FWindSimPainter& P, const FWindSimControlHelp& C, float X, float Y, float W, FVector2D To, bool bLeft)
    {
        constexpr float H = 78.0f;
        const bool bOver = P.Pointer.X >= X && P.Pointer.X <= X + W && P.Pointer.Y >= Y && P.Pointer.Y <= Y + H;
        const FLinearColor Color = bOver ? Orange : Cyan;
        const float Edge = bLeft ? X + W : X, Elbow = Edge + (bLeft ? 26.0f : -26.0f), Mid = Y + 0.5f * H;
        P.Line(Edge, Mid, Elbow, Mid, bOver ? 4.0f : 2.0f, Color);
        P.Line(Elbow, Mid, To.X, To.Y, bOver ? 4.0f : 2.0f, Color.CopyWithNewOpacity(bOver ? 1.0f : 0.7f));
        P.Disc(To.X, To.Y, bOver ? 13.0f : 7.0f, FLinearColor(0.0f, 0.0f, 0.0f, 0.6f));
        P.Disc(To.X, To.Y, bOver ? 10.0f : 5.0f, Color);
        P.Round(X, Y, W, H, 8.0f, bOver ? FLinearColor(0.10f, 0.050f, 0.012f, 1.0f) : FLinearColor(0.026f, 0.050f, 0.084f, 1.0f));
        P.Box(bLeft ? X + W - 4.0f : X, Y + 6.0f, 4.0f, H - 12.0f, Color);
        P.Text(C.Button, X + 14.0f, Y + 6.0f, W - 28.0f, 18.0f, Color);
        P.Text(C.Flight, X + 14.0f, Y + 27.0f, W - 28.0f, 21.0f, White);
        if (!C.Ground.IsEmpty()) P.Text(WsTr(TEXT("Au sol : "), TEXT("On the ground: ")) + C.Ground, X + 14.0f, Y + 52.0f, W - 28.0f, 18.0f, Amber);
    }

    const FLinearColor KeyCap(0.17f, 0.21f, 0.27f, 1.0f);

    /** The filmed model with a label for each control, tied to the control itself. */
    void DrawController(const FWindSimPainter& P, const P4& Pawn, const TArray<FWindSimControlHelp>& All, float Y, float H, int32 LeftCount, float Step)
    {
        const float W = 0.25f * P.Size.X, X = 2.0f * Margin + W, PictureW = P.Size.X - 2.0f * X;
        TArray<FVector2D> Points;
        if (AWindSimStudio* Studio = Pawn.GetStudio())
        {
            Studio->SetAspect(PictureW / H);
            P.Hit(X, Y, PictureW, H, EWindSimHit::Model, 0);
            P.Picture(Studio->GetPicture(), X, Y, PictureW, H);
            const auto OnPage = [&](const FVector2D& At) { return FVector2D(X, Y) + At * FVector2D(PictureW, H); };
            for (const FVector2D& At : Studio->GetControlPoints()) Points.Add(OnPage(At));
            for (const auto& Name : Studio->GetButtonNames())
            {
                const FVector2D At = OnPage(Name.Value);
                P.Text(Name.Key, At.X - 20.0f, At.Y - 10.0f, 40.0f, 20.0f, White, 0);
            }
        }
        for (int32 I = 0; I < All.Num(); ++I)
        {
            if (All[I].Button.IsEmpty()) continue;
            const bool bLeft = I < LeftCount;
            const float Lx = bLeft ? Margin : P.Size.X - Margin - W, Ly = Y + Step * (bLeft ? I : I - LeftCount);
            DrawCallout(P, All[I], Lx, Ly, W, Points.IsValidIndex(I) ? Points[I] : FVector2D(bLeft ? Lx + W : Lx, Ly + 39.0f), bLeft);
        }
        P.Text(P.bVr ? WsTr(TEXT("Viser et tenir la gachette : tourner le modele"), TEXT("Point and hold the trigger: turn the model")) : WsTr(TEXT("Glisser avec la souris : tourner le modele"), TEXT("Drag with the mouse: turn the model")),
               X, Y + H - 26.0f, PictureW, 17.0f, Dim, 0);
    }

    void DrawKeyboard(const FWindSimPainter& P, const TArray<FWindSimControlHelp>& All)
    {
        const int32 PerColumn = FMath::DivideAndRoundUp(All.Num(), 2);
        const float W = 0.5f * (P.Size.X - 3.0f * Margin);
        for (int32 I = 0; I < All.Num(); ++I)
        {
            const float X = Margin + (I / PerColumn) * (W + Margin), Y = 176.0f + 66.0f * (I % PerColumn);
            P.Box(X, Y, W, 60.0f, FLinearColor(0.026f, 0.050f, 0.084f, 1.0f));
            P.Box(X + 8.0f, Y + 9.0f, 0.34f * W, 42.0f, KeyCap);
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

void FWindSimPainter::Round(float X, float Y, float W, float H, float Radius, const FLinearColor& Color) const
{
    constexpr int32 PerCorner = 6;
    const FVector2D C = FVector2D(X + 0.5f * W, Y + 0.5f * H) * Scale;
    TArray<FVector2D, TInlineAllocator<32>> Rim;
    const FVector2D Corners[] = {{X + W - Radius, Y + H - Radius}, {X + Radius, Y + H - Radius}, {X + Radius, Y + Radius}, {X + W - Radius, Y + Radius}};
    for (int32 I = 0; I < 4; ++I)
    {
        for (int32 J = 0; J <= PerCorner; ++J)
        {
            const double A = UE_DOUBLE_HALF_PI * (I + static_cast<double>(J) / PerCorner);
            Rim.Add((Corners[I] + FVector2D(FMath::Cos(A), FMath::Sin(A)) * Radius) * Scale);
        }
    }
    TArray<FCanvasUVTri> Triangles;
    for (int32 I = 0; I < Rim.Num(); ++I)
    {
        FCanvasUVTri T;
        T.V0_Pos = C;
        T.V1_Pos = Rim[I];
        T.V2_Pos = Rim[(I + 1) % Rim.Num()];
        T.V0_Color = T.V1_Color = T.V2_Color = Color;
        Triangles.Add(T);
    }
    FCanvasTriangleItem Item(Triangles, GWhiteTexture);
    Item.BlendMode = SE_BLEND_Translucent;
    Canvas->DrawItem(Item);
}

void FWindSimPainter::Picture(const UTexture* Texture, float X, float Y, float W, float H) const
{
    if (Texture == nullptr || Texture->GetResource() == nullptr) return;
    FCanvasTileItem Tile(FVector2D(X, Y) * Scale, Texture->GetResource(), FVector2D(W, H) * Scale, FLinearColor::White);
    Tile.BlendMode = SE_BLEND_Opaque;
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

FBox2D WindSimPages::GetFreeMap(double PageWidth)
{
    // Room for half a name beside each pin, and a whole one above it.
    double Left = 2.0 * (Margin + HomeLeftW + 145.0) / PageWidth - 1.0, Right = 1.0 - 2.0 * (Margin + HomeRightW + 145.0) / PageWidth;
    if (Right < Left + 0.2)
    {
        const double Middle = 0.5 * (Left + Right); // A narrow window
        Left = Middle - 0.1;
        Right = Middle + 0.1;
    }
    return FBox2D(FVector2D(Left, -0.80), FVector2D(Right, 0.60));
}

void WindSimPages::DrawHome(const FWindSimPainter& P, const AWindSimFlightPawn& Pawn)
{
    DrawHeader(P, TEXT("FREE FLIGHT LAB"),
               Pawn.IsOpeningSite() ? WsTr(TEXT("CHARGEMENT DU SITE..."), TEXT("LOADING THE SITE...")) : Pawn.HasLaunchedOnce() ? WsTr(TEXT("VOL EN PAUSE"), TEXT("FLIGHT PAUSED"))
                   : WsTr(TEXT("Simulateur de parapente sur de vrais sites"), TEXT("Paragliding simulator over real sites")), Margin);
    DrawToolbar(P, Pawn);
    const float Top = HeaderH + 16.0f, Bottom = P.Size.Y - FooterH - 16.0f;
    const float LeftW = P.bVr ? 560.0f : HomeLeftW, RightW = P.bVr ? P.Size.X - LeftW - 3.0f * Margin : HomeRightW;
    DrawEquipment(P, Pawn, Margin, Top, LeftW, Bottom - Top);
    const float X = P.Size.X - Margin - RightW;
    if (Pawn.IsWholeMapShown()) DrawSites(P, Pawn, X, Top, RightW);
    else DrawFlight(P, Pawn, X, Top, RightW, Bottom - Top);
    DrawFooter(P, P.bVr ? WsTr(TEXT("Viser + Gachette D : choisir   |   Stick : ligne et reglage   |   A : valider   |   B : retour"), TEXT("Point + right trigger: choose   |   Stick: row and setting   |   A: select   |   B: back"))
                        : Pawn.IsWholeMapShown()
                        ? WsTr(TEXT("Clic : choisir   |   Fleches : ligne et reglage   |   [Entree] Valider   |   [Esc] Retour   |   [F] Plein ecran"), TEXT("Click: choose   |   Arrows: row and setting   |   [Enter] Select   |   [Esc] Back   |   [F] Full screen"))
                        : WsTr(TEXT("Clic : choisir   |   Fleches : ligne et reglage   |   [Entree] Valider   |   [Espace] Decoller   |   [Esc] Toute la carte"), TEXT("Click: choose   |   Arrows: row and setting   |   [Enter] Select   |   [Space] Take off   |   [Esc] Whole map")),
               WsTr(TEXT("Carte : IGN - RGE ALTI, BD ORTHO. Relief x2,5"), TEXT("Map: IGN - RGE ALTI, BD ORTHO. Relief x2.5")));
}

void WindSimPages::DrawSite(const FWindSimPainter& P, const AWindSimFlightPawn& Pawn)
{
    const FWindSimSiteOption& Site = Pawn.GetSelectedSite();
    DrawHeader(P, Site.MenuName(), Site.RegionLabel, 250.0f);
    const bool bOver = P.Hit(Margin, 18.0f, 190.0f, 48.0f, EWindSimHit::Row, AWindSimFlightPawn::RowIntroMap);
    P.Box(Margin, 18.0f, 190.0f, 48.0f, bOver ? FLinearColor(0.16f, 0.46f, 0.66f, 1.0f) : FLinearColor(0.05f, 0.12f, 0.19f, 1.0f));
    P.Text(WsTr(TEXT("< Carte"), TEXT("< Map")), Margin + 10.0f, 32.0f, 170.0f, 21.0f, White, 0);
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
    const TCHAR* Ears = WsTr(TEXT("[Pg Suiv]"), TEXT("[Page Down]"));
    const TCHAR* Bar = WsTr(TEXT("[Espace]"), TEXT("[Space]"));
    const TCHAR* Lean = WsTr(TEXT("[Fleches G/D]"), TEXT("[Left/Right arrows]"));
    const TCHAR* Start = WsTr(TEXT("tenir [I], puis [Espace] pour courir"), TEXT("hold [I], then [Space] to run"));
    switch (Pawn.GetControlsTab())
    {
        case EWindSimControlsTab::Quest:
            P.Text(WS_PRINTF(TEXT("Mode de freinage : %s. %s"), TEXT("Brake mode: %s. %s"), *FWindSimVrControls::GetVrBrakeModeLabel(Mode), *FWindSimVrControls::GetVrBrakeModeHint(Mode)),
                   Margin, 100.0f, P.Size.X - 2.0f * Margin, 21.0f, Pale, 0);
            P.Text(WsTr(TEXT("MAIN GAUCHE"), TEXT("LEFT HAND")), Margin, 138.0f, 0.25f * P.Size.X, 21.0f, Amber);
            P.Text(WsTr(TEXT("MAIN DROITE"), TEXT("RIGHT HAND")), P.Size.X - Margin - 0.25f * P.Size.X, 138.0f, 0.25f * P.Size.X, 21.0f, Amber, 1);
            DrawController(P, Pawn, All, 168.0f, 670.0f, 7, 86.0f);
            Ears = WsTr(TEXT("appui bref sur A"), TEXT("short press on A"));
            Bar = WsTr(TEXT("stick en avant"), TEXT("stick forward"));
            Lean = WsTr(TEXT("stick de cote"), TEXT("stick sideways"));
            Start = WsTr(TEXT("tenir les 2 Grips, puis stick en avant"), TEXT("hold both Grips, then stick forward"));
            break;
        case EWindSimControlsTab::Gamepad:
            DrawController(P, Pawn, All, 110.0f, 728.0f, 5, 100.0f);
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
