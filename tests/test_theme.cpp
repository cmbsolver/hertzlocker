#include "mainwindow.h"
#include "theme.h"
#include "timeline.h"

#include <QAction>
#include <QApplication>
#include <QImage>
#include <QMenu>
#include <QPalette>
#include <QSettings>
#include <QStyle>
#include <QTemporaryDir>
#include <QTimer>
#include <QtTest>

class ThemeTests : public QObject {
    Q_OBJECT

private slots:
    void preferenceLoadsAndPaletteSwitches();
    void invalidPreferenceFallsBackToSystem();
    void menuSwitchesThemeWithoutDirtyingProject();
    void timelineColorsAdaptToPalette();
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

QTEST_MAIN(ThemeTests)
#include "test_theme.moc"