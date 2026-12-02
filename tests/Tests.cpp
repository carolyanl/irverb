// Headless checks for IRVerb's audio processing. Run: build/IRVerbTests_artefacts/<Config>/IRVerbTests
#include "PluginProcessor.h"
#include "OfflineRenderer.h"
#include <juce_events/juce_events.h>
#include <iostream>

namespace
{
    int failures = 0;

    void check (bool ok, const juce::String& what)
    {
        std::cout << (ok ? "  PASS  " : "  FAIL  ") << what << std::endl;
        if (! ok) ++failures;
    }

    constexpr double sr = 48000.0;
    constexpr int block = 256;

    void setParam (IRVerbAudioProcessor& p, const char* id, float value)
    {
        auto* param = p.apvts.getParameter (id);
        param->setValueNotifyingHost (param->convertTo0to1 (value));
    }

    juce::AudioBuffer<float> run (IRVerbAudioProcessor& p, const juce::AudioBuffer<float>& input)
    {
        juce::AudioBuffer<float> out;
        out.makeCopyOf (input);
        juce::MidiBuffer midi;

        for (int pos = 0; pos < out.getNumSamples(); pos += block)
        {
            const int n = juce::jmin (block, out.getNumSamples() - pos);
            juce::AudioBuffer<float> view (out.getArrayOfWritePointers(), out.getNumChannels(), pos, n);
            p.processBlock (view, midi);
        }
        return out;
    }

    /** Lets the background IR build finish and the engine crossfade complete. */
    void settle (IRVerbAudioProcessor& p, int channels = 2)
    {
        juce::Thread::sleep (400);
        juce::AudioBuffer<float> silence (channels, (int) sr);
        silence.clear();
        run (p, silence);
    }

    juce::AudioBuffer<float> noise (int channels, int samples, int seed = 1)
    {
        juce::Random r (seed);
        juce::AudioBuffer<float> b (channels, samples);
        for (int ch = 0; ch < channels; ++ch)
            for (int i = 0; i < samples; ++i)
                b.setSample (ch, i, r.nextFloat() * 2.0f - 1.0f);
        return b;
    }

    juce::AudioBuffer<float> impulse (int channels, int samples)
    {
        juce::AudioBuffer<float> b (channels, samples);
        b.clear();
        for (int ch = 0; ch < channels; ++ch)
            b.setSample (ch, 0, 1.0f);
        return b;
    }

    juce::AudioBuffer<float> deltaIR (int channels, int length, int at, float value = 0.5f)
    {
        juce::AudioBuffer<float> b (channels, length);
        b.clear();
        for (int ch = 0; ch < channels; ++ch)
            b.setSample (ch, at, value);
        return b;
    }

    float maxDiff (const juce::AudioBuffer<float>& a, const juce::AudioBuffer<float>& b)
    {
        float d = 0.0f;
        for (int ch = 0; ch < a.getNumChannels(); ++ch)
            for (int i = 0; i < a.getNumSamples(); ++i)
                d = juce::jmax (d, std::abs (a.getSample (ch, i) - b.getSample (ch, i)));
        return d;
    }

    int peakIndex (const juce::AudioBuffer<float>& b, int ch)
    {
        int idx = 0;
        for (int i = 1; i < b.getNumSamples(); ++i)
            if (std::abs (b.getSample (ch, i)) > std::abs (b.getSample (ch, idx)))
                idx = i;
        return idx;
    }

    bool writeWav (const juce::File& file, const juce::AudioBuffer<float>& audio, double rate, int bits = 24)
    {
        file.deleteFile();
        std::unique_ptr<juce::OutputStream> stream (file.createOutputStream());
        juce::WavAudioFormat wav;
        auto writer = wav.createWriterFor (stream, juce::AudioFormatWriterOptions{}.withSampleRate (rate)
                                                     .withNumChannels (audio.getNumChannels())
                                                     .withBitsPerSample (bits));
        return writer != nullptr && writer->writeFromAudioSampleBuffer (audio, 0, audio.getNumSamples());
    }

    juce::AudioBuffer<float> readWav (const juce::File& file, double* rate = nullptr)
    {
        juce::WavAudioFormat wav;
        std::unique_ptr<juce::AudioFormatReader> r (wav.createReaderFor (file.createInputStream().release(), true));
        if (r == nullptr) return {};
        juce::AudioBuffer<float> b ((int) r->numChannels, (int) r->lengthInSamples);
        r->read (&b, 0, b.getNumSamples(), 0, true, true);
        if (rate != nullptr) *rate = r->sampleRate;
        return b;
    }

    std::unique_ptr<IRVerbAudioProcessor> makeProcessor()
    {
        auto p = std::make_unique<IRVerbAudioProcessor>();
        p->setPlayConfigDetails (2, 2, sr, block);
        p->prepareToPlay (sr, block);
        return p;
    }
}

/** Command-line render, for checking against other tools:
    IRVerbTests render <ir.wav> <input.wav> <output.wav> [amountPercent] [outputDb] */
static int renderCommand (const juce::StringArray& args)
{
    IRVerbAudioProcessor p;
    p.setPlayConfigDetails (2, 2, sr, block);
    p.prepareToPlay (sr, block);

    const auto error = p.loadImpulseResponse (juce::File (args[1]));
    if (error.isNotEmpty()) { std::cerr << error << std::endl; return 1; }

    setParam (p, ParamIDs::amount, args.size() > 4 ? args[4].getFloatValue() : 100.0f);
    setParam (p, ParamIDs::output, args.size() > 5 ? args[5].getFloatValue() : 0.0f);

    juce::MemoryBlock state;
    p.getStateInformation (state);
    const auto result = renderFileOffline (state, juce::File (args[2]), juce::File (args[3]));
    std::cout << (result.error.isEmpty() ? "rendered, peak " + juce::String (result.peakGain) : result.error) << std::endl;
    return result.error.isEmpty() ? 0 : 1;
}

int main (int argc, char* argv[])
{
    juce::ScopedJuceInitialiser_GUI juceInit;

    juce::StringArray args;
    for (int i = 1; i < argc; ++i)
        args.add (argv[i]);
    if (args.size() >= 4 && args[0] == "render")
        return renderCommand (args);

    std::cout << "IRVerb tests" << std::endl;

    // 0. Defaults give full convolution at unity output.
    {
        IRVerbAudioProcessor d;
        check (std::abs (*d.apvts.getRawParameterValue (ParamIDs::amount) - 100.0f) < 0.01f
                 && std::abs (*d.apvts.getRawParameterValue (ParamIDs::output)) < 0.01f,
               "defaults: Amount 100 %, Output 0 dB");
    }

    // 1. No IR: the sound passes straight through, even at Amount 100 %.
    {
        auto p = makeProcessor();
        setParam (*p, ParamIDs::amount, 100.0f);
        const auto in = noise (2, 4096);
        check (maxDiff (run (*p, in), in) < 1.0e-6f, "no IR loaded -> output equals input");
    }

    // 2. Single-click IR, wet only: output equals input (normalisation keeps unit gain).
    auto p = makeProcessor();
    setParam (*p, ParamIDs::amount, 100.0f);
    setParam (*p, ParamIDs::preDelay, 0.0f);
    p->setImpulseResponse (deltaIR (2, 256, 0), sr, "delta");
    settle (*p);
    {
        const auto in = noise (2, 8192, 2);
        const float d = maxDiff (run (*p, in), in);
        check (d < 1.0e-3f, "click IR, Amount 100 % -> identity (max err " + juce::String (d, 6) + ")");
    }

    // 3. Pre-delay of 10 ms delays the wet signal by 480 samples.
    setParam (*p, ParamIDs::preDelay, 10.0f);
    settle (*p);
    {
        const auto out = run (*p, impulse (2, 2048));
        check (peakIndex (out, 0) == 480 && peakIndex (out, 1) == 480,
               "pre-delay 10 ms -> peak at sample 480 (got " + juce::String (peakIndex (out, 0)) + ")");
    }
    setParam (*p, ParamIDs::preDelay, 0.0f);

    // 4. Reverse: a click at 100 in a 256-sample IR moves to 155.
    p->setImpulseResponse (deltaIR (2, 256, 100), sr, "late click");
    settle (*p);
    check (peakIndex (run (*p, impulse (2, 1024)), 0) == 100, "IR click at 100 -> output peak at 100");
    setParam (*p, ParamIDs::reverse, 1.0f);
    settle (*p);
    {
        const int idx = peakIndex (run (*p, impulse (2, 1024)), 0);
        check (idx == 155, "reverse on -> output peak at 155 (got " + juce::String (idx) + ")");
    }

    // 5. Amount and Output.
    setParam (*p, ParamIDs::reverse, 0.0f);
    p->setImpulseResponse (deltaIR (2, 256, 50), sr, "click at 50");   // convolved = input delayed by 50
    settle (*p);
    {
        const auto in = impulse (2, 1024);

        setParam (*p, ParamIDs::amount, 0.0f);
        settle (*p);
        auto out = run (*p, in);
        check (std::abs (out.getSample (0, 0) - 1.0f) < 1.0e-4f && std::abs (out.getSample (0, 50)) < 1.0e-4f,
               "Amount 0 % -> original only, IR has no effect");

        setParam (*p, ParamIDs::amount, 50.0f);
        settle (*p);
        out = run (*p, in);
        const float half = std::sqrt (0.5f);   // equal-power crossfade
        check (std::abs (out.getSample (0, 0) - half) < 1.0e-3f && std::abs (out.getSample (0, 50) - half) < 1.0e-3f,
               "Amount 50 % -> equal-power blend of original and convolved");

        setParam (*p, ParamIDs::amount, 100.0f);
        settle (*p);
        out = run (*p, in);
        check (std::abs (out.getSample (0, 0)) < 1.0e-4f && std::abs (out.getSample (0, 50) - 1.0f) < 1.0e-3f,
               "Amount 100 % -> convolved only");

        setParam (*p, ParamIDs::output, 6.0f);
        settle (*p);
        out = run (*p, in);
        check (std::abs (out.getSample (0, 50) - juce::Decibels::decibelsToGain (6.0f)) < 2.0e-3f,
               "Output +6 dB -> 2x level");
        setParam (*p, ParamIDs::output, 0.0f);
    }

    // 6. Session save/restore keeps the IR audio and the settings.
    {
        auto a = makeProcessor();
        auto ir = noise (2, 24000, 7);
        for (int i = 0; i < ir.getNumSamples(); ++i)   // decaying noise, like a real room
            for (int ch = 0; ch < 2; ++ch)
                ir.setSample (ch, i, ir.getSample (ch, i) * std::exp (-6.0f * (float) i / 24000.0f));

        a->setImpulseResponse (ir, sr, "room.wav");
        setParam (*a, ParamIDs::amount, 40.0f);
        setParam (*a, ParamIDs::output, -4.0f);
        setParam (*a, ParamIDs::preDelay, 25.0f);
        setParam (*a, ParamIDs::reverse, 1.0f);

        juce::MemoryBlock state;
        a->getStateInformation (state);
        std::cout << "        state size: " << state.getSize() / 1024 << " KB for a 0.5 s stereo IR" << std::endl;

        auto b = makeProcessor();
        b->setStateInformation (state.getData(), (int) state.getSize());

        const auto info = b->getIRInfo();
        check (info.name == "room.wav" && info.numChannels == 2 && info.numSamples == 24000,
               "restored IR name / channels / length");
        check (*b->apvts.getRawParameterValue (ParamIDs::reverse) > 0.5f
                 && std::abs (*b->apvts.getRawParameterValue (ParamIDs::preDelay) - 25.0f) < 0.2f
                 && std::abs (*b->apvts.getRawParameterValue (ParamIDs::amount) - 40.0f) < 0.2f,
               "restored parameters");

        settle (*a);
        settle (*b);
        const auto in = noise (2, 16384, 4);
        const float d = maxDiff (run (*a, in), run (*b, in));
        check (d < 1.0e-4f, "restored plugin sounds identical (max diff " + juce::String (d, 6) + ")");

        juce::MemoryBlock garbage ("not a state", 11);
        b->setStateInformation (garbage.getData(), (int) garbage.getSize());
        check (b->getIRInfo().name == "room.wav", "garbage state is ignored");
    }

    // 7. Load a real WAV file from disk, including a different sample rate.
    {
        auto file = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("irverb_test_ir.wav");
        check (writeWav (file, deltaIR (1, 4410, 0, 0.8f), 44100.0), "wrote test WAV");

        auto q = makeProcessor();
        const auto error = q->loadImpulseResponse (file);
        check (error.isEmpty(), "load WAV from disk" + (error.isEmpty() ? juce::String() : ": " + error));
        const auto info = q->getIRInfo();
        check (info.numChannels == 1 && info.numSamples == 4410 && std::abs (info.sampleRate - 44100.0) < 1.0,
               "WAV info: mono, 4410 samples, 44.1 kHz");

        setParam (*q, ParamIDs::amount, 100.0f);
        settle (*q);
        const auto in = noise (2, 8192, 5);
        const auto out = run (*q, in);
        const float ratio = out.getRMSLevel (0, 0, 8192) / in.getRMSLevel (0, 0, 8192);
        check (ratio > 0.8f && ratio < 1.25f,
               "44.1 kHz IR in 48 kHz session keeps level (ratio " + juce::String (ratio, 3) + ")");

        check (q->loadImpulseResponse (juce::File ("/nonexistent/x.wav")).isNotEmpty(), "missing file -> error message");
        file.deleteFile();
    }

    // 8. Mono in -> stereo out with a stereo IR gives different left/right.
    {
        auto m = std::make_unique<IRVerbAudioProcessor>();
        juce::AudioProcessor::BusesLayout layout;
        layout.inputBuses.add (juce::AudioChannelSet::mono());
        layout.outputBuses.add (juce::AudioChannelSet::stereo());
        check (m->setBusesLayout (layout), "mono -> stereo layout supported");
        m->prepareToPlay (sr, block);

        juce::AudioBuffer<float> ir (2, 256);
        ir.clear();
        ir.setSample (0, 0, 1.0f);
        ir.setSample (1, 50, 1.0f);
        m->setImpulseResponse (ir, sr, "LR");
        setParam (*m, ParamIDs::amount, 100.0f);
        settle (*m);

        juce::AudioBuffer<float> in (2, 1024);
        in.clear();
        in.setSample (0, 0, 1.0f);   // only channel 0 carries the mono input
        in.setSample (1, 0, 0.0f);
        const auto out = run (*m, in);
        check (peakIndex (out, 0) == 0 && peakIndex (out, 1) == 50, "mono input reaches both stereo IR channels");
    }

    // 9. Standalone file player: a loaded mono file replaces the input on both channels.
    {
        const auto tmp = juce::File::getSpecialLocation (juce::File::tempDirectory);
        const auto srcFile = tmp.getChildFile ("irverb_test_source.wav");
        auto src = noise (1, 6000, 9);
        src.applyGain (0.5f);
        writeWav (srcFile, src, sr, 32);   // 32-bit so the comparison is exact-ish

        auto s = makeProcessor();
        check (s->loadSourceFile (srcFile).isEmpty() && s->hasSourceFile(), "player: load source file");
        check (std::abs (s->getSourceLength() - 6000.0 / sr) < 1.0e-6, "player: length is correct");

        s->setSourcePlaying (true);
        juce::AudioBuffer<float> liveInput = noise (2, 4096, 10);   // should be ignored while playing
        const auto out = run (*s, liveInput);

        float err = 0.0f;
        for (int ch = 0; ch < 2; ++ch)
            for (int i = 0; i < 4096; ++i)
                err = juce::jmax (err, std::abs (out.getSample (ch, i) - src.getSample (0, i)));
        check (err < 1.0e-5f, "player: output is the file on both channels, live input ignored (err "
                                + juce::String (err, 7) + ")");

        run (*s, juce::AudioBuffer<float> (2, 4096));   // play past the end
        check (! s->isSourcePlaying(), "player: stops at the end when not looping");

        s->setSourceLooping (true);
        s->setSourcePlaying (true);
        run (*s, juce::AudioBuffer<float> (2, 12000));
        check (s->isSourcePlaying(), "player: keeps going when looping");
        srcFile.deleteFile();
    }

    // 10. Offline export: renders the file through the current settings, with the reverb tail.
    {
        const auto tmp = juce::File::getSpecialLocation (juce::File::tempDirectory);
        const auto inFile  = tmp.getChildFile ("irverb_test_render_in.wav");
        const auto outFile = tmp.getChildFile ("irverb_test_render_out.wav");
        auto in = noise (2, 20000, 11);
        in.applyGain (0.25f);
        writeWav (inFile, in, 44100.0, 32);

        auto e = makeProcessor();
        e->setImpulseResponse (deltaIR (2, 2000, 0), 44100.0, "click");
        setParam (*e, ParamIDs::amount, 100.0f);
        setParam (*e, ParamIDs::preDelay, 0.0f);
        juce::MemoryBlock state;
        e->getStateInformation (state);

        float lastProgress = 0.0f;
        const auto result = renderFileOffline (state, inFile, outFile, [&] (float p) { lastProgress = p; return true; });
        check (result.error.isEmpty(), "export: no error " + result.error);
        check (lastProgress > 0.999f, "export: progress reaches 100%");

        double rate = 0.0;
        const auto out = readWav (outFile, &rate);
        check (out.getNumChannels() == 2 && rate == 44100.0 && out.getNumSamples() > 20000 + 2000,
               "export: stereo, file's sample rate, includes tail (" + juce::String (out.getNumSamples()) + " samples)");

        float err = 0.0f;
        for (int ch = 0; ch < 2; ++ch)
            for (int i = 0; i < 20000; ++i)
                err = juce::jmax (err, std::abs (out.getSample (ch, i) - in.getSample (ch, i)));
        check (err < 1.0e-4f, "export: click IR reproduces the input exactly (err " + juce::String (err, 7) + ")");
        check (std::abs (result.peakGain - in.getMagnitude (0, 20000)) < 0.01f || result.peakGain > 0.2f,
               "export: peak level reported");

        const auto cancelled = renderFileOffline (state, inFile, outFile, [] (float) { return false; });
        check (cancelled.error == "Cancelled." && ! outFile.existsAsFile(), "export: cancel deletes the partial file");

        inFile.deleteFile();
        outFile.deleteFile();
    }

    std::cout << (failures == 0 ? "ALL TESTS PASSED" : juce::String (failures) + " TEST(S) FAILED") << std::endl;
    return failures == 0 ? 0 : 1;
}
