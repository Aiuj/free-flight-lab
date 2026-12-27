#pragma once

#include "CoreMinimal.h"

/** What the pilot's ears are exposed to. */
struct FWindSimWindSoundInput
{
    float AirspeedMs = 0.0f;  // Air past the head
    float Turbulence = 0.0f;  // [0, 1]
    float Flap = 0.0f;        // [0, 1] slack cloth: collapse, stall, big ears
    float WindAngleRad = 0.0f; // Where the wind comes from, relative to the face, + from the right
};

/**
 * Sound of the air around a paraglider pilot, in stereo. Levels and colours are *estimates*:
 * - Rumble of the turbulent air at each ear, separate left and right
 * - Broad rush of air over the helmet and harness, brighter when faster
 * - Faint hiss of the lines: vortex shedding at 0.2 x speed / line diameter
 * - Soft, dull rustle of the wing above when it collapses or stalls. An open wing is silent, also in
 *   turbulence: there the pilot hears the airspeed change.
 * Listens to the flight and never changes it.
 */
class WINDSIMUE_API FWindSimWindSynth
{
public:
    explicit FWindSimWindSynth(int32 InSampleRate = 48000);

    void SetInput(const FWindSimWindSoundInput& In) { Target = In; }
    /** Adds Frames interleaved left/right samples to Stereo. */
    void Render(float* Stereo, int32 Frames);

private:
    /** Two-pole filter (trapezoidal state variable), stable while its frequency moves. */
    struct FFilter
    {
        float A1 = 0.0f, A2 = 0.0f, A3 = 0.0f, K = 1.0f;
        float S1 = 0.0f, S2 = 0.0f;
        void Set(float FreqHz, float Q, float SampleRate);
        /** Low-pass output. Band gets the band-pass output with a peak gain of one. */
        float Run(float In, float& Band);
    };
    struct FEar
    {
        FFilter Rumble, Rush, RushTop, LineA, LineB, Cloth, ClothTop;
        float HighPass = 0.0f;
        float Buffet = 0.0f; // Fast level changes, unit variance
        float RumbleGain = 0.0f, RushGain = 0.0f, LineAGain = 0.0f, LineBGain = 0.0f; // Reached at the block end
    };

    float White(); // Uniform, unit variance
    void UpdateBlock();

    static constexpr int32 Block = 32;

    FWindSimWindSoundInput Target;
    FWindSimWindSoundInput Now; // Smoothed
    FEar Ears[2];
    float RumbleStep[2] = {}, RushStep[2] = {}, LineAStep[2] = {}, LineBStep[2] = {};
    float Gust = 0.0f;   // Slow level changes, unit variance
    float Wander = 0.0f; // Drift of the line pitch, unit variance
    float Rustle = 0.0f; // Uneven movement of the cloth, unit variance
    float ClothGain = 0.0f, ClothStep = 0.0f;
    float SampleRate = 48000.0f;
    int32 BlockLeft = 0;
    uint32 Rng = 0x12345678U;
};
