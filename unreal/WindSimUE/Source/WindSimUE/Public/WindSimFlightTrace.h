#pragma once

#include "CoreMinimal.h"

/**
 * Diagnostic trace of one flight (P4-B3): what is needed to fly it again and compare it. JSON lines:
 * a header, then `wind` and `command` when they change, `sample` once per second with the state hash,
 * and `end`. Paths of the installation are written as `$ROOT/`, so no user or folder name is kept.
 * The file stays on this machine. `windsim-cli trace` flies it again without Unreal.
 */
struct WINDSIMUE_API FWindSimTraceHeader
{
    static constexpr int32 Version = 1;
    FString SiteId;
    FString Scenario;     // JSON text with `$ROOT/` paths
    FString SettingsJson; // Choices of the start page, for the sky and the menus
    FString Glider;
    FString App;
    bool bGroundLaunch = false;
    bool bHighStart = false;
    int32 WindMode = 0;
};

struct WINDSIMUE_API FWindSimTraceEvent
{
    enum class EKind : uint8 { Wind, Command, Sample, End };
    EKind Kind = EKind::Sample;
    uint64 Tick = 0;
    uint64 Hash = 0;       // Sample and End
    int32 Value = 0;       // Wind: its mode. Command: its schema
    FString WindJson;
    TArray<uint8> Payload; // Command
};

struct WINDSIMUE_API FWindSimTrace
{
    FWindSimTraceHeader Header;
    TArray<FWindSimTraceEvent> Events;

    uint64 LastTick() const { return Events.IsEmpty() ? 0 : Events.Last().Tick; }

    /** A trace cut short by a crash still loads, up to its last complete line. */
    static bool Load(const FString& Path, FWindSimTrace& Out, FString& OutError);
    /** Newest trace of a site in a folder, empty without one. */
    static FString FindLatest(const FString& Folder, const FString& SiteId);
    static FString GetDefaultFolder();
    static FString ToPortable(const FString& Json);
    static FString FromPortable(const FString& Json);
};

/** Writes one trace. Nothing it does can reach the simulation. */
class WINDSIMUE_API FWindSimTraceWriter
{
public:
    static constexpr int32 KeptTraces = 20;

    ~FWindSimTraceWriter() { Close(); }
    bool Open(const FString& Folder, const FWindSimTraceHeader& Header);
    bool IsOpen() const { return Archive.IsValid() || bReleased; }
    const FString& GetPath() const { return Path; }
    void Wind(uint64 Tick, int32 Mode, const FString& WindJson);
    /** Written only when it differs from the previous one. */
    void Command(uint64 Tick, int32 Schema, const uint8* Data, int32 Size);
    void Sample(uint64 Tick, uint64 Hash, const FVector& PositionEnuM, double VarioMs, double AirspeedMs, int32 Phase);
    void End(uint64 Tick, uint64 Hash, const FString& Outcome);
    void Flush();
    /** Lets the file be read or copied. The next line opens it again. */
    void Release();
    void Close();

private:
    void Line(const FString& Text);

    TUniquePtr<FArchive> Archive;
    bool bReleased = false;
    FString Path;
    TArray<uint8> LastPayload;
};
