#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_audio_devices/juce_audio_devices.h>
#include <juce_dsp/juce_dsp.h>

namespace ParamIDs
{
    inline constexpr auto amount   = "amount";
    inline constexpr auto output   = "output";
    inline constexpr auto preDelay = "predelay";
    inline constexpr auto reverse  = "reverse";
}

/** Convolution reverb that uses an impulse response loaded by the user.
    The IR audio itself is stored inside the plugin state (the DAW session). */
class IRVerbAudioProcessor final : public juce::AudioProcessor,
                                   public juce::ChangeBroadcaster,
                                   private juce::AudioProcessorValueTreeState::Listener,
                                   private juce::AsyncUpdater
{
public:
    IRVerbAudioProcessor();
    ~IRVerbAudioProcessor() override;

    //==========================================================================
    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override                     { return true; }

    const juce::String getName() const override         { return "IRVerb"; }
    bool acceptsMidi() const override                   { return false; }
    bool producesMidi() const override                  { return false; }
    bool isMidiEffect() const override                  { return false; }
    double getTailLengthSeconds() const override;

    int getNumPrograms() override                       { return 1; }
    int getCurrentProgram() override                    { return 0; }
    void setCurrentProgram (int) override               {}
    const juce::String getProgramName (int) override    { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    //==========================================================================
    static constexpr double maxIRSeconds    = 30.0;
    static constexpr float  maxPreDelayMs   = 200.0f;
    static constexpr float  minDb           = -60.0f;   // treated as silence

    /** Reads an audio file and makes it the current IR. Returns an error message, or empty on success. */
    juce::String loadImpulseResponse (const juce::File& file);

    /** Makes the given (raw, un-normalised) buffer the current IR. */
    void setImpulseResponse (juce::AudioBuffer<float> ir, double sampleRate, const juce::String& name);

    struct IRInfo
    {
        juce::String name;
        double sampleRate = 0.0;
        int numChannels   = 0;
        int numSamples    = 0;
        bool truncated    = false;
    };

    bool hasImpulseResponse() const noexcept            { return irLoaded.load(); }
    IRInfo getIRInfo() const;

    /** The IR as it is currently being used (normalised, reversed if enabled). For drawing. */
    juce::AudioBuffer<float> getProcessedIR() const;

    /** Size of the IR the convolution engine is currently using (0 until the first engine is built). */
    int getEngineIRSize() const { return convolution.getCurrentIRSize(); }

    //==========================================================================
    // Source file player (used by the standalone app): when playing, the file
    // replaces the live input.
    static constexpr double maxSourceSeconds = 20.0 * 60.0;

    juce::String loadSourceFile (const juce::File& file);
    void setSourcePlaying (bool shouldPlay);
    void setSourceLooping (bool shouldLoop);
    void setSourcePosition (double seconds);
    bool isSourcePlaying() const;
    bool hasSourceFile() const;
    double getSourcePosition() const;
    double getSourceLength() const;
    juce::File getSourceFile() const;

    static juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();
    juce::AudioProcessorValueTreeState apvts;

private:
    juce::AudioTransportSource sourceTransport;
    std::unique_ptr<juce::MemoryAudioSource> sourceAudio;
    juce::AudioBuffer<float> sourceBuffer;
    juce::File sourceFile;
    std::atomic<int> sourceChannels { 0 };
    bool sourceLooping = false;

    void parameterChanged (const juce::String& parameterID, float newValue) override;
    void handleAsyncUpdate() override;
    void rebuildImpulseResponse();
    static float dbToGain (float db) noexcept;

    // Zero-latency, non-uniform partitioned convolution (fast for long IRs).
    juce::dsp::Convolution convolution { juce::dsp::Convolution::NonUniform { 512 } };
    juce::dsp::DelayLine<float, juce::dsp::DelayLineInterpolationTypes::Linear> preDelayLine { 1 };

    juce::AudioBuffer<float> wetBuffer;
    float lastDryGain = 1.0f, lastWetGain = 0.0f, lastDelaySamples = 0.0f;
    bool gainsInitialised = false;

    mutable juce::CriticalSection irLock;   // guards everything below (never taken on the audio thread)
    juce::AudioBuffer<float> irRaw;         // exactly as loaded; this is what gets saved in the session
    juce::AudioBuffer<float> irProcessed;
    double irSampleRate = 0.0;
    juce::String irName;
    bool irTruncated = false;

    std::atomic<bool>   irLoaded { false };
    std::atomic<bool>   builtReversed { false };
    std::atomic<double> irLengthSeconds { 0.0 };

    std::atomic<float>* amountParam   = nullptr;
    std::atomic<float>* outputParam   = nullptr;
    std::atomic<float>* preDelayParam = nullptr;
    std::atomic<float>* reverseParam  = nullptr;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (IRVerbAudioProcessor)
};
