#pragma once

#include <glm/glm.hpp>

// A tiny software mixer on top of the Windows waveOut API.
//
// PlaySound can only play one waveform at a time, so overlapping explosions
// always cut each other off.  This module owns the audio output instead: every
// sound is a voice with its own envelope and pan, and all active voices are
// summed into the stream.  Recursive shells get one accent per layer (layer 1
// deep and round, layer 2 shorter and drier), so layers stay distinguishable
// instead of turning into a continuous crackle texture.

void audioInit();
void audioShutdown();

// Pump finished buffers.  Call once a frame.
void audioUpdate();

// Where the listener is and which way is "right"; used for panning.
void audioSetListener(const glm::vec3& position, const glm::vec3& right);

// One boom; the newest boom ducks the older ones instead of stopping them.
void audioPlayBoom(const glm::vec3& position);

// One accent for a recursion layer (1 = first break, 2 = second break).
void audioPlaySplit(int layer, const glm::vec3& position);
