#include "spectrum.h"

#include <QByteArrayView>
#include <QFile>

#include <algorithm>
#include <bit>
#include <cmath>
#include <complex>
#include <limits>
#include <numbers>

namespace {

constexpr int FftSize = 8192;
constexpr int FftHop = FftSize / 2;
constexpr qint64 ProgressFrameInterval = 4096;
constexpr int MaximumWaveChunks = 65536;
constexpr qsizetype MaximumDataChunks = 4096;
constexpr double MinimumDbFs = -120.0;

struct DataChunk {
    qint64 offset = 0;
    quint32 size = 0;
};

struct WaveFormat {
    quint16 encoding = 0;
    quint16 channels = 0;
    quint32 sampleRate = 0;
    quint16 blockAlign = 0;
    quint16 bitsPerSample = 0;
    quint16 validBitsPerSample = 0;
};

void setError(QString *error, const QString &message)
{
    if (error) {
        *error = message;
    }
}

quint16 readU16(const char *data)
{
    const auto *bytes = reinterpret_cast<const unsigned char *>(data);
    return static_cast<quint16>(bytes[0] | (static_cast<quint16>(bytes[1]) << 8));
}

quint32 readU32(const char *data)
{
    const auto *bytes = reinterpret_cast<const unsigned char *>(data);
    return static_cast<quint32>(bytes[0])
        | (static_cast<quint32>(bytes[1]) << 8)
        | (static_cast<quint32>(bytes[2]) << 16)
        | (static_cast<quint32>(bytes[3]) << 24);
}

bool readExact(QFile &file, char *destination, qint64 size)
{
    qint64 totalRead = 0;
    while (totalRead < size) {
        const qint64 count = file.read(destination + totalRead, size - totalRead);
        if (count <= 0) {
            return false;
        }
        totalRead += count;
    }
    return true;
}

bool isPcmGuid(const QByteArray &guid)
{
    static const QByteArray tail = QByteArray::fromHex("00001000800000aa00389b71");
    return guid.size() == 16 && readU32(guid.constData()) == 1
        && guid.mid(4) == tail;
}

bool isFloatGuid(const QByteArray &guid)
{
    static const QByteArray tail = QByteArray::fromHex("00001000800000aa00389b71");
    return guid.size() == 16 && readU32(guid.constData()) == 3
        && guid.mid(4) == tail;
}

bool readWaveFormat(QFile &file, qint64 offset, quint32 size, WaveFormat *format, QString *error)
{
    if (size < 16 || size > 65536 || !file.seek(offset)) {
        setError(error, QStringLiteral("The WAV format chunk is invalid."));
        return false;
    }
    QByteArray bytes(static_cast<qsizetype>(size), Qt::Uninitialized);
    if (!readExact(file, bytes.data(), bytes.size())) {
        setError(error, QStringLiteral("The WAV format chunk is truncated."));
        return false;
    }

    WaveFormat parsed;
    parsed.encoding = readU16(bytes.constData());
    parsed.channels = readU16(bytes.constData() + 2);
    parsed.sampleRate = readU32(bytes.constData() + 4);
    parsed.blockAlign = readU16(bytes.constData() + 12);
    parsed.bitsPerSample = readU16(bytes.constData() + 14);
    parsed.validBitsPerSample = parsed.bitsPerSample;
    if (parsed.encoding == 0xfffe) {
        if (size < 40 || readU16(bytes.constData() + 16) < 22
            || readU16(bytes.constData() + 16) > size - 18) {
            setError(error, QStringLiteral("The extensible WAV format chunk is incomplete."));
            return false;
        }
        parsed.validBitsPerSample = readU16(bytes.constData() + 18);
        const QByteArray guid = bytes.mid(24, 16);
        if (isPcmGuid(guid)) {
            parsed.encoding = 1;
        } else if (isFloatGuid(guid)) {
            parsed.encoding = 3;
        } else {
            setError(error, QStringLiteral("This WAV encoding is not supported."));
            return false;
        }
    }

    const bool pcmBitsSupported = parsed.bitsPerSample == 8 || parsed.bitsPerSample == 16
        || parsed.bitsPerSample == 24 || parsed.bitsPerSample == 32;
    const bool floatBitsSupported = parsed.bitsPerSample == 32 || parsed.bitsPerSample == 64;
    if (parsed.channels == 0 || parsed.channels > 32 || parsed.sampleRate < 1000
        || parsed.sampleRate > 768000 || parsed.blockAlign == 0
        || (parsed.encoding != 1 && parsed.encoding != 3)
        || (parsed.encoding == 1 && (!pcmBitsSupported || parsed.validBitsPerSample == 0
            || parsed.validBitsPerSample > parsed.bitsPerSample))
        || (parsed.encoding == 3 && (!floatBitsSupported || parsed.validBitsPerSample != parsed.bitsPerSample))) {
        setError(error, QStringLiteral("This WAV format is not supported."));
        return false;
    }
    const quint32 expectedBlockAlign = static_cast<quint32>(parsed.channels)
        * static_cast<quint32>(parsed.bitsPerSample / 8);
    if (expectedBlockAlign != parsed.blockAlign) {
        setError(error, QStringLiteral("The WAV channel and sample layout is inconsistent."));
        return false;
    }
    *format = parsed;
    return true;
}

double decodeSample(const char *data, const WaveFormat &format)
{
    if (format.encoding == 3) {
        if (format.bitsPerSample == 32) {
            const float value = std::bit_cast<float>(readU32(data));
            return std::isfinite(value) ? std::clamp(static_cast<double>(value), -1.0, 1.0) : 0.0;
        }
        quint64 bits = 0;
        for (int index = 0; index < 8; ++index) {
            bits |= static_cast<quint64>(static_cast<unsigned char>(data[index])) << (index * 8);
        }
        const double value = std::bit_cast<double>(bits);
        return std::isfinite(value) ? std::clamp(value, -1.0, 1.0) : 0.0;
    }

    quint64 raw = 0;
    const int bytesPerSample = format.bitsPerSample / 8;
    for (int index = 0; index < bytesPerSample; ++index) {
        raw |= static_cast<quint64>(static_cast<unsigned char>(data[index])) << (index * 8);
    }
    qint64 value = 0;
    if (format.bitsPerSample == 8) {
        value = static_cast<qint64>(raw) - 128;
        value >>= format.bitsPerSample - format.validBitsPerSample;
    } else {
        const quint64 signBit = quint64{1} << (format.bitsPerSample - 1);
        value = (raw & signBit)
            ? static_cast<qint64>(raw) - static_cast<qint64>(quint64{1} << format.bitsPerSample)
            : static_cast<qint64>(raw);
        value >>= format.bitsPerSample - format.validBitsPerSample;
    }
    const double scale = std::ldexp(1.0, format.validBitsPerSample - 1);
    return std::clamp(static_cast<double>(value) / scale, -1.0, 1.0);
}

void fft(QVector<std::complex<double>> &values)
{
    const int size = values.size();
    for (int index = 1, reversed = 0; index < size; ++index) {
        int bit = size >> 1;
        for (; reversed & bit; bit >>= 1) {
            reversed ^= bit;
        }
        reversed ^= bit;
        if (index < reversed) {
            std::swap(values[index], values[reversed]);
        }
    }

    for (int length = 2; length <= size; length <<= 1) {
        const double angle = -2.0 * std::numbers::pi / length;
        const std::complex<double> step(std::cos(angle), std::sin(angle));
        for (int start = 0; start < size; start += length) {
            std::complex<double> factor(1.0, 0.0);
            for (int offset = 0; offset < length / 2; ++offset) {
                const std::complex<double> even = values[start + offset];
                const std::complex<double> odd = values[start + offset + length / 2] * factor;
                values[start + offset] = even + odd;
                values[start + offset + length / 2] = even - odd;
                factor *= step;
            }
        }
    }
}

bool parseWave(QFile &file, WaveFormat *format, QVector<DataChunk> *dataChunks, qint64 *frameCount,
               QString *error)
{
    if (file.size() < 12 || !file.seek(0)) {
        setError(error, QStringLiteral("The selected file is not a valid WAV file."));
        return false;
    }
    char header[12];
    if (!readExact(file, header, sizeof(header)) || QByteArrayView(header, 4) != QByteArrayView("RIFF", 4)
        || QByteArrayView(header + 8, 4) != QByteArrayView("WAVE", 4)) {
        setError(error, QStringLiteral("The selected file is not a RIFF/WAVE file."));
        return false;
    }
    const quint32 riffSize = readU32(header + 4);
    const qint64 riffEnd = 8 + static_cast<qint64>(riffSize);
    if (riffSize < 4 || riffEnd > file.size()) {
        setError(error, QStringLiteral("The WAV RIFF size does not match the file."));
        return false;
    }

    bool foundFormat = false;
    int chunksParsed = 0;
    qint64 position = 12;
    while (position < riffEnd) {
        if (++chunksParsed > MaximumWaveChunks) {
            setError(error, QStringLiteral("The WAV contains too many chunks to analyze safely."));
            return false;
        }
        if (riffEnd - position < 8 || !file.seek(position)) {
            setError(error, QStringLiteral("The WAV contains an incomplete chunk header."));
            return false;
        }
        char chunkHeader[8];
        if (!readExact(file, chunkHeader, sizeof(chunkHeader))) {
            setError(error, QStringLiteral("The WAV contains an incomplete chunk header."));
            return false;
        }
        const quint32 chunkSize = readU32(chunkHeader + 4);
        const qint64 chunkOffset = position + 8;
        const qint64 chunkEnd = chunkOffset + static_cast<qint64>(chunkSize);
        const qint64 paddedEnd = chunkEnd + (chunkSize & 1U);
        if (chunkEnd < chunkOffset || paddedEnd > riffEnd) {
            setError(error, QStringLiteral("A WAV chunk extends beyond the declared file size."));
            return false;
        }
        const QByteArrayView chunkId(chunkHeader, 4);
        if (chunkId == QByteArrayView("fmt ", 4)) {
            if (foundFormat || !readWaveFormat(file, chunkOffset, chunkSize, format, error)) {
                if (foundFormat) {
                    setError(error, QStringLiteral("The WAV contains more than one format chunk."));
                }
                return false;
            }
            foundFormat = true;
        } else if (chunkId == QByteArrayView("data", 4)) {
            if (dataChunks->size() >= MaximumDataChunks) {
                setError(error, QStringLiteral("The WAV contains too many audio data chunks."));
                return false;
            }
            dataChunks->append({chunkOffset, chunkSize});
        }
        position = paddedEnd;
    }
    if (!foundFormat || dataChunks->isEmpty()) {
        setError(error, QStringLiteral("The WAV must contain format and audio data chunks."));
        return false;
    }
    for (const DataChunk &chunk : *dataChunks) {
        if (chunk.size % format->blockAlign != 0) {
            setError(error, QStringLiteral("A WAV data chunk ends in a partial audio frame."));
            return false;
        }
        const qint64 frames = chunk.size / format->blockAlign;
        if (*frameCount > std::numeric_limits<qint64>::max() - frames) {
            setError(error, QStringLiteral("The WAV audio is too large to analyze."));
            return false;
        }
        *frameCount += frames;
    }
    if (*frameCount == 0) {
        setError(error, QStringLiteral("The WAV contains no audio frames."));
        return false;
    }
    return true;
}

} // namespace

bool analyzeWavSpectrum(const QString &path, SpectrumData *spectrum, QString *error,
                        const SpectrumProgress &progress)
{
    if (!spectrum) {
        setError(error, QStringLiteral("No spectrum output was provided."));
        return false;
    }
    if (error) {
        error->clear();
    }
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        setError(error, file.errorString());
        return false;
    }

    WaveFormat format;
    QVector<DataChunk> dataChunks;
    qint64 totalFrames = 0;
    if (!parseWave(file, &format, &dataChunks, &totalFrames, error)) {
        return false;
    }

    if (progress && !progress(0, totalFrames)) {
        return false;
    }
    const int binCount = FftSize / 2 + 1;
    QVector<double> accumulatedPower(binCount, 0.0);
    QVector<double> window(FftSize);
    double windowSum = 0.0;
    for (int index = 0; index < FftSize; ++index) {
        window[index] = 0.5 - 0.5 * std::cos(2.0 * std::numbers::pi * index / (FftSize - 1));
        windowSum += window[index];
    }
    QVector<double> ring(static_cast<qsizetype>(FftSize) * format.channels, 0.0);
    QVector<std::complex<double>> transformed(FftSize);
    qint64 framesRead = 0;
    qint64 framesSinceProgress = 0;
    qint64 windowCount = 0;

    QVector<double> activeWindow(FftSize);
    const auto accumulateWindow = [&](qint64 startFrame, qint64 availableFrames) {
        const qint64 activeFrames = std::clamp(availableFrames - startFrame, qint64{0}, qint64{FftSize});
        double activeWindowSum = 0.0;
        if (activeFrames == FftSize) {
            activeWindow = window;
            activeWindowSum = windowSum;
        } else {
            for (int index = 0; index < FftSize; ++index) {
                double weight = 0.0;
                if (index < activeFrames) {
                    weight = activeFrames <= 2 ? 1.0
                        : 0.5 - 0.5 * std::cos(2.0 * std::numbers::pi * index / (activeFrames - 1));
                }
                activeWindow[index] = weight;
                activeWindowSum += weight;
            }
        }
        for (int channel = 0; channel < format.channels; ++channel) {
            for (int index = 0; index < FftSize; ++index) {
                const qint64 absoluteFrame = startFrame + index;
                const double sample = absoluteFrame < availableFrames
                    ? ring[(absoluteFrame % FftSize) * format.channels + channel] : 0.0;
                transformed[index] = std::complex<double>(sample * activeWindow[index], 0.0);
            }
            fft(transformed);
            for (int bin = 0; bin < binCount; ++bin) {
                const double oneSidedScale = (bin == 0 || bin == FftSize / 2) ? 1.0 : 2.0;
                const double amplitude = activeWindowSum > 0.0
                    ? std::abs(transformed[bin]) * oneSidedScale / activeWindowSum : 0.0;
                accumulatedPower[bin] += amplitude * amplitude;
            }
        }
        ++windowCount;
    };

    QByteArray input;
    const int bytesPerSample = format.bitsPerSample / 8;
    const qint64 framesPerRead = std::max<qint64>(1, (1024 * 1024) / format.blockAlign);
    for (const DataChunk &chunk : dataChunks) {
        if (!file.seek(chunk.offset)) {
            setError(error, QStringLiteral("Unable to read audio data from the WAV file."));
            return false;
        }
        qint64 chunkFramesRead = 0;
        const qint64 chunkFrames = chunk.size / format.blockAlign;
        while (chunkFramesRead < chunkFrames) {
            const qint64 count = std::min(framesPerRead, chunkFrames - chunkFramesRead);
            const qint64 byteCount = count * format.blockAlign;
            input.resize(static_cast<qsizetype>(byteCount));
            if (!readExact(file, input.data(), byteCount)) {
                setError(error, QStringLiteral("The WAV audio data is truncated."));
                return false;
            }
            for (qint64 frame = 0; frame < count; ++frame) {
                const char *frameData = input.constData() + frame * format.blockAlign;
                for (int channel = 0; channel < format.channels; ++channel) {
                    const double sample = decodeSample(frameData + channel * bytesPerSample, format);
                    ring[(framesRead % FftSize) * format.channels + channel] = sample;
                }
                ++framesRead;
                ++chunkFramesRead;
                ++framesSinceProgress;
                if (framesRead >= FftSize && (framesRead - FftSize) % FftHop == 0) {
                    accumulateWindow(framesRead - FftSize, framesRead);
                }
                if (framesSinceProgress >= ProgressFrameInterval) {
                    framesSinceProgress = 0;
                    if (progress && !progress(framesRead, totalFrames)) {
                        return false;
                    }
                }
            }
        }
    }

    if (framesRead < FftSize) {
        accumulateWindow(0, framesRead);
    } else {
        const qint64 lastFullStart = ((framesRead - FftSize) / FftHop) * FftHop;
        const qint64 nextStart = lastFullStart + FftHop;
        if (lastFullStart + FftSize < framesRead) {
            accumulateWindow(nextStart, framesRead);
        }
    }
    if (progress && !progress(totalFrames, totalFrames)) {
        return false;
    }

    SpectrumData result;
    result.sampleRate = static_cast<int>(format.sampleRate);
    result.channels = format.channels;
    result.frameCount = totalFrames;
    result.fftSize = FftSize;
    result.frequenciesHz.resize(binCount);
    result.levelsDbFs.resize(binCount);
    double peakPower = 0.0;
    int peakBin = 0;
    const double divisor = static_cast<double>(windowCount) * format.channels;
    for (int bin = 0; bin < binCount; ++bin) {
        const double power = accumulatedPower[bin] / divisor;
        result.frequenciesHz[bin] = static_cast<double>(bin) * format.sampleRate / FftSize;
        result.levelsDbFs[bin] = power > 0.0 ? std::max(MinimumDbFs, 10.0 * std::log10(power)) : MinimumDbFs;
        if (bin > 0 && power > peakPower) {
            peakPower = power;
            peakBin = bin;
        }
    }
    result.peakFrequencyHz = result.frequenciesHz[peakBin];
    result.peakLevelDbFs = result.levelsDbFs[peakBin];
    *spectrum = std::move(result);
    return true;
}