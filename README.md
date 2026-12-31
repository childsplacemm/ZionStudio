# Zion Studio — native DAW starter v0.2.0

This revision replaces the initial layout with a graphite arrangement workspace, colored regions, a dedicated bottom mixer, vertical faders, pan knobs, channel meters and a switchable MIDI keyboard. The GUI changes are written but require macOS compilation and validation.

An original C++17 desktop DAW prototype using JUCE 7.0.12 and the macOS Core Audio/Core MIDI stack. It is intended as a starting point for an Apple Silicon recording and worship-production workstation, not a clone or a drop-in Logic Pro replacement.

## Build on your Mac (M1–M4 and later ARM Macs)

1. Install Apple's development tools: open Terminal, run `xcode-select --install`, and complete the installer. If already installed, you can skip this. Xcode from the Mac App Store is also an option.
2. Install CMake (3.22 or later) using Homebrew: `brew install cmake`. If you do not have Homebrew, install CMake from https://cmake.org/download/ (ensure its command-line tools are on PATH). You need Git too (`git --version`).
3. Extract the ZIP. Open Terminal and navigate into the extracted `ZionStudio-v02` folder; e.g. `cd ~/Downloads/ZionStudio-v02`.
4. Run:

   ```bash
   ./build-mac.sh
   ```

   The first build downloads the pinned JUCE release from GitHub and compiles a native ARM64 release bundle, then runs the engine tests. Internet access and several GB of free space may be needed. It launches the app if compilation succeeds. If the executable bit was lost, run `bash build-mac.sh`.
5. The built app is under `build/ZionStudio_artefacts/Release/Zion Studio.app`. It can be copied to Applications for personal testing. The starter does not include Developer ID signing, notarization, or an installer.

Manual build alternative:

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DCMAKE_OSX_ARCHITECTURES=arm64
cmake --build build --config Release --parallel 4
ctest --test-dir build -C Release --output-on-failure
open "build/ZionStudio_artefacts/Release/Zion Studio.app"
```

Already have a JUCE 7.0.12 checkout? Run `./build-mac.sh -DZION_JUCE_PATH=/absolute/path/to/JUCE` to avoid fetching it. Do not substitute an untested JUCE version without reviewing any API changes.

## First session

- Allow microphone permission if prompted. For audio interface use, open **Devices** and select the input and output. Begin with your interface's standard 44.1 or 48 kHz rate and a 256- or 512-sample buffer. Reduce buffer size if the system is stable and responsive. Input is mono channel 1; direct monitoring through an interface is useful because software audio input monitoring is intentionally off.
- Select an empty track and use **Import audio / MIDI**. The file appears at time zero. The importer automatically switches the target track to audio or MIDI and keeps its mixer settings. Up to 8 tracks/one clip per track are supported.
- Click the ruler or empty timeline to seek; **Play/Pause**, **Stop**, and **|<** (rewind) control transport. **Shift-drag** a populated clip to move its start time. View adjusts horizontal scale.
- The redesigned track strips provide mute (M), solo (S), and a confirmed clear command. The lower Mixer panel provides vertical gain faders, pan knobs, and per-channel signal meters. Keys / MIDI switches to the live MIDI keyboard. The master gain and peak meters sit in the toolbar. A red meter denotes samples exceeding digital full scale before hard clipping.
- To record audio, select an empty audio track, seek to the required position, and press **Record**. Click Finish take or Stop. Audio is captured as mono, added to the session, and separately saved as a 24-bit WAV under Documents/Zion Studio Recordings. Maximum 5 minutes per take (or 24 million samples, whichever is lower).
- For MIDI, connect a USB or Core MIDI keyboard. Open Devices if it is not detected and enable its MIDI input. Select an empty MIDI track 5–8; use the on-screen keyboard or connected MIDI keyboard to audition the built-in polyphonic synth; press Record and play, then Finish take. Note positions and velocities appear as a note overview. Standard MIDI file import merges paired notes into the chosen track and converts the source tempo map to seconds. Save MIDI exports the selected MIDI track including its offset, using the current BPM for the exported tempo. No external MIDI output.
- BPM adjusts the optional 4/4 click during audio transport (and recording). It does not stretch existing audio/MIDI or quantize notes. Click is excluded from the WAV mixdown.
- **Save project** creates a self-contained .zion project containing the actual audio and MIDI data, track settings, tempo, and playhead. **Open project** replaces the current session after confirmation. Save often; there is no autosave or undo yet.
- **Mixdown WAV** creates a 48 kHz, 24-bit stereo file using your mixer settings; fixed-rate render includes MIDI instrument audio, excludes the live keyboard and click, and honors mute/solo. Reduce the master gain if the meters clip. Export duration is limited to 10 minutes.

## Status: implemented in source vs planned

| Feature | v0.2 |
| --- | --- |
| Native macOS GUI and audio/MIDI device selector | Implemented; Mac integration unverified |
| Eight independently mixed audio/MIDI tracks | Implemented; engine tested |
| Sample-rate conversion for playback (linear interpolation) | Implemented; engine tested |
| Audio recording with automatically committed take / WAV | Core capture tested; JUCE IO and writing unverified |
| USB MIDI keyboard input, on-screen piano, record/playback | MIDI core tested; hardware/UI unverified |
| Built-in polyphonic sine/harmonic instrument | Core tested |
| Audio file import (WAV, AIFF, FLAC, MP3, Ogg where available) | JUCE integration written; format-specific decoding unverified |
| Standard MIDI file import/export | Integration written; unverified |
| Transport, waveform/note overview, clip movement | Engine tested for transport; UI unverified |
| Track gain, pan, mute, solo, master gain and per-channel meters | Engine tested |
| BPM/metronome | Engine tested for click |
| Project save/open and stereo WAV mixdown | Integration written; unverified |
| Full piano roll, velocity editing, quantization and MIDI CC | Planned |
| AU/VST3 plugin hosting, sample instruments, drum sampler | Planned |
| EQ, compressor, delay, reverb, sends and bus routing | Planned |
| Multiple clips per track, cut/split/trim/fades, comping and undo | Planned |
| Flexible track counts, stereo/multichannel recording, sample-accurate MIDI queue | Planned |
| Automation, MIDI clock/sync, tempo maps, time signatures, time stretching | Planned |
| Disk streaming, latency compensation, audio thread lock-free architecture | Planned |

## Engineering notes and limitations

- Fixed eight tracks, four audio and four MIDI initially. Each may be converted by importing a file into an empty track. Only one clip per track. Audio input capture is mono; imported stereo is retained.
- Audio remains in RAM; maximum import/project clip size is 24 million frames per channel. Large projects use considerable memory, especially during save/mixdown. The prototype format stores little-endian ARM64-native float PCM; it is versioned but not hardened for untrusted files.
- Audio callback does not intentionally allocate or wait for the GUI. It uses a try-lock around shared state, producing silence on contention; imports, project operations, or GUI refreshes can cause dropouts. This is a prototype, not a production-grade realtime engine.
- Note recording uses the current block-level transport clock; latency compensation and sample-accurate MIDI scheduling are not implemented. MIDI channels/controllers/program changes are not retained. Synth is simple, with modest output level; live key release is abrupt. No sustain pedal yet.
- Source playback uses linear interpolation; use a higher-quality band-limited resampler in a professional version. Hard clipping prevents samples above full scale but is not a limiter.
- Apple Silicon ARM64 and Release build settings are targeted, but there is no measured M3 Pro-specific performance benchmark, SIMD tuning, or Mac hardware validation.
- JUCE is separately fetched and is not included in this ZIP. Review its license before distributing a product: https://juce.com/legal/juce-7-licence/. This is a personal-development starter, not an App Store deliverable.
- No music or audio assets bundled; import your own recordings/MIDI.

## Validation

The dependency-free C++ engine tests were compiled and run on Linux, with GCC C++17 Release optimization and AddressSanitizer/UndefinedBehaviorSanitizer (leak detection disabled because of the execution environment). All passed. The JUCE application was not compiled or launched here because this environment has no macOS/Xcode, JUCE checkout, or CMake. Build and hardware validation must happen on a Mac.

Run independent engine tests without JUCE on macOS or Linux:

```bash
c++ -std=c++17 -O2 -Wall -Wextra -pedantic Tests/SessionTests.cpp -o zion-core-tests
./zion-core-tests
```

Or use the CMake core-only option:

```bash
cmake -S . -B build-core -DZION_CORE_ONLY=ON
cmake --build build-core
ctest --test-dir build-core --output-on-failure
```

### Suggested Mac integration test

1. Launch and check it is Apple Silicon native in Activity Monitor; verify Devices enumerates Core Audio interfaces and MIDI controllers.
2. Import your own WAV on track 1 and an independently recorded WAV on track 2. Audition, seek, move each clip, pan, mute and solo.
3. Record a ten-second vocal/input take on empty track 3. Check the WAV in Documents and play it in sync.
4. Record a few notes on track 5 via connected MIDI keyboard, verify correct pitch/velocity/audition, export MIDI, import on empty track 6.
5. Save .zion, close/reopen, compare track settings and media.
6. Export mixdown and open it in Logic or QuickTime. Check length, stereo channels, no clipping, and no click in the export.
7. Repeat with sample rate changes and 128/256/512 buffer sizes. Document glitches before trusting a live recording.

## Source map

- `Source/Session.h`: portable mixing, transport, resampling, capture and synth.
- `Source/Main.cpp`: JUCE desktop application, GUI, Core Audio/Core MIDI adapters, import/export and project serialization.
- `Tests/SessionTests.cpp`: portable engine regression tests.
- `CMakeLists.txt`: pinned JUCE dependency, arm64 build settings and tests.
- `build-mac.sh`: build/test/launch helper.
