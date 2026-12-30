// P4-A16: main menu, page of the site, controllers page, and a descent on big ears with the bar and the harness.
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "HAL/FileManager.h"
#include "Misc/Paths.h"
#include "WindSimFlightPawn.h"
#include "WindSimPages.h"
#include "WindSimRegionMap.h"
#include "WindSimSettings.h"
#include "WindSimSite.h"
#include "WindSimStudio.h"
#include "WindSimVrControls.h"

namespace
{
    using P = AWindSimFlightPawn;
    constexpr EAutomationTestFlags MenuFlags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWindSimMenuPagesTest, "WindSim.P4.MenuPages", MenuFlags)

bool FWindSimMenuPagesTest::RunTest(const FString& Parameters)
{
    (void)Parameters;
    P* Pawn = NewObject<P>();
    if (!TestTrue(TEXT("Session"), Pawn->GetSessionAdapter().CreateGroundLaunchSession())) return false;
    Pawn->ActionOpenIntroPage();

    // Each page only shows what belongs to it.
    const TArray<int32> Home = Pawn->GetIntroRows();
    TestTrue(TEXT("The main menu has the pilot and the wing"), Home.Contains(P::RowIntroPilot) && Home.Contains(P::RowIntroGlider));
    TestFalse(TEXT("but not the air"), Home.Contains(P::RowIntroWindSpeed) || Home.Contains(P::RowIntroGuide));
    TestFalse(TEXT("No flight to resume yet"), Home.Contains(P::RowIntroResume));
    Pawn->ActionMenuNavigate(-1);
    TestEqual(TEXT("The selection goes around the page"), Pawn->GetMenuSelectedIndex(), Home.Last());
    Pawn->ActionMenuNavigate(1);
    TestEqual(TEXT("and back"), Pawn->GetMenuSelectedIndex(), Home[0]);

    // Going back never starts a flight.
    Pawn->ActionCloseMenu();
    TestTrue(TEXT("Back on the main menu stays there"), Pawn->IsIntroPageOpen() && !Pawn->HasLaunchedOnce());

    Pawn->ActionContinueToSite();
    TestTrue(TEXT("The page of the site opens"), Pawn->IsSitePageOpen());
    const TArray<int32> Site = Pawn->GetIntroRows();
    TestTrue(TEXT("It has the air, the guide and the controllers"),
             Site.Contains(P::RowIntroWindSpeed) && Site.Contains(P::RowIntroGuide) && Site.Contains(P::RowIntroControls));
    TestFalse(TEXT("The wing is chosen on the main menu"), Site.Contains(P::RowIntroGlider));
    for (const int32 Row : Site) TestFalse(TEXT("Each row is explained"), P::GetIntroRowHelp(Row).IsEmpty());

    // The controllers, from the page of the site.
    Pawn->ActionMenuSelectAndActivate(P::RowIntroControls);
    TestTrue(TEXT("The controllers page opens"), Pawn->IsMenuHelpPageOpen());
    const EWindSimControlsTab First = Pawn->GetControlsTab();
    Pawn->ActionMenuAdjust(1);
    TestTrue(TEXT("Right shows another device"), Pawn->GetControlsTab() != First);
    Pawn->ActionMenuAdjust(-1);
    TestTrue(TEXT("and left the first one again"), Pawn->GetControlsTab() == First);
    Pawn->ActionCloseMenu();
    TestTrue(TEXT("Back to the page of the site"), Pawn->IsSitePageOpen() && !Pawn->IsMenuHelpPageOpen());

    // The fine settings of the air, from the page of the site.
    Pawn->ActionMenuSelectAndActivate(P::RowIntroAerology);
    TestTrue(TEXT("The air page opens"), Pawn->IsMenuAerologyPageOpen() && Pawn->GetCurrentMenuItemCount() == P::AerologyMenuItemCount);
    TestTrue(TEXT("with its own rows"), Pawn->GetMenuItemLabel(P::RowAeroBack).Contains(TEXT("Retour")));
    Pawn->ActionMenuSelectAndActivate(P::RowAeroBack);
    TestTrue(TEXT("Back on its row"), Pawn->IsSitePageOpen() && Pawn->GetMenuSelectedIndex() == P::RowIntroAerology);

    // Back to the main menu to change the site or the wing.
    Pawn->ActionMenuSelectAndActivate(P::RowIntroMap);
    TestTrue(TEXT("The main menu again"), Pawn->IsIntroPageOpen() && !Pawn->IsSitePageOpen() && Pawn->IsSiteSceneHidden());
    TestFalse(TEXT("on the launches of the site"), Pawn->IsWholeMapShown());
    Pawn->ActionCloseMenu();
    TestTrue(TEXT("then the whole map"), Pawn->IsWholeMapShown() && Pawn->IsIntroPageOpen());

    // A press on the map.
    TArray<FWindSimHit>& Hits = Pawn->GetPageHits();
    const auto Add = [&](double X0, double X1, EWindSimHit Kind, int32 Index)
    {
        FWindSimHit Hit;
        Hit.Box = FBox2D(FVector2D(X0, 0.0), FVector2D(X1, 1.0));
        Hit.Kind = Kind;
        Hit.Index = Index;
        Hits.Add(Hit);
    };
    Add(0.0, 0.5, EWindSimHit::Site, Pawn->GetSelectedSiteIndex());
    Add(0.4, 0.5, EWindSimHit::Launch, 0);
    TestFalse(TEXT("Beside everything, nothing"), Pawn->PressPageAt(FVector2D(0.8, 0.5)));
    TestTrue(TEXT("On the pin of the site"), Pawn->PressPageAt(FVector2D(0.1, 0.5)));
    TestFalse(TEXT("its launches show"), Pawn->IsWholeMapShown() || Pawn->IsSitePageOpen());
    // P4-A19: the settings of the chosen site open beside the map.
    const TArray<int32> Chosen = Pawn->GetIntroRows();
    TestTrue(TEXT("with the wind, the hour and the take-off beside the map"),
             Chosen.Contains(P::RowIntroWindSpeed) && Chosen.Contains(P::RowIntroHour) && Chosen.Contains(P::RowIntroTakeOff));
    TestTrue(TEXT("and still the wing and the pilot"), Chosen.Contains(P::RowIntroGlider) && Chosen.Contains(P::RowIntroPilot));
    TestEqual(TEXT("ready to take off"), Pawn->GetMenuSelectedIndex(), static_cast<int32>(P::RowIntroTakeOff));
    for (const int32 Row : Chosen) TestFalse(TEXT("Each row beside the map is explained"), P::GetIntroRowHelp(Row).IsEmpty());
    const auto GoTo = [Pawn](int32 Row) { for (int32 I = 0; I < 40 && Pawn->GetMenuSelectedIndex() != Row; ++I) Pawn->ActionMenuNavigate(1); };
    const FString Wind = Pawn->GetMenuItemValue(P::RowIntroWindSpeed);
    GoTo(P::RowIntroWindSpeed);
    Pawn->ActionMenuAdjust(1);
    TestTrue(TEXT("The wind changes without leaving the map"), Pawn->GetMenuItemValue(P::RowIntroWindSpeed) != Wind && !Pawn->IsSitePageOpen());
    Pawn->ActionMenuAdjust(-1);
    TestTrue(TEXT("What lies on top wins: the launch"), Pawn->PressPageAt(FVector2D(0.45, 0.5)));
    TestTrue(TEXT("chosen on the map, which stays"), Pawn->GetSelectedLaunchIndex() == 0 && !Pawn->IsWholeMapShown() && !Pawn->IsSitePageOpen());
    GoTo(P::RowIntroWindSpeed);
    Pawn->ActionCloseMenu();
    TestTrue(TEXT("Back on the whole map, on a row it has"), Pawn->IsWholeMapShown() && Pawn->GetIntroRows().Contains(Pawn->GetMenuSelectedIndex()));
    Pawn->ActionContinueToSite();
    TestTrue(TEXT("All the settings, on the spot"), Pawn->IsSitePageOpen());

    // With a flight under way, back resumes it unchanged.
    Pawn->ActionLaunchFromIntro();
    TestTrue(TEXT("Launched"), Pawn->HasLaunchedOnce() && !Pawn->IsMenuOpen());
    const uint64 Hash = Pawn->GetSessionAdapter().GetStateHash();
    Pawn->ActionToggleMenu();
    Pawn->ActionMenuSelectAndActivate(P::RowFlightSiteMenu);
    TestTrue(TEXT("From the flight to the page of the site"), Pawn->IsSitePageOpen() && Pawn->GetIntroRows().Contains(P::RowIntroResume));
    Pawn->ActionMenuSelectAndActivate(P::RowIntroResume);
    TestTrue(TEXT("and back to the flight"), !Pawn->IsMenuOpen() && !Pawn->IsSiteSceneHidden());
    TestTrue(TEXT("which did not move"), Pawn->GetSessionAdapter().GetStateHash() == Hash);

    // The three devices describe their controls.
    for (int32 Tab = 0; Tab < static_cast<int32>(EWindSimControlsTab::Count); ++Tab)
    {
        const TArray<FWindSimControlHelp> Items = WindSimPages::GetControls(static_cast<EWindSimControlsTab>(Tab), FWindSimComfortSettings().VrBrakeMode);
        TestTrue(TEXT("A device has its controls"), Items.Num() >= 10);
        for (const FWindSimControlHelp& Item : Items) TestFalse(TEXT("named and explained"), Item.Button.IsEmpty() || Item.Flight.IsEmpty());
    }
    // Each label is tied to a point of the 3D model.
    const auto Labels = [](EWindSimControlsTab Tab) { return WindSimPages::GetControls(Tab, FWindSimComfortSettings().VrBrakeMode).Num(); };
    TestEqual(TEXT("Points on the Quest controllers"), AWindSimStudio::GetTouchPointsCm().Num(), Labels(EWindSimControlsTab::Quest));
    TestEqual(TEXT("Points on the gamepad"), AWindSimStudio::GetGamepadPointsCm().Num(), Labels(EWindSimControlsTab::Gamepad));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWindSimMapBelowMenuTest, "WindSim.P4.MapBelowMenu", MenuFlags)

bool FWindSimMapBelowMenuTest::RunTest(const FString& Parameters)
{
    (void)Parameters;
    // In the headset the menu stands above the table of the map. It must not hide a site, even the farthest.
    const double MenuLowDeg = FMath::RadiansToDegrees(FMath::Atan2(0.5 * P::VrPageHeightCm - P::VrHomeUpCm, P::VrPageAheadCm));
    const auto Check = [&](const TCHAR* Name, const FVector& PlaceCm)
    {
        const double PinDeg = AWindSimRegionMap::GetTablePinBelowDeg(PlaceCm);
        TestTrue(*FString::Printf(TEXT("%s (%.1f deg) is below the menu (%.1f deg)"), Name, PinDeg, MenuLowDeg), PinDeg > MenuLowDeg + 2.0);
    };
    Check(TEXT("Planfait"), AWindSimRegionMap::ToMapCm(45.86, 6.22, 950.0));
    for (const FWindSimSiteOption& Site : FWindSimSiteOption::FindAll())
    {
        for (const FWindSimPlace& Launch : Site.Launches) Check(*Site.Id, AWindSimRegionMap::PlaceOnMapCm(Site, Launch));
    }
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWindSimEarsBarLeanTest, "WindSim.P4.EarsBarAndLean", MenuFlags)

bool FWindSimEarsBarLeanTest::RunTest(const FString& Parameters)
{
    (void)Parameters;
    // A short press keeps the ears, the next one opens them, a long press lasts as long as it is held.
    FWindSimEarsButton Ears;
    constexpr float Dt = 0.05f;
    TestTrue(TEXT("Pressed: ears"), Ears.Update(true, true, Dt));
    TestTrue(TEXT("Released early: kept"), Ears.Update(false, true, Dt) && Ears.Update(false, true, 5.0f));
    Ears.Update(true, true, Dt);
    TestFalse(TEXT("Second press: open"), Ears.Update(false, true, Dt));
    for (int32 I = 0; I < 20; ++I) TestTrue(TEXT("Held"), Ears.Update(true, true, Dt));
    TestFalse(TEXT("Long press released: open"), Ears.Update(false, true, Dt));
    Ears.Update(true, true, Dt);
    Ears.Update(false, true, Dt);
    TestFalse(TEXT("A stall or the ground opens them"), Ears.Update(false, false, Dt));
    TestFalse(TEXT("for good"), Ears.Update(false, true, Dt));

    // The stick keeps its axes and gives both full values in the corner of its circle.
    TestEqual(TEXT("Forward"), FWindSimVrControls::StretchDiagonal(0.0f, 0.8f), FVector2f(0.0f, 0.8f));
    TestEqual(TEXT("Side"), FWindSimVrControls::StretchDiagonal(-1.0f, 0.0f), FVector2f(-1.0f, 0.0f));
    const FVector2f Corner = FWindSimVrControls::StretchDiagonal(0.7071f, 0.7071f);
    TestTrue(TEXT("Corner"), Corner.X > 0.97f && Corner.Y > 0.97f);

    // The bar and the harness go through while the ears are held, on Touch and on a gamepad.
    FWindSimRawInputs Raw;
    Raw.bBigEarsButton = true;
    Raw.VrLeftStickX = Raw.VrLeftStickY = 0.7071f;
    const FWindSimVrPoseInput Pose;
    const FWindSimVrCalibration Calib;
    const FWindSimComfortSettings Comfort;
    FWindSimControlInput Input = P::ComputeMappedControlsP2(Raw, Pose, Calib, Comfort);
    TestTrue(TEXT("Touch: ears, bar and harness"), Input.BigEars > 0.9f && Input.SpeedBar > 0.9f && Input.WeightShift > 0.9f);
    Raw.VrLeftStickX = Raw.VrLeftStickY = 0.0f;
    Raw.GamepadLeftStickX = -0.7071f;
    Raw.GamepadLeftStickY = 0.7071f;
    Input = P::ComputeMappedControlsP2(Raw, Pose, Calib, Comfort);
    TestTrue(TEXT("Gamepad: the same"), Input.BigEars > 0.9f && Input.SpeedBar > 0.9f && Input.WeightShift < -0.9f);

    // In flight: down faster than without, still turning with the harness.
    FWindSimSessionAdapter Flight;
    if (!TestTrue(TEXT("Airborne"), Flight.CreateAirborneSession(EWindSimWindMode::Uniform))) return false;
    FWindSimControlInput Hands;
    Hands.LeftBrake = Hands.RightBrake = 0.0f;
    TestTrue(TEXT("Trim"), Flight.StepExactTicks(6000, Hands));
    const double Trim = Flight.GetTelemetry().SinkRateMs;
    FWindSimControlInput Descent = Hands;
    Descent.BigEars = Descent.SpeedBar = 1.0f;
    TestTrue(TEXT("Ears and bar"), Flight.StepExactTicks(8000, Descent));
    TestTrue(TEXT("Both are applied"), Flight.GetTelemetry().BigEars > 0.9f && Flight.GetTelemetry().AppliedSpeedBar > 0.9f);
    TestTrue(TEXT("It goes down faster"), Flight.GetTelemetry().SinkRateMs > Trim + 0.5);
    const float Heading = Flight.GetTelemetry().AttitudeUe.Rotator().Yaw;
    Descent.WeightShift = 1.0f;
    TestTrue(TEXT("Lean"), Flight.StepExactTicks(5000, Descent));
    TestTrue(TEXT("The harness turns it"), FMath::Abs(FMath::FindDeltaAngleDegrees(Heading, Flight.GetTelemetry().AttitudeUe.Rotator().Yaw)) > 8.0f);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWindSimLeanSettingTest, "WindSim.P4.HeadsetLeanSaved", MenuFlags)

bool FWindSimLeanSettingTest::RunTest(const FString& Parameters)
{
    (void)Parameters;
    TestTrue(TEXT("On by default (body position steers the harness)"), FWindSimSavedSettings().bHeadsetLean);
    const FString Path = FPaths::ProjectSavedDir() / TEXT("Tests/lean-settings.json");
    FWindSimSavedSettings Written;
    Written.bHeadsetLean = false;
    TestTrue(TEXT("Write"), Written.Save(Path));
    FWindSimSavedSettings Read;
    TestTrue(TEXT("Read"), FWindSimSavedSettings::Load(Path, Read));
    TestFalse(TEXT("Kept"), Read.bHeadsetLean);
    IFileManager::Get().Delete(*Path);
    return true;
}

#endif
