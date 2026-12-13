#include "audio.h"

#include <QAudioFormat>
#include <QAudioSink>
#include <QMediaDevices>
#include <QSaveFile>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <functional>
#include <limits>
#include <utility>

namespace {

constexpr double Pi = 3.14159265358979323846;
constexpr qint64 RenderBlockFrames = 4096;

struct Segment {
    double startSeconds = 0.0;
    double endSeconds = 0.0;
    double frequencyHz = 0.0;
    bool rest = false;
    bool repeating = false;
};

double selectionEnd(const Project &project, const AudioRenderOptions &options)
{
    const double pieceEnd = pieceDurationSeconds(project);
    return options.endSeconds < 0.0 ? pieceEnd : std::min(options.endSeconds, pieceEnd);
}

QVector<Segment> segmentsForTrack(const Project &project, const Track &track, double pieceEnd)
{
    QVector<Segment> segments;
    double cursor = 0.0;
    const double secondsPerBeat = 60.0 / project.tempoBpm;
    for (const Chunk &chunk : track.chunks) {
        const double duration = chunk.beats * secondsPerBeat;
        const double end = chunk.repeatUntilEnd ? pieceEnd : cursor + duration;
        segments.append({cursor, end, chunk.frequencyHz, chunk.rest, chunk.repeatUntilEnd});
        if (chunk.repeatUntilEnd) {
            break;
        }
        cursor = end;
    }
    return segments;
}

double sampleForTrack(const QVector<Segment> &segments, qsizetype *segmentIndex, double timeSeconds)
{
    while (*segmentIndex < segments.size() && timeSeconds >= segments.at(*segmentIndex).endSeconds) {
        ++*segmentIndex;
    }
    if (*segmentIndex >= segments.size()) {
        return 0.0;
    }
    const Segment &segment = segments.at(*segmentIndex);
    if (timeSeconds < segment.startSeconds || segment.rest || segment.frequencyHz == 0.0) {
        return 0.0;
    }
    const long double cycles = std::remainder(
        static_cast<long double>(segment.frequencyHz) * (timeSeconds - segment.startSeconds), 1.0L);
    return std::sin(2.0 * Pi * static_cast<double>(cycles));
}

bool validateOptions(const Project &project, const AudioRenderOptions &options, QString *error)
{
    const auto fail = [error](const QString &message) {
        if (error) {
            *error = message;
        }
        return false;
    };
    if (options.sampleRate < 8000 || options.sampleRate > 384000) {
        return fail(QStringLiteral("The selected sample rate is outside the supported range (8–384 kHz)."));
    }
    if (options.channels != 1 && options.channels != 2) {
        return fail(QStringLiteral("Audio output must be mono or stereo."));
    }
    if (!std::isfinite(options.startSeconds) || options.startSeconds < 0.0) {
        return fail(QStringLiteral("The selection start is invalid."));
    }
    const double end = selectionEnd(project, options);
    if (!std::isfinite(end) || end < options.startSeconds) {
        return fail(QStringLiteral("The selection end must be after its start."));
    }
    if (!std::isfinite(project.tempoBpm) || project.tempoBpm <= 0.0) {
        return fail(QStringLiteral("The project tempo is invalid."));
    }
    return true;
}

RepeatMapping mappingFor(const Project &project, const AudioRenderOptions &options)
{
    return makeRepeatMapping(options.startSeconds, selectionEnd(project, options),
                             options.repeatStartSeconds, options.repeatEndSeconds,
                             options.repeatTotalPlays);
}

class RenderContext {
public:
    RenderContext(const Project &project, AudioRenderOptions options, RepeatMapping mapping)
        : m_options(std::move(options)), m_mapping(std::move(mapping))
    {
        m_segments.reserve(project.tracks.size());
        m_volume.reserve(project.tracks.size());
        m_pan.reserve(project.tracks.size());
        m_muted.reserve(project.tracks.size());
        m_solo.reserve(project.tracks.size());
        const double pieceEnd = pieceDurationSeconds(project);
        for (const Track &track : project.tracks) {
            m_segments.append(segmentsForTrack(project, track, pieceEnd));
            m_volume.append(track.volumePercent / 100.0);
            m_pan.append(std::clamp(track.pan, -1.0, 1.0));
            m_muted.append(track.muted);
            m_solo.append(track.solo);
            m_hasSolo = m_hasSolo || track.solo;
        }
        m_segmentIndices.fill(0, project.tracks.size());
    }

    QVector<float> render(qint64 firstFrame, qint64 frameCount)
    {
        const qint64 sampleCount = frameCount * m_options.channels;
        QVector<float> output(static_cast<qsizetype>(sampleCount), 0.0F);
        for (qint64 frame = 0; frame < frameCount; ++frame) {
            const double offset = static_cast<double>(firstFrame + frame) / m_options.sampleRate;
            const double sourceTime = m_mapping.sourceTimeAt(offset);
            if (m_hasPreviousSourceTime && sourceTime + 1e-12 < m_previousSourceTime) {
                m_segmentIndices.fill(0);
            }
            m_previousSourceTime = sourceTime;
            m_hasPreviousSourceTime = true;
            double monoMix = 0.0;
            double leftMix = 0.0;
            double rightMix = 0.0;
            for (qsizetype trackIndex = 0; trackIndex < m_segments.size(); ++trackIndex) {
                if (m_muted.at(trackIndex) || (m_hasSolo && !m_solo.at(trackIndex))) {
                    continue;
                }
                const double value = sampleForTrack(m_segments.at(trackIndex), &m_segmentIndices[trackIndex], sourceTime)
                    * m_volume.at(trackIndex);
                if (m_options.channels == 1) {
                    monoMix += value;
                } else {
                    const double angle = (m_pan.at(trackIndex) + 1.0) * Pi / 4.0;
                    leftMix += value * std::cos(angle);
                    rightMix += value * std::sin(angle);
                }
            }
            if (m_options.channels == 1) {
                output[static_cast<qsizetype>(frame)] = static_cast<float>(monoMix);
            } else {
                output[static_cast<qsizetype>(frame * 2)] = static_cast<float>(leftMix);
                output[static_cast<qsizetype>(frame * 2 + 1)] = static_cast<float>(rightMix);
            }
        }
        return output;
    }

private:
    AudioRenderOptions m_options;
    RepeatMapping m_mapping;
    QVector<QVector<Segment>> m_segments;
    QVector<double> m_volume;
    QVector<double> m_pan;
    QVector<bool> m_muted;
    QVector<bool> m_solo;
    QVector<qsizetype> m_segmentIndices;
    bool m_hasSolo = false;
    bool m_hasPreviousSourceTime = false;
    double m_previousSourceTime = 0.0;
};

QVector<float> renderBlock(RenderContext &renderer, qint64 firstFrame, qint64 frameCount)
{
    return renderer.render(firstFrame, frameCount);
}

void setError(QString *error, const QString &message)
{
    if (error) {
        *error = message;
    }
}

bool writeLittleEndian(QIODevice &file, quint32 value, int bytes)
{
    char data[4];
    for (int index = 0; index < bytes; ++index) {
        data[index] = static_cast<char>((value >> (index * 8)) & 0xffU);
    }
    return file.write(data, bytes) == bytes;
}

bool writeRenderedBlocks(const Project &project, const AudioRenderOptions &options,
                         const RepeatMapping &mapping,
                         const std::function<bool(const QVector<float> &, QString *)> &writeBlock,
                         const std::function<bool(qint64, qint64)> &progress,
                         QString *error)
{
    const qint64 totalFrames = static_cast<qint64>(std::ceil(mapping.outputDurationSeconds * options.sampleRate));
    if (progress && !progress(0, totalFrames)) {
        return false;
    }
    RenderContext renderer(project, options, mapping);
    for (qint64 firstFrame = 0; firstFrame < totalFrames; firstFrame += RenderBlockFrames) {
        const qint64 count = std::min(RenderBlockFrames, totalFrames - firstFrame);
        const QVector<float> samples = renderBlock(renderer, firstFrame, count);
        if (!writeBlock(samples, error)) {
            return false;
        }
        if (progress && !progress(firstFrame + count, totalFrames)) {
            return false;
        }
    }
    return true;
}

} // namespace

double RepeatMapping::sourceTimeAt(double outputOffsetSeconds) const
{
    const double offset = std::clamp(outputOffsetSeconds, 0.0, outputDurationSeconds);
    const double repeatDuration = repeatedEndSeconds - repeatedStartSeconds;
    if (repeatTotalPlays <= 1 || repeatDuration <= 0.0) {
        return std::min(selectionStartSeconds + offset, selectionEndSeconds);
    }
    const double beforeRepeat = repeatedStartSeconds - selectionStartSeconds;
    if (offset < beforeRepeat) {
        return selectionStartSeconds + offset;
    }
    const double repeatedOutputDuration = repeatDuration * repeatTotalPlays;
    const double afterRepeatStart = offset - beforeRepeat;
    if (afterRepeatStart < repeatedOutputDuration) {
        return repeatedStartSeconds + std::fmod(afterRepeatStart, repeatDuration);
    }
    return std::min(repeatedEndSeconds + afterRepeatStart - repeatedOutputDuration, selectionEndSeconds);
}

RepeatMapping makeRepeatMapping(double selectionStartSeconds, double selectionEndSeconds,
                                double repeatStartSeconds, double repeatEndSeconds,
                                int repeatTotalPlays)
{
    RepeatMapping mapping;
    mapping.selectionStartSeconds = std::max(0.0, selectionStartSeconds);
    mapping.selectionEndSeconds = std::max(mapping.selectionStartSeconds, selectionEndSeconds);
    mapping.repeatedStartSeconds = mapping.selectionStartSeconds;
    mapping.repeatedEndSeconds = mapping.selectionStartSeconds;
    mapping.repeatTotalPlays = std::max(1, repeatTotalPlays);
    const double start = std::max(mapping.selectionStartSeconds, repeatStartSeconds);
    const double end = std::min(mapping.selectionEndSeconds, repeatEndSeconds);
    if (mapping.repeatTotalPlays > 1 && std::isfinite(start) && std::isfinite(end) && end > start) {
        mapping.repeatedStartSeconds = start;
        mapping.repeatedEndSeconds = end;
        mapping.outputDurationSeconds = mapping.selectionEndSeconds - mapping.selectionStartSeconds
            + (mapping.repeatTotalPlays - 1) * (end - start);
    } else {
        mapping.repeatTotalPlays = 1;
        mapping.outputDurationSeconds = mapping.selectionEndSeconds - mapping.selectionStartSeconds;
    }
    return mapping;
}

QVector<float> renderAudio(const Project &project, const AudioRenderOptions &options,
                           const std::function<bool(qint64, qint64)> &progress)
{
    if (!validateOptions(project, options, nullptr)) {
        return {};
    }
    const RepeatMapping mapping = mappingFor(project, options);
    const qint64 frames = static_cast<qint64>(std::ceil(mapping.outputDurationSeconds * options.sampleRate));
    if (frames > std::numeric_limits<qsizetype>::max() / options.channels) {
        return {};
    }
    if (progress && !progress(0, frames)) {
        return {};
    }
    QVector<float> output(static_cast<qsizetype>(frames * options.channels));
    RenderContext renderer(project, options, mapping);
    for (qint64 firstFrame = 0; firstFrame < frames; firstFrame += RenderBlockFrames) {
        const qint64 count = std::min(RenderBlockFrames, frames - firstFrame);
        const QVector<float> block = renderBlock(renderer, firstFrame, count);
        std::copy(block.cbegin(), block.cend(), output.begin() + firstFrame * options.channels);
        if (progress && !progress(firstFrame + count, frames)) {
            return {};
        }
    }
    return output;
}

bool exportWav(const Project &project, const QString &path, const AudioRenderOptions &options, QString *error,
               const std::function<bool(qint64, qint64)> &progress)
{
    if (error) {
        error->clear();
    }
    if (!validateOptions(project, options, error)) {
        return false;
    }
    const RepeatMapping mapping = mappingFor(project, options);
    const qint64 frameCount = static_cast<qint64>(std::ceil(mapping.outputDurationSeconds * options.sampleRate));
    const quint64 dataBytes = static_cast<quint64>(frameCount) * options.channels * 3U;
    if (dataBytes > std::numeric_limits<quint32>::max() - 36U) {
        setError(error, QStringLiteral("WAV export exceeds the RIFF file size limit."));
        return false;
    }

    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly)) {
        setError(error, file.errorString());
        return false;
    }
    const bool headerWritten = file.write("RIFF", 4) == 4
        && writeLittleEndian(file, static_cast<quint32>(dataBytes + 36U), 4)
        && file.write("WAVEfmt ", 8) == 8
        && writeLittleEndian(file, 16, 4)
        && writeLittleEndian(file, 1, 2)
        && writeLittleEndian(file, static_cast<quint32>(options.channels), 2)
        && writeLittleEndian(file, static_cast<quint32>(options.sampleRate), 4)
        && writeLittleEndian(file, static_cast<quint32>(options.sampleRate * options.channels * 3), 4)
        && writeLittleEndian(file, static_cast<quint32>(options.channels * 3), 2)
        && writeLittleEndian(file, 24, 2)
        && file.write("data", 4) == 4
        && writeLittleEndian(file, static_cast<quint32>(dataBytes), 4);
    if (!headerWritten) {
        setError(error, file.errorString());
        file.cancelWriting();
        return false;
    }

    const bool success = writeRenderedBlocks(project, options, mapping,
        [&file](const QVector<float> &samples, QString *writeError) {
            QByteArray bytes;
            bytes.resize(samples.size() * 3);
            for (qsizetype index = 0; index < samples.size(); ++index) {
                const double value = std::clamp(static_cast<double>(samples.at(index)), -1.0, 1.0);
                const qint32 pcm = static_cast<qint32>(std::lrint(value * 8388607.0));
                bytes[index * 3] = static_cast<char>(pcm & 0xff);
                bytes[index * 3 + 1] = static_cast<char>((pcm >> 8) & 0xff);
                bytes[index * 3 + 2] = static_cast<char>((pcm >> 16) & 0xff);
            }
            if (file.write(bytes) != bytes.size()) {
                setError(writeError, file.errorString());
                return false;
            }
            return true;
        }, progress, error);
    if (!success) {
        if (!error || error->isEmpty()) {
            file.cancelWriting();
            return false;
        }
        file.cancelWriting();
        return false;
    }
    if (file.error() != QFileDevice::NoError) {
        setError(error, file.errorString());
        file.cancelWriting();
        return false;
    }
    if (!file.commit()) {
        setError(error, file.errorString());
        return false;
    }
    return true;
}

class AudioPlayer::Stream final : public QIODevice {
public:
    Stream(const Project &project, AudioRenderOptions options, QAudioFormat format)
        : m_project(project), m_options(std::move(options)), m_format(std::move(format)),
          m_mapping(mappingFor(project, m_options)), m_renderer(m_project, m_options, m_mapping)
    {
        m_totalFrames = static_cast<qint64>(std::ceil(m_mapping.outputDurationSeconds * m_options.sampleRate));
    }

    bool isSequential() const override { return true; }
    qint64 bytesAvailable() const override { return QIODevice::bytesAvailable() + 65536; }

protected:
    qint64 readData(char *data, qint64 maxSize) override
    {
        const int bytesPerSample = m_format.bytesPerSample();
        const int channels = m_format.channelCount();
        const qint64 frameBytes = bytesPerSample * channels;
        if (frameBytes <= 0 || m_frame >= m_totalFrames) {
            return 0;
        }
        const qint64 framesRequested = maxSize / frameBytes;
        const qint64 count = std::min(framesRequested, m_totalFrames - m_frame);
        if (count <= 0) {
            return 0;
        }
        const QVector<float> samples = renderBlock(m_renderer, m_frame, count);
        if (m_format.sampleFormat() == QAudioFormat::Float) {
            std::memcpy(data, samples.constData(), static_cast<size_t>(samples.size() * sizeof(float)));
        } else if (m_format.sampleFormat() == QAudioFormat::Int16) {
            auto *output = reinterpret_cast<qint16 *>(data);
            for (qsizetype index = 0; index < samples.size(); ++index) {
                output[index] = static_cast<qint16>(std::lrint(
                    std::clamp(static_cast<double>(samples.at(index)), -1.0, 1.0) * 32767.0));
            }
        } else {
            return 0;
        }
        m_frame += count;
        return count * frameBytes;
    }

    qint64 writeData(const char *, qint64) override { return 0; }

private:
    Project m_project;
    AudioRenderOptions m_options;
    QAudioFormat m_format;
    RepeatMapping m_mapping;
    RenderContext m_renderer;
    qint64 m_totalFrames = 0;
    qint64 m_frame = 0;
};

AudioPlayer::AudioPlayer() = default;
AudioPlayer::~AudioPlayer() = default;

bool AudioPlayer::play(const Project &project, const AudioRenderOptions &options, QString *error)
{
    stop();
    if (!validateOptions(project, options, error)) {
        return false;
    }
    const QAudioDevice device = QMediaDevices::defaultAudioOutput();
    QAudioFormat format;
    format.setSampleRate(options.sampleRate);
    format.setChannelCount(options.channels);
    format.setSampleFormat(QAudioFormat::Float);
    if (!device.isFormatSupported(format)) {
        format.setSampleFormat(QAudioFormat::Int16);
    }
    if (!device.isFormatSupported(format)) {
        setError(error, QStringLiteral("The audio device does not support this sample rate and channel configuration. Choose another supported rate."));
        return false;
    }
    m_stream = std::make_unique<Stream>(project, options, format);
    if (!m_stream->open(QIODevice::ReadOnly)) {
        m_stream.reset();
        setError(error, QStringLiteral("Could not open the audio playback stream."));
        return false;
    }
    m_sink = std::make_unique<QAudioSink>(device, format);
    m_sink->start(m_stream.get());
    if (m_sink->error() != QtAudio::NoError) {
        setError(error, QStringLiteral("Audio playback could not start."));
        stop();
        return false;
    }
    m_mapping = mappingFor(project, options);
    m_durationSeconds = m_mapping.outputDurationSeconds;
    return true;
}

void AudioPlayer::pause()
{
    if (m_sink) {
        m_sink->suspend();
    }
}

void AudioPlayer::resume()
{
    if (m_sink) {
        m_sink->resume();
    }
}

void AudioPlayer::stop()
{
    if (m_sink) {
        m_sink->stop();
        m_sink.reset();
    }
    if (m_stream) {
        m_stream->close();
        m_stream.reset();
    }
}

bool AudioPlayer::isActive() const
{
    return m_sink && (m_sink->state() == QtAudio::ActiveState || m_sink->state() == QtAudio::SuspendedState);
}

double AudioPlayer::positionSeconds() const
{
    if (!m_sink) {
        return m_mapping.selectionStartSeconds;
    }
    return m_mapping.sourceTimeAt(std::min(m_sink->processedUSecs() / 1000000.0, m_durationSeconds));
}