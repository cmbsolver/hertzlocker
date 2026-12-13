#pragma once

#include <QString>
#include <QVector>

#include <functional>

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

using SpectrumProgress = std::function<bool(qint64 completedFrames, qint64 totalFrames)>;

bool analyzeWavSpectrum(const QString &path, SpectrumData *spectrum, QString *error = nullptr,
                        const SpectrumProgress &progress = {});