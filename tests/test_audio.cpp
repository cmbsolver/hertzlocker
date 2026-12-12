#include "audio.h"

#include <QFileInfo>
#include <QtTest>

#include <algorithm>
#include <cmath>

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
    void mp3ExportReportsAvailability();
};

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

void AudioTests::mp3ExportReportsAvailability()
{
    Project project;
    Track track;
    track.chunks = {{440.0, 1.0, false, false}};
    project.tracks = {track};
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString path = directory.filePath(QStringLiteral("tone.mp3"));
    QString error;
    const bool exported = exportMp3(project, path, {0.0, 0.1, 48000, 2, -1.0, -1.0, 1}, 192, &error);
    if (mp3EncodingAvailable()) {
        QVERIFY2(exported, qPrintable(error));
        QVERIFY(QFileInfo::exists(path));
        QVERIFY(QFileInfo(path).size() > 0);
    } else {
        QVERIFY(!exported);
        QVERIFY(error.contains(QStringLiteral("LAME")));
        QVERIFY(!QFileInfo::exists(path));
    }
}

QTEST_APPLESS_MAIN(AudioTests)
#include "test_audio.moc"