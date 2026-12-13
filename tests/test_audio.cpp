#include "audio.h"
#include "spectrum.h"

#include <QFile>
#include <QTemporaryDir>
#include <QtTest>

#include <algorithm>
#include <bit>
#include <cmath>
#include <numbers>

class AudioTests : public QObject {
    Q_OBJECT

private slots:
    void sectionRepeatMapsSelectedOverlapOnly();
    void restsAndMuteProduceSilence();
    void tracksMixAndShorterTracksEndInSilence();
    void sectionRepeatRepeatsTheAudioRegion();
    void chunkRepeatOverridesLaterChunksUntilPieceEnd();
    void monoMixIgnoresPanAndMuteOverridesSolo();
    void wavExportWrites24BitPcm();
    void wavExportReportsProgressAndHonorsCancellation();
    void wavExportHandlesEmptyOutputAndWriteFailure();
    void spectrumFindsToneAndPreservesStereoPhase();
    void spectrumSupportsPcmFloatAndExtensibleWav();
    void spectrumHandlesSilenceShortFilesAndOddChunks();
    void spectrumRejectsInvalidFilesAndHonorsCancellation();
    void floatWavLoadsInterleavedSamplesAndHonorsCancellation();
    void stftMeasuresToneAcrossWindowsAndOverlap();
    void stftSelectsStereoChannelsAndRejectsInvalidChannel();
    void stftHandlesSilenceShortInputAndBoundsDisplayColumns();
    void renderAudioReportsProgressAndHonorsCancellation();
};

namespace {

void appendU16(QByteArray &bytes, quint16 value)
{
    bytes.append(static_cast<char>(value & 0xff));
    bytes.append(static_cast<char>((value >> 8) & 0xff));
}

void appendU32(QByteArray &bytes, quint32 value)
{
    for (int index = 0; index < 4; ++index) {
        bytes.append(static_cast<char>((value >> (index * 8)) & 0xff));
    }
}

void appendChunk(QByteArray &body, const QByteArray &id, const QByteArray &data)
{
    body.append(id);
    appendU32(body, static_cast<quint32>(data.size()));
    body.append(data);
    if (data.size() & 1) {
        body.append('\0');
    }
}

QByteArray makeWave(const QVector<double> &interleavedSamples, int sampleRate, int channels,
                    int bits, int encoding = 1, bool extensible = false, bool oddChunk = false)
{
    QByteArray body("WAVE", 4);
    if (oddChunk) {
        appendChunk(body, QByteArrayLiteral("JUNK"), QByteArrayLiteral("x"));
    }
    QByteArray format;
    appendU16(format, extensible ? 0xfffe : static_cast<quint16>(encoding));
    appendU16(format, static_cast<quint16>(channels));
    appendU32(format, static_cast<quint32>(sampleRate));
    const int bytesPerSample = bits / 8;
    appendU32(format, static_cast<quint32>(sampleRate * channels * bytesPerSample));
    appendU16(format, static_cast<quint16>(channels * bytesPerSample));
    appendU16(format, static_cast<quint16>(bits));
    if (extensible) {
        appendU16(format, 22);
        appendU16(format, static_cast<quint16>(bits));
        appendU32(format, 0);
        format.append(encoding == 3 ? QByteArray::fromHex("0300000000001000800000aa00389b71")
                                    : QByteArray::fromHex("0100000000001000800000aa00389b71"));
    }
    appendChunk(body, QByteArrayLiteral("fmt "), format);

    QByteArray samples;
    for (const double sample : interleavedSamples) {
        const double clamped = std::clamp(sample, -1.0, 1.0);
        if (encoding == 3) {
            if (bits == 32) {
                appendU32(samples, std::bit_cast<quint32>(static_cast<float>(clamped)));
            } else {
                const quint64 value = std::bit_cast<quint64>(clamped);
                for (int index = 0; index < 8; ++index) {
                    samples.append(static_cast<char>((value >> (index * 8)) & 0xff));
                }
            }
        } else if (bits == 8) {
            samples.append(static_cast<char>(std::clamp(std::lround(clamped * 127.0) + 128L, 0L, 255L)));
        } else {
            const qint64 scale = (qint64{1} << (bits - 1)) - 1;
            const qint64 value = std::clamp(std::llround(clamped * scale), -scale - 1, scale);
            const quint64 raw = static_cast<quint64>(value);
            for (int index = 0; index < bytesPerSample; ++index) {
                samples.append(static_cast<char>((raw >> (index * 8)) & 0xff));
            }
        }
    }
    appendChunk(body, QByteArrayLiteral("data"), samples);
    QByteArray wave("RIFF", 4);
    appendU32(wave, static_cast<quint32>(body.size()));
    wave.append(body);
    return wave;
}

QVector<double> makeTone(int frames, int sampleRate, int channels, double frequency, double amplitude,
                         bool invertRight = false)
{
    QVector<double> samples;
    samples.reserve(frames * channels);
    for (int frame = 0; frame < frames; ++frame) {
        const double value = amplitude * std::sin(2.0 * std::numbers::pi * frequency * frame / sampleRate);
        for (int channel = 0; channel < channels; ++channel) {
            samples.append(invertRight && channel == 1 ? -value : value);
        }
    }
    return samples;
}

QString writeWave(QTemporaryDir &directory, const QString &name, const QByteArray &wave)
{
    const QString path = directory.filePath(name);
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly) || file.write(wave) != wave.size()) {
        return {};
    }
    return path;
}

} // namespace

void AudioTests::sectionRepeatMapsSelectedOverlapOnly()
{
    const RepeatMapping mapping = makeRepeatMapping(0.0, 10.0, 2.0, 6.0, 3);
    QCOMPARE(mapping.outputDurationSeconds, 18.0);
    QCOMPARE(mapping.sourceTimeAt(0.0), 0.0);
    QCOMPARE(mapping.sourceTimeAt(2.0), 2.0);
    QCOMPARE(mapping.sourceTimeAt(6.0), 2.0);
    QCOMPARE(mapping.sourceTimeAt(10.0), 2.0);
    QCOMPARE(mapping.sourceTimeAt(14.0), 6.0);

    const RepeatMapping partial = makeRepeatMapping(4.0, 8.0, 2.0, 6.0, 2);
    QCOMPARE(partial.outputDurationSeconds, 6.0);
    QCOMPARE(partial.sourceTimeAt(0.0), 4.0);
    QCOMPARE(partial.sourceTimeAt(2.0), 4.0);
    QCOMPARE(partial.sourceTimeAt(4.0), 6.0);
    QCOMPARE(partial.sourceTimeAt(6.0), 8.0);
}

void AudioTests::restsAndMuteProduceSilence()
{
    Project project;
    Track track;
    track.chunks = {{440.0, 1.0, true, false}};
    project.tracks = {track};

    const QVector<float> rest = renderAudio(project, {0.0, 0.1, 48000, 1, 0, 1});
    QVERIFY(std::all_of(rest.cbegin(), rest.cend(), [](float sample) { return sample == 0.0F; }));

    project.tracks[0].chunks[0].rest = false;
    project.tracks[0].muted = true;
    const QVector<float> muted = renderAudio(project, {0.0, 0.1, 48000, 1, 0, 1});
    QVERIFY(std::all_of(muted.cbegin(), muted.cend(), [](float sample) { return sample == 0.0F; }));
}

void AudioTests::tracksMixAndShorterTracksEndInSilence()
{
    Project project;
    project.tempoBpm = 60.0;
    Track shortTrack;
    shortTrack.chunks = {{220.0, 1.0, false, false}};
    Track longTrack;
    longTrack.chunks = {{440.0, 2.0, false, false}};
    project.tracks = {shortTrack, longTrack};
    const QVector<float> samples = renderAudio(project, {1.0, 1.5, 48000, 1, -1.0, -1.0, 1});
    QCOMPARE(samples.size(), 24000);
    const double expectedLongTrackSample = std::sin(2.0 * 3.14159265358979323846 * 440.0 * 1.005);
    QVERIFY(std::abs(samples.at(240) - expectedLongTrackSample) < 1e-5);

    project.tracks[0].chunks[0].beats = 2.0;
    const QVector<float> mix = renderAudio(project, {0.0, 1.0, 48000, 1, -1.0, -1.0, 1});
    QVERIFY(*std::max_element(mix.cbegin(), mix.cend()) > 1.0F);
}

void AudioTests::sectionRepeatRepeatsTheAudioRegion()
{
    Project project;
    project.tempoBpm = 60.0;
    Track track;
    track.chunks = {{100.0, 1.0, false, false}, {220.0, 1.0, false, false}};
    project.tracks = {track};
    const QVector<float> samples = renderAudio(project, {0.0, 2.0, 48000, 1, 1.0, 2.0, 2});
    QCOMPARE(samples.size(), 3 * 48000);
    const qsizetype firstRegionSample = static_cast<qsizetype>(1.1 * 48000);
    const qsizetype repeatedRegionSample = static_cast<qsizetype>(2.1 * 48000);
    QVERIFY(std::abs(samples.at(firstRegionSample) - samples.at(repeatedRegionSample)) < 1e-5F);
}

void AudioTests::chunkRepeatOverridesLaterChunksUntilPieceEnd()
{
    Project project;
    project.tempoBpm = 60.0;
    Track repeating;
    repeating.chunks = {{110.0, 1.0, false, true}, {330.0, 2.0, false, false}};
    Track endpoint;
    endpoint.chunks = {{440.0, 4.0, false, false}};
    endpoint.muted = true;
    project.tracks = {repeating, endpoint};
    QCOMPARE(pieceDurationSeconds(project), 4.0);

    const QVector<float> samples = renderAudio(project, {1.0, 1.1, 48000, 1, -1.0, -1.0, 1});
    const double expected = std::sin(2.0 * 3.14159265358979323846 * 110.0 * 1.005);
    QVERIFY(std::abs(samples.at(240) - expected) < 1e-5);
}

void AudioTests::monoMixIgnoresPanAndMuteOverridesSolo()
{
    Project project;
    Track ordinary;
    ordinary.chunks = {{220.0, 1.0, false, false}};
    Track selected;
    selected.chunks = {{440.0, 1.0, false, false}};
    selected.muted = true;
    selected.solo = true;
    project.tracks = {ordinary, selected};
    const AudioRenderOptions options{0.0, 0.1, 48000, 1, -1.0, -1.0, 1};
    const QVector<float> mutedSolo = renderAudio(project, options);
    QVERIFY(std::all_of(mutedSolo.cbegin(), mutedSolo.cend(), [](float sample) { return sample == 0.0F; }));

    project.tracks[0].solo = true;
    project.tracks[1].solo = false;
    const QVector<float> left = renderAudio(project, options);
    project.tracks[0].pan = 1.0;
    const QVector<float> right = renderAudio(project, options);
    QCOMPARE(left, right);
}

void AudioTests::wavExportWrites24BitPcm()
{
    Project project;
    Track track;
    track.chunks = {{440.0, 1.0, false, false}};
    project.tracks = {track};

    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString path = directory.filePath(QStringLiteral("tone.wav"));
    QString error;
    QVERIFY2(exportWav(project, path, {0.0, 0.1, 48000, 1, 0, 1}, &error), qPrintable(error));

    QFile file(path);
    QVERIFY(file.open(QIODevice::ReadOnly));
    const QByteArray header = file.read(44);
    QCOMPARE(header.left(4), QByteArray("RIFF"));
    QCOMPARE(header.mid(8, 4), QByteArray("WAVE"));
    QCOMPARE(static_cast<unsigned char>(header.at(34)), static_cast<unsigned char>(24));
    QCOMPARE(static_cast<unsigned char>(header.at(35)), static_cast<unsigned char>(0));
    QCOMPARE(file.size(), 44 + 4800 * 3);
}

void AudioTests::wavExportReportsProgressAndHonorsCancellation()
{
    Project project;
    project.tempoBpm = 60.0;
    Track track;
    track.chunks = {{440.0, 4.0, false, false}};
    project.tracks = {track};
    QTemporaryDir directory;
    QVERIFY(directory.isValid());

    QVector<qint64> completedFrames;
    QVector<qint64> totalFrames;
    QString error;
    const QString path = directory.filePath(QStringLiteral("tone.wav"));
    const AudioRenderOptions repeatedOptions{0.0, 2.0, 8000, 1, 1.0, 1.5, 3};
    QVERIFY2(exportWav(project, path, repeatedOptions, &error,
                       [&completedFrames, &totalFrames](qint64 completed, qint64 total) {
                           completedFrames.append(completed);
                           totalFrames.append(total);
                           return true;
                       }), qPrintable(error));
    QCOMPARE(completedFrames.first(), 0);
    QCOMPARE(completedFrames.last(), 24000);
    QCOMPARE(totalFrames.size(), completedFrames.size());
    QVERIFY(std::all_of(totalFrames.cbegin(), totalFrames.cend(), [](qint64 total) { return total == 24000; }));
    QVERIFY(std::is_sorted(completedFrames.cbegin(), completedFrames.cend()));
    QVERIFY(completedFrames.size() > 2);

    const QByteArray original = QByteArrayLiteral("existing destination");
    QFile existingFile(path);
    QVERIFY(existingFile.open(QIODevice::WriteOnly | QIODevice::Truncate));
    QCOMPARE(existingFile.write(original), original.size());
    existingFile.close();

    error.clear();
    QVERIFY(!exportWav(project, path, {0.0, 4.0, 8000, 1, -1.0, -1.0, 1}, &error,
                       [](qint64 completed, qint64) { return completed < 4096; }));
    QVERIFY(error.isEmpty());
    QVERIFY(existingFile.open(QIODevice::ReadOnly));
    QCOMPARE(existingFile.readAll(), original);
}

void AudioTests::wavExportHandlesEmptyOutputAndWriteFailure()
{
    Project project;
    Track track;
    project.tracks = {track};
    QTemporaryDir directory;
    QVERIFY(directory.isValid());

    const QString path = directory.filePath(QStringLiteral("empty.wav"));
    QVector<QPair<qint64, qint64>> updates;
    QString error;
    QVERIFY2(exportWav(project, path, {0.0, 0.0, 8000, 1}, &error,
                       [&updates](qint64 completed, qint64 total) {
                           updates.append({completed, total});
                           return true;
                       }), qPrintable(error));
    QCOMPARE(updates.size(), 1);
    QCOMPARE(updates.first(), qMakePair(qint64(0), qint64(0)));
    QFile emptyFile(path);
    QVERIFY(emptyFile.open(QIODevice::ReadOnly));
    QCOMPARE(emptyFile.size(), qint64(44));

    QVERIFY(!exportWav(project, directory.path(), {0.0, 0.0, 8000, 1}, &error));
    QVERIFY(!error.isEmpty());
}

void AudioTests::spectrumFindsToneAndPreservesStereoPhase()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    constexpr int sampleRate = 8192;
    constexpr double frequency = 440.0;
    const QString monoPath = writeWave(directory, QStringLiteral("mono.wav"),
        makeWave(makeTone(sampleRate * 2, sampleRate, 1, frequency, 0.5), sampleRate, 1, 16));
    QVERIFY(!monoPath.isEmpty());

    SpectrumData mono;
    QString error;
    QVERIFY2(analyzeWavSpectrum(monoPath, &mono, &error), qPrintable(error));
    QCOMPARE(mono.sampleRate, sampleRate);
    QCOMPARE(mono.channels, 1);
    QCOMPARE(mono.frameCount, sampleRate * 2);
    QCOMPARE(mono.fftSize, 8192);
    QVERIFY(std::abs(mono.peakFrequencyHz - frequency) < 1.0);
    QVERIFY2(std::abs(mono.peakLevelDbFs - 20.0 * std::log10(0.5)) < 0.1,
             qPrintable(QStringLiteral("Peak level was %1 dBFS").arg(mono.peakLevelDbFs)));

    const QString stereoPath = writeWave(directory, QStringLiteral("phase.wav"),
        makeWave(makeTone(sampleRate, sampleRate, 2, 1000.0, 0.5, true), sampleRate, 2, 24));
    QVERIFY(!stereoPath.isEmpty());
    SpectrumData stereo;
    QVERIFY2(analyzeWavSpectrum(stereoPath, &stereo, &error), qPrintable(error));
    QCOMPARE(stereo.channels, 2);
    QVERIFY(std::abs(stereo.peakFrequencyHz - 1000.0) < 1.0);
    QVERIFY(std::abs(stereo.peakLevelDbFs - 20.0 * std::log10(0.5)) < 0.1);
}

void AudioTests::spectrumSupportsPcmFloatAndExtensibleWav()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    constexpr int sampleRate = 8192;
    const QVector<double> samples = makeTone(sampleRate, sampleRate, 1, 1000.0, 0.5);
    const struct {
        int bits;
        int encoding;
        bool extensible;
        const char *name;
    } cases[] = {
        {8, 1, false, "pcm8.wav"},
        {16, 1, false, "pcm16.wav"},
        {24, 1, true, "pcm24-extensible.wav"},
        {32, 1, false, "pcm32.wav"},
        {32, 3, false, "float32.wav"},
        {64, 3, false, "float64.wav"},
        {32, 3, true, "float32-extensible.wav"}
    };
    for (const auto &testCase : cases) {
        const QString path = writeWave(directory, QString::fromLatin1(testCase.name),
            makeWave(samples, sampleRate, 1, testCase.bits, testCase.encoding, testCase.extensible));
        QVERIFY(!path.isEmpty());
        SpectrumData spectrum;
        QString error;
        QVERIFY2(analyzeWavSpectrum(path, &spectrum, &error), qPrintable(error));
        QVERIFY2(std::abs(spectrum.peakFrequencyHz - 1000.0) < 1.0, testCase.name);
        QVERIFY2(std::abs(spectrum.peakLevelDbFs - 20.0 * std::log10(0.5)) < 0.2,
                 qPrintable(QStringLiteral("%1 peak level was %2 dBFS").arg(QLatin1String(testCase.name))
                                .arg(spectrum.peakLevelDbFs)));
    }
}

void AudioTests::spectrumHandlesSilenceShortFilesAndOddChunks()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    constexpr int sampleRate = 8192;
    QVector<double> silence(sampleRate, 0.0);
    const QString silencePath = writeWave(directory, QStringLiteral("silence.wav"),
        makeWave(silence, sampleRate, 1, 16, 1, false, true));
    QVERIFY(!silencePath.isEmpty());
    SpectrumData silentSpectrum;
    QString error;
    QVERIFY2(analyzeWavSpectrum(silencePath, &silentSpectrum, &error), qPrintable(error));
    QVERIFY(std::all_of(silentSpectrum.levelsDbFs.cbegin(), silentSpectrum.levelsDbFs.cend(),
                        [](double level) { return level == -120.0; }));

    const QString shortPath = writeWave(directory, QStringLiteral("short.wav"),
        makeWave(makeTone(128, sampleRate, 1, 440.0, 0.5), sampleRate, 1, 16));
    QVERIFY(!shortPath.isEmpty());
    SpectrumData shortSpectrum;
    QVERIFY2(analyzeWavSpectrum(shortPath, &shortSpectrum, &error), qPrintable(error));
    QCOMPARE(shortSpectrum.frameCount, 128);
    QCOMPARE(shortSpectrum.frequenciesHz.size(), shortSpectrum.fftSize / 2 + 1);
    QVERIFY(std::isfinite(shortSpectrum.peakLevelDbFs));
}

void AudioTests::spectrumRejectsInvalidFilesAndHonorsCancellation()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString invalidPath = writeWave(directory, QStringLiteral("broken.wav"), QByteArrayLiteral("RIFFbad"));
    QVERIFY(!invalidPath.isEmpty());
    SpectrumData result;
    result.sampleRate = 12345;
    result.peakFrequencyHz = 678.0;
    QString error;
    QVERIFY(!analyzeWavSpectrum(invalidPath, &result, &error));
    QVERIFY(!error.isEmpty());
    QCOMPARE(result.sampleRate, 12345);
    QCOMPARE(result.peakFrequencyHz, 678.0);

    QByteArray partialFrame = makeWave(QVector<double>(7, 0.25), 8192, 1, 16);
    partialFrame[40] = 13;
    const QString partialPath = writeWave(directory, QStringLiteral("partial-frame.wav"), partialFrame);
    QVERIFY(!partialPath.isEmpty());
    QVERIFY(!analyzeWavSpectrum(partialPath, &result, &error));
    QVERIFY(error.contains(QStringLiteral("partial audio frame")));
    QCOMPARE(result.sampleRate, 12345);

    constexpr int sampleRate = 8192;
    const QString validPath = writeWave(directory, QStringLiteral("valid.wav"),
        makeWave(makeTone(sampleRate * 3, sampleRate, 1, 440.0, 0.5), sampleRate, 1, 16));
    QVERIFY(!validPath.isEmpty());
    bool progressStarted = false;
    bool progressCanceled = false;
    int progressCalls = 0;
    QVERIFY(!analyzeWavSpectrum(validPath, &result, &error,
        [&progressStarted, &progressCanceled, &progressCalls](qint64 completed, qint64 total) {
            ++progressCalls;
            if (completed == 0) {
                progressStarted = total > 0;
                return true;
            }
            progressCanceled = completed > 0;
            return false;
        }));
    QVERIFY(progressStarted);
    QVERIFY(progressCanceled);
    QVERIFY(progressCalls >= 2);
    QVERIFY(error.isEmpty());
    QCOMPARE(result.sampleRate, 12345);
    QCOMPARE(result.peakFrequencyHz, 678.0);
}

void AudioTests::floatWavLoadsInterleavedSamplesAndHonorsCancellation()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    constexpr int sampleRate = 8192;
    const QVector<double> source = makeTone(16, sampleRate, 2, 1024.0, 0.5, true);
    const QString path = writeWave(directory, QStringLiteral("stereo-float.wav"),
        makeWave(source, sampleRate, 2, 32, 3, true));
    QVERIFY(!path.isEmpty());

    FloatAudioBuffer buffer;
    QString error;
    QVERIFY2(loadWavPcm(path, &buffer, &error), qPrintable(error));
    QCOMPARE(buffer.sampleRate, sampleRate);
    QCOMPARE(buffer.channels, 2);
    QCOMPARE(buffer.frameCount(), 16);
    QCOMPARE(buffer.samples.size(), 32);
    for (int frame = 0; frame < 16; ++frame) {
        QVERIFY(std::abs(buffer.samples.at(frame * 2) - source.at(frame * 2)) < 1e-6F);
        QVERIFY(std::abs(buffer.samples.at(frame * 2 + 1) - source.at(frame * 2 + 1)) < 1e-6F);
    }

    FloatAudioBuffer preserved;
    preserved.sampleRate = 12345;
    preserved.channels = 1;
    preserved.samples = {0.25F};
    QVERIFY(!loadWavPcm(path, &preserved, &error,
                        [](qint64 completed, qint64) { return completed != 0; }));
    QCOMPARE(preserved.sampleRate, 12345);
    QCOMPARE(preserved.samples, QVector<float>{0.25F});

    const QString invalidPath = writeWave(directory, QStringLiteral("invalid.wav"), QByteArrayLiteral("RIFFbad"));
    QVERIFY(!loadWavPcm(invalidPath, &preserved, &error));
    QVERIFY(!error.isEmpty());
}

void AudioTests::stftMeasuresToneAcrossWindowsAndOverlap()
{
    constexpr int sampleRate = 8192;
    const QVector<double> samples = makeTone(sampleRate, sampleRate, 2, 1024.0, 0.5, true);
    FloatAudioBuffer buffer;
    buffer.sampleRate = sampleRate;
    buffer.channels = 2;
    buffer.samples.reserve(samples.size());
    for (const double sample : samples) {
        buffer.samples.append(static_cast<float>(sample));
    }

    for (const StftWindow window : {StftWindow::Hann, StftWindow::Hamming, StftWindow::BlackmanHarris}) {
        for (const double overlap : {50.0, 62.5, 75.0, 87.5}) {
            StftOptions options{512, overlap, window};
            SpectrogramData data;
            QString error;
            QVERIFY2(computeSpectrogram(buffer, options, &data, &error), qPrintable(error));
            QCOMPARE(data.sampleRate, sampleRate);
            QCOMPARE(data.channels, 2);
            QCOMPARE(data.frameCount, sampleRate);
            QCOMPARE(data.hopSize, static_cast<int>(std::llround(512 * (1.0 - overlap / 100.0))));
            QCOMPARE(data.bins, 257);
            QCOMPARE(data.columns, 1 + (sampleRate - 1) / data.hopSize);
            const int toneBin = 1024 * 512 / sampleRate;
            QVERIFY(std::abs(data.levelAt(data.columns / 2, toneBin) - 20.0 * std::log10(0.5)) < 0.2);
            QVERIFY(std::abs(data.levelAt(data.columns / 2, toneBin) - data.levelAt(data.columns / 2, toneBin + 4)) > 10.0F);
        }
    }

    SpectrogramData unchanged;
    unchanged.sampleRate = 12345;
    StftOptions invalid{300, 75.0, StftWindow::Hann};
    QString error;
    QVERIFY(!computeSpectrogram(buffer, invalid, &unchanged, &error));
    QVERIFY(!error.isEmpty());
    QCOMPARE(unchanged.sampleRate, 12345);
    invalid.fftSize = 512;
    invalid.overlapPercent = 40.0;
    QVERIFY(!computeSpectrogram(buffer, invalid, &unchanged, &error));
}

void AudioTests::stftSelectsStereoChannelsAndRejectsInvalidChannel()
{
    constexpr int sampleRate = 8192;
    constexpr int frameCount = sampleRate;
    FloatAudioBuffer stereo;
    stereo.sampleRate = sampleRate;
    stereo.channels = 2;
    stereo.samples.resize(frameCount * stereo.channels);
    for (int frame = 0; frame < frameCount; ++frame) {
        stereo.samples[frame * 2] = static_cast<float>(0.25 * std::sin(
            2.0 * std::numbers::pi * 512.0 * frame / sampleRate));
        stereo.samples[frame * 2 + 1] = static_cast<float>(0.75 * std::sin(
            2.0 * std::numbers::pi * 1024.0 * frame / sampleRate));
    }

    QString error;
    SpectrogramData combined;
    QVERIFY2(computeSpectrogram(stereo, {512, 75.0, StftWindow::Hann}, &combined, &error), qPrintable(error));
    QCOMPARE(combined.channel, -1);

    SpectrogramData left;
    QVERIFY2(computeSpectrogram(stereo, {512, 75.0, StftWindow::Hann, 0}, &left, &error), qPrintable(error));
    QCOMPARE(left.channel, 0);
    SpectrogramData right;
    QVERIFY2(computeSpectrogram(stereo, {512, 75.0, StftWindow::Hann, 1}, &right, &error), qPrintable(error));
    QCOMPARE(right.channel, 1);

    const int column = left.columns / 2;
    const int leftToneBin = 512 * 512 / sampleRate;
    const int rightToneBin = 1024 * 512 / sampleRate;
    QVERIFY(std::abs(left.levelAt(column, leftToneBin) - 20.0 * std::log10(0.25)) < 0.2);
    QVERIFY(std::abs(right.levelAt(column, rightToneBin) - 20.0 * std::log10(0.75)) < 0.2);
    QVERIFY(left.levelAt(column, rightToneBin) < -80.0F);
    QVERIFY(right.levelAt(column, leftToneBin) < -80.0F);
    QVERIFY(std::abs(combined.levelAt(column, leftToneBin)
                     - (20.0 * std::log10(0.25) - 10.0 * std::log10(2.0))) < 0.2);

    SpectrogramData unchanged;
    unchanged.channel = 7;
    QVERIFY(!computeSpectrogram(stereo, {512, 75.0, StftWindow::Hann, 2}, &unchanged, &error));
    QVERIFY(!error.isEmpty());
    QCOMPARE(unchanged.channel, 7);
    QVERIFY(!computeSpectrogram(stereo, {512, 75.0, StftWindow::Hann, -2}, &unchanged, &error));
}

void AudioTests::stftHandlesSilenceShortInputAndBoundsDisplayColumns()
{
    QString error;
    FloatAudioBuffer silence{8192, 1, QVector<float>(4096, 0.0F)};
    SpectrogramData silentData;
    QVERIFY2(computeSpectrogram(silence, {256, 50.0, StftWindow::Hann}, &silentData, &error), qPrintable(error));
    QVERIFY(std::all_of(silentData.levelsDbFs.cbegin(), silentData.levelsDbFs.cend(),
                        [](float level) { return level == -120.0F; }));

    FloatAudioBuffer shortInput{8192, 1, {0.5F}};
    SpectrogramData shortData;
    QVERIFY2(computeSpectrogram(shortInput, {256, 87.5, StftWindow::Hann}, &shortData, &error), qPrintable(error));
    QCOMPARE(shortData.columns, 1);
    QVERIFY(std::isfinite(shortData.levelAt(0, 0)));
    QCOMPARE(shortData.levelAt(-1, 0), -120.0F);

    FloatAudioBuffer longBuffer{8192, 1, QVector<float>(100000, 0.1F)};
    SpectrogramData bounded;
    QVERIFY2(computeSpectrogram(longBuffer, {256, 87.5, StftWindow::Hann}, &bounded, &error), qPrintable(error));
    QCOMPARE(bounded.columns, 2048);

    FloatAudioBuffer malformed{8192, 2, {0.1F}};
    QVERIFY(!computeSpectrogram(malformed, {}, &bounded, &error));
    QVERIFY(!error.isEmpty());
}

void AudioTests::renderAudioReportsProgressAndHonorsCancellation()
{
    Project project;
    project.tempoBpm = 60.0;
    Track track;
    track.chunks = {{440.0, 2.0, false, false}};
    project.tracks = {track};
    const AudioRenderOptions options{0.0, 2.0, 8192, 1};
    const QVector<float> baseline = renderAudio(project, options);
    qint64 lastCompleted = 0;
    int calls = 0;
    bool validProgress = true;
    const QVector<float> rendered = renderAudio(project, options,
        [&lastCompleted, &calls, &validProgress](qint64 completed, qint64 total) {
            ++calls;
            validProgress = validProgress && total == 16384 && completed >= lastCompleted;
            lastCompleted = completed;
            return true;
        });
    QCOMPARE(rendered, baseline);
    QCOMPARE(lastCompleted, 16384);
    QVERIFY(calls > 2);
    QVERIFY(validProgress);

    const QVector<float> canceled = renderAudio(project, options,
        [](qint64 completed, qint64) { return completed == 0; });
    QVERIFY(canceled.isEmpty());
}

QTEST_APPLESS_MAIN(AudioTests)
#include "test_audio.moc"