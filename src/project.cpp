#include "project.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>

#include <algorithm>
#include <cmath>

namespace {

void warn(ProjectLoadResult &result, const QString &message)
{
    result.recovered = true;
    result.warnings.append(message);
}

bool finiteNumber(const QJsonValue &value, double *number)
{
    if (!value.isDouble()) {
        return false;
    }
    *number = value.toDouble();
    return std::isfinite(*number);
}

QJsonObject chunkToJson(const Chunk &chunk)
{
    return {{QStringLiteral("frequencyHz"), chunk.frequencyHz},
            {QStringLiteral("beats"), chunk.beats},
            {QStringLiteral("rest"), chunk.rest},
            {QStringLiteral("repeatUntilEnd"), chunk.repeatUntilEnd},
            {QStringLiteral("label"), chunk.label}};
}

QJsonObject trackToJson(const Track &track)
{
    QJsonArray chunks;
    for (const Chunk &chunk : track.chunks) {
        chunks.append(chunkToJson(chunk));
    }
    return {{QStringLiteral("name"), track.name},
            {QStringLiteral("chunks"), chunks},
            {QStringLiteral("volumePercent"), track.volumePercent},
            {QStringLiteral("pan"), track.pan},
            {QStringLiteral("muted"), track.muted},
            {QStringLiteral("solo"), track.solo}};
}

bool allowedDenominator(int denominator)
{
    return denominator == 1 || denominator == 2 || denominator == 4 || denominator == 8
        || denominator == 16 || denominator == 32;
}

} // namespace

double beatsToSeconds(double beats, double tempoBpm)
{
    if (!std::isfinite(beats) || !std::isfinite(tempoBpm) || tempoBpm <= 0.0) {
        return 0.0;
    }
    return beats * 60.0 / tempoBpm;
}

double trackDurationSeconds(const Project &project, const Track &track)
{
    double beats = 0.0;
    for (const Chunk &chunk : track.chunks) {
        if (std::isfinite(chunk.beats) && chunk.beats > 0.0) {
            beats += chunk.beats;
        }
    }
    return beatsToSeconds(beats, project.tempoBpm);
}

double pieceDurationSeconds(const Project &project)
{
    double duration = 0.0;
    for (const Track &track : project.tracks) {
        duration = std::max(duration, trackDurationSeconds(project, track));
    }
    return duration;
}

QByteArray saveProject(const Project &project)
{
    QJsonArray tracks;
    for (const Track &track : project.tracks) {
        tracks.append(trackToJson(track));
    }
    const QJsonObject root{{QStringLiteral("version"), project.version},
                           {QStringLiteral("tempoBpm"), project.tempoBpm},
                           {QStringLiteral("timeSignatureNumerator"), project.timeSignatureNumerator},
                           {QStringLiteral("timeSignatureDenominator"), project.timeSignatureDenominator},
                           {QStringLiteral("sampleRate"), project.sampleRate},
                           {QStringLiteral("sectionRepeatEnabled"), project.sectionRepeatEnabled},
                           {QStringLiteral("sectionRepeatStartSeconds"), project.sectionRepeatStartSeconds},
                           {QStringLiteral("sectionRepeatEndSeconds"), project.sectionRepeatEndSeconds},
                           {QStringLiteral("sectionRepeatTotalPlays"), project.sectionRepeatTotalPlays},
                           {QStringLiteral("wholePieceLoop"), project.wholePieceLoop},
                           {QStringLiteral("tracks"), tracks}};
    return QJsonDocument(root).toJson(QJsonDocument::Indented);
}

ProjectLoadResult loadProject(const QByteArray &json)
{
    ProjectLoadResult result;
    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(json, &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isObject()) {
        warn(result, QStringLiteral("The project JSON is invalid; a new empty project was opened."));
        return result;
    }

    const QJsonObject root = document.object();
    const int version = root.value(QStringLiteral("version")).toInt(-1);
    if (version != 1) {
        warn(result, QStringLiteral("Unsupported or missing project version; supported fields were recovered."));
    }

    double number = 0.0;
    if (finiteNumber(root.value(QStringLiteral("tempoBpm")), &number) && number > 0.0 && number <= 1000.0) {
        result.project.tempoBpm = number;
    } else if (root.contains(QStringLiteral("tempoBpm"))) {
        warn(result, QStringLiteral("Invalid tempo was replaced with 120 BPM."));
    }

    const int numerator = root.value(QStringLiteral("timeSignatureNumerator")).toInt(4);
    if (numerator > 0 && numerator <= 32) {
        result.project.timeSignatureNumerator = numerator;
    } else {
        warn(result, QStringLiteral("Invalid time-signature numerator was replaced with 4."));
    }
    const int denominator = root.value(QStringLiteral("timeSignatureDenominator")).toInt(4);
    if (allowedDenominator(denominator)) {
        result.project.timeSignatureDenominator = denominator;
    } else {
        warn(result, QStringLiteral("Invalid time-signature denominator was replaced with 4."));
    }

    const int sampleRate = root.value(QStringLiteral("sampleRate")).toInt(48000);
    if (sampleRate >= 8000 && sampleRate <= 384000) {
        result.project.sampleRate = sampleRate;
    } else {
        warn(result, QStringLiteral("Invalid sample rate was replaced with 48 kHz."));
    }

    result.project.sectionRepeatEnabled = root.value(QStringLiteral("sectionRepeatEnabled")).toBool(false);
    result.project.wholePieceLoop = root.value(QStringLiteral("wholePieceLoop")).toBool(false);
    if (finiteNumber(root.value(QStringLiteral("sectionRepeatStartSeconds")), &number) && number >= 0.0) {
        result.project.sectionRepeatStartSeconds = number;
    } else if (root.contains(QStringLiteral("sectionRepeatStartSeconds"))) {
        warn(result, QStringLiteral("Invalid section-repeat start was reset."));
    }
    if (finiteNumber(root.value(QStringLiteral("sectionRepeatEndSeconds")), &number) && number >= 0.0) {
        result.project.sectionRepeatEndSeconds = number;
    } else if (root.contains(QStringLiteral("sectionRepeatEndSeconds"))) {
        warn(result, QStringLiteral("Invalid section-repeat end was reset."));
    }
    const int repeatPlays = root.value(QStringLiteral("sectionRepeatTotalPlays")).toInt(2);
    if (repeatPlays >= 1 && repeatPlays <= 1000) {
        result.project.sectionRepeatTotalPlays = repeatPlays;
    } else {
        warn(result, QStringLiteral("Invalid section-repeat count was reset to 2."));
    }

    const QJsonValue tracksValue = root.value(QStringLiteral("tracks"));
    if (!tracksValue.isArray()) {
        warn(result, QStringLiteral("Missing or invalid track list; available project data was recovered."));
        return result;
    }

    if (result.project.sectionRepeatEnabled
        && result.project.sectionRepeatEndSeconds <= result.project.sectionRepeatStartSeconds) {
        warn(result, QStringLiteral("Invalid section-repeat region was disabled."));
        result.project.sectionRepeatEnabled = false;
    }

    const QJsonArray tracks = tracksValue.toArray();
    for (qsizetype trackIndex = 0; trackIndex < tracks.size(); ++trackIndex) {
        if (!tracks.at(trackIndex).isObject()) {
            warn(result, QStringLiteral("Skipped invalid track %1.").arg(trackIndex + 1));
            continue;
        }
        const QJsonObject object = tracks.at(trackIndex).toObject();
        Track track;
        track.name = object.value(QStringLiteral("name")).toString(
            QStringLiteral("Track %1").arg(trackIndex + 1));
        if (finiteNumber(object.value(QStringLiteral("volumePercent")), &number)
            && number >= 0.0 && number <= 100.0) {
            track.volumePercent = number;
        } else if (object.contains(QStringLiteral("volumePercent"))) {
            warn(result, QStringLiteral("Invalid volume on track %1 was reset.").arg(trackIndex + 1));
        }
        if (finiteNumber(object.value(QStringLiteral("pan")), &number)
            && number >= -1.0 && number <= 1.0) {
            track.pan = number;
        } else if (object.contains(QStringLiteral("pan"))) {
            warn(result, QStringLiteral("Invalid pan on track %1 was reset.").arg(trackIndex + 1));
        }
        track.muted = object.value(QStringLiteral("muted")).toBool(false);
        track.solo = object.value(QStringLiteral("solo")).toBool(false);

        const QJsonValue chunksValue = object.value(QStringLiteral("chunks"));
        if (!chunksValue.isArray()) {
            warn(result, QStringLiteral("Missing chunks on track %1; an empty track was recovered.").arg(trackIndex + 1));
        } else {
            const QJsonArray chunks = chunksValue.toArray();
            for (qsizetype chunkIndex = 0; chunkIndex < chunks.size(); ++chunkIndex) {
                if (!chunks.at(chunkIndex).isObject()) {
                    warn(result, QStringLiteral("Skipped invalid chunk %1 on track %2.")
                                    .arg(chunkIndex + 1).arg(trackIndex + 1));
                    continue;
                }
                const QJsonObject chunkObject = chunks.at(chunkIndex).toObject();
                Chunk chunk;
                if (chunkObject.value(QStringLiteral("label")).isString()) {
                    chunk.label = chunkObject.value(QStringLiteral("label")).toString();
                } else if (chunkObject.contains(QStringLiteral("label"))) {
                    warn(result, QStringLiteral("Invalid label on chunk %1 on track %2 was ignored.")
                                    .arg(chunkIndex + 1).arg(trackIndex + 1));
                }
                chunk.rest = chunkObject.value(QStringLiteral("rest")).toBool(false);
                if (finiteNumber(chunkObject.value(QStringLiteral("beats")), &number) && number > 0.0) {
                    chunk.beats = number;
                } else {
                    warn(result, QStringLiteral("Skipped chunk with invalid duration on track %1.").arg(trackIndex + 1));
                    continue;
                }
                if (!chunk.rest) {
                    if (finiteNumber(chunkObject.value(QStringLiteral("frequencyHz")), &number) && number > 0.0) {
                        chunk.frequencyHz = number;
                    } else {
                        warn(result, QStringLiteral("Skipped chunk with invalid frequency on track %1.").arg(trackIndex + 1));
                        continue;
                    }
                }
                chunk.repeatUntilEnd = chunkObject.value(QStringLiteral("repeatUntilEnd")).toBool(false);
                track.chunks.append(chunk);
            }
        }
        result.project.tracks.append(track);
    }
    return result;
}