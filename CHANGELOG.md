# Changelog

## 0.1.0 — Initial implementation

- Added a Qt desktop editor for sine-wave and rest chunks across multiple tracks.
- Added versioned JSON projects, playback/repeat mapping, and 24-bit PCM WAV export.
- Added project/audio tests and source-build/release packaging entry points.
- Added persistent System, Light, and Dark application appearances.
- Added cancellable WAV export progress and removed MP3 export support.
- Added interactive waveform, configurable STFT spectrogram, and stereo/dual-track X–Y phase inspection with synchronized transport and PNG export.
- Added cancellable float-PCM WAV decoding and bounded background spectrogram rendering for long audio buffers.
- Added per-channel waveform and spectrogram inspection plus atomic PDF reports with selected analysis settings and all inspection views.
- Added compact, palette-aware action icons with descriptive tooltips and accessible names across track creation, audio inspection, analyzer, and custom dialogs.
- Added simultaneous left/right waveform and spectrogram panes, plus cancellable PDF reports containing every discrete analysis-choice combination for each source channel.
- Stacked the left channel above the right in simultaneous waveform and spectrogram views.