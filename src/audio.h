#pragma once

#include "project.h"

#include <QAudioDevice>
#include <QByteArray>
#include <QVector>

#include <functional>
#include <memory>

struct AudioRenderOptions {
    double startSeconds = 0.0;
    double endSeconds = -1.0;
    int sampleRate = 48000;
    int channels = 2;
    double repeatStartSeconds = -1.0;
    double repeatEndSeconds = -1.0;
    int repeatTotalPlays = 1;
};

struct RepeatMapping {
    double selectionStartSeconds = 0.0;
    double selectionEndSeconds = 0.0;
    double repeatedStartSeconds = 0.0;
    double repeatedEndSeconds = 0.0;
    int repeatTotalPlays = 1;
    double outputDurationSeconds = 0.0;

    double sourceTimeAt(double outputOffsetSeconds) const;
};

RepeatMapping makeRepeatMapping(double selectionStartSeconds, double selectionEndSeconds,
                                double repeatStartSeconds, double repeatEndSeconds,
                                int repeatTotalPlays);
QVector<float> renderAudio(const Project &project, const AudioRenderOptions &options,
                           const std::function<bool(qint64 completedFrames, qint64 totalFrames)> &progress = {});
bool exportWav(const Project &project, const QString &path, const AudioRenderOptions &options,
               QString *error = nullptr,
               const std::function<bool(qint64 completedFrames, qint64 totalFrames)> &progress = {});

class AudioPlayer {
public:
    AudioPlayer();
    ~AudioPlayer();

    bool play(const Project &project, const AudioRenderOptions &options, QString *error = nullptr);
    void pause();
    void resume();
    void stop();
    bool isActive() const;
    double positionSeconds() const;

private:
    class Stream;
    std::unique_ptr<Stream> m_stream;
    std::unique_ptr<class QAudioSink> m_sink;
    RepeatMapping m_mapping;
    double m_durationSeconds = 0.0;
};