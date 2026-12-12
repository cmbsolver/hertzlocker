# Hertzlocker

Hertzlocker is a C++20/Qt desktop tone composer. Build tracks from sine tones and rests, set their frequency in hertz and duration in beats, then mix, play, save, and export a piece.

Project repository: <https://github.com/cmbsolver/hertzlocker>

## Features

- Multiple concurrent tracks with editable tone/rest chunks, volume, pan, mute, and solo.
- Configurable tempo, time signature, and audio sample rate (48 kHz initially).
- Finite section repeats, per-chunk repeats to the original piece end, and playback-only whole-piece looping.
- Versioned JSON project files, selection-based playback/export, and 24-bit PCM WAV export.
- Selectable-bitrate MP3 export through the in-process LGPL LAME library when its development files are present at build time.
- System, light, and dark appearances, with the selected preference remembered independently of project files.

## Build from source

Requirements: CMake 3.25+, a C++20 compiler, and **Qt 6.11.2** with Core, Widgets, and Multimedia. The project pins this Qt release in `CMakeLists.txt`. Qt Test is needed for tests. Install the LGPL-licensed LAME development package to enable MP3 encoding; otherwise the application reports MP3 export as unavailable. Do not use a command-line MP3 encoder: encoding is intentionally performed in-process.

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
2. Click **Add track**, or drag **New chunk** onto a track. In the dialog choose a tone or rest and enter its duration in beats; tone frequencies display to 0.01 Hz.
3. Drag chunks to reorder or move them between tracks. Right-click a chunk for editing, deletion, or repeat-to-piece-end. Use the row controls for volume, stereo pan, mute, and solo.
4. Click the timeline to position playback or drag to select a section. Use **Repeat region…** to set a finite start-inclusive/end-exclusive region and total play count.
5. Save as a `.hertzlocker.json` project. Export creates one mixed WAV or MP3 file; a selected timeline range is exported when present.

Choose **View > Appearance** to follow the system appearance or switch immediately to Light or Dark. The choice is saved as an application preference and does not modify the current project.

Frequencies at or above half the selected sample rate are warned about but are allowed. Playback checks the audio device's supported format and asks for a different choice when the rate is unsupported. Mono output ignores pan; clipping is not automatically reduced.

## Licensing

The application is GPLv3; see `LICENSE`. Qt modules and optional LAME are open-source dependencies, but their exact versions and distribution terms must be checked and notices/source access included with releases. See `THIRD_PARTY_NOTICES.md`; this is project guidance, not legal advice.
