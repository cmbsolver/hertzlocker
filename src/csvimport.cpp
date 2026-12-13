#include "csvimport.h"

#include <QLocale>
#include <QStringDecoder>

#include <cmath>
#include <utility>

namespace {

constexpr int MaximumTrackCount = 1024;
constexpr double MinimumChunkBeats = 0.001;
constexpr double MaximumChunkBeats = 1000000.0;

struct CsvRecord {
    QStringList fields;
    int line = 1;
};

struct ImportedChunk {
    int trackIndex = 0;
    Chunk chunk;
};

void setError(QString *error, const QString &message)
{
    if (error) {
        *error = message;
    }
}

bool parseRecords(const QString &text, QVector<CsvRecord> *records, QString *error)
{
    QStringList fields;
    QString field;
    bool inQuotes = false;
    bool afterQuote = false;
    bool recordStarted = false;
    int line = 1;
    int recordLine = 1;

    const auto finishRecord = [&] {
        fields.append(field);
        if (recordStarted) {
            records->append({fields, recordLine});
        }
        fields.clear();
        field.clear();
        afterQuote = false;
        recordStarted = false;
    };

    for (qsizetype index = 0; index < text.size(); ++index) {
        const QChar character = text.at(index);
        if (inQuotes) {
            if (character == QLatin1Char('"')) {
                if (index + 1 < text.size() && text.at(index + 1) == QLatin1Char('"')) {
                    field.append(QLatin1Char('"'));
                    ++index;
                } else {
                    inQuotes = false;
                    afterQuote = true;
                }
            } else if (character == QLatin1Char('\r') || character == QLatin1Char('\n')) {
                if (character == QLatin1Char('\r') && index + 1 < text.size()
                    && text.at(index + 1) == QLatin1Char('\n')) {
                    ++index;
                }
                field.append(QLatin1Char('\n'));
                ++line;
            } else {
                field.append(character);
            }
            continue;
        }

        if (afterQuote) {
            if (character == QLatin1Char(',')) {
                fields.append(field);
                field.clear();
                afterQuote = false;
                recordStarted = true;
            } else if (character == QLatin1Char('\r') || character == QLatin1Char('\n')) {
                finishRecord();
                if (character == QLatin1Char('\r') && index + 1 < text.size()
                    && text.at(index + 1) == QLatin1Char('\n')) {
                    ++index;
                }
                ++line;
                recordLine = line;
            } else if (!character.isSpace()) {
                setError(error, QStringLiteral("Line %1: unexpected character after a quoted field.").arg(line));
                return false;
            }
            continue;
        }

        if (character == QLatin1Char('"')) {
            if (!field.isEmpty()) {
                setError(error, QStringLiteral("Line %1: quote inside an unquoted field.").arg(line));
                return false;
            }
            inQuotes = true;
            recordStarted = true;
        } else if (character == QLatin1Char(',')) {
            fields.append(field);
            field.clear();
            recordStarted = true;
        } else if (character == QLatin1Char('\r') || character == QLatin1Char('\n')) {
            finishRecord();
            if (character == QLatin1Char('\r') && index + 1 < text.size()
                && text.at(index + 1) == QLatin1Char('\n')) {
                ++index;
            }
            ++line;
            recordLine = line;
        } else {
            field.append(character);
            if (!character.isSpace()) {
                recordStarted = true;
            }
        }
    }

    if (inQuotes) {
        setError(error, QStringLiteral("Line %1: unterminated quoted field.").arg(recordLine));
        return false;
    }
    if (recordStarted || !fields.isEmpty() || !field.isEmpty() || afterQuote) {
        finishRecord();
    }
    return true;
}

bool isBlankRecord(const CsvRecord &record)
{
    return record.fields.size() == 1 && record.fields.first().trimmed().isEmpty();
}

bool isHeader(const CsvRecord &record)
{
    if (record.fields.size() != 4) {
        return false;
    }
    return record.fields.at(0).trimmed().compare(QStringLiteral("track"), Qt::CaseInsensitive) == 0
        && record.fields.at(1).trimmed().compare(QStringLiteral("label"), Qt::CaseInsensitive) == 0
        && record.fields.at(2).trimmed().compare(QStringLiteral("beats"), Qt::CaseInsensitive) == 0
        && record.fields.at(3).trimmed().compare(QStringLiteral("frequency"), Qt::CaseInsensitive) == 0;
}

bool parseFiniteDouble(const QString &text, double *value)
{
    bool ok = false;
    const double parsed = QLocale::c().toDouble(text.trimmed(), &ok);
    if (!ok || !std::isfinite(parsed)) {
        return false;
    }
    *value = parsed;
    return true;
}

} // namespace

bool importCsvIntoProject(const QByteArray &csv, Project *project, QString *error)
{
    if (!project) {
        setError(error, QStringLiteral("No project is available for import."));
        return false;
    }

    QByteArray contents = csv;
    if (contents.startsWith("\xEF\xBB\xBF")) {
        contents.remove(0, 3);
    }
    QStringDecoder decoder(QStringDecoder::Utf8);
    const QString text = decoder(contents);
    if (decoder.hasError()) {
        setError(error, QStringLiteral("The CSV file is not valid UTF-8."));
        return false;
    }

    QVector<CsvRecord> records;
    if (!parseRecords(text, &records, error)) {
        return false;
    }
    while (!records.isEmpty() && isBlankRecord(records.first())) {
        records.removeFirst();
    }
    while (!records.isEmpty() && isBlankRecord(records.last())) {
        records.removeLast();
    }
    if (records.isEmpty()) {
        setError(error, QStringLiteral("The CSV file contains no chunk rows."));
        return false;
    }

    int firstDataRecord = 0;
    if (isHeader(records.first())) {
        firstDataRecord = 1;
    }
    if (firstDataRecord == records.size()) {
        setError(error, QStringLiteral("The CSV file contains a header but no chunk rows."));
        return false;
    }

    QVector<ImportedChunk> importedChunks;
    int requiredTrackCount = static_cast<int>(project->tracks.size());
    for (int recordIndex = firstDataRecord; recordIndex < records.size(); ++recordIndex) {
        const CsvRecord &record = records.at(recordIndex);
        if (isBlankRecord(record)) {
            continue;
        }
        if (record.fields.size() != 4) {
            setError(error, QStringLiteral("Line %1: expected exactly four columns (track, label, beats, frequency).")
                                .arg(record.line));
            return false;
        }

        bool trackOk = false;
        const int trackNumber = record.fields.at(0).trimmed().toInt(&trackOk);
        if (!trackOk || trackNumber < 1 || trackNumber > MaximumTrackCount) {
            setError(error, QStringLiteral("Line %1: track number must be an integer from 1 to %2.")
                                .arg(record.line).arg(MaximumTrackCount));
            return false;
        }

        double beats = 0.0;
        if (!parseFiniteDouble(record.fields.at(2), &beats)
            || beats < MinimumChunkBeats || beats > MaximumChunkBeats) {
            setError(error, QStringLiteral("Line %1: beats must be a number from %2 to %3.")
                                .arg(record.line).arg(MinimumChunkBeats).arg(MaximumChunkBeats));
            return false;
        }

        double frequency = 0.0;
        if (!parseFiniteDouble(record.fields.at(3), &frequency) || frequency < 0.0) {
            setError(error, QStringLiteral("Line %1: frequency must be a finite number greater than or equal to zero.")
                                .arg(record.line));
            return false;
        }

        const bool rest = frequency == 0.0;
        Chunk chunk;
        chunk.frequencyHz = rest ? 0.0 : frequency;
        chunk.beats = beats;
        chunk.rest = rest;
        chunk.label = record.fields.at(1);
        const int trackIndex = trackNumber - 1;
        requiredTrackCount = qMax(requiredTrackCount, trackNumber);
        importedChunks.append({trackIndex, chunk});
    }

    if (importedChunks.isEmpty()) {
        setError(error, QStringLiteral("The CSV file contains no chunk rows."));
        return false;
    }

    Project updatedProject = *project;
    while (updatedProject.tracks.size() < requiredTrackCount) {
        Track track;
        track.name = QStringLiteral("Track %1").arg(updatedProject.tracks.size() + 1);
        updatedProject.tracks.append(track);
    }
    for (const ImportedChunk &entry : importedChunks) {
        updatedProject.tracks[entry.trackIndex].chunks.append(entry.chunk);
    }
    *project = std::move(updatedProject);
    if (error) {
        error->clear();
    }
    return true;
}