// P4-A17: the game in French or in English.
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Dom/JsonObject.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "WindSimCoord.h"
#include "WindSimFeedback.h"
#include "WindSimFlightPawn.h"
#include "WindSimLanguage.h"
#include "WindSimPages.h"
#include "WindSimSettings.h"
#include "WindSimVrControls.h"

namespace
{
    using LangPawn = AWindSimFlightPawn;
    constexpr EAutomationTestFlags LangFlags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter;

    /** The same text in both languages. */
    template <typename TGet> TPair<FString, FString> Both(TGet Get)
    {
        FString French, English;
        {
            const FWindSimLanguageScope Scope(EWindSimLanguage::French);
            French = Get();
        }
        {
            const FWindSimLanguageScope Scope(EWindSimLanguage::English);
            English = Get();
        }
        return {French, English};
    }
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWindSimLanguageChoiceTest, "WindSim.P4.LanguageChoice", LangFlags)

bool FWindSimLanguageChoiceTest::RunTest(const FString& Parameters)
{
    (void)Parameters;
    using L = FWindSimLanguage;
    TestTrue(TEXT("French computers"), L::FromCulture(TEXT("fr-FR")) == EWindSimLanguage::French && L::FromCulture(TEXT("fr")) == EWindSimLanguage::French);
    TestTrue(TEXT("The others"), L::FromCulture(TEXT("de-DE")) == EWindSimLanguage::English && L::FromCulture(TEXT("")) == EWindSimLanguage::English);

    const FWindSimLanguageScope Scope(EWindSimLanguage::French);
    LangPawn* Pawn = NewObject<LangPawn>();
    if (!TestTrue(TEXT("Session"), Pawn->GetSessionAdapter().CreateGroundLaunchSession())) return false;
    const FString Path = FPaths::ProjectSavedDir() / TEXT("Tests/language-settings.json");
    IFileManager::Get().Delete(*Path);
    Pawn->SetSettingsPath(Path);
    Pawn->ActionOpenIntroPage();
    TestTrue(TEXT("On the main menu"), Pawn->GetIntroRows().Contains(LangPawn::RowIntroLanguage));
    const FString Label = Pawn->GetMenuItemLabel(LangPawn::RowIntroLanguage);
    TestTrue(TEXT("readable in both"), Label.Contains(TEXT("Langue")) && Label.Contains(TEXT("Language")));
    Pawn->ActionMenuSelectAndActivate(LangPawn::RowIntroLanguage);
    TestTrue(TEXT("One press: English"), L::IsEnglish() && Pawn->GetMenuItemValue(LangPawn::RowIntroLanguage).Contains(TEXT("English")));
    TestTrue(TEXT("at once"), Pawn->GetMenuItemLabel(LangPawn::RowIntroQuit) == TEXT("Quit the game"));
    FWindSimSavedSettings Read;
    TestTrue(TEXT("Saved"), FWindSimSavedSettings::Load(Path, Read) && Read.Language == EWindSimLanguage::English);
    Pawn->ActionResetIntroDefaults();
    TestTrue(TEXT("The default values keep it"), L::IsEnglish());
    FWindSimSavedSettings Other;
    Other.Language = EWindSimLanguage::French;
    Pawn->ApplySettings(Other);
    TestTrue(TEXT("A replay from someone else too"), L::IsEnglish());
    Pawn->SetMenuSelectedIndex(LangPawn::RowIntroLanguage);
    Pawn->ActionMenuAdjust(-1);
    TestFalse(TEXT("French again"), L::IsEnglish());

    TestTrue(TEXT("Settings from before the choice stay in French"),
             FWindSimSavedSettings::FromJson(TEXT("{\"version\":1}"), Read) && Read.Language == EWindSimLanguage::French);
    TestTrue(TEXT("An unknown one too"),
             FWindSimSavedSettings::FromJson(TEXT("{\"version\":1,\"language\":\"xx\"}"), Read) && Read.Language == EWindSimLanguage::French);
    Pawn->SetSettingsPath(FString());
    IFileManager::Get().Delete(*Path);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWindSimLanguageCompleteTest, "WindSim.P4.LanguageComplete", LangFlags)

bool FWindSimLanguageCompleteTest::RunTest(const FString& Parameters)
{
    (void)Parameters;
    const FWindSimLanguageScope Scope(EWindSimLanguage::French);
    LangPawn* Pawn = NewObject<LangPawn>();
    if (!TestTrue(TEXT("Session"), Pawn->GetSessionAdapter().CreateGroundLaunchSession())) return false;

    // Words written the same way in both languages.
    const TSet<FString> Same = {TEXT("Site"), TEXT("Langue / Language"), TEXT("Menus")};
    const auto Differs = [&](const TCHAR* What, const TPair<FString, FString>& T)
    {
        if (T.Key.IsEmpty() && T.Value.IsEmpty()) return;
        TestTrue(*FString::Printf(TEXT("%s: '%s' has an English version"), What, *T.Key), Same.Contains(T.Key) || (T.Key != T.Value && !T.Value.IsEmpty()));
    };
    Pawn->ActionOpenIntroPage();
    for (int32 Row = 0; Row < LangPawn::IntroMenuItemCount; ++Row)
    {
        Differs(TEXT("Row"), Both([&]() { return Pawn->GetMenuItemLabel(Row); }));
        Differs(TEXT("Heading"), Both([&]() { return LangPawn::GetIntroRowHeading(Row); }));
        Differs(TEXT("Help"), Both([&]() { return LangPawn::GetIntroRowHelp(Row); }));
    }
    Pawn->ActionContinueToSite();
    Pawn->ActionMenuSelectAndActivate(LangPawn::RowIntroAerology);
    for (int32 Row = 0; Row < LangPawn::AerologyMenuItemCount; ++Row) Differs(TEXT("Air"), Both([&]() { return Pawn->GetMenuItemLabel(Row); }));
    Pawn->ActionCloseMenu();
    Pawn->ActionLaunchFromIntro();
    Pawn->ActionToggleMenu();
    for (int32 Row = 0; Row < Pawn->GetCurrentMenuItemCount(); ++Row) Differs(TEXT("Flight menu"), Both([&]() { return Pawn->GetMenuItemLabel(Row); }));
    for (int32 I = 0; I < FWindSimFeedback::QuestionCount; ++I) Differs(TEXT("Question"), Both([&]() { return FString(FWindSimFeedback::GetQuestionLabel(I)); }));
    for (int32 I = 0; I < FWindSimFeedback::ProblemCount; ++I) Differs(TEXT("Problem"), Both([&]() { return FString(FWindSimFeedback::GetProblemLabel(I)); }));
    for (int32 Mode = 0; Mode < 4; ++Mode)
    {
        const EWindSimVrBrakeMode Brakes = static_cast<EWindSimVrBrakeMode>(Mode);
        Differs(TEXT("Brakes"), Both([&]() { return FWindSimVrControls::GetVrBrakeModeLabel(Brakes); }));
        for (int32 Tab = 0; Tab < static_cast<int32>(EWindSimControlsTab::Count); ++Tab)
        {
            const EWindSimControlsTab Device = static_cast<EWindSimControlsTab>(Tab);
            for (int32 I = 0; I < WindSimPages::GetControls(Device, Brakes).Num(); ++I)
            {
                Differs(TEXT("Control"), Both([&]() { return WindSimPages::GetControls(Device, Brakes)[I].Flight; }));
                Differs(TEXT("On the ground"), Both([&]() { return WindSimPages::GetControls(Device, Brakes)[I].Ground; }));
            }
        }
    }
    {
        // The key O is not the west.
        const FWindSimLanguageScope English(EWindSimLanguage::English);
        TestTrue(TEXT("The letters of the keys stay"), WindSimPages::GetControls(EWindSimControlsTab::Keyboard, EWindSimVrBrakeMode::ButtonsOnly)
                     .ContainsByPredicate([](const FWindSimControlHelp& C) { return C.Button == TEXT("O"); }));
    }

    // The names of the routes come from the data, in French.
    const FString Sites = FPaths::Combine(WindSimCoord::GetRepoRootDir(), TEXT("sites"));
    TArray<FString> Folders;
    IFileManager::Get().FindFiles(Folders, *FPaths::Combine(Sites, TEXT("*")), false, true);
    int32 Routes = 0;
    for (const FString& Folder : Folders)
    {
        FString Text;
        TSharedPtr<FJsonObject> Root;
        const FString File = FPaths::Combine(Sites, Folder, TEXT("sports/paragliding/routes.json"));
        const TArray<TSharedPtr<FJsonValue>>* List = nullptr;
        if (!FPaths::FileExists(File) || !FFileHelper::LoadFileToString(Text, *File) ||
            !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Root) || !Root->TryGetArrayField(TEXT("routes"), List)) continue;
        for (const TSharedPtr<FJsonValue>& Route : *List)
        {
            ++Routes;
            Differs(TEXT("Route"), Both([&]() { return WsName(Route->AsObject()->GetStringField(TEXT("name"))); }));
        }
    }
    TestTrue(TEXT("Routes were found"), Routes > 0);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWindSimLanguageNeutralTest, "WindSim.P4.LanguageChangesNothingElse", LangFlags)

bool FWindSimLanguageNeutralTest::RunTest(const FString& Parameters)
{
    (void)Parameters;
    const FWindSimLanguageScope Scope(EWindSimLanguage::French);
    LangPawn* Pawn = NewObject<LangPawn>();
    if (!TestTrue(TEXT("Session"), Pawn->GetSessionAdapter().CreateGroundLaunchSession())) return false;
    Pawn->ActionOpenIntroPage();

    // Route results are found again by this text.
    FWindSimAerologySettings Air = Pawn->GetAerologySettings();
    const TPair<FString, FString> Day = Both([&]() { return Air.DescribeDay(); });
    TestEqual(TEXT("The saved name of a day"), Day.Value, Day.Key);

    // The red of a dangerous wind does not depend on the words.
    Air.BreezeSpeedMs = 30.0f / 3.6f;
    Pawn->ApplyAerologySettings(Air);
    TestTrue(TEXT("Danger in both"), Pawn->IsMenuValueDanger(LangPawn::RowIntroWindSpeed));
    Air.BreezeSpeedMs = 15.0f / 3.6f;
    Pawn->ApplyAerologySettings(Air);
    TestFalse(TEXT("No danger"), Pawn->IsMenuValueDanger(LangPawn::RowIntroWindSpeed));

    // The state of the flight is the same after a change of language.
    const uint64 Hash = Pawn->GetSessionAdapter().GetStateHash();
    Pawn->ActionMenuSelectAndActivate(LangPawn::RowIntroLanguage);
    TestTrue(TEXT("The flight did not move"), Pawn->GetSessionAdapter().GetStateHash() == Hash);
    return true;
}

#endif
