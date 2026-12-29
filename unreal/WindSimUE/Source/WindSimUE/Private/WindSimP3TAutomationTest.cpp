#include "Dom/JsonObject.h"
#include "HAL/FileManager.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "WindSimAerologyActor.h"
#include "WindSimCloudscape.h"
#include "WindSimFlightPawn.h"
#include "WindSimSite.h"
#include "WindSimGuidePathActor.h"
#include "WindSimRouteActor.h"
#include "WindSimRouteResults.h"
#include "WindSimSessionAdapter.h"
#include "WindSimVarioComponent.h"
#include "WindSimWindSynth.h"
#include "WindSimWindsockActor.h"

#if WITH_AUTOMATION_TESTS

namespace
{
constexpr EAutomationTestFlags P3TFlags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext |
    EAutomationTestFlags::ProductFilter;

TSharedPtr<FJsonObject> ParseJson(const FString& Text)
{
    TSharedPtr<FJsonObject> Root;
    FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Root);
    return Root;
}

/** First difference between two JSON values, with 1e-3 between numbers. Empty when they match. */
FString JsonDifference(const TSharedPtr<FJsonValue>& A, const TSharedPtr<FJsonValue>& B, const FString& Path)
{
    if (!A.IsValid() || !B.IsValid() || A->Type != B->Type)
    {
        return Path + TEXT(" is missing or has another type");
    }
    if (A->Type == EJson::Number)
    {
        return FMath::Abs(A->AsNumber() - B->AsNumber()) <= 1.0e-3 ? FString()
            : FString::Printf(TEXT("%s: %f and %f"), *Path, A->AsNumber(), B->AsNumber());
    }
    if (A->Type == EJson::Object)
    {
        TSet<FString> Keys;
        for (const auto& Pair : A->AsObject()->Values) Keys.Add(FString(Pair.Key));
        for (const auto& Pair : B->AsObject()->Values) Keys.Add(FString(Pair.Key));
        for (const FString& Key : Keys)
        {
            const FString Difference = JsonDifference(A->AsObject()->TryGetField(Key), B->AsObject()->TryGetField(Key),
                                                      Path + TEXT("/") + Key);
            if (!Difference.IsEmpty()) return Difference;
        }
        return FString();
    }
    if (A->Type == EJson::Array)
    {
        if (A->AsArray().Num() != B->AsArray().Num()) return Path + TEXT(" has another length");
        for (int32 I = 0; I < A->AsArray().Num(); ++I)
        {
            const FString Difference = JsonDifference(A->AsArray()[I], B->AsArray()[I], FString::Printf(TEXT("%s/%d"), *Path, I));
            if (!Difference.IsEmpty()) return Difference;
        }
        return FString();
    }
    if (A->Type == EJson::Boolean) return A->AsBool() == B->AsBool() ? FString() : Path;
    return A->AsString() == B->AsString() ? FString() : Path;
}

FWindSimAerologySettings ModeSettings(EWindSimThermalMode Mode, int32 Seed = 7)
{
    FWindSimAerologySettings S;
    S.InstabilityLevel = 3;
    S.SelectThermalMode(Mode);
    S.DaySeed = Seed;
    return S;
}

/** Short synthetic route: leave a small cylinder around the airborne start and glide south into a wide goal. */
FString WriteRoute()
{
    const FString Path = FPaths::CreateTempFilename(*FPaths::ProjectIntermediateDir(), TEXT("route"), TEXT(".json"));
    FFileHelper::SaveStringToFile(
        TEXT("{\"schema_version\":0,\"site_id\":\"test\",\"status\":\"estimate\",\"routes\":[{\"id\":\"short\",\"name\":\"Essai\","
             "\"status\":\"estimate\",\"level\":1,\"distance_m\":500,\"required_glide\":4.0,\"climbs_needed\":0,\"turnpoints\":["
             "{\"name\":\"Depart\",\"kind\":\"start\",\"east_m\":-150,\"north_m\":-90,\"radius_m\":30,\"ground_m\":251},"
             "{\"name\":\"But\",\"kind\":\"goal\",\"east_m\":0,\"north_m\":-500,\"radius_m\":200,\"ground_m\":110}]}]}"),
        *Path, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
    return Path;
}
} // namespace

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWindSimScenarioPresetsTest, "WindSim.P3.ScenarioPresets", P3TFlags)

bool FWindSimScenarioPresetsTest::RunTest(const FString& Parameters)
{
    (void)Parameters;
    // The menu and the command line fly the same preset day.
    for (const TCHAR* Name : {TEXT("calm-morning"), TEXT("spring-thermal"), TEXT("strong-ridge")})
    {
        const FString Path = FWindSimSessionAdapter::GetPresetScenarioPath(Name);
        FWindSimAerologySettings Settings;
        FString Wind;
        if (!TestTrue(FString::Printf(TEXT("%s has conditions"), Name), FWindSimSessionAdapter::LoadScenarioConditions(Path, Settings)) ||
            !TestTrue(TEXT("and a wind"), FWindSimSessionAdapter::LoadScenarioWindJson(Path, Wind)))
        {
            continue;
        }
        const auto Menu = ParseJson(FWindSimSessionAdapter::BuildCustomAerologyWindJson(Settings));
        const auto File = ParseJson(Wind);
        if (TestTrue(TEXT("Both winds parse"), Menu.IsValid() && File.IsValid()))
        {
            TestEqual(FString::Printf(TEXT("%s: menu wind and scenario wind"), Name),
                      JsonDifference(MakeShared<FJsonValueObject>(Menu), MakeShared<FJsonValueObject>(File), TEXT("wind")), FString());
        }
    }
    // The row on the start page applies them.
    AWindSimFlightPawn* Pawn = NewObject<AWindSimFlightPawn>();
    Pawn->ActionOpenIntroPage();
    Pawn->ActionApplyIntroPreset(4);
    TestEqual(TEXT("Spring is in April"), Pawn->GetAerologySettings().Month, 4);
    Pawn->ActionApplyIntroPreset(1);
    TestEqual(TEXT("The calm morning is stable"), Pawn->GetAerologySettings().InstabilityLevel, 0);
    Pawn->ActionApplyIntroPreset(5);
    TestEqual(TEXT("The list wraps to the default day"), Pawn->GetAerologySettings().Month, 6);
    FWindSimAerologySettings Unchanged;
    Unchanged.Month = 3;
    TestFalse(TEXT("A missing file is refused"), FWindSimSessionAdapter::LoadScenarioConditions(TEXT("no-such-file.json"), Unchanged));
    TestEqual(TEXT("and changes nothing"), Unchanged.Month, 3);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWindSimThermalModesTest, "WindSim.P3T.ThermalModes", P3TFlags)

bool FWindSimThermalModesTest::RunTest(const FString& Parameters)
{
    (void)Parameters;
    const FWindSimControlInput Neutral;
    const auto Clouds = [](const FWindSimSessionAdapter& S)
    {
        TArray<double> Out;
        for (int32 I = 0; I < S.GetThermalCount(); ++I)
        {
            FWindSimThermalInfo Info;
            Out.Add(S.QueryThermalInfo(I, Info) ? Info.StrengthMs : -1.0);
        }
        return Out;
    };
    const auto Range = [](const TArray<TArray<double>>& Samples)
    {
        double Largest = 0.0;
        for (int32 I = 0; I < Samples[0].Num(); ++I)
        {
            double Low = 1.0e9, High = -1.0e9;
            for (const TArray<double>& Sample : Samples)
            {
                Low = FMath::Min(Low, Sample[I]);
                High = FMath::Max(High, Sample[I]);
            }
            Largest = FMath::Max(Largest, High - Low);
        }
        return Largest;
    };

    double Change[5] = {};
    for (int32 Mode = 1; Mode <= 4; ++Mode)
    {
        FWindSimSessionAdapter A, B;
        const FWindSimAerologySettings Day = ModeSettings(static_cast<EWindSimThermalMode>(Mode));
        if (!TestTrue(TEXT("Two sessions with the mode"),
                      A.CreateHighSession() && B.CreateHighSession() &&
                          A.ApplyCustomAerology(Day) && B.ApplyCustomAerology(Day)) ||
            !TestTrue(TEXT("The day has thermals"), A.GetThermalCount() > 0))
        {
            return false;
        }
        TArray<TArray<double>> Samples;
        for (int32 K = 0; K < 8; ++K)
        {
            Samples.Add(Clouds(A));
            A.StepExactTicks(5000, Neutral);
            B.StepExactTicks(5000, Neutral);
        }
        Change[Mode] = Range(Samples);
        TestEqual(TEXT("The same day number gives the same air and the same flight"), A.GetStateHash(), B.GetStateHash());
    }
    TestTrue(TEXT("Stable thermals do not change"), Change[1] < 1.0e-6);
    TestTrue(TEXT("Living thermals change"), Change[2] > 0.1);
    TestTrue(TEXT("Engaged thermals change"), Change[3] > 0.1);

    // Another day number is another day.
    const FString DayA = FWindSimSessionAdapter::BuildCustomAerologyWindJson(ModeSettings(EWindSimThermalMode::Random, 7));
    const FString DayB = FWindSimSessionAdapter::BuildCustomAerologyWindJson(ModeSettings(EWindSimThermalMode::Random, 8));
    TestNotEqual(TEXT("Day numbers reach the simulation"), DayA, DayB);

    // One switch per effect.
    FWindSimAerologySettings Windy = ModeSettings(EWindSimThermalMode::Living);
    Windy.BreezeSpeedMs = 9.0f;
    FWindSimSessionAdapter S;
    AWindSimAerologyActor* Aero = NewObject<AWindSimAerologyActor>();
    TestTrue(TEXT("Windy day"), S.CreateGroundLaunchSession() && S.ApplyCustomAerology(Windy));
    Aero->RebuildFromSession(S);
    TestTrue(TEXT("Rollers behind the ridge"), Aero->GetRollerCount() > 0);
    Windy.bRotors = false;
    TestTrue(TEXT("Rotors off"), S.ApplyCustomAerology(Windy));
    Aero->RebuildFromSession(S);
    TestEqual(TEXT("No rollers"), Aero->GetRollerCount(), 0);
    Windy.bThermals = false;
    TestTrue(TEXT("Thermals off"), S.ApplyCustomAerology(Windy));
    for (int32 I = 0; I < S.GetThermalCount(); ++I)
    {
        FWindSimThermalInfo Info;
        TestTrue(TEXT("No lift is left"), !S.QueryThermalInfo(I, Info) || Info.StrengthMs < 1.0e-6);
    }
    Windy.bGusts = Windy.bTurbulence = false;
    TestTrue(TEXT("Gusts and turbulence off"), S.ApplyCustomAerology(Windy));
    FVector First, Later;
    S.QueryWindEnuMs(0.0, -300.0, 500.0, First);
    S.StepExactTicks(9000, Neutral);
    S.QueryWindEnuMs(0.0, -300.0, 500.0, Later);
    TestTrue(TEXT("The air is steady with every effect off"), First.Equals(Later, 0.6));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWindSimLiveCumulusTest, "WindSim.P3T.CumulusFollowThermals", P3TFlags)

bool FWindSimLiveCumulusTest::RunTest(const FString& Parameters)
{
    (void)Parameters;
    AWindSimFlightPawn* Pawn = NewObject<AWindSimFlightPawn>();
    FWindSimSessionAdapter& S = Pawn->GetSessionAdapter();
    FWindSimSessionAdapter Plain;
    const FWindSimAerologySettings Day = ModeSettings(EWindSimThermalMode::Living);
    if (!TestTrue(TEXT("Sessions"), S.CreateHighSession() && Plain.CreateHighSession() && Plain.ApplyCustomAerology(Day)))
    {
        return false;
    }
    Pawn->ApplyAerologySettings(Day);
    auto* Sky = Pawn->FindComponentByClass<UWindSimCloudscapeComponent>();
    const int32 Thermals = S.GetThermalCount();
    if (!TestNotNull(TEXT("Cloud component"), Sky) || !TestTrue(TEXT("Thermals"), Thermals > 0) ||
        !TestEqual(TEXT("Every thermal has its cloud"), Sky->GetThermalCloudCount(), Thermals))
    {
        return false;
    }
    const FWindSimControlInput Neutral;
    TArray<double> Smallest, Largest;
    Smallest.Init(1.0e9, Thermals);
    Largest.Init(-1.0, Thermals);
    int32 Wrong = 0;
    for (int32 K = 0; K < 60; ++K)
    {
        S.StepExactTicks(10000, Neutral);
        Plain.StepExactTicks(10000, Neutral);
        Sky->UpdateFromSession(S);
        for (int32 I = 0; I < Thermals; ++I)
        {
            FWindSimThermalInfo Info;
            S.QueryThermalInfo(I, Info);
            const FWindSimCloud& Cloud = Sky->GetClouds()[I];
            // Height drawn in the middle of the cloud. Another cloud may cover the same place.
            const double Now = Info.Cloud < 1.0e-6 ? Cloud.Amount : Sky->GetDrawnHeightM(Cloud.CentreM.X, Cloud.CentreM.Y);
            Smallest[I] = FMath::Min(Smallest[I], Now);
            Largest[I] = FMath::Max(Largest[I], Now);
            // A cloud is seen exactly where the simulation has one.
            Wrong += Info.Cloud > 0.5 && Now < 60.0 ? 1 : 0;
            Wrong += Info.Cloud < 1.0e-6 && Now > 0.0 ? 1 : 0;
            Wrong += Info.Cloud > 0.0 && FMath::Abs(Cloud.CentreM.X - Info.CloudBaseEnuM.X) > 1.0 ? 1 : 0;
        }
        if (S.GetTelemetry().bTouchdown) break;
    }
    TestEqual(TEXT("Clouds match the thermals of the simulation"), Wrong, 0);
    int32 Alive = 0;
    for (int32 I = 0; I < Thermals; ++I) Alive += Largest[I] > 2.0 * Smallest[I] + 60.0 ? 1 : 0;
    TestTrue(TEXT("At least one cloud grows or fades"), Alive > 0);
    TestEqual(TEXT("Drawing clouds never changes the flight"), S.GetStateHash(), Plain.GetStateHash());
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWindSimCloudHeightTest, "WindSim.P4.CloudsAboveTheGround", P3TFlags)

bool FWindSimCloudHeightTest::RunTest(const FString& Parameters)
{
    (void)Parameters;
    const FWindSimSiteOption Before = FWindSimSiteOption::Active();
    for (const FWindSimSiteOption& Site : FWindSimSiteOption::FindAll())
    {
        FWindSimSiteOption::SetActive(Site);
        for (const EWindSimThermalMode Mode : {EWindSimThermalMode::Free, EWindSimThermalMode::Living})
        {
            FWindSimSessionAdapter S;
            FWindSimAerologySettings Day = ModeSettings(Mode);
            Day.AdaptToActiveSite();
            if (!TestTrue(Site.Id + TEXT(": session"), S.CreateGroundLaunchSession() && S.ApplyCustomAerology(Day))) continue;
            auto* Sky = NewObject<UWindSimCloudscapeComponent>();
            Sky->Rebuild(S, EWindSimWeatherCondition::ScatteredCumulus, true);
            const TArray<FWindSimCloud>& Clouds = Sky->GetClouds();
            const int32 Thermals = Sky->GetThermalCloudCount();
            TestTrue(Site.Id + TEXT(": distant clouds"), Clouds.Num() > Thermals + 20);
            int32 Low = 0, Misleading = 0;
            double Lowest = 1.0e9, Highest = 0.0;
            for (int32 I = 0; I < Clouds.Num(); ++I)
            {
                const FWindSimCloud& C = Clouds[I];
                Low += C.BaseM < Sky->HighestGroundM(S, C.CentreM, C.RadiusM) + UWindSimCloudscapeComponent::GroundClearanceM - 1.0 ? 1 : 0;
                Lowest = FMath::Min(Lowest, C.BaseM);
                Highest = FMath::Max(Highest, C.BaseM);
                for (int32 T = 0; T < Thermals && I >= Thermals; ++T)
                {
                    Misleading += FVector2D::Distance(C.CentreM, Clouds[T].CentreM) < 0.8 * UWindSimCloudscapeComponent::DecorDistanceM ? 1 : 0;
                }
            }
            AddInfo(FString::Printf(TEXT("%s mode %d: %d thermal clouds, %d distant, level %.0f m, bases %.0f to %.0f m"), *Site.Id,
                                    static_cast<int32>(Mode), Thermals, Clouds.Num() - Thermals, Sky->GetLevelM(), Lowest, Highest));
            TestEqual(Site.Id + TEXT(": clouds in the ground"), Low, 0);
            TestEqual(Site.Id + TEXT(": distant clouds near a thermal"), Misleading, 0);
            TestTrue(Site.Id + TEXT(": the base is well above the launch"), Lowest > Site.LaunchElevationM + 500.0);
        }
    }
    FWindSimSiteOption::SetActive(Before);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWindSimWindsockTest, "WindSim.P3.WindsockFollowsWind", P3TFlags)

bool FWindSimWindsockTest::RunTest(const FString& Parameters)
{
    (void)Parameters;
    FWindSimAerologySettings Day;
    Day.InstabilityLevel = 0;
    Day.bThermals = Day.bGusts = Day.bTurbulence = Day.bRotors = false;
    double Rise[2] = {};
    int32 Case = 0;
    for (const float SpeedMs : {2.0f, 10.0f})
    {
        for (const float FromDeg : {180.0f, 270.0f})
        {
            Day.BreezeSpeedMs = SpeedMs;
            Day.BreezeFromDeg = FromDeg;
            FWindSimSessionAdapter S;
            if (!TestTrue(TEXT("Session"), S.CreateGroundLaunchSession() && S.ApplyCustomAerology(Day))) return false;
            AWindSimWindsockActor* Sock = NewObject<AWindSimWindsockActor>();
            Sock->Place(S, 134.8, -700.0);
            const uint64 Before = S.GetStateHash();
            Sock->UpdateFromSession(S);
            TestEqual(TEXT("The windsock never changes the flight"), S.GetStateHash(), Before);
            for (int32 K = 0; K < 40; ++K)
            {
                S.StepExactTicks(250, FWindSimControlInput());
                Sock->UpdateFromSession(S);
            }
            double Ground = 0.0;
            FVector Wind;
            S.QueryTerrainElevationM(134.8, -700.0, Ground);
            S.QueryWindEnuMs(134.8, -700.0, Ground + AWindSimWindsockActor::MastM, Wind);
            const FVector Sock2D = Sock->GetSockDirectionEnu().GetSafeNormal2D();
            TestTrue(TEXT("The free end is downwind"), FVector::DotProduct(Sock2D, Wind.GetSafeNormal2D()) > 0.95);
            Rise[Case] = Sock->GetSockDirectionEnu().Z;
        }
        ++Case;
    }
    TestTrue(TEXT("Strong wind lifts the sock"), Rise[1] > Rise[0] + 0.2);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWindSimWindSoundTest, "WindSim.P4.WindSound", P3TFlags)

bool FWindSimWindSoundTest::RunTest(const FString& Parameters)
{
    (void)Parameters;
    constexpr int32 Rate = 48000;
    struct FHeard
    {
        double Rms[2] = {};
        double Peak = 0.0;
        double Bright = 0.0; // Level of the sample differences over the level: grows with the pitch
    };
    // Twenty seconds of steady flight, without the first one: the slow gusts need time to average out.
    const auto Listen = [](const FWindSimWindSoundInput& In, const TCHAR* Name) {
        constexpr int32 Seconds = 21;
        FWindSimWindSynth Synth(Rate);
        Synth.SetInput(In);
        TArray<float> S;
        S.SetNumZeroed(2 * Seconds * Rate);
        Synth.Render(S.GetData(), Seconds * Rate);
        // -WindSimSoundDump=Folder keeps the raw 32 bit float stereo for a listener or an analyser.
        FString Folder;
        if (FParse::Value(FCommandLine::Get(), TEXT("WindSimSoundDump="), Folder))
        {
            FFileHelper::SaveArrayToFile(TArrayView<const uint8>(reinterpret_cast<const uint8*>(S.GetData()), S.Num() * 4),
                                         *FPaths::Combine(Folder, FString(Name) + TEXT(".f32")));
        }
        FHeard H;
        double Sum = 0.0, Steps = 0.0;
        for (int32 I = 2 * Rate; I < S.Num(); ++I)
        {
            H.Rms[I % 2] += FMath::Square(S[I]);
            H.Peak = FMath::Max(H.Peak, static_cast<double>(FMath::Abs(S[I])));
            Sum += FMath::Square(S[I]);
            Steps += FMath::Square(S[I] - S[I - 2]);
        }
        for (double& R : H.Rms) R = FMath::Sqrt(R / ((Seconds - 1.0) * Rate));
        H.Bright = FMath::Sqrt(Steps / FMath::Max(Sum, 1.0e-12));
        return H;
    };
    FWindSimWindSoundInput In;
    TestTrue(TEXT("Still air is silent"), Listen(In, TEXT("still")).Peak < 1.0e-4);
    In.AirspeedMs = 7.0f;
    const FHeard Slow = Listen(In, TEXT("slow"));
    In.AirspeedMs = 10.5f;
    const FHeard Trim = Listen(In, TEXT("trim"));
    In.AirspeedMs = 22.0f;
    const FHeard Fast = Listen(In, TEXT("spiral"));
    AddInfo(FString::Printf(TEXT("RMS slow %.4f, trim %.4f, spiral %.4f; spiral peak %.2f"), Slow.Rms[0], Trim.Rms[0],
                            Fast.Rms[0], Fast.Peak));
    TestTrue(TEXT("Trim speed stays under the vario"), Trim.Rms[0] > 0.03 && Trim.Rms[0] < 0.09);
    TestTrue(TEXT("Slowing down is clearly quieter"), Slow.Rms[0] < 0.6 * Trim.Rms[0]);
    TestTrue(TEXT("A spiral is much louder"), Fast.Rms[0] > 2.5 * Trim.Rms[0]);
    TestTrue(TEXT("Faster air sounds brighter"), Fast.Bright > Trim.Bright && Trim.Bright > Slow.Bright);
    In.AirspeedMs = 10.5f;
    In.WindAngleRad = UE_HALF_PI;
    const FHeard Turned = Listen(In, TEXT("turned"));
    TestTrue(TEXT("The ear in the wind hears more"), Turned.Rms[1] > 1.5 * Turned.Rms[0]);
    In.WindAngleRad = 0.0f;
    In.Turbulence = 0.7f;
    const FHeard Rough = Listen(In, TEXT("turbulent"));
    TestTrue(TEXT("An open wing adds no sound in turbulence"),
             Rough.Rms[0] < 1.2 * Trim.Rms[0] && Rough.Peak < 1.5 * Trim.Peak);
    In.Flap = 0.8f;
    const FHeard Folded = Listen(In, TEXT("collapse"));
    TestTrue(TEXT("A collapse rustles softly, without claps"),
             Folded.Rms[0] > 1.03 * Rough.Rms[0] && Folded.Rms[0] < 1.6 * Rough.Rms[0] && Folded.Peak < 1.8 * Trim.Peak);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWindSimRoutesTest, "WindSim.P3T.RoutesInGame", P3TFlags)

bool FWindSimRoutesTest::RunTest(const FString& Parameters)
{
    (void)Parameters;
    const FString RouteFile = WriteRoute();
    const FString Results = FPaths::CreateTempFilename(*FPaths::ProjectIntermediateDir(), TEXT("results"), TEXT(".jsonl"));
    IFileManager::Get().Delete(*Results, false, false, true);

    AWindSimFlightPawn* Pawn = NewObject<AWindSimFlightPawn>();
    Pawn->SetRouteResultsPath(Results);
    FWindSimSessionAdapter& S = Pawn->GetSessionAdapter();
    FWindSimSessionAdapter Plain;
    if (!TestTrue(TEXT("Sessions"), S.CreateAirborneSession(EWindSimWindMode::Uniform) &&
                                        Plain.CreateAirborneSession(EWindSimWindMode::Uniform)) ||
        !TestTrue(TEXT("Routes load"), S.LoadRoutes(RouteFile)) || !TestEqual(TEXT("One route"), S.GetRoutes().Num(), 1))
    {
        return false;
    }
    const FWindSimRoute Route = S.GetRoutes()[0];
    // Light stable air: the low airborne start cannot reach the goal against the wind of the scenario.
    FWindSimAerologySettings Light;
    Light.InstabilityLevel = 0;
    Light.BreezeSpeedMs = 2.5f;
    Pawn->ApplyAerologySettings(Light);
    TestTrue(TEXT("Same air for the plain flight"), Plain.ApplyCustomAerology(Light));
    TestTrue(TEXT("The route is read whole"), Route.Turnpoints.Num() == 2 && Route.Turnpoints[1].bGoal && Route.Name == TEXT("Essai"));

    // The start page selects it.
    Pawn->ActionOpenIntroPage();
    TestTrue(TEXT("Without a route"), Pawn->GetMenuItemValue(AWindSimFlightPawn::RowIntroRoute).Contains(TEXT("Aucun")));
    Pawn->SetMenuSelectedIndex(AWindSimFlightPawn::RowIntroRoute);
    Pawn->ActionMenuAdjust(1);
    TestEqual(TEXT("Route selected"), S.GetSelectedRoute(), 0);
    TestTrue(TEXT("and named"), Pawn->GetMenuItemValue(AWindSimFlightPawn::RowIntroRoute).Contains(TEXT("Essai")));
    TestTrue(TEXT("No result before the start"), Pawn->GetRouteText().IsEmpty());

    AWindSimRouteActor* Actor = NewObject<AWindSimRouteActor>();
    const FWindSimGuide NoGuide;
    const FVector Eye = S.GetTelemetry().PositionUeCm;
    Actor->ShowTargets(AWindSimRouteActor::FindTargets(NoGuide, &Route, 0, S), S, Eye);
    TestTrue(TEXT("Inside the start, the goal is the place to reach"), Actor->GetTargets().Num() == 1 && Actor->GetTargets()[0].bNext);
    TestTrue(TEXT("with its name and distance"), Actor->GetSignText(0).StartsWith(TEXT("ARRIVEE : ")) && Actor->GetSignText(0).EndsWith(TEXT("m")));
    FWindSimRoute Outside = Route;
    Outside.Turnpoints[0].CenterEnuM += FVector(2000.0, 0.0, 0.0);
    Actor->ShowTargets(AWindSimRouteActor::FindTargets(NoGuide, &Outside, 0, S), S, Eye);
    TestTrue(TEXT("Outside, the start first and then the goal"), Actor->GetTargets().Num() == 2 && Actor->GetTargets()[0].bNext && !Actor->GetTargets()[1].bNext);
    Actor->ShowTargets(AWindSimRouteActor::FindTargets(NoGuide, nullptr, 0, S), S, Eye);
    TestEqual(TEXT("No route, nothing to reach"), Actor->GetTargets().Num(), 0);
    TestTrue(TEXT("The order names the place and the side"), FWindSimGuide::GetRouteOrder(Route, S.GetRouteProgress(), S.GetTelemetry()).StartsWith(TEXT("2/2 ")));

    // The legs, as arrows
    AWindSimGuidePathActor* Arrows = NewObject<AWindSimGuidePathActor>();
    const uint64 BeforeArrows = S.GetStateHash();
    Arrows->ShowPath(FWindSimGuide(), &Route, 0, S);
    TestTrue(TEXT("Arrows to the goal"), Arrows->GetArrowCount() > 0 &&
             FVector::Dist2D(Arrows->GetPath().Last().EnuM, Route.Turnpoints[1].CenterEnuM) < 1.0);
    TestTrue(TEXT("Inside the start, straight to the first beacon"), Arrows->GetPath().Last().Leg == EWindSimPathLeg::NextLeg);
    FWindSimRoute Away = Route;
    Away.Turnpoints[0].CenterEnuM += FVector(2000.0, 0.0, 0.0);
    const TArray<FWindSimPathPoint> Legs = AWindSimGuidePathActor::PlanRoute(Away, 0, S);
    TestTrue(TEXT("Outside, the next leg and then the others"), Legs[0].Leg == EWindSimPathLeg::NextLeg &&
             Legs.Last().Leg == EWindSimPathLeg::LaterLeg);
    TestTrue(TEXT("Drawing changes nothing"), S.GetStateHash() == BeforeArrows);
    Arrows->ShowPath(FWindSimGuide(), nullptr, 0, S);
    TestEqual(TEXT("No route, no arrows"), Arrows->GetArrowCount(), 0);

    const auto Fly = [&](int32 MaxSeconds, FWindSimSessionAdapter* Other)
    {
        FWindSimControlInput Trim;
        Trim.LeftBrake = Trim.RightBrake = 0.1f;
        for (int32 K = 0; K < MaxSeconds && !S.GetRouteProgress().bFinished; ++K)
        {
            // Steer to the goal: the scenario does not start on the line.
            const FWindSimTelemetry& T = S.GetTelemetry();
            const FVector Forward = T.AttitudeUe.GetForwardVector();
            const double Heading = FMath::RadiansToDegrees(FMath::Atan2(Forward.X, -Forward.Y));
            const double Error = FMath::FindDeltaAngleDegrees(Heading, S.GetRouteProgress().BearingDeg);
            Trim.WeightShift = static_cast<float>(FMath::Clamp(Error / 60.0, -0.6, 0.6));
            S.StepExactTicks(1000, Trim);
            if (Other != nullptr) Other->StepExactTicks(1000, Trim);
            Pawn->UpdateRoute();
        }
        const FWindSimTelemetry& T = S.GetTelemetry();
        AddInfo(FString::Printf(TEXT("Route flight ends at %.0f s, E %.0f N %.0f, %.0f m above the ground, turnpoint %d"),
                                T.SimTimeS, T.EastM, T.NorthM, T.AltitudeAglM, S.GetRouteProgress().Next));
        return S.GetRouteProgress();
    };
    const FWindSimRouteProgress Done = Fly(150, &Plain);
    TestTrue(TEXT("The route is flown"), Done.bStarted && Done.bFinished && Done.ElapsedS > 1.0);
    TestEqual(TEXT("Following a route never changes the flight"), S.GetStateHash(), Plain.GetStateHash());
    TestTrue(TEXT("The end is announced"), Pawn->IsRouteJustFinished() && Pawn->GetRouteText().Contains(TEXT("termine en")) &&
                                                Pawn->GetRouteText().Contains(TEXT("premier temps")));
    TArray<FString> Lines;
    Pawn->UpdateRoute();
    FFileHelper::LoadFileToStringArray(Lines, *Results);
    Lines.RemoveAll([](const FString& L) { return L.IsEmpty(); });
    TestEqual(TEXT("Saved once"), Lines.Num(), 1);

    // The same flight again compares with the first.
    TestTrue(TEXT("Restart"), S.ResetSession());
    Pawn->UpdateRoute();
    TestFalse(TEXT("The progress starts over"), S.GetRouteProgress().bFinished);
    Fly(150, nullptr);
    TestTrue(TEXT("The best time is shown"), Pawn->GetRouteText().Contains(TEXT("record :")));

    // Changing the air on the way does not count.
    TestTrue(TEXT("Restart again"), S.ResetSession());
    Pawn->UpdateRoute();
    for (int32 K = 0; K < 60 && !S.GetRouteProgress().bStarted; ++K)
    {
        S.StepExactTicks(1000, FWindSimControlInput());
        Pawn->UpdateRoute();
    }
    if (TestTrue(TEXT("Started, not finished"), S.GetRouteProgress().bStarted && !S.GetRouteProgress().bFinished))
    {
        TestTrue(TEXT("An unfinished route says so"), Pawn->GetRouteText().Contains(TEXT("non termine")));
        FWindSimAerologySettings Other;
        Other.InstabilityLevel = 0;
        Pawn->ApplyAerologySettings(Other);
        TestTrue(TEXT("The new air keeps the route"), S.GetSelectedRoute() == 0);
        Fly(200, nullptr);
        TestTrue(TEXT("Not ranked"), Pawn->GetRouteText().Contains(TEXT("non classe")));
        Lines.Reset();
        FFileHelper::LoadFileToStringArray(Lines, *Results);
        Lines.RemoveAll([](const FString& L) { return L.IsEmpty(); });
        TestEqual(TEXT("and not saved"), Lines.Num(), 2);
    }

    // Vario box
    UWindSimVarioComponent* Vario = NewObject<UWindSimVarioComponent>();
    FWindSimRouteProgress P;
    P.bActive = P.bStarted = true;
    P.Next = 1;
    P.DistanceToNextM = 1200.0;
    P.BearingDeg = 182.0;
    P.GlideToNext = 6.4;
    P.ElapsedS = 65.0;
    Vario->SetRoute(&Route, P);
    TestTrue(TEXT("Next turnpoint and bearing"), Vario->GetRouteLine1().Contains(TEXT("But")) && Vario->GetRouteLine1().Contains(TEXT("182")));
    TestTrue(TEXT("Distance, glide and time"), Vario->GetRouteLine2().Contains(TEXT("1.2 km")) &&
             Vario->GetRouteLine2().Contains(TEXT("6.4")) && Vario->GetRouteLine2().Contains(TEXT("1:05")));
    Vario->SetRoute(nullptr, FWindSimRouteProgress());
    TestTrue(TEXT("No route, no box"), Vario->GetRouteLine1().IsEmpty());

    // Results: only the same route, day, start and wing compare. A damaged line is skipped.
    FWindSimRouteResult R{TEXT("a"), TEXT("jour 1"), TEXT("sol"), 100.0};
    IFileManager::Get().Delete(*Results, false, false, true);
    TestTrue(TEXT("Append"), R.AppendTo(Results));
    FFileHelper::SaveStringToFile(FString(TEXT("damaged\n")), *Results, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM,
                                  &IFileManager::Get(), FILEWRITE_Append);
    R.TimeS = 90.0;
    TestTrue(TEXT("Append again"), R.AppendTo(Results));
    TestEqual(TEXT("Best time"), R.FindBestS(Results), 90.0);
    R.Day = TEXT("jour 2");
    TestTrue(TEXT("Another day has no best time"), R.FindBestS(Results) < 0.0);

    IFileManager::Get().Delete(*Results, false, false, true);
    IFileManager::Get().Delete(*RouteFile, false, false, true);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWindSimAerologyPageTest, "WindSim.P3.AerologyMenuSwitches", P3TFlags)

bool FWindSimAerologyPageTest::RunTest(const FString& Parameters)
{
    (void)Parameters;
    AWindSimFlightPawn* Pawn = NewObject<AWindSimFlightPawn>();
    if (!TestTrue(TEXT("Session"), Pawn->GetSessionAdapter().CreateGroundLaunchSession())) return false;
    Pawn->ActionToggleMenu();
    Pawn->SetMenuSelectedIndex(AWindSimFlightPawn::RowFlightAerology);
    Pawn->ActionMenuActivate();
    for (int32 Row = 0; Row < AWindSimFlightPawn::AerologyMenuItemCount; ++Row)
    {
        TestFalse(TEXT("Every row has a label and a value"),
                  Pawn->GetMenuItemLabel(Row).IsEmpty() || Pawn->GetMenuItemValue(Row).IsEmpty());
    }
    const auto Adjust = [&](int32 Row, int32 Delta)
    {
        Pawn->SetMenuSelectedIndex(Row);
        Pawn->ActionMenuAdjust(Delta);
        return Pawn->GetAerologySettings();
    };
    TestFalse(TEXT("Thermals switch"), Adjust(AWindSimFlightPawn::RowAeroThermals, 1).bThermals);
    TestFalse(TEXT("Gusts switch"), Adjust(AWindSimFlightPawn::RowAeroGusts, 1).bGusts);
    TestFalse(TEXT("Turbulence switch"), Adjust(AWindSimFlightPawn::RowAeroRoughAir, 1).bTurbulence);
    TestFalse(TEXT("Rotors switch"), Adjust(AWindSimFlightPawn::RowAeroRotors, 1).bRotors);
    TestTrue(TEXT("and back"), Adjust(AWindSimFlightPawn::RowAeroRotors, -1).bRotors);
    TestTrue(TEXT("Realistic slope lift"), Adjust(AWindSimFlightPawn::RowAeroSlopeLift, 1).bRealisticSlopeLift);
    Pawn->SetMenuSelectedIndex(AWindSimFlightPawn::RowAeroPresetThermal);
    Pawn->ActionMenuActivate();
    TestTrue(TEXT("A preset keeps it"), Pawn->GetAerologySettings().bRealisticSlopeLift);
    Pawn->ActionApplyIntroPreset(1);
    TestTrue(TEXT("and so does a type of day"), Pawn->GetAerologySettings().bRealisticSlopeLift);
    TestFalse(TEXT("and easy again"), Adjust(AWindSimFlightPawn::RowAeroSlopeLift, 1).bRealisticSlopeLift);
    TestTrue(TEXT("Mode"), Adjust(AWindSimFlightPawn::RowAeroThermalMode, 1).ThermalMode == EWindSimThermalMode::Stable);
    TestEqual(TEXT("The day number wraps"), Adjust(AWindSimFlightPawn::RowAeroDaySeed, -1).DaySeed, 999);
    TestEqual(TEXT("both ways"), Adjust(AWindSimFlightPawn::RowAeroDaySeed, 1).DaySeed, 1);
    Pawn->SetMenuSelectedIndex(AWindSimFlightPawn::RowAeroPresetThermal);
    Pawn->ActionMenuActivate();
    TestTrue(TEXT("A preset leaves the thermal modes"), Pawn->GetAerologySettings().ThermalMode == EWindSimThermalMode::Free);
    Pawn->SetMenuSelectedIndex(AWindSimFlightPawn::RowAeroBack);
    Pawn->ActionMenuActivate();
    TestEqual(TEXT("Back to the pilot menu"), Pawn->GetMenuSelectedIndex(), static_cast<int32>(AWindSimFlightPawn::RowFlightAerology));
    return true;
}

#endif // WITH_AUTOMATION_TESTS
