#pragma once

#include <QByteArray>
#include <QString>
#include <QStringList>
#include <QVector>

struct Chunk {
    double frequencyHz = 440.0;
    double beats = 1.0;
    bool rest = false;
    bool repeatUntilEnd = false;
    QString label;
};

struct Track {
    QString name;
    QVector<Chunk> chunks;
    double volumePercent = 100.0;
    double pan = 0.0;
    bool muted = false;
    bool solo = false;
};

struct Project {
    int version = 1;
    double tempoBpm = 120.0;
    int timeSignatureNumerator = 4;
    int timeSignatureDenominator = 4;
    int sampleRate = 48000;
    bool sectionRepeatEnabled = false;
    double sectionRepeatStartSeconds = 0.0;
    double sectionRepeatEndSeconds = 0.0;
    int sectionRepeatTotalPlays = 2;
    bool wholePieceLoop = false;
    QVector<Track> tracks;
};

struct ProjectLoadResult {
    Project project;
    QStringList warnings;
    bool recovered = false;
};

double beatsToSeconds(double beats, double tempoBpm);
double trackDurationSeconds(const Project &project, const Track &track);
double pieceDurationSeconds(const Project &project);
QByteArray saveProject(const Project &project);
ProjectLoadResult loadProject(const QByteArray &json);