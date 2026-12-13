# Hertzlocker

Hertzlocker is a C++20/Qt desktop tone composer. Build tracks from sine tones and rests, set their frequency in hertz and duration in beats, then mix, play, save, and export a piece.

Project repository: <https://github.com/cmbsolver/hertzlocker>

## Features

- Multiple concurrent tracks with editable tone/rest chunks, draggable and numerically editable volume and pan, renameable track/chunk labels, mute, and solo.
- Configurable tempo, time signature, and audio sample rate (48 kHz initially).
- Finite section repeats, per-chunk repeats to the original piece end, and playback-only whole-piece looping.
- Versioned JSON project files, selection-based playback/export, and 24-bit PCM WAV export.
- A separate WAV spectrum analyzer with a frequency/dBFS graph.
- Interactive waveform, per-channel configurable STFT spectrogram, stereo/dual-track X–Y phase inspection, PNG export, and PDF reports.
- CSV chunk import with track placement, labels, beat lengths, and frequencies.
- System, light, and dark appearances, with the selected preference remembered independently of project files.

## Build from source

Requirements: CMake 3.25+, a C++20 compiler, and **Qt 6.11.2** with Core, Widgets, and Multimedia. The project pins this Qt release in `CMakeLists.txt`. Qt Test is needed for tests.

On Ubuntu 22.04, install the compiler, CMake, and matching Qt 6.11.2 development packages using the Qt online installer or a compatible package source. Then configure and build:

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON
cmake --build build --parallel
ctest --test-dir build --output-on-failure
```

CMake generates the platform-native build files. To request a Makefile generator explicitly, configure with `-G "Unix Makefiles"`; use `cmake --build build` for a generator-independent build command. Run the program as `build/hertzlocker` on Linux, or use the generated app/executable on macOS and Windows.

The supported release baselines are Windows 11, macOS 14, and Ubuntu 22.04. Build on the target operating system. `scripts/release-windows.ps1`, `scripts/release-macos.sh`, and `scripts/release-linux.sh` are release packaging entry points; they require the matching Qt deployment tool (`windeployqt`, `macdeployqt`, or `linuxdeployqt`) and have not yet been validated on all three platforms.

## Basic use

1. Set tempo, time signature, and sample rate in the top controls.
2. Click the track-plus icon (**Add track**), or the waveform icon (**New chunk**) to choose its destination track; dragging **New chunk** onto a row preselects that track. Hover over the icons for their tooltips. Right-click a track and choose **Add chunk to this track…** to create one there directly. In the dialog choose a tone or rest and enter its duration in beats; tone frequencies display to 0.01 Hz.
3. Drag chunks to reorder them or move them between tracks; the target row and insertion point are highlighted while dragging. Right-click a chunk for editing, deletion, or repeat-to-piece-end; edit its optional label in the chunk dialog. Use the row sliders or numeric fields for volume and stereo pan (`-1` is left, `0` is center, `+1` is right), and right-click a track to rename or add a chunk; mute and solo remain in the row controls.
4. Click the timeline to position playback or drag to select a section. Use **Repeat region…** to set a finite start-inclusive/end-exclusive region and total play count.
   The transport row provides icon buttons with tooltips, plus marker navigation to the start or end and backward/forward steps of 30 seconds or 1 second. The marker stays centered and the timeline auto-scrolls during navigation and playback; scrolling clamps at the timeline edges. Navigation clamps to the piece; playback continues from the new marker, and a selected range applies when the marker is inside it.
5. Save as a `.hertzlocker.json` project. Export creates one mixed 24-bit PCM WAV file; a selected timeline range is exported when present. A progress dialog tracks rendering and allows cancellation without replacing an existing file.

Choose **File > Import CSV…** to append chunks from a UTF-8 comma-separated file. Each row has four columns: one-based track number, chunk label, duration in beats, and frequency in hertz; frequency `0` creates a rest. An optional first row may be `track,label,beats,frequency`. Quote fields containing commas, line breaks, or double quotes using standard CSV quoting. Existing tracks and project settings are preserved, and missing tracks are created as `Track N` up to track 1024. The complete file is validated before import, so invalid rows do not partially change the project.

Choose **View > Appearance** to follow the system appearance or switch immediately to Light or Dark. The choice is saved as an application preference and does not modify the current project.

Choose **View > Spectrum analyzer…** to open a separate window and inspect a WAV file without changing the current project. The compact open button and progress cancel button have descriptive tooltips. It reads uncompressed PCM (8/16/24/32-bit) and IEEE float (32/64-bit) WAV files, including extensible WAV headers. The graph uses a logarithmic frequency axis and dBFS level; it averages windowed FFT power across the whole file and across channels, so opposite-phase stereo does not cancel. The 8192-sample FFT with 50% overlap gives a bin spacing of sample-rate / 8192 Hz; short files are zero-padded. Large files are analyzed incrementally with progress and cancellation.

Choose **View > Audio inspection…** to inspect the selected project track or master mix, or use the compact open button to load PCM/float WAV audio independently of the project transport; the open and export buttons have tooltips and accessible names. The **Channel** selector shows any individual source channel or, for stereo/multichannel audio, **Both channels** to display the first two channels simultaneously in separately labeled waveform and spectrogram panes, with the left channel above the right and synchronized time navigation. Mono sources expose only their mono channel. The Waveform tab shows raw sample amplitude; scroll to zoom time, Shift+scroll to zoom amplitude, and middle-drag to pan (Shift+middle-drag pans vertically). Click to seek the project marker or drag a region to select it for playback. The Spectrogram tab computes its STFT off the UI thread; choose FFT size (`256`–`4096`), overlap (`50%`–`87.5%`), window, linear/log frequency scale, min/max Hz, dBFS range, and grayscale/Viridis/Magma palette. Its cursor follows project playback, and hovering reports time, sample, amplitude, frequency, and level. The X–Y phase tab plots selected channels or isolated tracks over a configurable persistence interval. Export the current view or full buffer as PNG, or create a PDF report with waveform, spectrogram, and phase overviews plus every FFT-size, overlap, window, frequency-scale, and palette combination for every source channel. Each STFT page groups all six scale/palette variants; the selected frequency and dBFS limits, plot range, and axes setting are held constant. PDF export shows progress, can be canceled, and preserves any existing destination on cancellation. Audio buffers are limited to 512 MiB and long spectrograms are sampled to at most 2048 time columns to keep rendering bounded.

Frequencies at or above half the selected sample rate are warned about but are allowed. Playback checks the audio device's supported format and asks for a different choice when the rate is unsupported. Mono output ignores pan; clipping is not automatically reduced.

## Licensing

The application is GPLv3; see `LICENSE`. Qt modules are open-source dependencies, but their exact versions and distribution terms must be checked and notices/source access included with releases. See `THIRD_PARTY_NOTICES.md`; this is project guidance, not legal advice.
