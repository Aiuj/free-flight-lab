#include "WindSimFeedback.h"

#include "Dom/JsonObject.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformMisc.h"
#include "Misc/App.h"
#include "Misc/DateTime.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "RHI.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "WindSimLanguage.h"
#include "WindSimUE.h"

namespace
{
    struct FQuestion { const TCHAR* Id; const TCHAR* French; const TCHAR* English; };
    constexpr FQuestion Questions[FWindSimFeedback::QuestionCount] = {
        {TEXT("menus"), TEXT("Menus et mise en route"), TEXT("Menus and getting started")},
        {TEXT("launch"), TEXT("Decollage"), TEXT("Take-off")},
        {TEXT("handling"), TEXT("Pilotage de la voile"), TEXT("Handling of the wing")},
        {TEXT("air"), TEXT("Vent, thermiques et turbulences"), TEXT("Wind, thermals and turbulence")},
        {TEXT("landing"), TEXT("Approche et atterrissage"), TEXT("Approach and landing")},
        {TEXT("scenery"), TEXT("Decor : je reconnais les lieux"), TEXT("Scenery: I recognise the place")},
        {TEXT("comfort"), TEXT("Confort (images, fluidite, nausee)"), TEXT("Comfort (picture, smoothness, nausea)")},
    };
    constexpr const TCHAR* ProblemIds[FWindSimFeedback::ProblemCount] = {
        TEXT("none"), TEXT("start"), TEXT("controls"), TEXT("menus"), TEXT("picture"), TEXT("sound"), TEXT("crash")};
    constexpr const TCHAR* ProblemLabels[FWindSimFeedback::ProblemCount][2] = {
        {TEXT("Aucun"), TEXT("None")}, {TEXT("Lancement du jeu"), TEXT("Starting the game")}, {TEXT("Commandes"), TEXT("Controls")},
        {TEXT("Menus"), TEXT("Menus")}, {TEXT("Image"), TEXT("Picture")}, {TEXT("Son"), TEXT("Sound")},
        {TEXT("Arret du programme"), TEXT("Program stopped")}};
}

const TCHAR* FWindSimFeedback::GetQuestionId(int32 I) { return Questions[FMath::Clamp(I, 0, QuestionCount - 1)].Id; }
const TCHAR* FWindSimFeedback::GetQuestionLabel(int32 I)
{
    const FQuestion& Q = Questions[FMath::Clamp(I, 0, QuestionCount - 1)];
    return WsTr(Q.French, Q.English);
}
const TCHAR* FWindSimFeedback::GetProblemLabel(int32 I)
{
    const auto& Label = ProblemLabels[FMath::Clamp(I, 0, ProblemCount - 1)];
    return WsTr(Label[0], Label[1]);
}

FString FWindSimFeedback::FormatRating(int32 Rating)
{
    const TCHAR* Words[] = {WsTr(TEXT("sans avis"), TEXT("no opinion")), WsTr(TEXT("1/5 mauvais"), TEXT("1/5 bad")), TEXT("2/5"), WsTr(TEXT("3/5 correct"), TEXT("3/5 fair")), TEXT("4/5"), WsTr(TEXT("5/5 tres bien"), TEXT("5/5 very good"))};
    return Words[FMath::Clamp(Rating, 0, 5)];
}

bool FWindSimFeedback::IsEmpty() const
{
    if (Problem != 0) return false;
    for (const int32 R : Ratings)
    {
        if (R != 0) return false;
    }
    return true;
}

FString FWindSimFeedback::GetDefaultFolder()
{
    return FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("WindSim"), TEXT("feedback"));
}

FString FWindSimFeedback::SaveTo(const FString& ParentFolder, const FContext& C) const
{
    const TSharedRef<FJsonObject> Root = MakeShared<FJsonObject>();
    Root->SetStringField(TEXT("schema"), TEXT("windsim-feedback"));
    Root->SetNumberField(TEXT("version"), 1);
    const TSharedRef<FJsonObject> Answers = MakeShared<FJsonObject>();
    for (int32 I = 0; I < QuestionCount; ++I)
    {
        if (Ratings[I] > 0) Answers->SetNumberField(GetQuestionId(I), Ratings[I]);
    }
    Root->SetObjectField(TEXT("ratings_1_to_5"), Answers);
    Root->SetStringField(TEXT("problem"), ProblemIds[FMath::Clamp(Problem, 0, ProblemCount - 1)]);
    Root->SetStringField(TEXT("site"), C.SiteId);
    Root->SetStringField(TEXT("glider"), C.Glider);
    Root->SetStringField(TEXT("day"), C.Day);
    Root->SetStringField(TEXT("flight"), C.Result);
    Root->SetBoolField(TEXT("vr"), C.bVr);
    // The machine matters for performance. No name of the user or of the computer.
    Root->SetStringField(TEXT("gpu"), GRHIAdapterName);
    Root->SetStringField(TEXT("cpu"), FPlatformMisc::GetCPUBrand().TrimStartAndEnd());
    Root->SetStringField(TEXT("build"), FApp::GetBuildVersion());

    const FString Folder = FPaths::Combine(ParentFolder, FDateTime::Now().ToString(TEXT("%Y%m%d-%H%M%S-%s")));
    IFileManager& Files = IFileManager::Get();
    const bool bTrace = bAttachTrace && !C.TracePath.IsEmpty() && FPaths::FileExists(C.TracePath) &&
        Files.MakeDirectory(*Folder, true) && Files.Copy(*FPaths::Combine(Folder, TEXT("trace.jsonl")), *C.TracePath) == COPY_OK;
    Root->SetBoolField(TEXT("trace"), bTrace);
    FString Text;
    FJsonSerializer::Serialize(Root, TJsonWriterFactory<>::Create(&Text));
    if (!FFileHelper::SaveStringToFile(Text, *FPaths::Combine(Folder, TEXT("feedback.json")), FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM))
    {
        UE_LOG(LogWindSimUE, Warning, TEXT("Feedback not saved in %s"), *Folder);
        return FString();
    }
    return Folder;
}
