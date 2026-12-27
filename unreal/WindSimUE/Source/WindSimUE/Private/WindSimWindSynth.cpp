#include "WindSimWindSynth.h"

namespace
{
    // RMS levels at the reference speed, close to the trim speed of a wing.
    constexpr float ReferenceMs = 10.5f;
    constexpr float RumbleRms = 0.050f;
    constexpr float RushRms = 0.030f;
    constexpr float LineRms = 0.0022f;
    constexpr float ClothRms = 0.035f; // Fully collapsed, about 7 m above the head

    constexpr float Strouhal = 0.2f;
    constexpr float LineADiameterM = 0.0013f; // Main lines
    constexpr float LineBDiameterM = 0.0008f; // Upper lines

    /** Gain that gives unit variance white noise a level of one through a band-pass of unit peak gain. */
    float BandMakeup(float FreqHz, float Q, float SampleRate)
    {
        return FMath::Sqrt(SampleRate * Q / (UE_PI * FMath::Max(FreqHz, 1.0f)));
    }
}

void FWindSimWindSynth::FFilter::Set(float FreqHz, float Q, float InSampleRate)
{
    const float G = FMath::Tan(UE_PI * FMath::Clamp(FreqHz / InSampleRate, 0.0001f, 0.45f));
    K = 1.0f / Q;
    A1 = 1.0f / (1.0f + G * (G + K));
    A2 = G * A1;
    A3 = G * A2;
}

float FWindSimWindSynth::FFilter::Run(float In, float& Band)
{
    const float V3 = In - S2;
    const float V1 = A1 * S1 + A2 * V3;
    const float V2 = S2 + A2 * S1 + A3 * V3;
    S1 = 2.0f * V1 - S1;
    S2 = 2.0f * V2 - S2;
    Band = K * V1;
    return V2;
}

FWindSimWindSynth::FWindSimWindSynth(int32 InSampleRate)
    : SampleRate(static_cast<float>(InSampleRate))
{
}

float FWindSimWindSynth::White()
{
    Rng ^= Rng << 13;
    Rng ^= Rng >> 17;
    Rng ^= Rng << 5;
    return (static_cast<float>(Rng >> 8) / 8388608.0f - 1.0f) * 1.7320508f;
}

void FWindSimWindSynth::UpdateBlock()
{
    const float Dt = Block / SampleRate;
    // The flight updates once per frame, or less. Smooth it so that no step is heard.
    const float Follow = 1.0f - FMath::Exp(-Dt / 0.09f);
    Now.AirspeedMs += Follow * (FMath::Clamp(Target.AirspeedMs, 0.0f, 45.0f) - Now.AirspeedMs);
    Now.Turbulence += Follow * (FMath::Clamp(Target.Turbulence, 0.0f, 1.0f) - Now.Turbulence);
    Now.Flap += Follow * (FMath::Clamp(Target.Flap, 0.0f, 1.0f) - Now.Flap);
    Now.WindAngleRad += Follow * FMath::FindDeltaAngleRadians(Now.WindAngleRad, Target.WindAngleRad);

    // First order noise of unit variance and the given cut-off.
    const auto Drift = [this, Dt](float& State, float CutHz) {
        const float Keep = FMath::Exp(-UE_TWO_PI * CutHz * Dt);
        State = Keep * State + FMath::Sqrt(1.0f - Keep * Keep) * White();
    };
    Drift(Gust, 0.35f + 0.2f * Now.Turbulence);
    Drift(Rustle, 2.5f);
    Drift(Wander, 0.5f);

    const float V = Now.AirspeedMs;
    const float Ratio = V / ReferenceMs;
    // Pressure of turbulent air grows with the square of the speed, the sound of thin lines faster.
    // Above the reference speed the growth is held back: a spiral must stay loud without drowning the vario.
    const float Square = Ratio <= 1.0f ? Ratio * Ratio : FMath::Pow(Ratio, 1.4f);
    const float Side = FMath::Sin(Now.WindAngleRad);
    const float ClothHz = 300.0f + 12.0f * V;
    for (int32 E = 0; E < 2; ++E)
    {
        FEar& Ear = Ears[E];
        Drift(Ear.Buffet, 5.0f);
        // The ear turned into the wind hears more, and higher, than the sheltered one.
        const float Exposed = E == 0 ? -Side : Side;
        const float Swell = FMath::Exp((0.13f + 0.08f * Now.Turbulence) * FMath::Clamp(Gust, -2.5f, 2.5f) +
                                       0.15f * FMath::Clamp(Ear.Buffet, -2.5f, 2.5f));
        const float Level = Square * Swell * (1.0f + 0.4f * Exposed);

        const float RumbleHz = 70.0f + 11.0f * V;
        const float RushHz = (120.0f + 38.0f * V) * (1.0f + 0.25f * Exposed) * FMath::Pow(Swell, 0.5f);
        const float LineAHz = 60.0f + Strouhal * V / LineADiameterM * (1.0f + 0.05f * Wander);
        const float LineBHz = 60.0f + Strouhal * V / LineBDiameterM * (1.0f - 0.04f * Wander);
        Ear.Rumble.Set(RumbleHz, 0.6f, SampleRate);
        Ear.Rush.Set(RushHz, 0.45f, SampleRate);
        Ear.RushTop.Set(1.7f * RushHz, 0.7f, SampleRate); // Without it the rush hisses like a radio
        Ear.LineA.Set(LineAHz, 3.0f, SampleRate);
        Ear.LineB.Set(LineBHz, 3.0f, SampleRate);
        Ear.Cloth.Set(ClothHz, 0.6f, SampleRate);
        Ear.ClothTop.Set(1.8f * ClothHz, 0.7f, SampleRate);

        const auto Ramp = [](float Goal, float Current) { return (Goal - Current) / Block; };
        // The low-pass keeps the same noise power as a band-pass of that frequency and Q.
        RumbleStep[E] = Ramp(RumbleRms * Level * BandMakeup(RumbleHz, 1.0f / 0.6f, SampleRate), Ear.RumbleGain);
        RushStep[E] = Ramp(RushRms * Level * FMath::Sqrt(Ratio) * BandMakeup(RushHz, 0.45f, SampleRate), Ear.RushGain);
        const float Line = LineRms * Square * FMath::Min(Ratio, 1.5f) * (1.0f + 0.2f * Exposed);
        LineAStep[E] = Ramp(Line * BandMakeup(LineAHz, 3.0f, SampleRate), Ear.LineAGain);
        LineBStep[E] = Ramp(0.7f * Line * BandMakeup(LineBHz, 3.0f, SampleRate), Ear.LineBGain);
    }

    // Slack cloth rustles. Small folds are not heard over the wind.
    const float Cloth = ClothRms * FMath::Square(Now.Flap) * FMath::Clamp(0.5f + 0.5f * Ratio, 0.5f, 1.3f) *
                        FMath::Exp(0.35f * FMath::Clamp(Rustle, -2.0f, 2.0f)) * BandMakeup(ClothHz, 0.6f, SampleRate);
    ClothStep = (Cloth - ClothGain) / Block;
}

void FWindSimWindSynth::Render(float* Stereo, int32 Frames)
{
    for (int32 I = 0; I < Frames; ++I)
    {
        if (BlockLeft == 0)
        {
            UpdateBlock();
            BlockLeft = Block;
        }
        --BlockLeft;
        const float Shared = White();
        ClothGain += ClothStep;
        for (int32 E = 0; E < 2; ++E)
        {
            FEar& Ear = Ears[E];
            Ear.RumbleGain += RumbleStep[E];
            Ear.RushGain += RushStep[E];
            Ear.LineAGain += LineAStep[E];
            Ear.LineBGain += LineBStep[E];
            const float Own = White();
            float Unused, Rush, LineA, LineB, Cloth;
            // Rumble is made at each ear. The lines are heard by both.
            const float Low = Ear.Rumble.Run(Own, Unused);
            Ear.Rush.Run(Ear.RushTop.Run(0.8f * Own + 0.6f * Shared, Unused), Rush);
            Ear.LineA.Run(Shared, LineA);
            Ear.LineB.Run(Shared, LineB);
            Ear.Cloth.Run(Ear.ClothTop.Run(0.5f * Own + 0.866f * Shared, Unused), Cloth);
            float Sum = Ear.RumbleGain * Low + Ear.RushGain * Rush + Ear.LineAGain * LineA + Ear.LineBGain * LineB +
                        ClothGain * Cloth;
            // Nothing useful below about 25 Hz: it only eats headroom.
            Ear.HighPass += UE_TWO_PI * 25.0f / SampleRate * (Sum - Ear.HighPass);
            Sum -= Ear.HighPass;
            Stereo[2 * I + E] += Sum;
        }
    }
}
