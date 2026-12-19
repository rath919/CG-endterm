// Small software audio mixer built on waveOut.
//
// PlaySound can only play one waveform at a time, so overlapping explosions
// used to cut each other off.  Here every sound is a voice: voices are summed,
// each keeps its own envelope, and a new boom only ducks the older ones.
//
// A recursive shell gets exactly one accent per recursion layer rather than a
// stream of crackle pops.  Layer 1 is a deep, round burst; layer 2 is a
// shorter, darker, heavier answer.  Different shells still overlap naturally
// through the mixer.

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <mmsystem.h>

#include "audio.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <random>
#include <utility>
#include <vector>

namespace {

constexpr int kSampleRate = 44100;
constexpr int kBlockFrames = 256;          // ~5.8 ms per buffer
constexpr int kBufferCount = 8;            // ~46 ms of queued audio
constexpr int kMaxVoices = 32;
constexpr float kPi = 3.14159265358979f;
constexpr float kTwoPi = 2.0f * kPi;

struct Sound {
    std::vector<float> samples;  // mono, 44100 Hz, peak around 1
};

enum class VoiceKind { Boom, Split };

struct Voice {
    int sound = -1;
    double cursor = 0.0;
    float rate = 1.0f;
    float gain = 1.0f;
    float panL = 0.7071f;
    float panR = 0.7071f;
    float duck = 1.0f;
    float duckTarget = 1.0f;
    float duckHold = 0.0f;
    VoiceKind kind = VoiceKind::Split;
    bool active = false;
};

HWAVEOUT gDevice = nullptr;
WAVEHDR gHeaders[kBufferCount] = {};
int16_t gBuffers[kBufferCount][kBlockFrames * 2] = {};

Voice gVoices[kMaxVoices];

std::vector<Sound> gSounds;
int gBoomFirst = 0;
int gBoomCount = 0;
int gSplitFirst = 0;

glm::vec3 gListenerPosition(0.0f);
glm::vec3 gListenerRight(1.0f, 0.0f, 0.0f);

std::mt19937 gRng(0x5EED1234u);

float randomFloat(float a, float b) {
    return std::uniform_real_distribution<float>(a, b)(gRng);
}

int randomInt(int a, int b) {
    return std::uniform_int_distribution<int>(a, b)(gRng);
}

float randomNoise(uint32_t& state) {
    state ^= state << 13;
    state ^= state >> 17;
    state ^= state << 5;
    return static_cast<float>(state & 0xFFFFu) / 32767.5f - 1.0f;
}

void normalize(std::vector<float>& samples, float peak) {
    float maximum = 0.0f;
    for (float value : samples) {
        maximum = std::max(maximum, std::abs(value));
    }
    if (maximum < 1e-6f) {
        return;
    }
    const float scale = peak / maximum;
    for (float& value : samples) {
        value *= scale;
    }
}

// ---------------------------------------------------------------------------
// Procedural sounds
// ---------------------------------------------------------------------------

Sound makeBoom(int variant) {
    const float duration = 1.15f;
    const int count = static_cast<int>(duration * kSampleRate);
    std::vector<float> samples(static_cast<size_t>(count));

    const float startFrequency = 96.0f + 14.0f * static_cast<float>(variant);
    const float endFrequency = 34.0f + 4.0f * static_cast<float>(variant);
    const float decay = 3.6f + 0.35f * static_cast<float>(variant);

    uint32_t noiseState = 0x12345678u + 7919u * static_cast<uint32_t>(variant);
    float phase = 0.0f;
    float lowpass = 0.0f;
    for (int i = 0; i < count; ++i) {
        const float t = static_cast<float>(i) / kSampleRate;
        const float frequency = startFrequency + (endFrequency - startFrequency) * (t / duration);
        phase += kTwoPi * frequency / kSampleRate;

        const float noise = randomNoise(noiseState);
        lowpass += (noise - lowpass) * 0.08f;
        const float highpass = noise - lowpass;  // keeps the crack audible on laptop speakers

        const float body = 0.62f * std::sin(phase);
        const float crack = 0.50f * highpass * std::exp(-22.0f * t);
        const float rumble = 0.30f * noise * std::exp(-6.0f * t);
        samples[static_cast<size_t>(i)] = (body + crack + rumble) * std::exp(-decay * t);
    }
    normalize(samples, 0.95f);
    return Sound{std::move(samples)};
}

Sound makeSplitSound(int layer, int variant) {
    // One compact accent, not a texture.  Layer 1 is low and round with a few
    // soft inner thumps; layer 2 is shorter and heavier with dark, low ticks.
    const bool firstLayer = layer == 1;
    const float duration = firstLayer ? 1.30f : 1.10f;
    const int count = static_cast<int>(duration * kSampleRate);
    std::vector<float> samples(static_cast<size_t>(count), 0.0f);

    uint32_t noiseState = 0xA341316Cu + 9176u * static_cast<uint32_t>(layer * 4 + variant);

    const float lowCorner = firstLayer ? 0.030f : 0.032f;   // ~210 / 225 Hz
    const float highCorner = firstLayer ? 0.11f : 0.10f;    // ~770 / 700 Hz
    const float bodyDecay = firstLayer ? 2.6f : 2.9f;
    const float bodyGain = firstLayer ? 0.78f : 0.68f;
    const float thumpFrequency = (firstLayer ? 70.0f : 80.0f) + 4.0f * static_cast<float>(variant);
    const float thumpDecay = firstLayer ? 6.0f : 7.2f;
    const float thumpGain = firstLayer ? 0.62f : 0.48f;

    float lowBand = 0.0f;
    float highBand = 0.0f;
    float thumpPhase = 0.0f;
    for (int i = 0; i < count; ++i) {
        const float t = static_cast<float>(i) / kSampleRate;
        const float noise = randomNoise(noiseState);

        lowBand += (noise - lowBand) * lowCorner;
        highBand += (noise - highBand) * highCorner;
        const float body = highBand - lowBand;

        thumpPhase += kTwoPi * thumpFrequency / kSampleRate;
        const float thump = thumpGain * std::sin(thumpPhase) * std::exp(-thumpDecay * t);

        samples[static_cast<size_t>(i)] += body * bodyGain * std::exp(-bodyDecay * t) + thump;
    }

    // A handful of low, soft thumps baked into the accent, spread over the long tail.
    const int events = 5;
    for (int e = 0; e < events; ++e) {
        const float startTime =
            (firstLayer ? 0.10f + 0.11f * static_cast<float>(e)
                        : 0.03f + 0.085f * static_cast<float>(e)) +
            randomFloat(-0.008f, 0.008f);
        int start = std::clamp(static_cast<int>(startTime * kSampleRate), 0, count - 1);
        int length = static_cast<int>((firstLayer ? 0.13f : 0.10f) * kSampleRate);
        length = std::min(length, count - start);

        const float frequency =
            (firstLayer ? 95.0f + 20.0f * static_cast<float>(e)
                        : 110.0f + 22.0f * static_cast<float>(e)) +
            3.0f * static_cast<float>(variant);
        const float amplitude = firstLayer ? 0.32f : 0.22f;
        const float decay = firstLayer ? 26.0f : 38.0f;

        float phase = 0.0f;
        float low = 0.0f;
        float high = 0.0f;
        for (int i = 0; i < length; ++i) {
            const float t = static_cast<float>(i) / kSampleRate;
            const float noise = randomNoise(noiseState);
            low += (noise - low) * 0.08f;   // ~560 Hz
            high += (noise - high) * 0.18f; // ~1260 Hz
            const float band = high - low;

            phase += kTwoPi * frequency / kSampleRate;
            float value =
                (0.72f * std::sin(phase) + 0.28f * band) * std::exp(-decay * t) * amplitude;
            value *= std::min(1.0f, static_cast<float>(length - i) / 64.0f);
            samples[static_cast<size_t>(start + i)] += value;
        }
    }

    // Soft attack and a short tail fade so nothing ends with a click.
    const int fadeOut = std::max(1, static_cast<int>(0.12f * kSampleRate));
    for (int i = 0; i < count; ++i) {
        const float t = static_cast<float>(i) / kSampleRate;
        float envelope = std::min(1.0f, t / 0.008f);
        envelope *= std::min(1.0f, static_cast<float>(count - i) / static_cast<float>(fadeOut));
        samples[static_cast<size_t>(i)] *= envelope;
    }
    normalize(samples, firstLayer ? 0.85f : 0.75f);
    return Sound{std::move(samples)};
}

// ---------------------------------------------------------------------------
// Voices and mixing
// ---------------------------------------------------------------------------

void startVoice(int soundIndex, VoiceKind kind, const glm::vec3& position, float gain,
                float rate, float panJitter) {
    if (soundIndex < 0 || soundIndex >= static_cast<int>(gSounds.size())) {
        return;
    }

    int slot = -1;
    for (int i = 0; i < kMaxVoices; ++i) {
        if (!gVoices[i].active) {
            slot = i;
            break;
        }
    }

    if (slot < 0) {
        // Steal a split accent first; a boom is the last thing to give up.
        float bestProgress = -1.0f;
        for (int pass = 0; pass < 2 && slot < 0; ++pass) {
            const VoiceKind wanted = pass == 0 ? VoiceKind::Split : VoiceKind::Boom;
            for (int i = 0; i < kMaxVoices; ++i) {
                const Voice& voice = gVoices[i];
                if (!voice.active || voice.kind != wanted) {
                    continue;
                }
                const float length =
                    static_cast<float>(std::max<size_t>(1, gSounds[voice.sound].samples.size()));
                const float progress = static_cast<float>(voice.cursor) / length;
                if (progress > bestProgress) {
                    bestProgress = progress;
                    slot = i;
                }
            }
        }
    }

    if (slot < 0) {
        slot = 0;
    }

    Voice& voice = gVoices[slot];
    voice = Voice();
    voice.sound = soundIndex;
    voice.kind = kind;
    voice.gain = gain;
    voice.rate = rate;
    voice.active = true;

    const glm::vec3 relative = position - gListenerPosition;
    const float distance = std::max(glm::length(relative), 0.001f);
    float pan = glm::dot(relative / distance, gListenerRight);
    pan = glm::clamp(pan + randomFloat(-panJitter, panJitter), -1.0f, 1.0f);

    const float angle = (pan + 1.0f) * 0.25f * kPi;
    const float distanceGain = 1.0f / (1.0f + 0.004f * distance);
    voice.panL = std::cos(angle) * distanceGain;
    voice.panR = std::sin(angle) * distanceGain;
}

void renderBlock(int index) {
    float left[kBlockFrames] = {};
    float right[kBlockFrames] = {};

    for (Voice& voice : gVoices) {
        if (!voice.active) {
            continue;
        }
        const Sound& sound = gSounds[static_cast<size_t>(voice.sound)];
        const double length = static_cast<double>(sound.samples.size());

        for (int i = 0; i < kBlockFrames; ++i) {
            if (voice.cursor >= length) {
                voice.active = false;
                break;
            }
            const float value =
                sound.samples[static_cast<size_t>(voice.cursor)] * voice.gain * voice.duck;
            left[i] += value * voice.panL;
            right[i] += value * voice.panR;
            voice.cursor += static_cast<double>(voice.rate);

            if (voice.duckHold > 0.0f) {
                voice.duckHold -= 1.0f / kSampleRate;
                if (voice.duckHold <= 0.0f) {
                    voice.duckTarget = 1.0f;
                }
            }
            // ~1/190 s time constant: smooth enough to avoid clicks, quick
            // enough that the newest boom is clearly in front.
            voice.duck += (voice.duckTarget - voice.duck) * 0.00012f;
        }
    }

    int16_t* output = gBuffers[index];
    for (int i = 0; i < kBlockFrames; ++i) {
        // tanh is a soft limiter: overlapping booms never clip hard.
        const float l = std::tanh(left[i] * 1.2f);
        const float r = std::tanh(right[i] * 1.2f);
        output[i * 2 + 0] =
            static_cast<int16_t>(std::lround(glm::clamp(l, -1.0f, 1.0f) * 32000.0f));
        output[i * 2 + 1] =
            static_cast<int16_t>(std::lround(glm::clamp(r, -1.0f, 1.0f) * 32000.0f));
    }
}

} // namespace

// ---------------------------------------------------------------------------
// Public interface
// ---------------------------------------------------------------------------

void audioInit() {
    gSounds.clear();
    for (int i = 0; i < 3; ++i) {
        gSounds.push_back(makeBoom(i));
    }
    gBoomFirst = 0;
    gBoomCount = 3;

    gSplitFirst = static_cast<int>(gSounds.size());
    for (int layer = 1; layer <= 2; ++layer) {
        for (int variant = 0; variant < 2; ++variant) {
            gSounds.push_back(makeSplitSound(layer, variant));
        }
    }

    WAVEFORMATEX format = {};
    format.wFormatTag = WAVE_FORMAT_PCM;
    format.nChannels = 2;
    format.nSamplesPerSec = kSampleRate;
    format.wBitsPerSample = 16;
    format.nBlockAlign = static_cast<WORD>(format.nChannels * format.wBitsPerSample / 8);
    format.nAvgBytesPerSec = format.nSamplesPerSec * format.nBlockAlign;

    if (waveOutOpen(&gDevice, WAVE_MAPPER, &format, 0, 0, CALLBACK_NULL) != MMSYSERR_NOERROR) {
        std::fprintf(stderr, "audio: waveOutOpen failed, sound disabled\n");
        gDevice = nullptr;
        return;
    }

    for (int i = 0; i < kBufferCount; ++i) {
        gHeaders[i].lpData = reinterpret_cast<LPSTR>(gBuffers[i]);
        gHeaders[i].dwBufferLength = sizeof(gBuffers[i]);
        waveOutPrepareHeader(gDevice, &gHeaders[i], sizeof(WAVEHDR));
        renderBlock(i);  // silence at startup, but keeps the queue full
        waveOutWrite(gDevice, &gHeaders[i], sizeof(WAVEHDR));
    }
}

void audioShutdown() {
    if (gDevice == nullptr) {
        return;
    }
    waveOutReset(gDevice);
    for (int i = 0; i < kBufferCount; ++i) {
        waveOutUnprepareHeader(gDevice, &gHeaders[i], sizeof(WAVEHDR));
    }
    waveOutClose(gDevice);
    gDevice = nullptr;
}

void audioUpdate() {
    if (gDevice == nullptr) {
        return;
    }
    for (int i = 0; i < kBufferCount; ++i) {
        if ((gHeaders[i].dwFlags & WHDR_DONE) == 0) {
            continue;
        }
        gHeaders[i].dwFlags &= ~WHDR_DONE;
        renderBlock(i);
        waveOutWrite(gDevice, &gHeaders[i], sizeof(WAVEHDR));
    }
}

void audioSetListener(const glm::vec3& position, const glm::vec3& right) {
    gListenerPosition = position;
    gListenerRight = right;
}

void audioPlayBoom(const glm::vec3& position) {
    if (gDevice == nullptr) {
        return;
    }
    // Duck the booms that are still ringing instead of cutting them off.
    for (Voice& voice : gVoices) {
        if (voice.active && voice.kind == VoiceKind::Boom) {
            voice.duckTarget = 0.62f;
            voice.duckHold = 0.15f;
        }
    }
    const int sound = gBoomFirst + randomInt(0, gBoomCount - 1);
    startVoice(sound, VoiceKind::Boom, position, randomFloat(0.80f, 0.95f),
               randomFloat(0.92f, 1.08f), 0.05f);
}

void audioPlaySplit(int layer, const glm::vec3& position) {
    if (gDevice == nullptr) {
        return;
    }
    const int clamped = std::clamp(layer, 1, 2);
    const int sound = gSplitFirst + (clamped - 1) * 2 + randomInt(0, 1);
    const float gain =
        clamped == 1 ? randomFloat(0.55f, 0.70f) : randomFloat(0.35f, 0.50f);
    startVoice(sound, VoiceKind::Split, position, gain, randomFloat(0.94f, 1.06f), 0.10f);
}
