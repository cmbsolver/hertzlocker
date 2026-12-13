#include "csvimport.h"
#include "project.h"

#include <QtTest>

class ProjectTests : public QObject {
    Q_OBJECT

private slots:
    void beatTimingUsesBpm();
    void pieceEndIgnoresChunkRepeatExtension();
    void projectRoundTripPreservesEditingState();
    void olderProjectsLoadChunksWithoutLabels();
    void invalidProjectRecoversValidData();
    void csvImportAppendsChunksAcrossTracks();
    void csvImportRejectsInvalidInputAtomically();
};

void ProjectTests::beatTimingUsesBpm()
{
    Project project;
    project.tempoBpm = 120.0;
    QCOMPARE(beatsToSeconds(1.0, project.tempoBpm), 0.5);
    QCOMPARE(beatsToSeconds(0.5, project.tempoBpm), 0.25);
}

void ProjectTests::pieceEndIgnoresChunkRepeatExtension()
{
    Project project;
    Track repeating;
    repeating.chunks = {{440.0, 1.0, false, true}, {660.0, 3.0, false, false}};
    Track longer;
    longer.chunks = {{220.0, 8.0, false, false}};
    project.tracks = {repeating, longer};

    QCOMPARE(trackDurationSeconds(project, project.tracks.at(0)), 2.0);
    QCOMPARE(pieceDurationSeconds(project), 4.0);
}

void ProjectTests::projectRoundTripPreservesEditingState()
{
    Project project;
    project.tempoBpm = 137.5;
    project.timeSignatureNumerator = 6;
    project.timeSignatureDenominator = 8;
    project.sampleRate = 44100;
    project.sectionRepeatEnabled = true;
    project.sectionRepeatStartSeconds = 0.25;
    project.sectionRepeatEndSeconds = 1.25;
    project.sectionRepeatTotalPlays = 3;
    project.wholePieceLoop = true;
    Track track;
    track.name = QStringLiteral("Lead");
    track.volumePercent = 72.0;
    track.pan = -0.25;
    track.muted = true;
    track.chunks = {{440.25, 1.5, false, false}, {0.0, 0.5, true, true}};
    track.chunks[0].label = QStringLiteral("Opening");
    project.tracks = {track};

    const ProjectLoadResult loaded = loadProject(saveProject(project));
    QVERIFY2(loaded.warnings.isEmpty(), qPrintable(loaded.warnings.join('\n')));
    QCOMPARE(loaded.project.tempoBpm, project.tempoBpm);
    QCOMPARE(loaded.project.timeSignatureNumerator, project.timeSignatureNumerator);
    QCOMPARE(loaded.project.timeSignatureDenominator, project.timeSignatureDenominator);
    QCOMPARE(loaded.project.sampleRate, project.sampleRate);
    QVERIFY(loaded.project.sectionRepeatEnabled);
    QCOMPARE(loaded.project.sectionRepeatStartSeconds, 0.25);
    QCOMPARE(loaded.project.sectionRepeatEndSeconds, 1.25);
    QCOMPARE(loaded.project.sectionRepeatTotalPlays, 3);
    QVERIFY(loaded.project.wholePieceLoop);
    QCOMPARE(loaded.project.tracks.at(0).name, track.name);
    QCOMPARE(loaded.project.tracks.at(0).volumePercent, track.volumePercent);
    QCOMPARE(loaded.project.tracks.at(0).pan, track.pan);
    QVERIFY(loaded.project.tracks.at(0).muted);
    QCOMPARE(loaded.project.tracks.at(0).chunks.size(), 2);
    QCOMPARE(loaded.project.tracks.at(0).chunks.at(0).frequencyHz, 440.25);
    QCOMPARE(loaded.project.tracks.at(0).chunks.at(0).label, QStringLiteral("Opening"));
    QVERIFY(loaded.project.tracks.at(0).chunks.at(1).rest);
    QVERIFY(loaded.project.tracks.at(0).chunks.at(1).repeatUntilEnd);
}

void ProjectTests::olderProjectsLoadChunksWithoutLabels()
{
    const QByteArray olderProject = R"({
        "version": 1,
        "tracks": [{
            "name": "Track 1",
            "chunks": [{"frequencyHz": 440, "beats": 1, "rest": false}]
        }]
    })";

    const ProjectLoadResult loaded = loadProject(olderProject);
    QVERIFY2(loaded.warnings.isEmpty(), qPrintable(loaded.warnings.join('\n')));
    QCOMPARE(loaded.project.tracks.size(), 1);
    QCOMPARE(loaded.project.tracks.at(0).chunks.size(), 1);
    QVERIFY(loaded.project.tracks.at(0).chunks.at(0).label.isEmpty());
}

void ProjectTests::invalidProjectRecoversValidData()
{
    const QByteArray damaged = R"({
        "version": 1,
        "tempoBpm": 120,
        "tracks": [{
            "name": "Recovered",
            "chunks": [
                {"frequencyHz": 440, "beats": 1, "rest": false},
                {"frequencyHz": "bad", "beats": -2, "rest": false}
            ]
        }]
    })";

    const ProjectLoadResult loaded = loadProject(damaged);
    QVERIFY(loaded.recovered);
    QVERIFY(!loaded.warnings.isEmpty());
    QCOMPARE(loaded.project.tracks.size(), 1);
    QCOMPARE(loaded.project.tracks.at(0).chunks.size(), 1);
    QCOMPARE(loaded.project.tracks.at(0).chunks.at(0).frequencyHz, 440.0);
}

void ProjectTests::csvImportAppendsChunksAcrossTracks()
{
    Project project;
    project.tempoBpm = 137.5;
    Track existing;
    existing.name = QStringLiteral("Existing");
    existing.volumePercent = 65.0;
    existing.chunks.append({220.0, 2.0, false, false, QStringLiteral("Keep me")});
    project.tracks.append(existing);

    const QByteArray csv = QByteArray("\xEF\xBB\xBF")
        + "track,label,beats,frequency\r\n"
          "2,\"hello, \"\"world\"\"\",1.25,440.5\r\n"
          "\r\n"
          "1,Existing track,0.5,0\r\n"
          "2,Second tone,0.75,220.25\r\n"
          "3,\"multi\nline\",2,0\r\n";
    QString error;
    QVERIFY2(importCsvIntoProject(csv, &project, &error), qPrintable(error));
    QVERIFY(error.isEmpty());

    QCOMPARE(project.tempoBpm, 137.5);
    QCOMPARE(project.tracks.size(), 3);
    QCOMPARE(project.tracks.at(0).name, QStringLiteral("Existing"));
    QCOMPARE(project.tracks.at(0).volumePercent, 65.0);
    QCOMPARE(project.tracks.at(0).chunks.size(), 2);
    QCOMPARE(project.tracks.at(0).chunks.at(0).label, QStringLiteral("Keep me"));
    QVERIFY(project.tracks.at(0).chunks.at(1).rest);
    QCOMPARE(project.tracks.at(0).chunks.at(1).beats, 0.5);
    QCOMPARE(project.tracks.at(1).name, QStringLiteral("Track 2"));
    QCOMPARE(project.tracks.at(1).chunks.size(), 2);
    QCOMPARE(project.tracks.at(1).chunks.at(0).frequencyHz, 440.5);
    QCOMPARE(project.tracks.at(1).chunks.at(0).beats, 1.25);
    QCOMPARE(project.tracks.at(1).chunks.at(0).label, QStringLiteral("hello, \"world\""));
    QCOMPARE(project.tracks.at(1).chunks.at(1).frequencyHz, 220.25);
    QCOMPARE(project.tracks.at(1).chunks.at(1).beats, 0.75);
    QCOMPARE(project.tracks.at(2).name, QStringLiteral("Track 3"));
    QCOMPARE(project.tracks.at(2).chunks.at(0).label, QStringLiteral("multi\nline"));
    QVERIFY(project.tracks.at(2).chunks.at(0).rest);

    QVERIFY2(importCsvIntoProject(QByteArray("1,No header,0.25,110.5\n"), &project, &error), qPrintable(error));
    QCOMPARE(project.tracks.at(0).chunks.size(), 3);
    QCOMPARE(project.tracks.at(0).chunks.last().label, QStringLiteral("No header"));
    QCOMPARE(project.tracks.at(0).chunks.last().frequencyHz, 110.5);
}

void ProjectTests::csvImportRejectsInvalidInputAtomically()
{
    const QList<QByteArray> invalidFiles = {
        QByteArray(),
        QByteArray("track,label,beats,frequency\n"),
        QByteArray("0,label,1,440\n"),
        QByteArray("1025,label,1,440\n"),
        QByteArray("1,label,0,440\n"),
        QByteArray("1,label,1,-1\n"),
        QByteArray("1,label,1,nan\n"),
        QByteArray("1,label,1\n"),
        QByteArray("1,\"broken,1,440\n"),
        QByteArray("1,un\"escaped,1,440\n"),
        QByteArray("1,quoted\" ,1,440\n"),
        QByteArray::fromHex("312c6c6162656c2c312cff"),
    };

    Project original;
    original.tempoBpm = 90.0;
    Track track;
    track.name = QStringLiteral("Preserved");
    track.chunks.append({440.0, 2.0, false, false, QStringLiteral("Original")});
    original.tracks.append(track);

    for (const QByteArray &csv : invalidFiles) {
        Project project = original;
        QString error;
        QVERIFY(!importCsvIntoProject(csv, &project, &error));
        QVERIFY(!error.isEmpty());
        QCOMPARE(saveProject(project), saveProject(original));
    }

    QString error;
    const QByteArray originalJson = saveProject(original);
    QVERIFY(!importCsvIntoProject(QByteArray("1,label,1,440\n2,bad,invalid,500\n"), &original, &error));
    QCOMPARE(saveProject(original), originalJson);
    QVERIFY(error.contains(QStringLiteral("Line 2")));
}

QTEST_APPLESS_MAIN(ProjectTests)
#include "test_project.moc"