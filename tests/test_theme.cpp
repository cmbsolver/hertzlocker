#include "mainwindow.h"
#include "inspectiondialog.h"
#include "spectrumdialog.h"
#include "theme.h"
#include "timeline.h"

#include <QAction>
#include <QApplication>
#include <QComboBox>
#include <QContextMenuEvent>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFile>
#include <QFileDialog>
#include <QImage>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMouseEvent>
#include <QMessageBox>
#include <QMenuBar>
#include <QPalette>
#include <QPushButton>
#include <QProgressDialog>
#include <QRegularExpression>
#include <QSettings>
#include <QScrollArea>
#include <QScrollBar>
#include <QSlider>
#include <QStyle>
#include <QTemporaryDir>
#include <QTimer>
#include <QTabWidget>
#include <QtTest>
#include <QWheelEvent>

#include <algorithm>
#include <cmath>
#include <numbers>

namespace {

void appendWaveU16(QByteArray &bytes, quint16 value)
{
    bytes.append(static_cast<char>(value & 0xff));
    bytes.append(static_cast<char>((value >> 8) & 0xff));
}

void appendWaveU32(QByteArray &bytes, quint32 value)
{
    for (int index = 0; index < 4; ++index) {
        bytes.append(static_cast<char>((value >> (index * 8)) & 0xff));
    }
}

QString writeSpectrumFixture(QTemporaryDir &directory)
{
    constexpr int sampleRate = 8192;
    constexpr int frameCount = sampleRate * 2;
    QByteArray data;
    data.reserve(frameCount * 2);
    for (int frame = 0; frame < frameCount; ++frame) {
        const double sample = 0.5 * std::sin(2.0 * std::numbers::pi * 440.0 * frame / sampleRate);
        const qint16 pcm = static_cast<qint16>(std::lrint(sample * 32767.0));
        appendWaveU16(data, static_cast<quint16>(pcm));
    }
    QByteArray body("WAVEfmt ", 8);
    appendWaveU32(body, 16);
    appendWaveU16(body, 1);
    appendWaveU16(body, 1);
    appendWaveU32(body, sampleRate);
    appendWaveU32(body, sampleRate * 2);
    appendWaveU16(body, 2);
    appendWaveU16(body, 16);
    body.append("data", 4);
    appendWaveU32(body, static_cast<quint32>(data.size()));
    body.append(data);
    QByteArray wave("RIFF", 4);
    appendWaveU32(wave, static_cast<quint32>(body.size()));
    wave.append(body);
    const QString path = directory.filePath(QStringLiteral("spectrum-tone.wav"));
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly) || file.write(wave) != wave.size()) {
        return {};
    }
    return path;
}

} // namespace

class ThemeTests : public QObject {
    Q_OBJECT

private slots:
    void preferenceLoadsAndPaletteSwitches();
    void invalidPreferenceFallsBackToSystem();
    void menuSwitchesThemeWithoutDirtyingProject();
    void timelineColorsAdaptToPalette();
    void timelineVolumeReadoutsUpdate();
    void timelineChunkDragShowsInsertionFeedback();
    void actionButtonsHaveIconsTooltipsAndAccessibleNames();
    void mainWindowCanEditTrackAndChunkLabels();
    void mainWindowCanChooseChunkTrackAndAddFromTrackMenu();
    void mainWindowCanImportCsv();
    void transportButtonsNavigateMarkerAndRefreshIcons();
    void mainWindowExportsWavWithProgressAndCancellation();
    void mainWindowOpensSpectrumAnalyzer();
    void audioInspectionDisplaysViewsAndSynchronizesTransport();
    void audioInspectionSelectsChannelsAndExportsPdfReport();
    void audioInspectionStacksChannelsVertically();
    void audioInspectionCancelsPendingPhaseWhenReturningToChannels();
    void audioInspectionHandlesEmptyAndLowRateBuffers();
    void mainWindowOpensAudioInspection();
};

void ThemeTests::preferenceLoadsAndPaletteSwitches()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    settings.setValue(QStringLiteral("appearance/theme"), QStringLiteral("dark"));

    auto &application = *qobject_cast<QApplication *>(QCoreApplication::instance());
    const QString systemStyle = application.style()->objectName();
    ThemeController controller(application, settings);
    QCOMPARE(controller.appearance(), ThemeController::Appearance::Dark);
    QCOMPARE(application.style()->objectName().toLower(), QStringLiteral("fusion"));
    QVERIFY(application.palette().color(QPalette::Window).lightness() < 128);

    controller.setAppearance(ThemeController::Appearance::Light);
    QCOMPARE(settings.value(QStringLiteral("appearance/theme")).toString(), QStringLiteral("light"));
    QVERIFY(application.palette().color(QPalette::Window).lightness() > 200);

    controller.setAppearance(ThemeController::Appearance::System);
    QCOMPARE(application.style()->objectName(), systemStyle);
}

void ThemeTests::invalidPreferenceFallsBackToSystem()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    settings.setValue(QStringLiteral("appearance/theme"), QStringLiteral("ultraviolet"));

    auto &application = *qobject_cast<QApplication *>(QCoreApplication::instance());
    const QString systemStyle = application.style()->objectName();
    ThemeController controller(application, settings);
    QCOMPARE(controller.appearance(), ThemeController::Appearance::System);
    QCOMPARE(settings.value(QStringLiteral("appearance/theme")).toString(), QStringLiteral("system"));
    QCOMPARE(application.style()->objectName(), systemStyle);
}

void ThemeTests::menuSwitchesThemeWithoutDirtyingProject()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    settings.setValue(QStringLiteral("appearance/theme"), QStringLiteral("system"));

    auto &application = *qobject_cast<QApplication *>(QCoreApplication::instance());
    ThemeController controller(application, settings);
    MainWindow window(controller);
    window.show();
    QCoreApplication::processEvents();

    auto *appearanceMenu = window.findChild<QMenu *>(QStringLiteral("appearanceMenu"));
    auto *systemAction = window.findChild<QAction *>(QStringLiteral("appearanceSystem"));
    auto *lightAction = window.findChild<QAction *>(QStringLiteral("appearanceLight"));
    auto *darkAction = window.findChild<QAction *>(QStringLiteral("appearanceDark"));
    QVERIFY(appearanceMenu);
    QVERIFY(systemAction);
    QVERIFY(lightAction);
    QVERIFY(darkAction);
    QVERIFY(systemAction->isChecked());

    darkAction->trigger();
    QCOMPARE(controller.appearance(), ThemeController::Appearance::Dark);
    QVERIFY(darkAction->isChecked());
    QVERIFY(!systemAction->isChecked());
    QVERIFY(!lightAction->isChecked());

    bool unsavedPromptShown = false;
    QTimer watchdog;
    watchdog.setSingleShot(true);
    connect(&watchdog, &QTimer::timeout, &window, [&unsavedPromptShown] {
        if (QWidget *modal = QApplication::activeModalWidget()) {
            unsavedPromptShown = true;
            modal->close();
        }
    });
    watchdog.start();
    const bool closed = window.close();
    watchdog.stop();
    QVERIFY(closed);
    QVERIFY(!unsavedPromptShown);

    controller.setAppearance(ThemeController::Appearance::System);
}

void ThemeTests::timelineColorsAdaptToPalette()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);

    auto &application = *qobject_cast<QApplication *>(QCoreApplication::instance());
    ThemeController controller(application, settings);
    TimelineWidget timeline;
    Project project;
    Track track;
    track.chunks = {{440.0, 1.0, false, false}};
    project.tracks = {track};
    timeline.setProject(project);
    timeline.show();

    const auto renderedToneColor = [&timeline] {
        QCoreApplication::processEvents();
        QImage image(timeline.size(), QImage::Format_ARGB32_Premultiplied);
        image.fill(Qt::transparent);
        timeline.render(&image);
        return image.pixelColor(260, 42);
    };

    controller.setAppearance(ThemeController::Appearance::Light);
    const QColor lightTone = renderedToneColor();
    QCOMPARE(lightTone, QColor(42, 101, 154));
    controller.setAppearance(ThemeController::Appearance::Dark);
    const QColor darkTone = renderedToneColor();
    QCOMPARE(darkTone, QColor(47, 118, 170));
    QVERIFY(lightTone != darkTone);

    controller.setAppearance(ThemeController::Appearance::System);
}

void ThemeTests::timelineVolumeReadoutsUpdate()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);

    auto &application = *qobject_cast<QApplication *>(QCoreApplication::instance());
    ThemeController controller(application, settings);
    controller.setAppearance(ThemeController::Appearance::Light);

    TimelineWidget timeline;
    Project project;
    Track firstTrack;
    firstTrack.volumePercent = 0.0;
    firstTrack.pan = -1.0;
    firstTrack.chunks = {{440.0, 1.0, false, false}};
    Track secondTrack;
    secondTrack.volumePercent = 12.3;
    secondTrack.pan = 0.25;
    project.tracks = {firstTrack, secondTrack};
    timeline.setProject(project);
    timeline.show();
    QCoreApplication::processEvents();

    auto *volumeSlider = timeline.findChild<QSlider *>(QStringLiteral("trackVolumeSlider_0"));
    auto *volumeValue = timeline.findChild<QDoubleSpinBox *>(QStringLiteral("trackVolumeValue_0"));
    auto *panSlider = timeline.findChild<QSlider *>(QStringLiteral("trackPanSlider_1"));
    auto *panValue = timeline.findChild<QDoubleSpinBox *>(QStringLiteral("trackPanValue_1"));
    QVERIFY(volumeSlider);
    QVERIFY(volumeValue);
    QVERIFY(panSlider);
    QVERIFY(panValue);
    QCOMPARE(volumeValue->value(), 0.0);
    QCOMPARE(volumeValue->decimals(), 1);
    QCOMPARE(panValue->value(), 0.25);

    connect(&timeline, &TimelineWidget::trackVolumeChanged, &timeline,
            [&project, &timeline](int trackIndex, double volumePercent) {
                project.tracks[trackIndex].volumePercent = volumePercent;
                timeline.setProject(project);
            });
    connect(&timeline, &TimelineWidget::trackPanChanged, &timeline,
            [&project, &timeline](int trackIndex, double pan) {
                project.tracks[trackIndex].pan = pan;
                timeline.setProject(project);
            });

    volumeSlider->setValue(1000);
    QCOMPARE(project.tracks.at(0).volumePercent, 100.0);
    QCOMPARE(volumeValue->value(), 100.0);
    volumeSlider->setValue(0);
    QCOMPARE(project.tracks.at(0).volumePercent, 0.0);
    volumeValue->setValue(37.5);
    QCOMPARE(project.tracks.at(0).volumePercent, 37.5);
    QCOMPARE(volumeSlider->value(), 375);

    panSlider->setValue(-1000);
    QCOMPARE(project.tracks.at(1).pan, -1.0);
    QCOMPARE(panValue->value(), -1.0);
    panSlider->setValue(1000);
    QCOMPARE(project.tracks.at(1).pan, 1.0);
    panValue->setValue(-0.25);
    QCOMPARE(project.tracks.at(1).pan, -0.25);
    QCOMPARE(panSlider->value(), -250);

    panValue->setFocus();
    QTest::keyClick(panValue, Qt::Key_A, Qt::ControlModifier);
    QTest::keyClicks(panValue, "-0.75");
    QTest::keyClick(panValue, Qt::Key_Return);
    QCOMPARE(project.tracks.at(1).pan, -0.75);
    QCOMPARE(panSlider->value(), -750);

    volumeValue->setFocus();
    QTest::keyClick(volumeValue, Qt::Key_A, Qt::ControlModifier);
    QTest::keyClicks(volumeValue, "42.3");
    QTest::keyClick(volumeValue, Qt::Key_Return);
    QCOMPARE(project.tracks.at(0).volumePercent, 42.3);
    QCOMPARE(volumeSlider->value(), 423);

    QSlider *firstSlider = volumeSlider;
    volumeValue->clearFocus();
    project.tracks[0].volumePercent = 51.2;
    timeline.setProject(project);
    QCOMPARE(timeline.findChild<QSlider *>(QStringLiteral("trackVolumeSlider_0")), firstSlider);
    QCOMPARE(volumeSlider->value(), 512);
    QCOMPARE(volumeValue->value(), 51.2);

    project.tracks.removeAt(0);
    timeline.setProject(project);
    QCOMPARE(timeline.findChild<QSlider *>(QStringLiteral("trackVolumeSlider_0")), firstSlider);
    QVERIFY(!timeline.findChild<QSlider *>(QStringLiteral("trackVolumeSlider_1")));
    firstSlider->setValue(800);
    QCOMPARE(project.tracks.at(0).volumePercent, 80.0);

    QSignalSpy positionSpy(&timeline, &TimelineWidget::positionChanged);
    QTest::mouseClick(&timeline, Qt::LeftButton, Qt::NoModifier, QPoint(360, 45));
    QCOMPARE(positionSpy.size(), 1);
    QCOMPARE(positionSpy.takeFirst().at(0).toDouble(), 1.0);

    controller.setAppearance(ThemeController::Appearance::System);
}

void ThemeTests::timelineChunkDragShowsInsertionFeedback()
{
    TimelineWidget timeline;
    Project project;
    Track source;
    source.name = QStringLiteral("Source");
    source.chunks = {{440.0, 1.0, false, false, QStringLiteral("A")},
                     {660.0, 2.0, false, false, QStringLiteral("B")}};
    Track destination;
    destination.name = QStringLiteral("Destination");
    destination.chunks = {{330.0, 1.0, false, false, QStringLiteral("C")}};
    project.tracks = {source, destination};
    timeline.setProject(project);
    timeline.show();
    QCoreApplication::processEvents();

    const auto renderTimeline = [&timeline] {
        QCoreApplication::processEvents();
        QImage image(timeline.size(), QImage::Format_ARGB32_Premultiplied);
        image.fill(Qt::transparent);
        timeline.render(&image);
        return image;
    };
    const QImage beforeDrag = renderTimeline();
    QSignalSpy moveSpy(&timeline, &TimelineWidget::chunkMoved);

    const auto sendMouseEvent = [&timeline](QEvent::Type type, const QPoint &point,
                                             Qt::MouseButton button, Qt::MouseButtons buttons) {
        const QPointF localPosition(point);
        const QPointF globalPosition(timeline.mapToGlobal(point));
        QMouseEvent event(type, localPosition, globalPosition, button, buttons, Qt::NoModifier);
        QApplication::sendEvent(&timeline, &event);
    };

    sendMouseEvent(QEvent::MouseButtonPress, QPoint(270, 64), Qt::LeftButton, Qt::LeftButton);
    sendMouseEvent(QEvent::MouseMove, QPoint(340, 136), Qt::NoButton, Qt::LeftButton);
    const QImage withInsertionFeedback = renderTimeline();
    QVERIFY(withInsertionFeedback != beforeDrag);
    QVERIFY(withInsertionFeedback.pixelColor(900, 102) != beforeDrag.pixelColor(900, 102));
    sendMouseEvent(QEvent::MouseButtonRelease, QPoint(340, 136), Qt::LeftButton, Qt::NoButton);
    QCOMPARE(moveSpy.size(), 1);
    const QList<QVariant> crossTrackMove = moveSpy.takeFirst();
    QCOMPARE(crossTrackMove.at(0).toInt(), 0);
    QCOMPARE(crossTrackMove.at(1).toInt(), 0);
    QCOMPARE(crossTrackMove.at(2).toInt(), 1);
    QCOMPARE(crossTrackMove.at(3).toInt(), 1);

    sendMouseEvent(QEvent::MouseButtonPress, QPoint(270, 64), Qt::LeftButton, Qt::LeftButton);
    sendMouseEvent(QEvent::MouseMove, QPoint(450, 64), Qt::NoButton, Qt::LeftButton);
    sendMouseEvent(QEvent::MouseButtonRelease, QPoint(450, 64), Qt::LeftButton, Qt::NoButton);
    QCOMPARE(moveSpy.size(), 1);
    const QList<QVariant> reorder = moveSpy.takeFirst();
    QCOMPARE(reorder.at(0).toInt(), 0);
    QCOMPARE(reorder.at(1).toInt(), 0);
    QCOMPARE(reorder.at(2).toInt(), 0);
    QCOMPARE(reorder.at(3).toInt(), 2);

    sendMouseEvent(QEvent::MouseButtonPress, QPoint(270, 64), Qt::LeftButton, Qt::LeftButton);
    sendMouseEvent(QEvent::MouseMove, QPoint(450, 20), Qt::NoButton, Qt::LeftButton);
    sendMouseEvent(QEvent::MouseButtonRelease, QPoint(450, 20), Qt::LeftButton, Qt::NoButton);
    QCOMPARE(moveSpy.size(), 0);
}

void ThemeTests::mainWindowCanEditTrackAndChunkLabels()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);

    auto &application = *qobject_cast<QApplication *>(QCoreApplication::instance());
    ThemeController controller(application, settings);
    MainWindow window(controller);
    window.show();
    QCoreApplication::processEvents();

    auto *timeline = window.findChild<TimelineWidget *>();
    auto *newChunkButton = window.findChild<QPushButton *>(QStringLiteral("newChunkButton"));
    QVERIFY(timeline);
    QVERIFY(newChunkButton);

    QString dialogError;
    QTimer::singleShot(0, &window, [&dialogError] {
        auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
        auto *label = dialog ? dialog->findChild<QLineEdit *>(QStringLiteral("chunkLabelEdit")) : nullptr;
        auto *duration = dialog ? dialog->findChild<QDoubleSpinBox *>(QStringLiteral("chunkDurationEdit")) : nullptr;
        auto *buttons = dialog ? dialog->findChild<QDialogButtonBox *>() : nullptr;
        auto *accept = buttons ? buttons->button(QDialogButtonBox::Ok) : nullptr;
        auto *cancel = buttons ? buttons->button(QDialogButtonBox::Cancel) : nullptr;
        if (!dialog || !label || !duration || !accept || !cancel) {
            dialogError = QStringLiteral("New-chunk dialog controls were not available.");
            if (dialog) {
                dialog->reject();
            }
            return;
        }
        if (accept->icon().isNull() || accept->toolTip().isEmpty() || accept->accessibleName().isEmpty()
            || cancel->icon().isNull() || cancel->toolTip().isEmpty() || cancel->accessibleName().isEmpty()) {
            dialogError = QStringLiteral("New-chunk dialog buttons are missing icons or descriptions.");
            dialog->reject();
            return;
        }
        label->setText(QStringLiteral("Intro"));
        duration->setValue(4.0);
        buttons->button(QDialogButtonBox::Ok)->click();
    });
    QTest::mouseClick(newChunkButton, Qt::LeftButton);
    QVERIFY2(dialogError.isEmpty(), qPrintable(dialogError));
    QCoreApplication::processEvents();

    const auto renderTimeline = [timeline] {
        QCoreApplication::processEvents();
        QImage image(timeline->size(), QImage::Format_ARGB32_Premultiplied);
        image.fill(Qt::transparent);
        timeline->render(&image);
        return image;
    };
    const QImage initialChunk = renderTimeline();

    const auto answerDialog = [&window, timeline, &dialogError](const QString &labelText, bool accept, bool rename) {
        dialogError.clear();
        QTimer::singleShot(0, &window, [&window, &dialogError, labelText, accept, rename] {
            QWidget *modal = QApplication::activeModalWidget();
            if (rename) {
                auto *input = qobject_cast<QInputDialog *>(modal);
                if (!input) {
                    dialogError = QStringLiteral("Track rename dialog was not available.");
                    return;
                }
                input->setTextValue(labelText);
                if (accept) {
                    input->accept();
                } else {
                    input->reject();
                }
                return;
            }
            auto *dialog = qobject_cast<QDialog *>(modal);
            auto *label = dialog ? dialog->findChild<QLineEdit *>(QStringLiteral("chunkLabelEdit")) : nullptr;
            auto *buttons = dialog ? dialog->findChild<QDialogButtonBox *>() : nullptr;
            auto *acceptButton = buttons ? buttons->button(QDialogButtonBox::Ok) : nullptr;
            auto *cancelButton = buttons ? buttons->button(QDialogButtonBox::Cancel) : nullptr;
            if (!dialog || !label || !acceptButton || !cancelButton) {
                dialogError = QStringLiteral("Chunk edit dialog controls were not available.");
                if (dialog) {
                    dialog->reject();
                }
                return;
            }
            if (acceptButton->icon().isNull() || acceptButton->toolTip().isEmpty()
                || acceptButton->accessibleName().isEmpty() || cancelButton->icon().isNull()
                || cancelButton->toolTip().isEmpty() || cancelButton->accessibleName().isEmpty()) {
                dialogError = QStringLiteral("Chunk edit buttons are missing icons or descriptions.");
                dialog->reject();
                return;
            }
            label->setText(labelText);
            if (accept && buttons->button(QDialogButtonBox::Ok)) {
                buttons->button(QDialogButtonBox::Ok)->click();
            } else {
                dialog->reject();
            }
        });
        if (rename) {
            timeline->trackRenameRequested(0);
        } else {
            timeline->chunkEditRequested(0, 0);
        }
    };

    QImage beforeCancelledEdit = renderTimeline();
    answerDialog(QStringLiteral("Cancelled"), false, false);
    QVERIFY2(dialogError.isEmpty(), qPrintable(dialogError));
    QCOMPARE(renderTimeline(), beforeCancelledEdit);

    answerDialog(QStringLiteral("Verse"), true, false);
    QVERIFY2(dialogError.isEmpty(), qPrintable(dialogError));
    QVERIFY(renderTimeline() != initialChunk);

    const QImage originalTrackName = renderTimeline().copy(QRect(0, 28, 230, 28));
    answerDialog(QStringLiteral("Cancelled"), false, true);
    QVERIFY2(dialogError.isEmpty(), qPrintable(dialogError));
    QCOMPARE(renderTimeline().copy(QRect(0, 28, 230, 28)), originalTrackName);

    answerDialog(QStringLiteral("Bass"), true, true);
    QVERIFY2(dialogError.isEmpty(), qPrintable(dialogError));
    QVERIFY(renderTimeline().copy(QRect(0, 28, 230, 28)) != originalTrackName);
}

void ThemeTests::mainWindowCanChooseChunkTrackAndAddFromTrackMenu()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);

    auto &application = *qobject_cast<QApplication *>(QCoreApplication::instance());
    ThemeController controller(application, settings);
    MainWindow window(controller);
    window.show();
    QCoreApplication::processEvents();

    auto *timeline = window.findChild<TimelineWidget *>();
    auto *newChunkButton = window.findChild<QPushButton *>(QStringLiteral("newChunkButton"));
    auto *addTrackButton = window.findChild<QPushButton *>(QStringLiteral("addTrackButton"));
    QVERIFY(timeline);
    QVERIFY(newChunkButton);
    QVERIFY(addTrackButton);

    QString dialogError;
    QTimer::singleShot(0, &window, [&dialogError] {
        auto *input = qobject_cast<QInputDialog *>(QApplication::activeModalWidget());
        if (!input) {
            dialogError = QStringLiteral("Add-track dialog was not available.");
            return;
        }
        input->setTextValue(QStringLiteral("Track 1"));
        input->accept();
    });
    QTest::mouseClick(addTrackButton, Qt::LeftButton);
    QVERIFY2(dialogError.isEmpty(), qPrintable(dialogError));
    QCoreApplication::processEvents();

    const auto renderTimeline = [timeline] {
        QCoreApplication::processEvents();
        QImage image(timeline->size(), QImage::Format_ARGB32_Premultiplied);
        image.fill(Qt::transparent);
        timeline->render(&image);
        return image;
    };

    const auto answerChunkDialog = [&window, &dialogError](int expectedDefault, int selectedTrack,
                                                            const QString &labelText, bool accept) {
        QTimer::singleShot(0, &window, [&dialogError, expectedDefault, selectedTrack, labelText, accept] {
            auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
            auto *selector = dialog ? dialog->findChild<QComboBox *>(QStringLiteral("chunkTrackSelector")) : nullptr;
            auto *label = dialog ? dialog->findChild<QLineEdit *>(QStringLiteral("chunkLabelEdit")) : nullptr;
            auto *duration = dialog ? dialog->findChild<QDoubleSpinBox *>(QStringLiteral("chunkDurationEdit")) : nullptr;
            auto *buttons = dialog ? dialog->findChild<QDialogButtonBox *>() : nullptr;
            if (!dialog || !selector || !label || !duration || !buttons || selector->count() != 2
                || selector->currentIndex() != expectedDefault
                || selector->itemData(0).toInt() != 0 || selector->itemData(1).toInt() != 1) {
                dialogError = QStringLiteral("New-chunk destination controls were not set up correctly.");
                if (dialog) {
                    dialog->reject();
                }
                return;
            }
            selector->setCurrentIndex(selectedTrack);
            label->setText(labelText);
            duration->setValue(labelText == QStringLiteral("Context") ? 2.0 : 1.0);
            if (accept && buttons->button(QDialogButtonBox::Ok)) {
                buttons->button(QDialogButtonBox::Ok)->click();
            } else {
                dialog->reject();
            }
        });
    };

    answerChunkDialog(1, 0, QStringLiteral("Selected"), true);
    QTest::mouseClick(newChunkButton, Qt::LeftButton);
    QVERIFY2(dialogError.isEmpty(), qPrintable(dialogError));
    const QImage afterToolbarChunk = renderTimeline();

    auto addChunkFromTrackMenu = [&](int trackIndex, int selectedTrack, const QString &labelText, bool accept) {
        dialogError.clear();
        QTimer::singleShot(0, &window, [&, trackIndex, selectedTrack, labelText, accept] {
            auto *menu = qobject_cast<QMenu *>(QApplication::activePopupWidget());
            if (!menu) {
                for (QWidget *widget : QApplication::topLevelWidgets()) {
                    auto *candidate = qobject_cast<QMenu *>(widget);
                    if (candidate && candidate->isVisible()) {
                        menu = candidate;
                        break;
                    }
                }
            }
            QAction *addAction = menu ? menu->findChild<QAction *>(QStringLiteral("addChunkToTrackAction")) : nullptr;
            if (!menu || !addAction) {
                dialogError = QStringLiteral("Track context menu did not offer Add chunk.");
                if (menu) {
                    menu->close();
                }
                return;
            }
            answerChunkDialog(trackIndex, selectedTrack, labelText, accept);
            QTest::mouseClick(menu, Qt::LeftButton, Qt::NoModifier, menu->actionGeometry(addAction).center());
        });
        const QPoint point(180, 28 + trackIndex * 72 + 36);
        QTimer watchdog;
        watchdog.setSingleShot(true);
        connect(&watchdog, &QTimer::timeout, &window, [&dialogError] {
            dialogError = QStringLiteral("Track context menu did not close.");
            if (QWidget *popup = QApplication::activePopupWidget()) {
                popup->close();
            }
            if (QWidget *modal = QApplication::activeModalWidget()) {
                modal->close();
            }
        });
        watchdog.start(3000);
        QContextMenuEvent event(QContextMenuEvent::Mouse, point, timeline->mapToGlobal(point));
        QApplication::sendEvent(timeline, &event);
        watchdog.stop();
    };

    addChunkFromTrackMenu(1, 1, QStringLiteral("Cancelled"), false);
    QVERIFY2(dialogError.isEmpty(), qPrintable(dialogError));
    QCOMPARE(renderTimeline(), afterToolbarChunk);

    addChunkFromTrackMenu(0, 0, QStringLiteral("Context"), true);
    QVERIFY2(dialogError.isEmpty(), qPrintable(dialogError));
    const QImage beforeReorder = renderTimeline();

    timeline->chunkMoved(0, 0, 0, 2);
    const QImage afterReorder = renderTimeline();
    QVERIFY(afterReorder != beforeReorder);
    timeline->chunkMoved(0, 0, 0, 0);
    QCOMPARE(renderTimeline(), afterReorder);

    timeline->chunkMoved(0, 0, 1, 0);
    const QImage afterCrossTrackMove = renderTimeline();
    const QColor toneColor = timeline->palette().color(QPalette::Window).lightness() < 128
        ? QColor(47, 118, 170) : QColor(42, 101, 154);
    QCOMPARE(afterCrossTrackMove.pixelColor(260, 58), toneColor);
    QCOMPARE(afterCrossTrackMove.pixelColor(320, 58), timeline->palette().base().color());
    QCOMPARE(afterCrossTrackMove.pixelColor(320, 130), toneColor);
    QCOMPARE(afterCrossTrackMove.pixelColor(370, 130), timeline->palette().alternateBase().color());
}

void ThemeTests::mainWindowCanImportCsv()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);

    const QString validPath = directory.filePath(QStringLiteral("chunks.csv"));
    QFile validFile(validPath);
    QVERIFY(validFile.open(QIODevice::WriteOnly));
    const QByteArray validCsv = QByteArray("track,label,beats,frequency\n")
        + "2,Second track,1.5,440.25\n1,Rest,0.5,0\n";
    QCOMPARE(validFile.write(validCsv), validCsv.size());
    validFile.close();

    const QString invalidPath = directory.filePath(QStringLiteral("invalid.csv"));
    QFile invalidFile(invalidPath);
    QVERIFY(invalidFile.open(QIODevice::WriteOnly));
    const QByteArray invalidCsv = QByteArray("3,Would be created,1,220\n1,Bad duration,0,440\n");
    QCOMPARE(invalidFile.write(invalidCsv), invalidCsv.size());
    invalidFile.close();

    auto &application = *qobject_cast<QApplication *>(QCoreApplication::instance());
    ThemeController controller(application, settings);
    MainWindow window(controller);
    window.show();
    QCoreApplication::processEvents();

    QAction *importAction = window.findChild<QAction *>(QStringLiteral("importCsvAction"));
    auto *timeline = window.findChild<TimelineWidget *>();
    QVERIFY(importAction);
    QVERIFY(timeline);

    QString dialogError;
    const auto importUsingFileDialog = [&](const QString &path, bool accept, bool expectError) {
        dialogError.clear();
        QTimer::singleShot(0, &window, [&window, &dialogError, path, accept, expectError] {
            auto *dialog = qobject_cast<QFileDialog *>(QApplication::activeModalWidget());
            if (!dialog) {
                dialogError = QStringLiteral("CSV file dialog was not available.");
                return;
            }
            dialog->selectFile(path);
            if (expectError) {
                QTimer::singleShot(0, &window, [&dialogError] {
                    auto *message = qobject_cast<QMessageBox *>(QApplication::activeModalWidget());
                    if (!message) {
                        dialogError = QStringLiteral("CSV import error dialog was not shown.");
                        return;
                    }
                    message->accept();
                });
            }
            if (accept) {
                QMetaObject::invokeMethod(dialog, "accept", Qt::DirectConnection);
            } else {
                dialog->reject();
            }
        });
        importAction->trigger();
        QCoreApplication::processEvents();
        QVERIFY2(dialogError.isEmpty(), qPrintable(dialogError));
    };

    importUsingFileDialog(validPath, true, false);
    QVERIFY(window.windowTitle().contains(QLatin1Char('*')));
    QCOMPARE(timeline->findChildren<QSlider *>().size(), 4);

    importUsingFileDialog(invalidPath, true, true);
    QCOMPARE(timeline->findChildren<QSlider *>().size(), 4);

    importUsingFileDialog(QString(), false, false);
    QCOMPARE(timeline->findChildren<QSlider *>().size(), 4);
}

void ThemeTests::transportButtonsNavigateMarkerAndRefreshIcons()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);

    Project project;
    Track track;
    track.name = QStringLiteral("Long track");
    Chunk chunk;
    chunk.beats = 120.0;
    track.chunks.append(chunk);
    project.tracks.append(track);
    for (int trackIndex = 1; trackIndex < 20; ++trackIndex) {
        project.tracks.append(Track{});
    }
    const QString projectPath = directory.filePath(QStringLiteral("transport.json"));
    QFile projectFile(projectPath);
    QVERIFY(projectFile.open(QIODevice::WriteOnly));
    const QByteArray projectData = saveProject(project);
    QCOMPARE(projectFile.write(projectData), projectData.size());
    projectFile.close();

    auto &application = *qobject_cast<QApplication *>(QCoreApplication::instance());
    ThemeController controller(application, settings);
    MainWindow window(controller);
    window.show();
    QCoreApplication::processEvents();

    const QStringList transportButtons = {
        QStringLiteral("playButton"), QStringLiteral("fromStartButton"), QStringLiteral("pauseButton"),
        QStringLiteral("stopButton"), QStringLiteral("seekStartButton"), QStringLiteral("back30Button"),
        QStringLiteral("back1Button"), QStringLiteral("forward1Button"), QStringLiteral("forward30Button"),
        QStringLiteral("seekEndButton"), QStringLiteral("repeatButton")
    };
    for (const QString &name : transportButtons) {
        auto *button = window.findChild<QPushButton *>(name);
        QVERIFY2(button, qPrintable(name));
        QVERIFY2(!button->icon().isNull(), qPrintable(name));
        QVERIFY2(!button->toolTip().isEmpty(), qPrintable(name));
        QVERIFY2(!button->accessibleName().isEmpty(), qPrintable(name));
    }

    auto *emptyCounter = window.findChild<QLabel *>(QStringLiteral("positionCounter"));
    auto *emptyEnd = window.findChild<QPushButton *>(QStringLiteral("seekEndButton"));
    auto *emptyForward = window.findChild<QPushButton *>(QStringLiteral("forward30Button"));
    auto *emptyStart = window.findChild<QPushButton *>(QStringLiteral("seekStartButton"));
    auto *emptyBack30 = window.findChild<QPushButton *>(QStringLiteral("back30Button"));
    auto *emptyBack1 = window.findChild<QPushButton *>(QStringLiteral("back1Button"));
    auto *emptyForward1 = window.findChild<QPushButton *>(QStringLiteral("forward1Button"));
    QVERIFY(emptyCounter);
    QVERIFY(emptyEnd);
    QVERIFY(emptyForward);
    QVERIFY(emptyStart && emptyBack30 && emptyBack1 && emptyForward1);
    emptyStart->click();
    emptyBack30->click();
    emptyBack1->click();
    emptyForward1->click();
    emptyEnd->click();
    emptyForward->click();
    QCOMPARE(emptyCounter->text(), QStringLiteral("Position 00:00.000 / 00:00.000"));

    QAction *openAction = nullptr;
    for (QAction *menuAction : window.menuBar()->actions()) {
        if (menuAction->menu()) {
            for (QAction *action : menuAction->menu()->actions()) {
                if (action->text() == QStringLiteral("&Open…")) {
                    openAction = action;
                    break;
                }
            }
        }
    }
    QVERIFY(openAction);
    QString dialogError;
    QTimer::singleShot(0, &window, [&window, &dialogError, projectPath] {
        auto *dialog = qobject_cast<QFileDialog *>(QApplication::activeModalWidget());
        if (!dialog) {
            dialogError = QStringLiteral("Project file dialog was not available.");
            return;
        }
        dialog->selectFile(projectPath);
        QMetaObject::invokeMethod(dialog, "accept", Qt::DirectConnection);
    });
    openAction->trigger();
    QCoreApplication::processEvents();
    QVERIFY2(dialogError.isEmpty(), qPrintable(dialogError));

    auto *timeline = window.findChild<TimelineWidget *>();
    auto *counter = window.findChild<QLabel *>(QStringLiteral("positionCounter"));
    auto *scrollArea = window.findChild<QScrollArea *>();
    QVERIFY(timeline);
    QVERIFY(counter);
    QVERIFY(scrollArea);
    auto *horizontalScrollBar = scrollArea->horizontalScrollBar();
    auto *verticalScrollBar = scrollArea->verticalScrollBar();
    QVERIFY(verticalScrollBar->maximum() > 0);
    verticalScrollBar->setValue(75);
    const int verticalPosition = verticalScrollBar->value();
    const auto expectedHorizontalPosition = [timeline, scrollArea, horizontalScrollBar] {
        return std::clamp(timeline->positionPixel() - scrollArea->viewport()->width() / 2,
                          horizontalScrollBar->minimum(), horizontalScrollBar->maximum());
    };
    QCOMPARE(counter->text(), QStringLiteral("Position 00:00.000 / 01:00.000"));

    QTest::mouseClick(timeline, Qt::LeftButton, Qt::NoModifier, QPoint(240 + 25 * 120, 45));
    QCOMPARE(counter->text(), QStringLiteral("Position 00:25.000 / 01:00.000"));
    QCOMPARE(horizontalScrollBar->value(), expectedHorizontalPosition());
    QCOMPARE(verticalScrollBar->value(), verticalPosition);

    timeline->sectionSelected(10.0, 20.0);
    QCOMPARE(counter->text(), QStringLiteral("Position 00:10.000 / 01:00.000"));
    QCOMPARE(horizontalScrollBar->value(), expectedHorizontalPosition());
    QCOMPARE(verticalScrollBar->value(), verticalPosition);
    auto *back30 = window.findChild<QPushButton *>(QStringLiteral("back30Button"));
    auto *back1 = window.findChild<QPushButton *>(QStringLiteral("back1Button"));
    auto *forward1 = window.findChild<QPushButton *>(QStringLiteral("forward1Button"));
    auto *forward30 = window.findChild<QPushButton *>(QStringLiteral("forward30Button"));
    auto *toStart = window.findChild<QPushButton *>(QStringLiteral("seekStartButton"));
    auto *toEnd = window.findChild<QPushButton *>(QStringLiteral("seekEndButton"));
    QVERIFY(back30 && back1 && forward1 && forward30 && toStart && toEnd);
    forward1->click();
    QCOMPARE(counter->text(), QStringLiteral("Position 00:11.000 / 01:00.000"));
    QCOMPARE(horizontalScrollBar->value(), expectedHorizontalPosition());
    QVERIFY(timeline->hasSelection());
    QCOMPARE(timeline->selectionStartSeconds(), 10.0);
    QCOMPARE(timeline->selectionEndSeconds(), 20.0);
    back1->click();
    QCOMPARE(counter->text(), QStringLiteral("Position 00:10.000 / 01:00.000"));
    back30->click();
    QCOMPARE(counter->text(), QStringLiteral("Position 00:00.000 / 01:00.000"));
    back30->click();
    QCOMPARE(counter->text(), QStringLiteral("Position 00:00.000 / 01:00.000"));
    back1->click();
    QCOMPARE(counter->text(), QStringLiteral("Position 00:00.000 / 01:00.000"));
    forward30->click();
    QCOMPARE(counter->text(), QStringLiteral("Position 00:30.000 / 01:00.000"));
    forward1->click();
    QCOMPARE(counter->text(), QStringLiteral("Position 00:31.000 / 01:00.000"));
    forward30->click();
    QCOMPARE(counter->text(), QStringLiteral("Position 01:00.000 / 01:00.000"));
    forward1->click();
    QCOMPARE(counter->text(), QStringLiteral("Position 01:00.000 / 01:00.000"));
    forward30->click();
    QCOMPARE(counter->text(), QStringLiteral("Position 01:00.000 / 01:00.000"));
    toStart->click();
    QCOMPARE(counter->text(), QStringLiteral("Position 00:00.000 / 01:00.000"));
    QCOMPARE(horizontalScrollBar->value(), horizontalScrollBar->minimum());
    toEnd->click();
    QCOMPARE(counter->text(), QStringLiteral("Position 01:00.000 / 01:00.000"));
    QCOMPARE(horizontalScrollBar->value(), horizontalScrollBar->maximum());
    QVERIFY(timeline->hasSelection());

    horizontalScrollBar->setValue(horizontalScrollBar->minimum() + 300);
    verticalScrollBar->setValue(verticalScrollBar->minimum() + 125);
    const int manualHorizontalPosition = horizontalScrollBar->value();
    const int manualVerticalPosition = verticalScrollBar->value();
    auto *volumeSlider = timeline->findChild<QSlider *>(QStringLiteral("trackVolumeSlider_0"));
    QVERIFY(volumeSlider);
    volumeSlider->setValue(volumeSlider->value() - 10);
    QCOMPARE(horizontalScrollBar->value(), manualHorizontalPosition);
    QCOMPARE(verticalScrollBar->value(), manualVerticalPosition);

    window.findChild<QPushButton *>(QStringLiteral("playButton"))->setIcon(QIcon());
    controller.setAppearance(ThemeController::Appearance::Dark);
    for (const QString &name : transportButtons) {
        auto *button = window.findChild<QPushButton *>(name);
        QVERIFY(button);
        QVERIFY(!button->icon().isNull());
    }
    controller.setAppearance(ThemeController::Appearance::System);
}

void ThemeTests::actionButtonsHaveIconsTooltipsAndAccessibleNames()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);

    auto &application = *qobject_cast<QApplication *>(QCoreApplication::instance());
    ThemeController controller(application, settings);
    MainWindow window(controller);
    window.show();
    QCoreApplication::processEvents();

    auto *addTrack = window.findChild<QPushButton *>(QStringLiteral("addTrackButton"));
    auto *newChunk = window.findChild<QPushButton *>(QStringLiteral("newChunkButton"));
    QVERIFY(addTrack);
    QVERIFY(newChunk);
    for (QPushButton *button : {addTrack, newChunk}) {
        QVERIFY(!button->icon().isNull());
        QVERIFY(!button->toolTip().isEmpty());
        QVERIFY(!button->accessibleName().isEmpty());
        QVERIFY(button->text().isEmpty());
    }
    QVERIFY(addTrack->icon().pixmap(QSize(24, 24)).toImage()
            != newChunk->icon().pixmap(QSize(24, 24)).toImage());

    const QImage lightIcon = addTrack->icon().pixmap(QSize(24, 24)).toImage();
    controller.setAppearance(ThemeController::Appearance::Dark);
    QCoreApplication::processEvents();
    QVERIFY(!addTrack->icon().isNull());
    QVERIFY(addTrack->icon().pixmap(QSize(24, 24)).toImage() != lightIcon);

    AudioInspectionDialog inspection;
    const QStringList inspectionButtons = {
        QStringLiteral("openInspectionWavButton"), QStringLiteral("exportInspectionPngButton"),
        QStringLiteral("exportInspectionPdfButton")
    };
    for (const QString &name : inspectionButtons) {
        auto *button = inspection.findChild<QPushButton *>(name);
        QVERIFY2(button, qPrintable(name));
        QVERIFY2(!button->icon().isNull(), qPrintable(name));
        QVERIFY2(!button->toolTip().isEmpty(), qPrintable(name));
        QVERIFY2(!button->accessibleName().isEmpty(), qPrintable(name));
        QVERIFY2(button->text().isEmpty(), qPrintable(name));
    }
    auto *pngButton = inspection.findChild<QPushButton *>(QStringLiteral("exportInspectionPngButton"));
    auto *pdfButton = inspection.findChild<QPushButton *>(QStringLiteral("exportInspectionPdfButton"));
    QVERIFY(pngButton && pdfButton);
    QVERIFY(pngButton->icon().pixmap(QSize(24, 24)).toImage()
            != pdfButton->icon().pixmap(QSize(24, 24)).toImage());

    SpectrumDialog spectrum;
    auto *openSpectrum = spectrum.findChild<QPushButton *>(QStringLiteral("openSpectrumWavButton"));
    QVERIFY(openSpectrum);
    QVERIFY(!openSpectrum->icon().isNull());
    QVERIFY(!openSpectrum->toolTip().isEmpty());
    QVERIFY(!openSpectrum->accessibleName().isEmpty());

    const QImage inspectionIcon = pngButton->icon().pixmap(QSize(24, 24)).toImage();
    const QImage spectrumIcon = openSpectrum->icon().pixmap(QSize(24, 24)).toImage();
    controller.setAppearance(ThemeController::Appearance::Light);
    QCoreApplication::processEvents();
    QVERIFY(pngButton->icon().pixmap(QSize(24, 24)).toImage() != inspectionIcon);
    QVERIFY(openSpectrum->icon().pixmap(QSize(24, 24)).toImage() != spectrumIcon);

    controller.setAppearance(ThemeController::Appearance::System);
}

void ThemeTests::mainWindowExportsWavWithProgressAndCancellation()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);

    Project project;
    project.tempoBpm = 60.0;
    Track track;
    track.chunks = {{440.0, 6.0, false, false}};
    project.tracks.append(track);
    const QString projectPath = directory.filePath(QStringLiteral("export-project.json"));
    QFile projectFile(projectPath);
    QVERIFY(projectFile.open(QIODevice::WriteOnly));
    const QByteArray projectData = saveProject(project);
    QCOMPARE(projectFile.write(projectData), projectData.size());
    projectFile.close();

    auto &application = *qobject_cast<QApplication *>(QCoreApplication::instance());
    ThemeController controller(application, settings);
    MainWindow window(controller);
    window.show();
    QCoreApplication::processEvents();

    QAction *openAction = nullptr;
    for (QAction *menuAction : window.menuBar()->actions()) {
        if (menuAction->menu()) {
            for (QAction *action : menuAction->menu()->actions()) {
                if (action->text() == QStringLiteral("&Open…")) {
                    openAction = action;
                    break;
                }
            }
        }
    }
    QVERIFY(openAction);
    QString dialogError;
    QTimer::singleShot(0, &window, [&dialogError, projectPath] {
        auto *dialog = qobject_cast<QFileDialog *>(QApplication::activeModalWidget());
        if (!dialog) {
            dialogError = QStringLiteral("Project file dialog was not available.");
            return;
        }
        dialog->selectFile(projectPath);
        QMetaObject::invokeMethod(dialog, "accept", Qt::DirectConnection);
    });
    openAction->trigger();
    QVERIFY2(dialogError.isEmpty(), qPrintable(dialogError));

    auto *exportAction = window.findChild<QAction *>(QStringLiteral("exportAudioAction"));
    QVERIFY(exportAction);
    QTimer progressPoll;
    progressPoll.setInterval(1);
    bool sawProgress = false;
    bool sawProgressUpdate = false;
    bool sawConfiguredProgressCancel = false;
    bool cancelWhenUpdated = false;
    connect(&progressPoll, &QTimer::timeout, &window, [&] {
        auto *dialog = qobject_cast<QProgressDialog *>(QApplication::activeModalWidget());
        if (!dialog) {
            for (QWidget *widget : QApplication::topLevelWidgets()) {
                auto *candidate = qobject_cast<QProgressDialog *>(widget);
                if (candidate && candidate->isVisible()) {
                    dialog = candidate;
                    break;
                }
            }
        }
        if (!dialog || !dialog->isVisible()) {
            return;
        }
        sawProgress = true;
        auto *cancelButton = dialog->findChild<QPushButton *>(QStringLiteral("progressCancelButton"));
        sawConfiguredProgressCancel = cancelButton && !cancelButton->icon().isNull()
            && !cancelButton->toolTip().isEmpty() && !cancelButton->accessibleName().isEmpty();
        if (dialog->value() > 0) {
            sawProgressUpdate = true;
            if (cancelWhenUpdated) {
                dialog->cancel();
            }
        }
    });

    const auto exportTo = [&](const QString &path, bool cancel) {
        dialogError.clear();
        sawProgress = false;
        sawProgressUpdate = false;
        sawConfiguredProgressCancel = false;
        cancelWhenUpdated = cancel;
        QTimer::singleShot(0, &window, [&] {
            auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
            const auto combos = dialog ? dialog->findChildren<QComboBox *>() : QList<QComboBox *>{};
            auto *channels = dialog ? dialog->findChild<QComboBox *>(QStringLiteral("exportChannelsCombo")) : nullptr;
            auto *sampleRate = dialog ? dialog->findChild<QComboBox *>(QStringLiteral("exportSampleRateCombo")) : nullptr;
            auto *buttons = dialog ? dialog->findChild<QDialogButtonBox *>() : nullptr;
            auto *accept = buttons ? buttons->button(QDialogButtonBox::Ok) : nullptr;
            auto *cancel = buttons ? buttons->button(QDialogButtonBox::Cancel) : nullptr;
            bool mentionsMp3 = false;
            if (dialog) {
                for (QLabel *label : dialog->findChildren<QLabel *>()) {
                    mentionsMp3 = mentionsMp3 || label->text().contains(QStringLiteral("MP3"), Qt::CaseInsensitive);
                }
            }
            if (!dialog || dialog->objectName() != QStringLiteral("exportSettingsDialog")
                || combos.size() != 2 || !channels || !sampleRate || !accept || !cancel || mentionsMp3) {
                dialogError = QStringLiteral("Export settings were not WAV-only.");
                if (dialog) {
                    dialog->reject();
                }
                return;
            }
            if (accept->icon().isNull() || accept->toolTip().isEmpty() || accept->accessibleName().isEmpty()
                || cancel->icon().isNull() || cancel->toolTip().isEmpty() || cancel->accessibleName().isEmpty()) {
                dialogError = QStringLiteral("Export settings buttons are missing icons or descriptions.");
                dialog->reject();
                return;
            }
            sampleRate->setCurrentIndex(0);
            QTimer::singleShot(0, &window, [&dialogError, path] {
                auto *saveDialog = qobject_cast<QFileDialog *>(QApplication::activeModalWidget());
                if (!saveDialog) {
                    dialogError = QStringLiteral("Export file dialog was not available.");
                    return;
                }
                saveDialog->selectFile(path);
                QMetaObject::invokeMethod(saveDialog, "accept", Qt::DirectConnection);
            });
            progressPoll.start();
            buttons->button(QDialogButtonBox::Ok)->click();
        });
        exportAction->trigger();
        progressPoll.stop();
        return dialogError.isEmpty() && sawProgress && sawProgressUpdate && sawConfiguredProgressCancel;
    };

    const QString canceledPath = directory.filePath(QStringLiteral("cancelled.wav"));
    QVERIFY(exportTo(canceledPath, true));
    QVERIFY(!QFile::exists(canceledPath));

    const QString completedPath = directory.filePath(QStringLiteral("completed.wav"));
    QVERIFY(exportTo(completedPath, false));
    QFile completedFile(completedPath);
    QVERIFY(completedFile.open(QIODevice::ReadOnly));
    QCOMPARE(completedFile.read(4), QByteArrayLiteral("RIFF"));
}

void ThemeTests::mainWindowOpensSpectrumAnalyzer()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString wavPath = writeSpectrumFixture(directory);
    QVERIFY(!wavPath.isEmpty());
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);

    auto &application = *qobject_cast<QApplication *>(QCoreApplication::instance());
    ThemeController controller(application, settings);
    MainWindow window(controller);
    window.show();
    QCoreApplication::processEvents();

    auto *action = window.findChild<QAction *>(QStringLiteral("spectrumAnalyzerAction"));
    QVERIFY(action);
    const QString initialWindowTitle = window.windowTitle();
    action->trigger();
    auto *spectrumDialog = window.findChild<SpectrumDialog *>();
    QVERIFY(spectrumDialog);
    QVERIFY(spectrumDialog->isVisible());
    QCOMPARE(window.windowTitle(), initialWindowTitle);

    QString dialogError;
    QTimer::singleShot(0, &window, [&dialogError, wavPath] {
        auto *fileDialog = qobject_cast<QFileDialog *>(QApplication::activeModalWidget());
        if (!fileDialog) {
            dialogError = QStringLiteral("Spectrum WAV chooser was not available.");
            return;
        }
        fileDialog->selectFile(wavPath);
        QMetaObject::invokeMethod(fileDialog, "accept", Qt::DirectConnection);
    });
    auto *openButton = spectrumDialog->findChild<QPushButton *>(QStringLiteral("openSpectrumWavButton"));
    QVERIFY(openButton);
    openButton->click();
    QVERIFY2(dialogError.isEmpty(), qPrintable(dialogError));
    QCOMPARE(spectrumDialog->loadedFilePath(), wavPath);
    QCOMPARE(spectrumDialog->spectrum().sampleRate, 8192);
    QCOMPARE(spectrumDialog->spectrum().channels, 1);
    QVERIFY(std::abs(spectrumDialog->spectrum().peakFrequencyHz - 440.0) < 1.0);
    QVERIFY(spectrumDialog->findChild<QLabel *>(QStringLiteral("spectrumInfoLabel"))->text()
                .contains(QStringLiteral("Hz/bin")));
    QVERIFY(spectrumDialog->findChild<QLabel *>(QStringLiteral("spectrumStatusLabel"))->text()
                .contains(QStringLiteral("Analysis complete")));

    QWidget *plot = spectrumDialog->findChild<QWidget *>(QStringLiteral("spectrumPlot"));
    QVERIFY(plot);
    const QImage renderedPlot = plot->grab().toImage();
    QVERIFY(!renderedPlot.isNull());
    const QColor highlight = plot->palette().color(QPalette::Highlight);
    bool foundSpectrumPixel = false;
    for (int y = 0; y < renderedPlot.height() && !foundSpectrumPixel; ++y) {
        for (int x = 0; x < renderedPlot.width(); ++x) {
            if (renderedPlot.pixelColor(x, y) == highlight) {
                foundSpectrumPixel = true;
                break;
            }
        }
    }
    QVERIFY(foundSpectrumPixel);

    bool sawProgressDialog = false;
    bool sawConfiguredProgressCancel = false;
    QTimer::singleShot(0, &window, [&sawProgressDialog, &sawConfiguredProgressCancel] {
        for (QWidget *widget : QApplication::topLevelWidgets()) {
            auto *progress = qobject_cast<QProgressDialog *>(widget);
            if (progress && progress->isVisible()) {
                sawProgressDialog = true;
                auto *cancelButton = progress->findChild<QPushButton *>(QStringLiteral("progressCancelButton"));
                sawConfiguredProgressCancel = cancelButton && !cancelButton->icon().isNull()
                    && !cancelButton->toolTip().isEmpty() && !cancelButton->accessibleName().isEmpty();
                progress->cancel();
                return;
            }
        }
    });
    QVERIFY(!spectrumDialog->analyzeFile(wavPath));
    QVERIFY(sawProgressDialog);
    QVERIFY(sawConfiguredProgressCancel);
    QCOMPARE(spectrumDialog->loadedFilePath(), wavPath);
    QVERIFY(spectrumDialog->findChild<QLabel *>(QStringLiteral("spectrumStatusLabel"))->text()
                .contains(QStringLiteral("cancelled")));

    QVERIFY(!spectrumDialog->analyzeFile(directory.filePath(QStringLiteral("missing.wav"))));
    QCOMPARE(spectrumDialog->loadedFilePath(), wavPath);
    QVERIFY(!spectrumDialog->findChild<QLabel *>(QStringLiteral("spectrumStatusLabel"))->text().isEmpty());
}

void ThemeTests::audioInspectionDisplaysViewsAndSynchronizesTransport()
{
    AudioInspectionDialog dialog;
    Project project;
    project.tempoBpm = 60.0;
    project.sampleRate = 8192;
    Track track;
    track.name = QStringLiteral("Tone");
    track.chunks = {{440.0, 1.0, false, false}};
    project.tracks = {track};
    dialog.setProjectAudio(project, project.sampleRate, 0);
    dialog.show();

    QSignalSpy seekSpy(&dialog, &AudioInspectionDialog::seekRequested);
    QSignalSpy selectionSpy(&dialog, &AudioInspectionDialog::selectionRequested);
    auto *views = dialog.findChild<QTabWidget *>(QStringLiteral("inspectionViews"));
    auto *source = dialog.findChild<QComboBox *>(QStringLiteral("inspectionSourceCombo"));
    auto *overlap = dialog.findChild<QComboBox *>(QStringLiteral("inspectionOverlapCombo"));
    auto *phaseSource = dialog.findChild<QComboBox *>(QStringLiteral("inspectionPhaseSourceA"));
    auto *floorSlider = dialog.findChild<QSlider *>(QStringLiteral("inspectionFloorDb"));
    auto *status = dialog.findChild<QLabel *>(QStringLiteral("inspectionStatusLabel"));
    QVERIFY(views);
    QVERIFY(source);
    QVERIFY(overlap);
    QVERIFY(phaseSource);
    QVERIFY(floorSlider);
    QVERIFY(status);
    QCOMPARE(views->count(), 3);
    QCOMPARE(source->currentData().toInt(), 0);
    QCOMPARE(overlap->count(), 4);
    QCOMPARE(phaseSource->count(), 3);
    QCOMPARE(floorSlider->minimum(), -160);
    QCOMPARE(floorSlider->maximum(), -1);
    QTRY_VERIFY_WITH_TIMEOUT(status->text().contains(QStringLiteral("STFT ready")), 5000);

    auto *waveform = dialog.findChild<QWidget *>(QStringLiteral("waveformPlot"));
    QVERIFY(waveform);
    QTest::mouseClick(waveform, Qt::LeftButton, Qt::NoModifier,
                      QPoint((waveform->width() + 52) / 2, waveform->height() / 2));
    QCOMPARE(seekSpy.count(), 1);
    const double seekSeconds = seekSpy.takeFirst().at(0).toDouble();
    QVERIFY(std::abs(seekSeconds - 0.5) < 0.02);

    selectionSpy.clear();
    QTest::mousePress(waveform, Qt::LeftButton, Qt::NoModifier, QPoint(130, waveform->height() / 2));
    QTest::mouseRelease(waveform, Qt::LeftButton, Qt::NoModifier, QPoint(330, waveform->height() / 2));
    QCOMPARE(selectionSpy.count(), 1);
    const QList<QVariant> selection = selectionSpy.takeFirst();
    QVERIFY(selection.at(1).toDouble() > selection.at(0).toDouble());

    views->setCurrentIndex(2);
    QVERIFY(phaseSource->isVisible());
    auto *persistence = dialog.findChild<QDoubleSpinBox *>(QStringLiteral("inspectionPersistence"));
    QVERIFY(persistence);
    persistence->setValue(0.1);
    QCOMPARE(persistence->value(), 0.1);

    FloatAudioBuffer wavBuffer{8192, 1, QVector<float>(8192, 0.2F)};
    dialog.setAudioBuffer(wavBuffer, QStringLiteral("standalone.wav"));
    QVERIFY(!dialog.hasProjectSource());
    seekSpy.clear();
    dialog.setPlaybackPosition(0.75);
    views->setCurrentIndex(0);
    QTest::mouseClick(waveform, Qt::LeftButton, Qt::NoModifier,
                      QPoint((waveform->width() + 52) / 2, waveform->height() / 2));
    QCOMPARE(seekSpy.count(), 0);
}

void ThemeTests::audioInspectionSelectsChannelsAndExportsPdfReport()
{
    AudioInspectionDialog dialog;
    QTemporaryDir directory;
    QVERIFY(directory.isValid());

    FloatAudioBuffer stereo{8192, 2, QVector<float>(8192 * 2, 0.0F)};
    for (int frame = 0; frame < stereo.frameCount(); ++frame) {
        stereo.samples[frame * 2] = 0.25F;
        stereo.samples[frame * 2 + 1] = -0.75F;
    }
    dialog.setAudioBuffer(stereo, QStringLiteral("stereo.wav"));
    auto *channel = dialog.findChild<QComboBox *>(QStringLiteral("inspectionChannelCombo"));
    auto *phaseSource = dialog.findChild<QComboBox *>(QStringLiteral("inspectionPhaseSourceA"));
    auto *status = dialog.findChild<QLabel *>(QStringLiteral("inspectionStatusLabel"));
    auto *readout = dialog.findChild<QLabel *>(QStringLiteral("inspectionReadoutLabel"));
    auto *waveformLeft = dialog.findChild<QWidget *>(QStringLiteral("waveformPlot"));
    auto *waveformRight = dialog.findChild<QWidget *>(QStringLiteral("waveformRightPlot"));
    auto *spectrogramRight = dialog.findChild<QWidget *>(QStringLiteral("spectrogramRightPlot"));
    QVERIFY(channel);
    QVERIFY(phaseSource);
    QVERIFY(status);
    QVERIFY(readout);
    QVERIFY(waveformLeft);
    QVERIFY(waveformRight);
    QVERIFY(spectrogramRight);
    QCOMPARE(channel->count(), 3);
    QCOMPARE(channel->itemText(0), QStringLiteral("Left channel"));
    QCOMPARE(channel->itemText(1), QStringLiteral("Right channel"));
    QCOMPARE(channel->itemText(2), QStringLiteral("Both channels"));
    dialog.show();
    QCoreApplication::processEvents();

    QString error;
    QVERIFY(!dialog.exportPdfReport(directory.filePath(QStringLiteral("pending.pdf")), false, &error));
    QVERIFY(error.contains(QStringLiteral("Wait")));
    QTRY_VERIFY_WITH_TIMEOUT(status->text().contains(QStringLiteral("STFT ready")), 5000);

    channel->setCurrentIndex(2);
    QCOMPARE(channel->currentData().toInt(), -2);
    QVERIFY(!waveformRight->isHidden());
    QVERIFY(!spectrogramRight->isHidden());
    QTRY_VERIFY_WITH_TIMEOUT(status->text().contains(QStringLiteral("STFT ready")), 5000);
    QTest::mouseMove(waveformLeft, QPoint(waveformLeft->width() / 2, waveformLeft->height() / 2));
    QVERIFY(readout->text().contains(QStringLiteral("Left channel")));
    QVERIFY(readout->text().contains(QStringLiteral("amplitude 0.250000")));
    QTest::mouseMove(waveformRight, QPoint(waveformRight->width() / 2, waveformRight->height() / 2));
    QVERIFY(readout->text().contains(QStringLiteral("Right channel")));
    QVERIFY(readout->text().contains(QStringLiteral("amplitude -0.750000")));
    const QString pdfPath = directory.filePath(QStringLiteral("inspection.pdf"));
    QVERIFY2(dialog.exportPdfReport(pdfPath, false, &error), qPrintable(error));
    QFile pdf(pdfPath);
    QVERIFY(pdf.open(QIODevice::ReadOnly));
    const QByteArray pdfData = pdf.readAll();
    QVERIFY(pdfData.startsWith("%PDF-"));
    QRegularExpression pagePattern(QStringLiteral("/Type\\s*/Page\\b"));
    auto pageMatches = pagePattern.globalMatch(QString::fromLatin1(pdfData));
    int pageCount = 0;
    while (pageMatches.hasNext()) {
        pageMatches.next();
        ++pageCount;
    }
    QCOMPARE(pageCount, 124);

    QVERIFY(!dialog.exportPdfReport(directory.path(), false, &error));
    QVERIFY(!error.isEmpty());

    const QByteArray sentinel("keep existing report");
    QFile existingReport(pdfPath);
    QVERIFY(existingReport.open(QIODevice::WriteOnly | QIODevice::Truncate));
    QCOMPARE(existingReport.write(sentinel), static_cast<qint64>(sentinel.size()));
    existingReport.close();
    bool sawCancelledProgress = false;
    QTimer::singleShot(0, &dialog, [&dialog, &sawCancelledProgress] {
        auto *progress = dialog.findChild<QProgressDialog *>(QStringLiteral("inspectionPdfProgressDialog"));
        if (progress) {
            sawCancelledProgress = true;
            progress->cancel();
        }
    });
    QVERIFY(!dialog.exportPdfReport(pdfPath, false, &error));
    QVERIFY(sawCancelledProgress);
    QVERIFY(error.contains(QStringLiteral("cancel"), Qt::CaseInsensitive));
    QVERIFY(existingReport.open(QIODevice::ReadOnly));
    QCOMPARE(existingReport.readAll(), sentinel);
    existingReport.close();

    FloatAudioBuffer multichannel{8192, 3, QVector<float>(8192 * 3, 0.0F)};
    dialog.setAudioBuffer(multichannel, QStringLiteral("multichannel.wav"));
    QCOMPARE(channel->count(), 4);
    QCOMPARE(channel->itemText(2), QStringLiteral("Channel 3"));
    QCOMPARE(channel->itemText(3), QStringLiteral("Both channels"));
    QCOMPARE(phaseSource->count(), 3);
    QCOMPARE(phaseSource->itemText(2), QStringLiteral("Channel 3"));
    QTRY_VERIFY_WITH_TIMEOUT(status->text().contains(QStringLiteral("STFT ready")), 5000);

    FloatAudioBuffer mono{8192, 1, QVector<float>(8192, 0.0F)};
    dialog.setAudioBuffer(mono, QStringLiteral("mono.wav"));
    QCOMPARE(channel->count(), 1);
    QCOMPARE(channel->itemText(0), QStringLiteral("Mono channel"));
    QCOMPARE(phaseSource->count(), 1);
    QCOMPARE(phaseSource->itemText(0), QStringLiteral("Mono channel"));
    QTRY_VERIFY_WITH_TIMEOUT(status->text().contains(QStringLiteral("STFT ready")), 5000);
    const QString monoPdfPath = directory.filePath(QStringLiteral("mono.pdf"));
    QVERIFY2(dialog.exportPdfReport(monoPdfPath, false, &error), qPrintable(error));
    QFile monoPdf(monoPdfPath);
    QVERIFY(monoPdf.open(QIODevice::ReadOnly));
    const QByteArray monoPdfData = monoPdf.readAll();
    auto monoPageMatches = pagePattern.globalMatch(QString::fromLatin1(monoPdfData));
    int monoPageCount = 0;
    while (monoPageMatches.hasNext()) {
        monoPageMatches.next();
        ++monoPageCount;
    }
    QCOMPARE(monoPageCount, 64);
}

void ThemeTests::audioInspectionStacksChannelsVertically()
{
    AudioInspectionDialog dialog;
    FloatAudioBuffer stereo{8192, 2, QVector<float>(8192 * 2, 0.0F)};
    dialog.setAudioBuffer(stereo, QStringLiteral("stereo.wav"));

    auto *channel = dialog.findChild<QComboBox *>(QStringLiteral("inspectionChannelCombo"));
    auto *views = dialog.findChild<QTabWidget *>(QStringLiteral("inspectionViews"));
    auto *waveformLeft = dialog.findChild<QWidget *>(QStringLiteral("waveformPlot"));
    auto *waveformRight = dialog.findChild<QWidget *>(QStringLiteral("waveformRightPlot"));
    auto *spectrogramLeft = dialog.findChild<QWidget *>(QStringLiteral("spectrogramPlot"));
    auto *spectrogramRight = dialog.findChild<QWidget *>(QStringLiteral("spectrogramRightPlot"));
    QVERIFY(channel);
    QVERIFY(views);
    QVERIFY(waveformLeft);
    QVERIFY(waveformRight);
    QVERIFY(spectrogramLeft);
    QVERIFY(spectrogramRight);

    dialog.show();
    channel->setCurrentIndex(2);
    QCoreApplication::processEvents();
    QVERIFY(!waveformRight->isHidden());
    QVERIFY(!spectrogramRight->isHidden());
    const int dualWaveformWidth = waveformLeft->width();
    const int dualSpectrogramWidth = spectrogramLeft->width();

    QWidget *waveformPage = views->widget(0);
    QVERIFY(dualWaveformWidth > waveformPage->width() / 2);
    const QPoint waveformLeftPosition = waveformLeft->mapTo(waveformPage, QPoint(0, 0));
    const QPoint waveformRightPosition = waveformRight->mapTo(waveformPage, QPoint(0, 0));
    QVERIFY(waveformLeftPosition.y() < waveformRightPosition.y());
    QCOMPARE(waveformLeft->width(), waveformRight->width());

    QWidget *spectrogramPage = views->widget(1);
    QVERIFY(dualSpectrogramWidth > spectrogramPage->width() / 2);
    const QPoint spectrogramLeftPosition = spectrogramLeft->mapTo(spectrogramPage, QPoint(0, 0));
    const QPoint spectrogramRightPosition = spectrogramRight->mapTo(spectrogramPage, QPoint(0, 0));
    QVERIFY(spectrogramLeftPosition.y() < spectrogramRightPosition.y());
    QCOMPARE(spectrogramLeft->width(), spectrogramRight->width());

    channel->setCurrentIndex(0);
    QCoreApplication::processEvents();
    QVERIFY(waveformRight->parentWidget()->isHidden());
    QVERIFY(spectrogramRight->parentWidget()->isHidden());
    QCOMPARE(waveformLeft->width(), dualWaveformWidth);
    QCOMPARE(spectrogramLeft->width(), dualSpectrogramWidth);
}

void ThemeTests::audioInspectionCancelsPendingPhaseWhenReturningToChannels()
{
    AudioInspectionDialog dialog;
    Project project;
    project.tempoBpm = 60.0;
    project.sampleRate = 8192;
    Track first;
    first.name = QStringLiteral("First");
    first.chunks = {{440.0, 1.0, false, false}};
    Track second;
    second.name = QStringLiteral("Second");
    second.chunks = {{660.0, 1.0, false, false}};
    project.tracks = {first, second};
    dialog.setProjectAudio(project, project.sampleRate, 0);

    auto *status = dialog.findChild<QLabel *>(QStringLiteral("inspectionStatusLabel"));
    auto *phaseSource = dialog.findChild<QComboBox *>(QStringLiteral("inspectionPhaseSourceA"));
    QVERIFY(status);
    QVERIFY(phaseSource);
    QTRY_VERIFY_WITH_TIMEOUT(status->text().contains(QStringLiteral("STFT ready")), 5000);
    QCOMPARE(phaseSource->findData(0) >= 0, true);
    QCOMPARE(phaseSource->findData(-1) >= 0, true);

    phaseSource->setCurrentIndex(phaseSource->findData(0));
    phaseSource->setCurrentIndex(phaseSource->findData(-1));
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QString error;
    QVERIFY2(dialog.exportPdfReport(directory.filePath(QStringLiteral("phase-cancel.pdf")), false, &error),
             qPrintable(error));
}

void ThemeTests::audioInspectionHandlesEmptyAndLowRateBuffers()
{
    AudioInspectionDialog dialog;
    auto *waveform = dialog.findChild<QWidget *>(QStringLiteral("waveformPlot"));
    QVERIFY(waveform);
    const auto zoomTime = [](QWidget *plot) {
        const QPoint center = plot->rect().center();
        QWheelEvent event(QPointF(center), QPointF(plot->mapToGlobal(center)), QPoint(), QPoint(0, 120),
                          Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
        QApplication::sendEvent(plot, &event);
    };

    zoomTime(waveform);
    dialog.setAudioBuffer({}, QStringLiteral("loading.wav"));
    auto *status = dialog.findChild<QLabel *>(QStringLiteral("inspectionStatusLabel"));
    QVERIFY(status);
    QVERIFY(status->text().contains(QStringLiteral("no samples")));
    zoomTime(waveform);

    FloatAudioBuffer lowRate{1, 1, QVector<float>(1, 0.5F)};
    dialog.setAudioBuffer(std::move(lowRate), QStringLiteral("low-rate.wav"));
    QTRY_VERIFY_WITH_TIMEOUT(status->text().contains(QStringLiteral("STFT ready")), 5000);
    zoomTime(waveform);
}

void ThemeTests::mainWindowOpensAudioInspection()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    auto &application = *qobject_cast<QApplication *>(QCoreApplication::instance());
    ThemeController controller(application, settings);
    MainWindow window(controller);
    window.show();
    QCoreApplication::processEvents();

    auto *action = window.findChild<QAction *>(QStringLiteral("audioInspectionAction"));
    QVERIFY(action);
    action->trigger();
    auto *dialog = window.findChild<AudioInspectionDialog *>(QStringLiteral("audioInspectionDialog"));
    QVERIFY(dialog);
    QVERIFY(dialog->isVisible());
    QVERIFY(dialog->findChild<QWidget *>(QStringLiteral("waveformPlot")));
    QVERIFY(dialog->findChild<QWidget *>(QStringLiteral("spectrogramPlot")));
    QVERIFY(dialog->findChild<QWidget *>(QStringLiteral("phasePlot")));
}

QTEST_MAIN(ThemeTests)
#include "test_theme.moc"