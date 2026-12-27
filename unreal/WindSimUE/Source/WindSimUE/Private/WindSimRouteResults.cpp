#include "WindSimRouteResults.h"

#include "Dom/JsonObject.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Policies/CondensedJsonPrintPolicy.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"

FString FWindSimRouteResult::GetDefaultPath()
{
    return FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("WindSim"), TEXT("route-results.jsonl"));
}

FString FWindSimRouteResult::FormatTime(double Seconds)
{
    const int32 S = FMath::Max(0, FMath::FloorToInt32(Seconds));
    return FString::Printf(TEXT("%d min %02d s"), S / 60, S % 60);
}

bool FWindSimRouteResult::AppendTo(const FString& FilePath) const
{
    const TSharedRef<FJsonObject> Root = MakeShared<FJsonObject>();
    Root->SetStringField(TEXT("route"), RouteId);
    Root->SetStringField(TEXT("day"), Day);
    Root->SetStringField(TEXT("start"), Start);
    Root->SetNumberField(TEXT("time_s"), TimeS);
    FString Line;
    const auto Writer = TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&Line);
    return FJsonSerializer::Serialize(Root, Writer) &&
        FFileHelper::SaveStringToFile(Line + LINE_TERMINATOR, *FilePath, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM,
                                      &IFileManager::Get(), FILEWRITE_Append);
}

double FWindSimRouteResult::FindBestS(const FString& FilePath) const
{
    double Best = -1.0;
    TArray<FString> Lines;
    if (!FPaths::FileExists(FilePath) || !FFileHelper::LoadFileToStringArray(Lines, *FilePath))
    {
        return Best;
    }
    for (const FString& Line : Lines)
    {
        TSharedPtr<FJsonObject> Root;
        FString Route, OtherDay, OtherStart;
        double Time = 0.0;
        // A damaged line is skipped, the others still count.
        if (Line.IsEmpty() || !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Line), Root) || !Root.IsValid() ||
            !Root->TryGetStringField(TEXT("route"), Route) || !Root->TryGetStringField(TEXT("day"), OtherDay) ||
            !Root->TryGetStringField(TEXT("start"), OtherStart) || !Root->TryGetNumberField(TEXT("time_s"), Time))
        {
            continue;
        }
        if (Route == RouteId && OtherDay == Day && OtherStart == Start && (Best < 0.0 || Time < Best))
        {
            Best = Time;
        }
    }
    return Best;
}
