# IRVerb

A convolution reverb that uses your own impulse responses (IRs).

- **Load IR…** or drag a `.wav` / `.aif` / `.flac` file onto the window (mono or stereo, up to 30 s).
- **Amount** (0–100 %): how much the IR affects the sound. 0 % is the original, 100 % (the default) is fully convolved. In between it crossfades at steady loudness.
- **Pre-delay** (0–200 ms): a gap before the reverb starts.
- **Output** (-24 to +12 dB): overall level, since a convolved sound can come out louder or quieter than the original.
- **Reverse**: plays the IR backwards.

The IR audio is saved inside the DAW session, so sessions keep working on another
computer (Mac or Windows) without the original file. IRs are normalised to equal
energy so different IRs come out at similar loudness. Zero latency.

Supported track layouts: mono → mono, mono → stereo, stereo → stereo.

## Standalone app: processing recorded files

The standalone app (`build/IRVerb_artefacts/Release/Standalone/IRVerb.app`) has an extra
**Audio file** panel (not shown inside a DAW):

- **Load Audio…** or drop a WAV / AIFF / FLAC / MP3 onto the panel (up to 20 minutes).
- **Play / Stop / Loop**: while the file plays, it replaces the live input.
- **Export…**: renders the file through the current IR and settings to a 24-bit stereo
  WAV at the file's own sample rate, including the full reverb tail. The render runs
  offline, so the result has no dropouts. The status line shows the peak level and
  warns if the result clips.

## Building on Mac

```bash
./build_mac.sh
```

Builds VST3, AU and Standalone as universal binaries (Apple Silicon and Intel). It runs
the tests and installs the plugins into `~/Library/Audio/Plug-Ins`. It uses the local
JUCE copy from the Procedural Sound Designer project by default, or you can pass
another JUCE path as the first argument.

## Building on Windows

Push the repository to GitHub. The workflow in `.github/workflows/build.yml` builds the
Windows VST3 and the Mac plugins and runs the tests. Download the results from the
run's **Artifacts** section. To install on Windows, copy `IRVerb.vst3` to
`C:\Program Files\Common Files\VST3`.

## Pro Tools (AAX)

1. Create a free Avid developer account and download the AAX SDK.
2. Configure with `-DAAX_SDK_PATH=/path/to/aax-sdk`. AAX is then added to the formats.
3. Unsigned builds load only in Pro Tools Developer. To use the plugin in regular
   Pro Tools, sign it with PACE's wraptool (apply through Avid).

## License

IRVerb is released under the [GNU Affero General Public License v3.0](LICENSE).
It is built with [JUCE](https://juce.com), which is used here under its AGPLv3 option.
