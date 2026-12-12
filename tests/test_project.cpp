#include "project.h"

#include <QtTest>

class ProjectTests : public QObject {
    Q_OBJECT

private slots:
    void beatTimingUsesBpm();
    void pieceEndIgnoresChunkRepeatExtension();
    void projectRoundTripPreservesEditingState();
    void invalidProjectRecoversValidData();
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
    QVERIFY(loaded.project.tracks.at(0).chunks.at(1).rest);
    QVERIFY(loaded.project.tracks.at(0).chunks.at(1).repeatUntilEnd);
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

QTEST_APPLESS_MAIN(ProjectTests)
#include "test_project.moc"