#include "WindSimFlightTrace.h"

#include "Dom/JsonObject.h"
#include "HAL/FileManager.h"
#include "Misc/DateTime.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Policies/CondensedJsonPrintPolicy.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "WindSimCoord.h"
#include "WindSimUE.h"

namespace
{
    const TCHAR* TraceSchema = TEXT("windsim-flight-trace");

    FString RootPrefix()
    {
        FString Root = WindSimCoord::GetRepoRootDir().Replace(TEXT("\\"), TEXT("/"));
        FPaths::CollapseRelativeDirectories(Root);
        return Root.EndsWith(TEXT("/")) ? Root : Root + TEXT("/");
    }

    FString Condensed(const TSharedRef<FJsonObject>& Object)
    {
        FString Text;
        FJsonSerializer::Serialize(Object, TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&Text));
        return Text;
    }

    bool ReadHash(const FJsonObject& O, uint64& Out)
    {
        FString Text;
        if (!O.TryGetStringField(TEXT("hash"), Text) || Text.Len() != 16) return false;
        Out = FCString::Strtoui64(*Text, nullptr, 16);
        return true;
    }
}

FString FWindSimTrace::GetDefaultFolder()
{
    return FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("WindSim"), TEXT("traces"));
}

FString FWindSimTrace::ToPortable(const FString& Json)
{
    // Case is ignored: Windows paths come with either.
    return Json.Replace(*RootPrefix(), TEXT("$ROOT/"), ESearchCase::IgnoreCase);
}

FString FWindSimTrace::FromPortable(const FString& Json)
{
    return Json.Replace(TEXT("$ROOT/"), *RootPrefix(), ESearchCase::CaseSensitive);
}

FString FWindSimTrace::FindLatest(const FString& Folder, const FString& SiteId)
{
    TArray<FString> Names;
    IFileManager::Get().FindFiles(Names, *FPaths::Combine(Folder, FString::Printf(TEXT("trace-*-%s.jsonl"), *SiteId)), true, false);
    Names.Sort(); // The name starts with the date
    return Names.IsEmpty() ? FString() : FPaths::Combine(Folder, Names.Last());
}

bool FWindSimTrace::Load(const FString& Path, FWindSimTrace& Out, FString& OutError)
{
    TArray<FString> Lines;
    if (!FPaths::FileExists(Path) || !FFileHelper::LoadFileToStringArray(Lines, *Path) || Lines.IsEmpty())
    {
        OutError = TEXT("The trace cannot be read");
        return false;
    }
    FWindSimTrace Trace;
    TSharedPtr<FJsonObject> Root;
    FString Schema;
    int32 Version = 0;
    const TSharedPtr<FJsonObject>* Scenario = nullptr;
    if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Lines[0]), Root) || !Root.IsValid() ||
        !Root->TryGetStringField(TEXT("schema"), Schema) || Schema != TraceSchema ||
        !Root->TryGetNumberField(TEXT("version"), Version) || Version != FWindSimTraceHeader::Version ||
        !Root->TryGetStringField(TEXT("site"), Trace.Header.SiteId) ||
        !Root->TryGetObjectField(TEXT("scenario"), Scenario))
    {
        OutError = TEXT("Not a flight trace of this version");
        return false;
    }
    FWindSimTraceHeader& H = Trace.Header;
    H.Scenario = Condensed(Scenario->ToSharedRef());
    const TSharedPtr<FJsonObject>* Settings = nullptr;
    if (Root->TryGetObjectField(TEXT("settings"), Settings)) H.SettingsJson = Condensed(Settings->ToSharedRef());
    Root->TryGetStringField(TEXT("glider"), H.Glider);
    Root->TryGetStringField(TEXT("app"), H.App);
    Root->TryGetBoolField(TEXT("ground_launch"), H.bGroundLaunch);
    Root->TryGetBoolField(TEXT("high_start"), H.bHighStart);
    Root->TryGetNumberField(TEXT("wind_mode"), H.WindMode);

    for (int32 I = 1; I < Lines.Num(); ++I)
    {
        TSharedPtr<FJsonObject> O;
        FString Kind;
        double Tick = 0.0;
        FWindSimTraceEvent E;
        if (Lines[I].IsEmpty()) continue;
        bool bOk = FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Lines[I]), O) && O.IsValid() &&
            O->TryGetStringField(TEXT("kind"), Kind) && O->TryGetNumberField(TEXT("tick"), Tick) &&
            Tick >= static_cast<double>(Trace.LastTick());
        if (bOk)
        {
            E.Tick = static_cast<uint64>(Tick);
            const TSharedPtr<FJsonObject>* Wind = nullptr;
            FString Hex;
            if (Kind == TEXT("wind"))
            {
                E.Kind = FWindSimTraceEvent::EKind::Wind;
                bOk = O->TryGetObjectField(TEXT("wind"), Wind) && O->TryGetNumberField(TEXT("mode"), E.Value);
                if (bOk) E.WindJson = Condensed(Wind->ToSharedRef());
            }
            else if (Kind == TEXT("command"))
            {
                E.Kind = FWindSimTraceEvent::EKind::Command;
                bOk = O->TryGetStringField(TEXT("data"), Hex) && Hex.Len() % 2 == 0 && Hex.Len() <= 256 &&
                    O->TryGetNumberField(TEXT("schema"), E.Value);
                if (bOk)
                {
                    E.Payload.SetNumZeroed(Hex.Len() / 2);
                    bOk = BytesToHex(E.Payload.GetData(), HexToBytes(Hex, E.Payload.GetData())).Equals(Hex, ESearchCase::IgnoreCase);
                }
            }
            else if (Kind == TEXT("sample") || Kind == TEXT("end"))
            {
                E.Kind = Kind == TEXT("end") ? FWindSimTraceEvent::EKind::End : FWindSimTraceEvent::EKind::Sample;
                bOk = ReadHash(*O, E.Hash);
            }
            else
            {
                continue; // A kind added later
            }
        }
        if (!bOk)
        {
            if (I == Lines.Num() - 1) break; // Cut while writing
            OutError = FString::Printf(TEXT("Line %d is damaged"), I + 1);
            return false;
        }
        Trace.Events.Add(MoveTemp(E));
    }
    Out = MoveTemp(Trace);
    return true;
}

bool FWindSimTraceWriter::Open(const FString& Folder, const FWindSimTraceHeader& H)
{
    Close();
    TSharedPtr<FJsonObject> Scenario, Settings;
    if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(FWindSimTrace::ToPortable(H.Scenario)), Scenario) || !Scenario.IsValid())
    {
        return false;
    }
    IFileManager& Files = IFileManager::Get();
    Files.MakeDirectory(*Folder, true);
    // Keep the newest ones. Only files with the name of a trace are ever removed.
    TArray<FString> Old;
    Files.FindFiles(Old, *FPaths::Combine(Folder, TEXT("trace-*.jsonl")), true, false);
    Old.Sort();
    for (int32 I = 0; I <= Old.Num() - KeptTraces; ++I) Files.Delete(*FPaths::Combine(Folder, Old[I]));

    const FString Stamp = FDateTime::Now().ToString(TEXT("%Y%m%d-%H%M%S-%s"));
    Path = FPaths::Combine(Folder, FString::Printf(TEXT("trace-%s-%s.jsonl"), *Stamp, *H.SiteId));
    Archive.Reset(Files.CreateFileWriter(*Path, FILEWRITE_AllowRead));
    if (!Archive.IsValid())
    {
        UE_LOG(LogWindSimUE, Warning, TEXT("Flight trace not written in %s"), *Folder);
        return false;
    }
    const TSharedRef<FJsonObject> Root = MakeShared<FJsonObject>();
    Root->SetStringField(TEXT("schema"), TraceSchema);
    Root->SetNumberField(TEXT("version"), FWindSimTraceHeader::Version);
    Root->SetStringField(TEXT("app"), H.App);
    Root->SetStringField(TEXT("site"), H.SiteId);
    Root->SetStringField(TEXT("glider"), H.Glider);
    Root->SetBoolField(TEXT("ground_launch"), H.bGroundLaunch);
    Root->SetBoolField(TEXT("high_start"), H.bHighStart);
    Root->SetNumberField(TEXT("wind_mode"), H.WindMode);
    if (!H.SettingsJson.IsEmpty() &&
        FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(H.SettingsJson), Settings) && Settings.IsValid())
    {
        Root->SetObjectField(TEXT("settings"), Settings);
    }
    Root->SetObjectField(TEXT("scenario"), Scenario);
    Line(Condensed(Root));
    return true;
}

void FWindSimTraceWriter::Release()
{
    if (!Archive.IsValid()) return;
    Archive->Close();
    Archive.Reset();
    bReleased = true;
}

void FWindSimTraceWriter::Line(const FString& Text)
{
    if (bReleased)
    {
        bReleased = false;
        Archive.Reset(IFileManager::Get().CreateFileWriter(*Path, FILEWRITE_Append | FILEWRITE_AllowRead));
    }
    if (!Archive.IsValid()) return;
    const FTCHARToUTF8 Utf8(*(Text + TEXT("\n")));
    Archive->Serialize(const_cast<ANSICHAR*>(reinterpret_cast<const ANSICHAR*>(Utf8.Get())), Utf8.Length());
}

void FWindSimTraceWriter::Wind(uint64 Tick, int32 Mode, const FString& WindJson)
{
    Line(FString::Printf(TEXT("{\"kind\":\"wind\",\"tick\":%llu,\"mode\":%d,\"wind\":%s}"), Tick, Mode,
                         *FWindSimTrace::ToPortable(WindJson)));
}

void FWindSimTraceWriter::Command(uint64 Tick, int32 Schema, const uint8* Data, int32 Size)
{
    if (!IsOpen() || (LastPayload.Num() == Size && FMemory::Memcmp(LastPayload.GetData(), Data, Size) == 0)) return;
    LastPayload = TArray<uint8>(Data, Size);
    Line(FString::Printf(TEXT("{\"kind\":\"command\",\"tick\":%llu,\"schema\":%d,\"data\":\"%s\"}"), Tick, Schema,
                         *BytesToHex(Data, Size)));
}

void FWindSimTraceWriter::Sample(uint64 Tick, uint64 Hash, const FVector& P, double VarioMs, double AirspeedMs, int32 Phase)
{
    Line(FString::Printf(TEXT("{\"kind\":\"sample\",\"tick\":%llu,\"hash\":\"%016llx\",\"east_m\":%.1f,\"north_m\":%.1f,"
                              "\"up_m\":%.1f,\"vario_ms\":%.2f,\"airspeed_ms\":%.2f,\"phase\":%d}"),
                         Tick, Hash, P.X, P.Y, P.Z, VarioMs, AirspeedMs, Phase));
}

void FWindSimTraceWriter::End(uint64 Tick, uint64 Hash, const FString& Outcome)
{
    Line(FString::Printf(TEXT("{\"kind\":\"end\",\"tick\":%llu,\"hash\":\"%016llx\",\"outcome\":\"%s\"}"), Tick, Hash, *Outcome));
    Close();
}

void FWindSimTraceWriter::Flush()
{
    if (Archive.IsValid()) Archive->Flush();
}

void FWindSimTraceWriter::Close()
{
    if (Archive.IsValid()) Archive->Close();
    Archive.Reset();
    bReleased = false;
    LastPayload.Reset();
}
