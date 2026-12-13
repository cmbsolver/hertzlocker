#pragma once

#include <QString>
#include <QVector>

#include <functional>

struct FloatAudioBuffer {
    int sampleRate = 0;
    int channels = 0;
    QVector<float> samples;

    qint64 frameCount() const;
};

struct SpectrumData {
    int sampleRate = 0;
    int channels = 0;
    qint64 frameCount = 0;
    int fftSize = 0;
    QVector<double> frequenciesHz;
    QVector<double> levelsDbFs;
    double peakFrequencyHz = 0.0;
    double peakLevelDbFs = -120.0;
};

enum class StftWindow {
    Hann,
    Hamming,
    BlackmanHarris
};

struct StftOptions {
    int fftSize = 1024;
    double overlapPercent = 75.0;
    StftWindow window = StftWindow::Hann;
    int channel = -1;
};

struct SpectrogramData {
    int sampleRate = 0;
    int channels = 0;
    qint64 frameCount = 0;
    int fftSize = 0;
    int hopSize = 0;
    int channel = -1;
    int columns = 0;
    int bins = 0;
    QVector<float> levelsDbFs;

    float levelAt(int column, int bin) const;
};

using SpectrumProgress = std::function<bool(qint64 completedFrames, qint64 totalFrames)>;

bool analyzeWavSpectrum(const QString &path, SpectrumData *spectrum, QString *error = nullptr,
                        const SpectrumProgress &progress = {});
bool loadWavPcm(const QString &path, FloatAudioBuffer *buffer, QString *error = nullptr,
                const SpectrumProgress &progress = {});
bool computeSpectrogram(const FloatAudioBuffer &buffer, const StftOptions &options,
                        SpectrogramData *spectrogram, QString *error = nullptr,
                        const SpectrumProgress &progress = {});