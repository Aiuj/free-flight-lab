#include "WindSimAudioComponent.h"

#include "Components/AudioComponent.h"
#include "Sound/SoundWaveProcedural.h"
#include "WindSimUE.h"

UWindSimAudioComponent::UWindSimAudioComponent()
{
    PrimaryComponentTick.bCanEverTick = true;
    PrimaryComponentTick.TickGroup = TG_PostUpdateWork;
}

void UWindSimAudioComponent::BeginPlay()
{
    Super::BeginPlay();

    AActor* Owner = GetOwner();
    if (Owner == nullptr)
    {
        return;
    }

    SoundWave = NewObject<USoundWaveProcedural>(this, TEXT("WindSimProceduralAudioWave"));
    if (SoundWave == nullptr)
    {
        return;
    }

    SoundWave->SetSampleRate(SampleRate);
    SoundWave->NumChannels = Channels;
    SoundWave->Duration = INDEFINITELY_LOOPING_DURATION;
    SoundWave->SoundGroup = SOUNDGROUP_Effects;
    SoundWave->bLooping = false;
    SoundWave->bCanProcessAsync = false;

    AudioComp = NewObject<UAudioComponent>(Owner, TEXT("WindSimProceduralAudioComp"));
    if (AudioComp != nullptr)
    {
        AudioComp->bAutoActivate = false;
        AudioComp->bAllowSpatialization = false;
        AudioComp->bIsUISound = true;
        AudioComp->SetSound(SoundWave);
        AudioComp->RegisterComponent();
        AudioComp->Play();
    }
}

void UWindSimAudioComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
    if (AudioComp != nullptr)
    {
        AudioComp->Stop();
    }
    Super::EndPlay(EndPlayReason);
}

void UWindSimAudioComponent::UpdateFlightAudio(float VarioMs, bool bVarioActive, const FWindSimWindSoundInput& Wind)
{
    CurrentVarioMs = VarioMs;
    bIsAirborne = bVarioActive;
    WindSynth.SetInput(Wind);
}

void UWindSimAudioComponent::SetMuted(bool bInMuted)
{
    bMuted = bInMuted;
    if (AudioComp != nullptr)
    {
        AudioComp->SetVolumeMultiplier(bMuted ? 0.0f : 1.0f);
    }
}

void UWindSimAudioComponent::TickComponent(float DeltaTime, ELevelTick TickType,
                                           FActorComponentTickFunction* ThisTickFunction)
{
    Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
    PumpAudioBuffer();
}

void UWindSimAudioComponent::PumpAudioBuffer()
{
    if (SoundWave == nullptr || AudioComp == nullptr)
    {
        return;
    }

    // Keep ~100 ms of audio queued to avoid dropouts while keeping latency low.
    constexpr int32 FrameBytes = Channels * sizeof(int16);
    const int32 QueuedFrames = SoundWave->GetAvailableAudioByteCount() / FrameBytes;
    if (QueuedFrames >= SampleRate / 10)
    {
        return;
    }

    const int32 Frames = FMath::Max(SampleRate / 10 - QueuedFrames, 256);
    Mix.Reset();
    Mix.SetNumZeroed(Frames * Channels);
    if (!bMuted)
    {
        WindSynth.Render(Mix.GetData(), Frames);
    }
    TArray<int16> PcmBuffer;
    PcmBuffer.SetNumUninitialized(Frames * Channels);

    const double InvSampleRate = 1.0 / static_cast<double>(SampleRate);

    // Vario parameters
    const bool bLiftBeep = bIsAirborne && (CurrentVarioMs > 0.15f);
    const bool bSinkAlarm = bIsAirborne && (CurrentVarioMs < -2.5f);
    const float LiftClamped = FMath::Clamp(CurrentVarioMs, 0.0f, 6.0f);
    const double LiftFreqHz = 560.0 + LiftClamped * 135.0;   // 560 Hz .. 1370 Hz
    const double BeepRateHz = 1.4 + LiftClamped * 0.75;      // 1.4 Hz .. 5.9 Hz
    const double SinkFreqHz = FMath::Clamp(270.0 + (CurrentVarioMs + 2.5f) * 20.0, 180.0, 270.0);

    for (int32 i = 0; i < Frames; ++i)
    {
        float Sample = 0.0f;

        if (!bMuted)
        {
            if (bLiftBeep)
            {
                BeepCyclePhase += BeepRateHz * InvSampleRate;
                if (BeepCyclePhase >= 1.0)
                {
                    BeepCyclePhase -= 1.0;
                }
                // 48% duty cycle with smooth attack/release envelope
                float Env = 0.0f;
                if (BeepCyclePhase < 0.48)
                {
                    const float Attack = FMath::Clamp(static_cast<float>(BeepCyclePhase / 0.04), 0.0f, 1.0f);
                    const float Release = FMath::Clamp(static_cast<float>((0.48 - BeepCyclePhase) / 0.05), 0.0f, 1.0f);
                    Env = FMath::Min(Attack, Release);
                }

                TonePhase += 2.0 * PI * LiftFreqHz * InvSampleRate;
                if (TonePhase > 2.0 * PI)
                {
                    TonePhase -= 2.0 * PI;
                }
                Sample += Env * 0.18f * static_cast<float>(FMath::Sin(TonePhase));
            }
            else if (bSinkAlarm)
            {
                TonePhase += 2.0 * PI * SinkFreqHz * InvSampleRate;
                if (TonePhase > 2.0 * PI)
                {
                    TonePhase -= 2.0 * PI;
                }
                Sample += 0.12f * static_cast<float>(FMath::Sin(TonePhase));
            }
        }

        for (int32 Channel = 0; Channel < Channels; ++Channel)
        {
            // Almost linear at normal levels, and rounds off the peaks of a fast spiral.
            const float Soft = 0.95f * FMath::Tanh((Sample + Mix[i * Channels + Channel]) / 0.95f);
            PcmBuffer[i * Channels + Channel] = static_cast<int16>(Soft * 32767.0f);
        }
    }

    SoundWave->QueueAudio(reinterpret_cast<const uint8*>(PcmBuffer.GetData()),
                          PcmBuffer.Num() * static_cast<int32>(sizeof(int16)));
}
