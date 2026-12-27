#pragma once

#include "Components/ActorComponent.h"
#include "CoreMinimal.h"
#include "WindSimWindSynth.h"
#include "WindSimAudioComponent.generated.h"

class UAudioComponent;
class USoundWaveProcedural;

/**
 * Procedural paragliding audio component:
 * - Variometer beep tone (frequency and cadence driven by vertical speed m/s; sink alarm below -2.5 m/s)
 * - Air around the pilot in stereo, see FWindSimWindSynth
 *
 * Uses USoundWaveProcedural with zero external asset dependencies so it works in packaged builds
 * and silently degrades under -nosound headless runs.
 */
UCLASS(ClassGroup = (WindSim), meta = (BlueprintSpawnableComponent))
class WINDSIMUE_API UWindSimAudioComponent : public UActorComponent
{
    GENERATED_BODY()

public:
    UWindSimAudioComponent();

    virtual void BeginPlay() override;
    virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
    virtual void TickComponent(float DeltaTime, ELevelTick TickType,
                               FActorComponentTickFunction* ThisTickFunction) override;

    /** The vario sounds only in flight. The wind is also heard on the ground. */
    void UpdateFlightAudio(float VarioMs, bool bVarioActive, const FWindSimWindSoundInput& Wind);

    void SetMuted(bool bInMuted);
    bool IsMuted() const { return bMuted; }
    void ToggleMute() { SetMuted(!bMuted); }

private:
    void PumpAudioBuffer();

    UPROPERTY(Transient)
    TObjectPtr<UAudioComponent> AudioComp = nullptr;

    UPROPERTY(Transient)
    TObjectPtr<USoundWaveProcedural> SoundWave = nullptr;

    float CurrentVarioMs = 0.0f;
    bool bIsAirborne = false;
    bool bMuted = false;

    // Synthesis state
    double TonePhase = 0.0;
    double BeepCyclePhase = 0.0;
    TArray<float> Mix;

    static constexpr int32 SampleRate = 48000;
    static constexpr int32 Channels = 2;
    FWindSimWindSynth WindSynth{SampleRate};
};
