#include "PluginProcessor.h"
#include "PluginEditor.h"

namespace
{
    constexpr juce::uint32 stateMagic   = 0x49525642; // "IRVB"
    constexpr int          stateVersion = 1;
}

//==============================================================================
IRVerbAudioProcessor::IRVerbAudioProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput  ("Input",  juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "PARAMS", createParameterLayout())
{
    amountParam   = apvts.getRawParameterValue (ParamIDs::amount);
    outputParam   = apvts.getRawParameterValue (ParamIDs::output);
    preDelayParam = apvts.getRawParameterValue (ParamIDs::preDelay);
    reverseParam  = apvts.getRawParameterValue (ParamIDs::reverse);

    apvts.addParameterListener (ParamIDs::reverse, this);
}

IRVerbAudioProcessor::~IRVerbAudioProcessor()
{
    apvts.removeParameterListener (ParamIDs::reverse, this);
    cancelPendingUpdate();
    sourceTransport.setSource (nullptr);
}

//==============================================================================
juce::String IRVerbAudioProcessor::loadSourceFile (const juce::File& file)
{
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (file));

    if (reader == nullptr)
        return "Could not read \"" + file.getFileName() + "\".";

    if (reader->lengthInSamples <= 0 || reader->sampleRate <= 0.0)
        return "\"" + file.getFileName() + "\" is empty.";

    if (reader->lengthInSamples > (juce::int64) (maxSourceSeconds * reader->sampleRate))
        return "\"" + file.getFileName() + "\" is longer than 20 minutes.";

    const int numChannels = (int) juce::jmin ((juce::uint32) 2, reader->numChannels);
    juce::AudioBuffer<float> audio (numChannels, (int) reader->lengthInSamples);
    reader->read (&audio, 0, audio.getNumSamples(), 0, true, numChannels > 1);

    // Swap in the new file. setSource() locks against the audio thread, so the old
    // source is never read while it is being replaced.
    sourceTransport.stop();
    sourceTransport.setSource (nullptr);

    sourceBuffer = std::move (audio);
    sourceAudio = std::make_unique<juce::MemoryAudioSource> (sourceBuffer, false, sourceLooping);
    sourceChannels = numChannels;
    sourceFile = file;

    // Resamples automatically when the file rate differs from the device rate.
    sourceTransport.setSource (sourceAudio.get(), 0, nullptr, reader->sampleRate, 2);
    return {};
}

void IRVerbAudioProcessor::setSourcePlaying (bool shouldPlay)
{
    if (sourceAudio == nullptr)
        return;

    if (shouldPlay)
    {
        if (! sourceLooping && sourceTransport.getCurrentPosition() >= sourceTransport.getLengthInSeconds() - 0.01)
            sourceTransport.setPosition (0.0);

        sourceTransport.start();
    }
    else
    {
        sourceTransport.stop();
    }
}

void IRVerbAudioProcessor::setSourceLooping (bool shouldLoop)
{
    sourceLooping = shouldLoop;
    if (sourceAudio != nullptr)
        sourceAudio->setLooping (shouldLoop);
}

void IRVerbAudioProcessor::setSourcePosition (double seconds)  { sourceTransport.setPosition (seconds); }
bool IRVerbAudioProcessor::isSourcePlaying() const              { return sourceTransport.isPlaying(); }
bool IRVerbAudioProcessor::hasSourceFile() const                { return sourceAudio != nullptr; }
double IRVerbAudioProcessor::getSourceLength() const            { return sourceTransport.getLengthInSeconds(); }
juce::File IRVerbAudioProcessor::getSourceFile() const          { return sourceFile; }

double IRVerbAudioProcessor::getSourcePosition() const
{
    const double len = getSourceLength();
    const double pos = sourceTransport.getCurrentPosition();
    return len > 0.0 ? std::fmod (pos, len) : 0.0;   // position keeps counting up while looping
}

juce::AudioProcessorValueTreeState::ParameterLayout IRVerbAudioProcessor::createParameterLayout()
{
    using namespace juce;

    NormalisableRange<float> delayRange (0.0f, maxPreDelayMs, 0.1f);
    delayRange.setSkewForCentre (40.0f);

    AudioProcessorValueTreeState::ParameterLayout layout;

    // How much the IR affects the clip: 0% = original, 100% = fully convolved.
    layout.add (std::make_unique<AudioParameterFloat> (
        ParameterID { ParamIDs::amount, 1 }, "Amount", NormalisableRange<float> (0.0f, 100.0f, 0.1f), 100.0f,
        AudioParameterFloatAttributes().withLabel ("%")
            .withStringFromValueFunction ([] (float v, int) { return String (roundToInt (v)) + " %"; })));

    layout.add (std::make_unique<AudioParameterFloat> (
        ParameterID { ParamIDs::output, 1 }, "Output", NormalisableRange<float> (-24.0f, 12.0f, 0.1f), 0.0f,
        AudioParameterFloatAttributes().withLabel ("dB")
            .withStringFromValueFunction ([] (float v, int) { return (v > 0.0f ? "+" : "") + String (v, 1) + " dB"; })));

    layout.add (std::make_unique<AudioParameterFloat> (
        ParameterID { ParamIDs::preDelay, 1 }, "Pre-delay", delayRange, 0.0f,
        AudioParameterFloatAttributes().withLabel ("ms")
            .withStringFromValueFunction ([] (float v, int) { return String (v, 1) + " ms"; })));

    layout.add (std::make_unique<AudioParameterBool> (
        ParameterID { ParamIDs::reverse, 1 }, "Reverse", false));

    return layout;
}

//==============================================================================
bool IRVerbAudioProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto in  = layouts.getMainInputChannelSet();
    const auto out = layouts.getMainOutputChannelSet();

    const bool outOk = out == juce::AudioChannelSet::mono() || out == juce::AudioChannelSet::stereo();
    const bool inOk  = in == out || (in == juce::AudioChannelSet::mono() && out == juce::AudioChannelSet::stereo());
    return outOk && inOk;
}

void IRVerbAudioProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    const auto numOut = (juce::uint32) juce::jmax (1, getTotalNumOutputChannels());
    const juce::dsp::ProcessSpec spec { sampleRate, (juce::uint32) samplesPerBlock, numOut };

    convolution.prepare (spec);   // rebuilds the IR for the new sample rate / block size

    preDelayLine.setMaximumDelayInSamples ((int) std::ceil (maxPreDelayMs * 0.001 * sampleRate) + 4);
    preDelayLine.prepare (spec);
    preDelayLine.reset();

    wetBuffer.setSize ((int) numOut, samplesPerBlock);
    gainsInitialised = false;

    sourceTransport.prepareToPlay (samplesPerBlock, sampleRate);
}

void IRVerbAudioProcessor::releaseResources()
{
    sourceTransport.releaseResources();
}

float IRVerbAudioProcessor::dbToGain (float db) noexcept
{
    return db <= minDb ? 0.0f : juce::Decibels::decibelsToGain (db);
}

void IRVerbAudioProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;

    const int numIn      = getTotalNumInputChannels();
    const int numOut     = getTotalNumOutputChannels();
    const int numSamples = buffer.getNumSamples();

    if (numSamples == 0 || numOut == 0)
        return;

    // Mono in -> stereo out: feed the same signal to both sides.
    if (numIn == 1 && numOut == 2)
        buffer.copyFrom (1, 0, buffer, 0, 0, numSamples);

    // Standalone file player: the loaded file replaces the live input while playing.
    if (sourceTransport.isPlaying())
    {
        juce::AudioBuffer<float> view (buffer.getArrayOfWritePointers(), numOut, numSamples);
        juce::AudioSourceChannelInfo info (&view, 0, numSamples);
        sourceTransport.getNextAudioBlock (info);

        if (numOut == 2 && sourceChannels.load() == 1)
            buffer.copyFrom (1, 0, buffer, 0, 0, numSamples);
    }

    // Amount: equal-power crossfade between the original and the convolved signal,
    // so loudness stays steady while turning the knob. Without an IR the clip passes through.
    const bool  hasIR       = irLoaded.load();
    const float amount      = juce::jlimit (0.0f, 1.0f, amountParam->load() * 0.01f);
    const float outGain     = dbToGain (outputParam->load());
    const float angle       = amount * juce::MathConstants<float>::halfPi;
    const float dryTarget   = (hasIR ? std::cos (angle) : 1.0f) * outGain;
    const float wetTarget   = (hasIR ? std::sin (angle) : 0.0f) * outGain;
    const float delayTarget = preDelayParam->load() * 0.001f * (float) getSampleRate();

    if (! gainsInitialised)
    {
        lastDryGain = dryTarget;
        lastWetGain = wetTarget;
        lastDelaySamples = delayTarget;
        gainsInitialised = true;
    }

    // Always run the convolution when an IR is loaded, so turning Amount back up
    // never reveals a stale reverb tail.
    const bool runWet = hasIR;

    if (runWet)
    {
        // Hosts occasionally send a bigger block than promised.
        if (wetBuffer.getNumSamples() < numSamples || wetBuffer.getNumChannels() < numOut)
            wetBuffer.setSize (numOut, numSamples, false, false, true);

        for (int ch = 0; ch < numOut; ++ch)
            wetBuffer.copyFrom (ch, 0, buffer, ch, 0, numSamples);

        // Pre-delay, with the delay time ramped across the block to avoid clicks.
        const float delayStep = (delayTarget - lastDelaySamples) / (float) numSamples;

        for (int ch = 0; ch < numOut; ++ch)
        {
            auto* data = wetBuffer.getWritePointer (ch);
            float d = lastDelaySamples;

            for (int i = 0; i < numSamples; ++i)
            {
                d += delayStep;
                preDelayLine.setDelay (d);
                preDelayLine.pushSample (ch, data[i]);
                data[i] = preDelayLine.popSample (ch);
            }
        }

        juce::dsp::AudioBlock<float> block (wetBuffer.getArrayOfWritePointers(),
                                            (size_t) numOut, (size_t) numSamples);
        convolution.process (juce::dsp::ProcessContextReplacing<float> (block));
    }

    lastDelaySamples = delayTarget;

    // Mix: out = dryGain * input + wetGain * convolved, gains ramped per block.
    for (int ch = 0; ch < numOut; ++ch)
        buffer.applyGainRamp (ch, 0, numSamples, lastDryGain, dryTarget);

    if (runWet)
        for (int ch = 0; ch < numOut; ++ch)
            buffer.addFromWithRamp (ch, 0, wetBuffer.getReadPointer (ch), numSamples, lastWetGain, wetTarget);

    lastDryGain = dryTarget;
    lastWetGain = wetTarget;
}

double IRVerbAudioProcessor::getTailLengthSeconds() const
{
    return irLengthSeconds.load() + maxPreDelayMs * 0.001;
}

//==============================================================================
juce::String IRVerbAudioProcessor::loadImpulseResponse (const juce::File& file)
{
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();

    std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (file));

    if (reader == nullptr)
        return "Could not read \"" + file.getFileName() + "\". Use a WAV or AIFF file.";

    if (reader->lengthInSamples <= 0 || reader->sampleRate <= 0.0)
        return "\"" + file.getFileName() + "\" is empty.";

    const auto maxSamples = (juce::int64) (maxIRSeconds * reader->sampleRate);
    const int numSamples  = (int) juce::jmin (reader->lengthInSamples, maxSamples);
    const int numChannels = (int) juce::jmin ((juce::uint32) 2, reader->numChannels);

    juce::AudioBuffer<float> ir (numChannels, numSamples);
    reader->read (&ir, 0, numSamples, 0, true, numChannels > 1);

    setImpulseResponse (std::move (ir), reader->sampleRate, file.getFileName());

    {
        const juce::ScopedLock sl (irLock);
        irTruncated = reader->lengthInSamples > maxSamples;
    }

    sendChangeMessage();
    return {};
}

void IRVerbAudioProcessor::setImpulseResponse (juce::AudioBuffer<float> ir, double sampleRate, const juce::String& name)
{
    {
        const juce::ScopedLock sl (irLock);
        irRaw        = std::move (ir);
        irSampleRate = sampleRate;
        irName       = name;
        irTruncated  = false;
    }

    rebuildImpulseResponse();
}

void IRVerbAudioProcessor::rebuildImpulseResponse()
{
    juce::AudioBuffer<float> processed;
    double sr = 0.0;

    {
        const juce::ScopedLock sl (irLock);

        if (irRaw.getNumSamples() == 0 || irSampleRate <= 0.0)
        {
            irProcessed.setSize (0, 0);
            irLoaded = false;
            irLengthSeconds = 0.0;
            return;
        }

        processed.makeCopyOf (irRaw);
        sr = irSampleRate;
    }

    const bool reversed = reverseParam->load() >= 0.5f;
    builtReversed = reversed;

    if (reversed)
        processed.reverse (0, processed.getNumSamples());

    // Normalise to unit energy (loudest channel), so different IRs come out at
    // similar loudness and a single-click IR passes audio through unchanged.
    float maxEnergy = 0.0f;
    for (int ch = 0; ch < processed.getNumChannels(); ++ch)
    {
        const auto* d = processed.getReadPointer (ch);
        float e = 0.0f;
        for (int i = 0; i < processed.getNumSamples(); ++i)
            e += d[i] * d[i];
        maxEnergy = juce::jmax (maxEnergy, e);
    }

    if (maxEnergy > 1.0e-12f)
        processed.applyGain (1.0f / std::sqrt (maxEnergy));

    const auto stereo = processed.getNumChannels() > 1 ? juce::dsp::Convolution::Stereo::yes
                                                       : juce::dsp::Convolution::Stereo::no;

    juce::AudioBuffer<float> forEngine;
    forEngine.makeCopyOf (processed);

    // Thread-safe: the engine is built on a background thread and swapped in with a short crossfade.
    convolution.loadImpulseResponse (std::move (forEngine), sr, stereo,
                                     juce::dsp::Convolution::Trim::no,
                                     juce::dsp::Convolution::Normalise::no);

    {
        const juce::ScopedLock sl (irLock);
        irProcessed = std::move (processed);
    }

    irLengthSeconds = (double) irProcessed.getNumSamples() / sr;
    irLoaded = true;
}

IRVerbAudioProcessor::IRInfo IRVerbAudioProcessor::getIRInfo() const
{
    const juce::ScopedLock sl (irLock);
    return { irName, irSampleRate, irRaw.getNumChannels(), irRaw.getNumSamples(), irTruncated };
}

juce::AudioBuffer<float> IRVerbAudioProcessor::getProcessedIR() const
{
    const juce::ScopedLock sl (irLock);
    juce::AudioBuffer<float> copy;
    copy.makeCopyOf (irProcessed);
    return copy;
}

void IRVerbAudioProcessor::parameterChanged (const juce::String& id, float)
{
    if (id != ParamIDs::reverse)
        return;

    // Reloading the IR allocates, so never do it on the audio thread.
    if (juce::MessageManager::existsAndIsCurrentThread())
        handleAsyncUpdate();
    else
        triggerAsyncUpdate();
}

void IRVerbAudioProcessor::handleAsyncUpdate()
{
    // Skip if the IR already matches the Reverse setting (avoids a second, needless engine swap).
    if (builtReversed.load() == (reverseParam->load() >= 0.5f))
        return;

    rebuildImpulseResponse();
    sendChangeMessage();
}

//==============================================================================
// State = parameters + the IR audio itself (gzip-compressed), so sessions are
// self-contained and survive moving to another computer / OS.
void IRVerbAudioProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    juce::ValueTree root ("IRVerbState");
    root.setProperty ("version", stateVersion, nullptr);
    root.addChild (apvts.copyState(), -1, nullptr);

    {
        const juce::ScopedLock sl (irLock);

        if (irRaw.getNumSamples() > 0)
        {
            juce::ValueTree irTree ("IR");
            irTree.setProperty ("name", irName, nullptr);
            irTree.setProperty ("sampleRate", irSampleRate, nullptr);
            irTree.setProperty ("numChannels", irRaw.getNumChannels(), nullptr);
            irTree.setProperty ("numSamples", irRaw.getNumSamples(), nullptr);
            irTree.setProperty ("truncated", irTruncated, nullptr);

            juce::MemoryBlock samples;
            for (int ch = 0; ch < irRaw.getNumChannels(); ++ch)
                samples.append (irRaw.getReadPointer (ch), sizeof (float) * (size_t) irRaw.getNumSamples());

            irTree.setProperty ("data", juce::var (std::move (samples)), nullptr);
            root.addChild (irTree, -1, nullptr);
        }
    }

    juce::MemoryOutputStream out (destData, false);
    out.writeInt ((int) stateMagic);

    juce::GZIPCompressorOutputStream zip (out);
    root.writeToStream (zip);
}

void IRVerbAudioProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    juce::MemoryInputStream in (data, (size_t) sizeInBytes, false);

    if (sizeInBytes < 4 || (juce::uint32) in.readInt() != stateMagic)
        return;

    juce::GZIPDecompressorInputStream unzip (&in, false);
    const auto root = juce::ValueTree::readFromStream (unzip);

    if (! root.hasType ("IRVerbState"))
        return;

    const auto params = root.getChildWithName (apvts.state.getType());
    if (params.isValid())
        apvts.replaceState (params);

    const auto irTree = root.getChildWithName ("IR");

    if (irTree.isValid())
    {
        const int numChannels = irTree["numChannels"];
        const int numSamples  = irTree["numSamples"];
        const double sr       = irTree["sampleRate"];
        const auto* block     = irTree["data"].getBinaryData();

        if (block != nullptr && numChannels > 0 && numChannels <= 2 && numSamples > 0 && sr > 0.0
            && block->getSize() == sizeof (float) * (size_t) numChannels * (size_t) numSamples)
        {
            juce::AudioBuffer<float> ir (numChannels, numSamples);
            const auto* src = static_cast<const float*> (block->getData());

            for (int ch = 0; ch < numChannels; ++ch)
                ir.copyFrom (ch, 0, src + (size_t) ch * (size_t) numSamples, numSamples);

            const juce::ScopedLock sl (irLock);
            irRaw        = std::move (ir);
            irSampleRate = sr;
            irName       = irTree["name"].toString();
            irTruncated  = irTree["truncated"];
        }
    }
    else
    {
        const juce::ScopedLock sl (irLock);
        irRaw.setSize (0, 0);
        irSampleRate = 0.0;
        irName       = {};
        irTruncated  = false;
    }

    // One rebuild with the restored IR and the restored Reverse setting.
    cancelPendingUpdate();
    rebuildImpulseResponse();
    sendChangeMessage();
}

//==============================================================================
juce::AudioProcessorEditor* IRVerbAudioProcessor::createEditor()
{
    return new IRVerbAudioProcessorEditor (*this);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new IRVerbAudioProcessor();
}
