#include "OfflineRenderer.h"
#include "PluginProcessor.h"

OfflineRenderResult renderFileOffline (const juce::MemoryBlock& pluginState,
                                       const juce::File& input,
                                       const juce::File& output,
                                       std::function<bool (float)> onProgress)
{
    OfflineRenderResult result;

    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (input));

    if (reader == nullptr || reader->lengthInSamples <= 0 || reader->sampleRate <= 0.0)
    {
        result.error = "Could not read \"" + input.getFileName() + "\".";
        return result;
    }

    const double sampleRate = reader->sampleRate;   // render at the file's own rate
    const int blockSize     = 512;
    const auto inputLength  = reader->lengthInSamples;
    const int inChannels    = (int) juce::jmin ((juce::uint32) 2, reader->numChannels);

    // A fresh plugin instance with the same settings and IR as the one on screen.
    IRVerbAudioProcessor plugin;
    plugin.setPlayConfigDetails (2, 2, sampleRate, blockSize);
    plugin.prepareToPlay (sampleRate, blockSize);
    plugin.setStateInformation (pluginState.getData(), (int) pluginState.getSize());

    juce::AudioBuffer<float> block (2, blockSize);
    juce::MidiBuffer midi;

    auto processSilence = [&] (int numSamples)
    {
        for (int done = 0; done < numSamples; done += blockSize)
        {
            block.clear();
            plugin.processBlock (block, midi);
        }
    };

    // The IR engine is built on a background thread: wait until it is in use,
    // then let the 50 ms engine crossfade finish before rendering.
    juce::int64 tailSamples = 0;

    if (plugin.hasImpulseResponse())
    {
        const auto info = plugin.getIRInfo();
        const int expected = (int) ((double) info.numSamples * sampleRate / info.sampleRate);
        const auto deadline = juce::Time::getMillisecondCounter() + 15000;

        while (plugin.getEngineIRSize() < (int) (expected * 0.9))
        {
            if (juce::Time::getMillisecondCounter() > deadline)
            {
                result.error = "Timed out preparing the impulse response.";
                return result;
            }
            juce::Thread::sleep (5);
            processSilence (blockSize);
        }

        processSilence ((int) (0.2 * sampleRate));

        const float preDelayMs = plugin.apvts.getRawParameterValue (ParamIDs::preDelay)->load();
        tailSamples = expected + (juce::int64) (preDelayMs * 0.001 * sampleRate) + blockSize;
    }

    const juce::int64 totalSamples = inputLength + tailSamples;

    // Output file (24-bit WAV, stereo, same sample rate as the input).
    output.deleteFile();
    std::unique_ptr<juce::OutputStream> stream (output.createOutputStream());

    if (stream == nullptr)
    {
        result.error = "Could not write to \"" + output.getFullPathName() + "\".";
        return result;
    }

    juce::WavAudioFormat wav;
    auto writer = wav.createWriterFor (stream, juce::AudioFormatWriterOptions{}
                                                   .withSampleRate (sampleRate)
                                                   .withNumChannels (2)
                                                   .withBitsPerSample (24));
    if (writer == nullptr)
    {
        result.error = "Could not create the WAV file.";
        return result;
    }

    for (juce::int64 pos = 0; pos < totalSamples; pos += blockSize)
    {
        const int n = (int) juce::jmin ((juce::int64) blockSize, totalSamples - pos);
        block.clear();

        if (pos < inputLength)
        {
            const int toRead = (int) juce::jmin ((juce::int64) n, inputLength - pos);
            reader->read (&block, 0, toRead, pos, true, inChannels > 1);
            if (inChannels == 1)
                block.copyFrom (1, 0, block, 0, 0, toRead);
        }

        juce::AudioBuffer<float> view (block.getArrayOfWritePointers(), 2, n);
        plugin.processBlock (view, midi);

        for (int ch = 0; ch < 2; ++ch)
            result.peakGain = juce::jmax (result.peakGain, view.getMagnitude (ch, 0, n));

        writer->writeFromAudioSampleBuffer (view, 0, n);

        if (onProgress && ! onProgress ((float) ((double) (pos + n) / (double) totalSamples)))
        {
            writer.reset();
            output.deleteFile();
            result.error = "Cancelled.";
            return result;
        }
    }

    writer.reset();   // flushes and closes the file
    result.seconds = (double) totalSamples / sampleRate;
    return result;
}
