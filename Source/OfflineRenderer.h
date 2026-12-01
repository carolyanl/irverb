#pragma once

#include <juce_audio_formats/juce_audio_formats.h>
#include <functional>

/** Renders an audio file through IRVerb (a fresh instance set to `pluginState`)
    and writes a 24-bit stereo WAV including the full reverb tail.
    Safe to call from a background thread. */
struct OfflineRenderResult
{
    juce::String error;        // empty on success
    float peakGain = 0.0f;     // highest absolute sample value written
    double seconds = 0.0;      // length of the written file
};

OfflineRenderResult renderFileOffline (const juce::MemoryBlock& pluginState,
                                       const juce::File& input,
                                       const juce::File& output,
                                       std::function<bool (float progress)> onProgress = {});
