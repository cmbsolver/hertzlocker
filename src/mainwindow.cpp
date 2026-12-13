#include "mainwindow.h"

#include "csvimport.h"
#include "buttonicons.h"
#include "inspectiondialog.h"
#include "spectrumdialog.h"
#include "timeline.h"

#include <QAction>
#include <QActionGroup>
#include <QApplication>
#include <QCheckBox>
#include <QCloseEvent>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QDrag>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QMenuBar>
#include <QMessageBox>
#include <QMimeData>
#include <QPushButton>
#include <QProgressDialog>
#include <QSaveFile>
#include <QScrollArea>
#include <QScrollBar>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QStatusBar>
#include <QStyle>
#include <QTimer>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>
#include <limits>

namespace {

class ChunkToolButton final : public QPushButton {
public:
    explicit ChunkToolButton(QWidget *parent = nullptr)
        : QPushButton(parent)
    {
        configureButton(this, ButtonIcon::NewChunk,
                        QStringLiteral("Add a new chunk to the selected track, or drag it to a track."),
                        QStringLiteral("New chunk"));
    }

protected:
    void mousePressEvent(QMouseEvent *event) override
    {
        m_pressPosition = event->position().toPoint();
        m_dragStarted = false;
        QPushButton::mousePressEvent(event);
    }

    void mouseMoveEvent(QMouseEvent *event) override
    {
        if (!(event->buttons() & Qt::LeftButton)
            || (event->position().toPoint() - m_pressPosition).manhattanLength() < QApplication::startDragDistance()) {
            QPushButton::mouseMoveEvent(event);
            return;
        }
        auto *mime = new QMimeData;
        mime->setData(QStringLiteral("application/x-hertzlocker-new-chunk"), QByteArrayLiteral("new"));
        QDrag drag(this);
        drag.setMimeData(mime);
        m_dragStarted = true;
        setDown(false);
        drag.exec(Qt::CopyAction);
    }

    void mouseReleaseEvent(QMouseEvent *event) override
    {
        if (m_dragStarted) {
            m_dragStarted = false;
            event->accept();
            return;
        }
        QPushButton::mouseReleaseEvent(event);
    }

private:
    QPoint m_pressPosition;
    bool m_dragStarted = false;
};

class ChunkDialog final : public QDialog {
public:
    ChunkDialog(const Chunk *existing, const QVector<Track> &tracks, int selectedTrackIndex, QWidget *parent)
        : QDialog(parent)
    {
        setWindowTitle(existing ? QStringLiteral("Edit chunk") : QStringLiteral("New chunk"));
        auto *layout = new QVBoxLayout(this);
        auto *form = new QFormLayout;
        m_type = new QComboBox(this);
        m_type->addItem(QStringLiteral("Tone"), false);
        m_type->addItem(QStringLiteral("Rest"), true);
        m_label = new QLineEdit(this);
        m_label->setObjectName(QStringLiteral("chunkLabelEdit"));
        m_label->setPlaceholderText(QStringLiteral("Automatic description"));
        if (!existing) {
            m_track = new QComboBox(this);
            m_track->setObjectName(QStringLiteral("chunkTrackSelector"));
            for (int trackIndex = 0; trackIndex < tracks.size(); ++trackIndex) {
                const QString trackName = tracks.at(trackIndex).name.isEmpty()
                    ? QStringLiteral("Track %1").arg(trackIndex + 1) : tracks.at(trackIndex).name;
                m_track->addItem(QStringLiteral("%1 — %2").arg(trackIndex + 1).arg(trackName), trackIndex);
            }
            m_track->setCurrentIndex(std::clamp(selectedTrackIndex, 0, m_track->count() - 1));
            form->addRow(QStringLiteral("Track"), m_track);
        }
        m_frequency = new QDoubleSpinBox(this);
        m_frequency->setRange(0.01, std::numeric_limits<double>::max());
        m_frequency->setDecimals(2);
        m_frequency->setSingleStep(1.0);
        m_frequency->setSuffix(QStringLiteral(" Hz"));
        m_beats = new QDoubleSpinBox(this);
        m_beats->setObjectName(QStringLiteral("chunkDurationEdit"));
        m_beats->setRange(0.001, 1000000.0);
        m_beats->setDecimals(3);
        m_beats->setSingleStep(0.25);
        m_beats->setSuffix(QStringLiteral(" beats"));
        m_repeat = new QCheckBox(QStringLiteral("Repeat this chunk until the piece ends"), this);
        form->addRow(QStringLiteral("Chunk type"), m_type);
        form->addRow(QStringLiteral("Label (optional)"), m_label);
        form->addRow(QStringLiteral("Frequency"), m_frequency);
        form->addRow(QStringLiteral("Duration"), m_beats);
        layout->addLayout(form);
        layout->addWidget(m_repeat);
        auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
        configureDialogButtons(buttons, QStringLiteral("Apply the chunk settings"));
        connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
        connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
        layout->addWidget(buttons);
        connect(m_type, &QComboBox::currentIndexChanged, this, [this] {
            m_frequency->setEnabled(!m_type->currentData().toBool());
        });
        if (existing) {
            m_type->setCurrentIndex(existing->rest ? 1 : 0);
            m_label->setText(existing->label);
            m_frequency->setValue(existing->frequencyHz);
            m_beats->setValue(existing->beats);
            m_repeat->setChecked(existing->repeatUntilEnd);
        }
    }

    Chunk chunk() const
    {
        return {m_frequency->value(), m_beats->value(), m_type->currentData().toBool(),
                m_repeat->isChecked(), m_label->text().trimmed()};
    }

    int trackIndex() const
    {
        return m_track ? m_track->currentData().toInt() : -1;
    }

private:
    QComboBox *m_type = nullptr;
    QComboBox *m_track = nullptr;
    QLineEdit *m_label = nullptr;
    QDoubleSpinBox *m_frequency = nullptr;
    QDoubleSpinBox *m_beats = nullptr;
    QCheckBox *m_repeat = nullptr;
};

class ExportDialog final : public QDialog {
public:
    explicit ExportDialog(QWidget *parent)
        : QDialog(parent)
    {
        setWindowTitle(QStringLiteral("Export WAV audio"));
        setObjectName(QStringLiteral("exportSettingsDialog"));
        auto *layout = new QVBoxLayout(this);
        auto *form = new QFormLayout;
        m_channels = new QComboBox(this);
        m_channels->setObjectName(QStringLiteral("exportChannelsCombo"));
        m_channels->addItem(QStringLiteral("Stereo"), 2);
        m_channels->addItem(QStringLiteral("Mono"), 1);
        m_sampleRate = new QComboBox(this);
        m_sampleRate->setObjectName(QStringLiteral("exportSampleRateCombo"));
        for (const int rate : {32000, 44100, 48000, 88200, 96000, 192000}) {
            m_sampleRate->addItem(QStringLiteral("%1 kHz").arg(rate / 1000.0, 0, 'g', 4), rate);
        }
        m_sampleRate->setCurrentIndex(2);
        form->addRow(QStringLiteral("Channels"), m_channels);
        form->addRow(QStringLiteral("Sample rate"), m_sampleRate);
        layout->addLayout(form);
        auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
        configureDialogButtons(buttons, QStringLiteral("Use these export settings"));
        connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
        connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
        layout->addWidget(buttons);
    }

    int channels() const { return m_channels->currentData().toInt(); }
    int sampleRate() const { return m_sampleRate->currentData().toInt(); }

private:
    QComboBox *m_channels = nullptr;
    QComboBox *m_sampleRate = nullptr;
};

QString displayDuration(double seconds)
{
    const int wholeMilliseconds = std::max(0, static_cast<int>(std::round(seconds * 1000.0)));
    const int minutes = wholeMilliseconds / 60000;
    const int remainingSeconds = (wholeMilliseconds / 1000) % 60;
    const int milliseconds = wholeMilliseconds % 1000;
    return QStringLiteral("%1:%2.%3").arg(minutes, 2, 10, QLatin1Char('0'))
        .arg(remainingSeconds, 2, 10, QLatin1Char('0'))
        .arg(milliseconds, 3, 10, QLatin1Char('0'));
}

} // namespace

MainWindow::MainWindow(ThemeController &themeController, QWidget *parent)
    : QMainWindow(parent),
      m_themeController(themeController)
{
    setWindowTitle(QStringLiteral("Hertzlocker"));
    resize(1200, 760);
    Track initialTrack;
    initialTrack.name = QStringLiteral("Track 1");
    m_project.tracks.append(initialTrack);
    createMenus();
    createUi();
    connectTimeline();
    m_playbackTimer = new QTimer(this);
    m_playbackTimer->setInterval(50);
    connect(m_playbackTimer, &QTimer::timeout, this, &MainWindow::updatePlayback);
    m_inspectionRefreshTimer = new QTimer(this);
    m_inspectionRefreshTimer->setSingleShot(true);
    m_inspectionRefreshTimer->setInterval(150);
    connect(m_inspectionRefreshTimer, &QTimer::timeout, this, [this] {
        if (m_audioInspectionDialog && m_audioInspectionDialog->isVisible()
            && m_audioInspectionDialog->hasProjectSource()) {
            m_audioInspectionDialog->setProjectAudio(m_project, m_project.sampleRate, m_selectedTrack);
        }
    });
    refreshUi();
}

MainWindow::~MainWindow()
{
    m_player.stop();
}

void MainWindow::createMenus()
{
    QMenu *file = menuBar()->addMenu(QStringLiteral("&File"));
    const auto addShortcutAction = [this](QMenu *menu, const QString &text, const QKeySequence &shortcut, auto slot) {
        QAction *action = menu->addAction(text);
        action->setShortcut(shortcut);
        connect(action, &QAction::triggered, this, slot);
    };
    addShortcutAction(file, QStringLiteral("&New"), QKeySequence::New, &MainWindow::newProject);
    addShortcutAction(file, QStringLiteral("&Open…"), QKeySequence::Open, &MainWindow::openProject);
    addShortcutAction(file, QStringLiteral("&Save"), QKeySequence::Save, [this] {
        if (m_filePath.isEmpty()) {
            saveProjectAs();
        } else {
            saveToPath(m_filePath);
        }
    });
    addShortcutAction(file, QStringLiteral("Save &As…"), QKeySequence::SaveAs, [this] { saveProjectAs(); });
    file->addSeparator();
    QAction *importCsvAction = file->addAction(QStringLiteral("Import CSV…"), this, &MainWindow::importCsv);
    importCsvAction->setObjectName(QStringLiteral("importCsvAction"));
    QAction *exportAudioAction = file->addAction(QStringLiteral("&Export audio…"), this, &MainWindow::exportAudio);
    exportAudioAction->setObjectName(QStringLiteral("exportAudioAction"));
    file->addSeparator();
    addShortcutAction(file, QStringLiteral("E&xit"), QKeySequence::Quit, [this] { close(); });

    QMenu *edit = menuBar()->addMenu(QStringLiteral("&Edit"));
    edit->addAction(QStringLiteral("Add track"), this, &MainWindow::addTrack);
    edit->addAction(QStringLiteral("Add chunk to selected track"), this, [this] { addChunk(m_selectedTrack); });

    QMenu *view = menuBar()->addMenu(QStringLiteral("&View"));
    QAction *spectrumAction = view->addAction(QStringLiteral("Spectrum analyzer…"), this,
                                              &MainWindow::openSpectrumAnalyzer);
    spectrumAction->setObjectName(QStringLiteral("spectrumAnalyzerAction"));
    QAction *inspectionAction = view->addAction(QStringLiteral("Audio inspection…"), this,
                                                 &MainWindow::openAudioInspection);
    inspectionAction->setObjectName(QStringLiteral("audioInspectionAction"));
    QMenu *appearance = view->addMenu(QStringLiteral("Appearance"));
    appearance->setObjectName(QStringLiteral("appearanceMenu"));
    auto *appearanceGroup = new QActionGroup(appearance);
    appearanceGroup->setExclusive(true);
    const auto addAppearanceAction = [this, appearance, appearanceGroup](const QString &text,
                                                                          const QString &name,
                                                                          ThemeController::Appearance value) {
        QAction *action = appearance->addAction(text);
        action->setObjectName(name);
        action->setCheckable(true);
        action->setChecked(m_themeController.appearance() == value);
        appearanceGroup->addAction(action);
        connect(action, &QAction::triggered, this, [this, value] { m_themeController.setAppearance(value); });
        connect(&m_themeController, &ThemeController::appearanceChanged, action, [action, value](ThemeController::Appearance current) {
            action->setChecked(current == value);
        });
    };
    addAppearanceAction(QStringLiteral("System"), QStringLiteral("appearanceSystem"), ThemeController::Appearance::System);
    addAppearanceAction(QStringLiteral("Light"), QStringLiteral("appearanceLight"), ThemeController::Appearance::Light);
    addAppearanceAction(QStringLiteral("Dark"), QStringLiteral("appearanceDark"), ThemeController::Appearance::Dark);
    connect(&m_themeController, &ThemeController::appearanceChanged, this, [this] { updateTransportIcons(); });

    QMenu *help = menuBar()->addMenu(QStringLiteral("&Help"));
    help->addAction(QStringLiteral("&About"), this, &MainWindow::showAbout);
}

void MainWindow::openSpectrumAnalyzer()
{
    if (!m_spectrumDialog) {
        m_spectrumDialog = new SpectrumDialog(this);
        m_spectrumDialog->setAttribute(Qt::WA_DeleteOnClose);
    }
    m_spectrumDialog->show();
    m_spectrumDialog->raise();
    m_spectrumDialog->activateWindow();
}

void MainWindow::openAudioInspection()
{
    if (!m_audioInspectionDialog) {
        m_audioInspectionDialog = new AudioInspectionDialog(this);
        m_audioInspectionDialog->setAttribute(Qt::WA_DeleteOnClose);
        connect(m_audioInspectionDialog, &AudioInspectionDialog::seekRequested,
                this, &MainWindow::seekTo);
        connect(m_audioInspectionDialog, &AudioInspectionDialog::selectionRequested, this,
                [this](double start, double end) {
                    m_timeline->setSelection(start, end);
                    if (start >= 0.0 && end > start) {
                        seekTo(start);
                    }
                });
    }
    m_audioInspectionDialog->setProjectAudio(m_project, m_project.sampleRate, m_selectedTrack);
    m_inspectionRefreshTimer->stop();
    m_audioInspectionDialog->setPlaybackPosition(m_positionSeconds);
    if (m_timeline->hasSelection()) {
        m_audioInspectionDialog->setSelection(m_timeline->selectionStartSeconds(),
                                              m_timeline->selectionEndSeconds());
    }
    m_audioInspectionDialog->show();
    m_audioInspectionDialog->raise();
    m_audioInspectionDialog->activateWindow();
}

void MainWindow::createUi()
{
    auto *central = new QWidget(this);
    auto *layout = new QVBoxLayout(central);
    layout->setContentsMargins(8, 8, 8, 8);

    auto *settings = new QHBoxLayout;
    m_tempo = new QDoubleSpinBox(central);
    m_tempo->setRange(1.0, 1000.0);
    m_tempo->setDecimals(2);
    m_tempo->setSuffix(QStringLiteral(" BPM"));
    m_numerator = new QSpinBox(central);
    m_numerator->setRange(1, 32);
    m_denominator = new QComboBox(central);
    for (const int denominator : {1, 2, 4, 8, 16, 32}) {
        m_denominator->addItem(QString::number(denominator), denominator);
    }
    m_sampleRate = new QComboBox(central);
    for (const int rate : {32000, 44100, 48000, 88200, 96000, 192000}) {
        m_sampleRate->addItem(QStringLiteral("%1 kHz").arg(rate / 1000.0, 0, 'g', 4), rate);
    }
    settings->addWidget(new QLabel(QStringLiteral("Tempo"), central));
    settings->addWidget(m_tempo);
    settings->addWidget(new QLabel(QStringLiteral("Time signature"), central));
    settings->addWidget(m_numerator);
    settings->addWidget(new QLabel(QStringLiteral("/"), central));
    settings->addWidget(m_denominator);
    settings->addWidget(new QLabel(QStringLiteral("Sample rate"), central));
    settings->addWidget(m_sampleRate);
    settings->addStretch();
    auto *addTrackButton = new QPushButton(central);
    addTrackButton->setObjectName(QStringLiteral("addTrackButton"));
    configureButton(addTrackButton, ButtonIcon::AddTrack, QStringLiteral("Add a new track to the project"),
                    QStringLiteral("Add track"));
    auto *newChunkButton = new ChunkToolButton(central);
    newChunkButton->setObjectName(QStringLiteral("newChunkButton"));
    settings->addWidget(addTrackButton);
    settings->addWidget(newChunkButton);
    layout->addLayout(settings);

    auto *transport = new QHBoxLayout;
    const auto addTransportButton = [this, central, transport](const QString &objectName, const QString &text,
                                                                QStyle::StandardPixmap icon, const QString &tooltip,
                                                                const QString &accessibleName,
                                                                QStyle::StandardPixmap pausedIcon = QStyle::SP_CustomBase) {
        auto *button = new QPushButton(text, central);
        button->setObjectName(objectName);
        button->setProperty("standardIcon", static_cast<int>(icon));
        if (pausedIcon != QStyle::SP_CustomBase) {
            button->setProperty("pausedStandardIcon", static_cast<int>(pausedIcon));
        }
        button->setIconSize(QSize(20, 20));
        button->setToolTip(tooltip);
        button->setAccessibleName(accessibleName);
        transport->addWidget(button);
        return button;
    };
    auto *playButton = addTransportButton(QStringLiteral("playButton"), QString(), QStyle::SP_MediaPlay,
                                         QStringLiteral("Play from the current marker"), QStringLiteral("Play"));
    auto *fromStartButton = addTransportButton(QStringLiteral("fromStartButton"), QString(), QStyle::SP_MediaSkipBackward,
                                               QStringLiteral("Play from the start"), QStringLiteral("Play from start"));
    auto *pauseButton = addTransportButton(QStringLiteral("pauseButton"), QString(), QStyle::SP_MediaPause,
                                           QStringLiteral("Pause playback"), QStringLiteral("Pause or resume playback"),
                                           QStyle::SP_MediaPlay);
    auto *stopButton = addTransportButton(QStringLiteral("stopButton"), QString(), QStyle::SP_MediaStop,
                                          QStringLiteral("Stop playback and return to the start"), QStringLiteral("Stop"));
    auto *seekStartButton = addTransportButton(QStringLiteral("seekStartButton"), QString(), QStyle::SP_MediaSkipBackward,
                                               QStringLiteral("Move the marker to the start"), QStringLiteral("Go to start"));
    auto *back30Button = addTransportButton(QStringLiteral("back30Button"), QStringLiteral("−30s"), QStyle::SP_MediaSeekBackward,
                                            QStringLiteral("Move the marker back 30 seconds"), QStringLiteral("Back 30 seconds"));
    auto *back1Button = addTransportButton(QStringLiteral("back1Button"), QStringLiteral("−1s"), QStyle::SP_MediaSeekBackward,
                                           QStringLiteral("Move the marker back 1 second"), QStringLiteral("Back 1 second"));
    auto *forward1Button = addTransportButton(QStringLiteral("forward1Button"), QStringLiteral("+1s"), QStyle::SP_MediaSeekForward,
                                              QStringLiteral("Move the marker forward 1 second"), QStringLiteral("Forward 1 second"));
    auto *forward30Button = addTransportButton(QStringLiteral("forward30Button"), QStringLiteral("+30s"), QStyle::SP_MediaSeekForward,
                                               QStringLiteral("Move the marker forward 30 seconds"), QStringLiteral("Forward 30 seconds"));
    auto *seekEndButton = addTransportButton(QStringLiteral("seekEndButton"), QString(), QStyle::SP_MediaSkipForward,
                                             QStringLiteral("Move the marker to the end"), QStringLiteral("Go to end"));
    auto *repeatButton = addTransportButton(QStringLiteral("repeatButton"), QString(), QStyle::SP_BrowserReload,
                                            QStringLiteral("Configure a repeated section"), QStringLiteral("Repeat region"));
    m_loopCheck = new QCheckBox(QStringLiteral("Loop whole piece"), central);
    m_counter = new QLabel(central);
    m_counter->setObjectName(QStringLiteral("positionCounter"));
    transport->addWidget(m_loopCheck);
    transport->addStretch();
    transport->addWidget(m_counter);
    layout->addLayout(transport);

    m_scrollArea = new QScrollArea(central);
    m_scrollArea->setWidgetResizable(false);
    m_scrollArea->setAlignment(Qt::AlignLeft | Qt::AlignTop);
    m_timeline = new TimelineWidget(m_scrollArea);
    m_scrollArea->setWidget(m_timeline);
    layout->addWidget(m_scrollArea, 1);
    setCentralWidget(central);

    connect(addTrackButton, &QPushButton::clicked, this, &MainWindow::addTrack);
    connect(newChunkButton, &QPushButton::clicked, this, [this] { addChunk(m_selectedTrack); });
    connect(playButton, &QPushButton::clicked, this, &MainWindow::play);
    connect(fromStartButton, &QPushButton::clicked, this, [this] {
        setMarkerPosition(0.0);
        play();
    });
    connect(pauseButton, &QPushButton::clicked, this, &MainWindow::pauseOrResume);
    connect(stopButton, &QPushButton::clicked, this, &MainWindow::stopPlayback);
    connect(repeatButton, &QPushButton::clicked, this, &MainWindow::configureRepeatRegion);
    connect(seekStartButton, &QPushButton::clicked, this, [this] { seekTo(0.0); });
    connect(seekEndButton, &QPushButton::clicked, this, [this] { seekTo(pieceDurationSeconds(m_project)); });
    connect(back30Button, &QPushButton::clicked, this, [this] { seekBy(-30.0); });
    connect(back1Button, &QPushButton::clicked, this, [this] { seekBy(-1.0); });
    connect(forward1Button, &QPushButton::clicked, this, [this] { seekBy(1.0); });
    connect(forward30Button, &QPushButton::clicked, this, [this] { seekBy(30.0); });
    connect(m_loopCheck, &QCheckBox::toggled, this, [this](bool checked) {
        m_project.wholePieceLoop = checked;
        markChanged();
    });
    connect(m_tempo, &QDoubleSpinBox::valueChanged, this, [this](double value) {
        m_project.tempoBpm = value;
        markChanged();
    });
    connect(m_numerator, &QSpinBox::valueChanged, this, [this](int value) {
        m_project.timeSignatureNumerator = value;
        markChanged();
    });
    connect(m_denominator, &QComboBox::currentIndexChanged, this, [this](int index) {
        if (index >= 0) {
            m_project.timeSignatureDenominator = m_denominator->currentData().toInt();
            markChanged();
        }
    });
    connect(m_sampleRate, &QComboBox::currentIndexChanged, this, [this](int index) {
        if (index >= 0) {
            m_project.sampleRate = m_sampleRate->currentData().toInt();
            markChanged();
        }
    });
    updateTransportIcons();
}

void MainWindow::connectTimeline()
{
    connect(m_timeline, &TimelineWidget::positionChanged, this, [this](double seconds) {
        setMarkerPosition(seconds);
    });
    connect(m_timeline, &TimelineWidget::sectionSelected, this, [this](double start, double end) {
        m_timeline->setSelection(start, end);
        if (m_audioInspectionDialog && m_audioInspectionDialog->hasProjectSource()) {
            m_audioInspectionDialog->setSelection(start, end);
        }
        setMarkerPosition(start);
    });
    connect(m_timeline, &TimelineWidget::trackSelected, this, [this](int trackIndex) {
        m_selectedTrack = trackIndex;
    });
    connect(m_timeline, &TimelineWidget::newChunkDropped, this, &MainWindow::addChunk);
    connect(m_timeline, &TimelineWidget::chunkEditRequested, this, &MainWindow::editChunk);
    connect(m_timeline, &TimelineWidget::chunkDeleteRequested, this, &MainWindow::deleteChunk);
    connect(m_timeline, &TimelineWidget::chunkRepeatToggled, this, &MainWindow::toggleChunkRepeat);
    connect(m_timeline, &TimelineWidget::chunkMoved, this, &MainWindow::moveChunk);
    connect(m_timeline, &TimelineWidget::trackAddedRequested, this, &MainWindow::addTrack);
    connect(m_timeline, &TimelineWidget::trackAddChunkRequested, this, &MainWindow::addChunk);
    connect(m_timeline, &TimelineWidget::trackDeleteRequested, this, &MainWindow::deleteTrack);
    connect(m_timeline, &TimelineWidget::trackRenameRequested, this, &MainWindow::renameTrack);
    connect(m_timeline, &TimelineWidget::trackMuteToggled, this, &MainWindow::toggleTrackMute);
    connect(m_timeline, &TimelineWidget::trackSoloToggled, this, &MainWindow::toggleTrackSolo);
    connect(m_timeline, &TimelineWidget::trackVolumeChanged, this, &MainWindow::setTrackVolume);
    connect(m_timeline, &TimelineWidget::trackPanChanged, this, &MainWindow::setTrackPan);
}

void MainWindow::refreshUi()
{
    const QSignalBlocker tempoBlocker(m_tempo);
    const QSignalBlocker numeratorBlocker(m_numerator);
    const QSignalBlocker denominatorBlocker(m_denominator);
    const QSignalBlocker sampleRateBlocker(m_sampleRate);
    const QSignalBlocker loopBlocker(m_loopCheck);
    m_tempo->setValue(m_project.tempoBpm);
    m_numerator->setValue(m_project.timeSignatureNumerator);
    m_denominator->setCurrentIndex(m_denominator->findData(m_project.timeSignatureDenominator));
    int rateIndex = m_sampleRate->findData(m_project.sampleRate);
    if (rateIndex < 0) {
        m_sampleRate->addItem(QStringLiteral("%1 Hz").arg(m_project.sampleRate), m_project.sampleRate);
        rateIndex = m_sampleRate->count() - 1;
    }
    m_sampleRate->setCurrentIndex(rateIndex);
    m_loopCheck->setChecked(m_project.wholePieceLoop);
    m_timeline->setProject(m_project);
    m_timeline->setPosition(m_positionSeconds);
    if (m_timeline->hasSelection()) {
        m_timeline->setSelection(m_timeline->selectionStartSeconds(), m_timeline->selectionEndSeconds());
    }
    if (m_audioInspectionDialog && m_audioInspectionDialog->isVisible()) {
        if (m_audioInspectionDialog->hasProjectSource()) {
            m_inspectionRefreshTimer->start();
            m_audioInspectionDialog->setPlaybackPosition(m_positionSeconds);
            if (m_timeline->hasSelection()) {
                m_audioInspectionDialog->setSelection(m_timeline->selectionStartSeconds(),
                                                      m_timeline->selectionEndSeconds());
            }
        }
    }
    updateStatus();
    setWindowTitle(QStringLiteral("%1%2 — Hertzlocker")
                       .arg(m_filePath.isEmpty() ? QStringLiteral("Untitled") : QFileInfo(m_filePath).fileName())
                       .arg(m_modified ? QStringLiteral("* ") : QString()));
}

void MainWindow::markChanged()
{
    m_modified = true;
    refreshUi();
}

bool MainWindow::confirmUnsavedChanges()
{
    if (!m_modified) {
        return true;
    }
    const QMessageBox::StandardButton choice = QMessageBox::warning(
        this, QStringLiteral("Unsaved changes"), QStringLiteral("Save changes before continuing?"),
        QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel, QMessageBox::Save);
    if (choice == QMessageBox::Save) {
        return m_filePath.isEmpty() ? saveProjectAs() : saveToPath(m_filePath);
    }
    return choice == QMessageBox::Discard;
}

bool MainWindow::saveToPath(const QString &path)
{
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly)) {
        QMessageBox::critical(this, QStringLiteral("Save failed"), file.errorString());
        return false;
    }
    const QByteArray json = saveProject(m_project);
    if (file.write(json) != json.size() || !file.commit()) {
        QMessageBox::critical(this, QStringLiteral("Save failed"), file.errorString());
        return false;
    }
    m_filePath = path;
    m_modified = false;
    refreshUi();
    return true;
}

bool MainWindow::saveProjectAs()
{
    QString path = QFileDialog::getSaveFileName(this, QStringLiteral("Save project"), QString(),
                                                QStringLiteral("Hertzlocker project (*.hertzlocker.json);;JSON files (*.json)"));
    if (path.isEmpty()) {
        return false;
    }
    if (!path.endsWith(QStringLiteral(".json"), Qt::CaseInsensitive)) {
        path += QStringLiteral(".hertzlocker.json");
    }
    return saveToPath(path);
}

void MainWindow::openProject()
{
    if (!confirmUnsavedChanges()) {
        return;
    }
    const QString path = QFileDialog::getOpenFileName(this, QStringLiteral("Open project"), QString(),
                                                      QStringLiteral("Hertzlocker project (*.json);;All files (*)"));
    if (path.isEmpty()) {
        return;
    }
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        QMessageBox::critical(this, QStringLiteral("Open failed"), file.errorString());
        return;
    }
    ProjectLoadResult loaded = loadProject(file.readAll());
    if (loaded.recovered) {
        QMessageBox::warning(this, QStringLiteral("Project recovery"), loaded.warnings.join(QLatin1Char('\n'))
                                 + QStringLiteral("\n\nSave the recovered project under a new name to preserve the original file."));
        m_filePath.clear();
    } else {
        m_filePath = path;
    }
    m_player.stop();
    m_project = std::move(loaded.project);
    m_modified = loaded.recovered;
    m_positionSeconds = 0.0;
    m_selectedTrack = 0;
    m_timeline->setSelection(-1.0, -1.0);
    refreshUi();
    if (loaded.recovered) {
        QMessageBox::information(this, QStringLiteral("Save recovered project"),
                                 QStringLiteral("Use File → Save As to save the recovered project under a new filename."));
    }
}

void MainWindow::importCsv()
{
    const QString path = QFileDialog::getOpenFileName(this, QStringLiteral("Import CSV"), QString(),
                                                      QStringLiteral("CSV files (*.csv);;All files (*)"));
    if (path.isEmpty()) {
        return;
    }

    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        QMessageBox::critical(this, QStringLiteral("CSV import failed"), file.errorString());
        return;
    }

    Project importedProject = m_project;
    QString error;
    if (!importCsvIntoProject(file.readAll(), &importedProject, &error)) {
        QMessageBox::critical(this, QStringLiteral("CSV import failed"), error);
        return;
    }

    m_project = std::move(importedProject);
    m_selectedTrack = std::clamp(m_selectedTrack, 0, static_cast<int>(m_project.tracks.size()) - 1);
    markChanged();
    statusBar()->showMessage(QStringLiteral("Imported CSV chunks"), 5000);
}

void MainWindow::newProject()
{
    if (!confirmUnsavedChanges()) {
        return;
    }
    m_player.stop();
    m_project = Project{};
    Track track;
    track.name = QStringLiteral("Track 1");
    m_project.tracks.append(track);
    m_filePath.clear();
    m_modified = false;
    m_positionSeconds = 0.0;
    m_selectedTrack = 0;
    m_timeline->setSelection(-1.0, -1.0);
    refreshUi();
}

void MainWindow::exportAudio()
{
    ExportDialog dialog(this);
    if (dialog.exec() != QDialog::Accepted) {
        return;
    }
    QString path = QFileDialog::getSaveFileName(this, QStringLiteral("Export WAV audio"), QString(),
                                                QStringLiteral("WAV audio (*.wav)"));
    if (path.isEmpty()) {
        return;
    }
    if (!path.endsWith(QStringLiteral(".wav"), Qt::CaseInsensitive)) {
        path += QStringLiteral(".wav");
    }
    if (QFileInfo::exists(path)
        && QMessageBox::question(this, QStringLiteral("Replace file?"),
                                 QStringLiteral("The file already exists. Replace it?"),
                                 QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes) {
        return;
    }
    AudioRenderOptions options = renderOptions(true);
    options.startSeconds = m_timeline->hasSelection() ? m_timeline->selectionStartSeconds() : 0.0;
    options.endSeconds = m_timeline->hasSelection() ? m_timeline->selectionEndSeconds() : pieceDurationSeconds(m_project);
    options.sampleRate = dialog.sampleRate();
    options.channels = dialog.channels();
    warnForAliasing(options.sampleRate);
    QString error;
    QProgressDialog progressDialog(QStringLiteral("Rendering WAV audio…"), QStringLiteral("Cancel"), 0, 0, this);
    progressDialog.setObjectName(QStringLiteral("exportProgressDialog"));
    progressDialog.setWindowTitle(QStringLiteral("Export audio"));
    configureProgressDialogCancelButton(&progressDialog);
    progressDialog.setWindowModality(Qt::WindowModal);
    progressDialog.setMinimumDuration(0);
    progressDialog.setAutoClose(false);
    progressDialog.setAutoReset(false);
    progressDialog.show();
    QCoreApplication::processEvents();

    bool progressRangeSet = false;
    const bool success = exportWav(m_project, path, options, &error,
        [&progressDialog, &progressRangeSet](qint64 completedFrames, qint64 totalFrames) {
            if (!progressRangeSet) {
                progressDialog.setRange(0, static_cast<int>(std::max<qint64>(1, totalFrames)));
                progressRangeSet = true;
            }
            progressDialog.setValue(static_cast<int>(completedFrames));
            QCoreApplication::processEvents();
            return !progressDialog.wasCanceled();
        });
    if (!success) {
        const bool canceled = progressDialog.wasCanceled();
        progressDialog.close();
        if (!canceled) {
            QMessageBox::critical(this, QStringLiteral("Export failed"), error);
        }
        return;
    }
    progressDialog.setValue(progressDialog.maximum());
    progressDialog.close();
    statusBar()->showMessage(QStringLiteral("Exported %1").arg(QFileInfo(path).fileName()), 5000);
}

void MainWindow::addTrack()
{
    bool ok = false;
    const QString name = QInputDialog::getText(this, QStringLiteral("Add track"), QStringLiteral("Track name"),
                                               QLineEdit::Normal,
                                               QStringLiteral("Track %1").arg(m_project.tracks.size() + 1), &ok);
    if (!ok) {
        return;
    }
    Track track;
    track.name = name.trimmed().isEmpty() ? QStringLiteral("Track %1").arg(m_project.tracks.size() + 1) : name.trimmed();
    m_project.tracks.append(track);
    m_selectedTrack = m_project.tracks.size() - 1;
    markChanged();
}

void MainWindow::deleteTrack(int trackIndex)
{
    if (trackIndex < 0 || trackIndex >= m_project.tracks.size()) {
        return;
    }
    if (QMessageBox::question(this, QStringLiteral("Delete track?"),
                              QStringLiteral("Delete %1 and all of its chunks?").arg(m_project.tracks.at(trackIndex).name),
                              QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes) {
        return;
    }
    m_project.tracks.removeAt(trackIndex);
    const int trackCount = static_cast<int>(m_project.tracks.size());
    m_selectedTrack = std::clamp(m_selectedTrack, 0, std::max(0, trackCount - 1));
    markChanged();
}

void MainWindow::renameTrack(int trackIndex)
{
    if (trackIndex < 0 || trackIndex >= m_project.tracks.size()) {
        return;
    }
    Track &track = m_project.tracks[trackIndex];
    const QString currentName = track.name.isEmpty()
        ? QStringLiteral("Track %1").arg(trackIndex + 1) : track.name;
    bool accepted = false;
    const QString name = QInputDialog::getText(this, QStringLiteral("Rename track"), QStringLiteral("Track name"),
                                               QLineEdit::Normal, currentName, &accepted).trimmed();
    if (!accepted || name == track.name) {
        return;
    }
    track.name = name;
    markChanged();
}

void MainWindow::addChunk(int trackIndex)
{
    if (m_project.tracks.isEmpty()) {
        QMessageBox::information(this, QStringLiteral("No tracks"),
                                 QStringLiteral("Add a track before creating a chunk."));
        return;
    }
    if (trackIndex < 0 || trackIndex >= m_project.tracks.size()) {
        trackIndex = std::clamp(m_selectedTrack, 0, static_cast<int>(m_project.tracks.size()) - 1);
    }
    ChunkDialog dialog(nullptr, m_project.tracks, trackIndex, this);
    if (dialog.exec() != QDialog::Accepted) {
        return;
    }
    const int destinationTrack = dialog.trackIndex();
    if (destinationTrack < 0 || destinationTrack >= m_project.tracks.size()) {
        return;
    }
    const Chunk chunk = dialog.chunk();
    if (!chunk.rest && chunk.frequencyHz >= m_project.sampleRate / 2.0) {
        QMessageBox::warning(this, QStringLiteral("Frequency warning"),
                             QStringLiteral("This frequency is at or above half the sample rate and cannot be reproduced faithfully. It will still be accepted."));
    }
    m_project.tracks[destinationTrack].chunks.append(chunk);
    m_selectedTrack = destinationTrack;
    markChanged();
}

void MainWindow::editChunk(int trackIndex, int chunkIndex)
{
    if (trackIndex < 0 || trackIndex >= m_project.tracks.size()
        || chunkIndex < 0 || chunkIndex >= m_project.tracks.at(trackIndex).chunks.size()) {
        return;
    }
    const Chunk existing = m_project.tracks.at(trackIndex).chunks.at(chunkIndex);
    ChunkDialog dialog(&existing, m_project.tracks, trackIndex, this);
    if (dialog.exec() != QDialog::Accepted) {
        return;
    }
    const Chunk chunk = dialog.chunk();
    if (!chunk.rest && chunk.frequencyHz >= m_project.sampleRate / 2.0) {
        QMessageBox::warning(this, QStringLiteral("Frequency warning"),
                             QStringLiteral("This frequency is at or above half the sample rate and cannot be reproduced faithfully. It will still be accepted."));
    }
    m_project.tracks[trackIndex].chunks[chunkIndex] = chunk;
    markChanged();
}

void MainWindow::deleteChunk(int trackIndex, int chunkIndex)
{
    if (trackIndex < 0 || trackIndex >= m_project.tracks.size()
        || chunkIndex < 0 || chunkIndex >= m_project.tracks.at(trackIndex).chunks.size()) {
        return;
    }
    m_project.tracks[trackIndex].chunks.removeAt(chunkIndex);
    markChanged();
}

void MainWindow::moveChunk(int fromTrack, int fromChunk, int toTrack, int toChunk)
{
    if (fromTrack < 0 || fromTrack >= m_project.tracks.size() || toTrack < 0 || toTrack >= m_project.tracks.size()
        || fromChunk < 0 || fromChunk >= m_project.tracks.at(fromTrack).chunks.size()) {
        return;
    }
    toChunk = std::clamp(toChunk, 0, static_cast<int>(m_project.tracks.at(toTrack).chunks.size()));
    if (fromTrack == toTrack && (toChunk == fromChunk || toChunk == fromChunk + 1)) {
        return;
    }
    Chunk chunk = m_project.tracks[fromTrack].chunks.takeAt(fromChunk);
    if (fromTrack == toTrack && toChunk > fromChunk) {
        --toChunk;
    }
    toChunk = std::clamp(toChunk, 0, static_cast<int>(m_project.tracks.at(toTrack).chunks.size()));
    m_project.tracks[toTrack].chunks.insert(toChunk, chunk);
    markChanged();
}

void MainWindow::toggleChunkRepeat(int trackIndex, int chunkIndex)
{
    if (trackIndex < 0 || trackIndex >= m_project.tracks.size()
        || chunkIndex < 0 || chunkIndex >= m_project.tracks.at(trackIndex).chunks.size()) {
        return;
    }
    m_project.tracks[trackIndex].chunks[chunkIndex].repeatUntilEnd =
        !m_project.tracks.at(trackIndex).chunks.at(chunkIndex).repeatUntilEnd;
    markChanged();
}

void MainWindow::toggleTrackMute(int trackIndex)
{
    if (trackIndex >= 0 && trackIndex < m_project.tracks.size()) {
        m_project.tracks[trackIndex].muted = !m_project.tracks.at(trackIndex).muted;
        markChanged();
    }
}

void MainWindow::toggleTrackSolo(int trackIndex)
{
    if (trackIndex < 0 || trackIndex >= m_project.tracks.size()) {
        return;
    }
    const bool solo = !m_project.tracks.at(trackIndex).solo;
    for (Track &track : m_project.tracks) {
        track.solo = false;
    }
    m_project.tracks[trackIndex].solo = solo;
    markChanged();
}

void MainWindow::setTrackVolume(int trackIndex, double volumePercent)
{
    if (trackIndex >= 0 && trackIndex < m_project.tracks.size()) {
        m_project.tracks[trackIndex].volumePercent = volumePercent;
        markChanged();
    }
}

void MainWindow::setTrackPan(int trackIndex, double pan)
{
    if (trackIndex >= 0 && trackIndex < m_project.tracks.size()) {
        m_project.tracks[trackIndex].pan = pan;
        markChanged();
    }
}

void MainWindow::play()
{
    if (m_project.tracks.isEmpty() || pieceDurationSeconds(m_project) <= 0.0) {
        statusBar()->showMessage(QStringLiteral("Add a tone or rest before playback."), 3000);
        return;
    }
    setMarkerPosition(m_positionSeconds);
    m_player.stop();
    m_playbackTimer->stop();
    m_wasPlaying = false;
    m_isPaused = false;
    AudioRenderOptions options = renderOptions(!m_project.wholePieceLoop);
    m_playbackEndSeconds = options.endSeconds;
    warnForAliasing(options.sampleRate);
    QString error;
    if (!m_player.play(m_project, options, &error)) {
        updateTransportIcons();
        QMessageBox::warning(this, QStringLiteral("Playback unavailable"), error);
        return;
    }
    m_isPaused = false;
    m_wasPlaying = true;
    m_playbackTimer->start();
    updateTransportIcons();
}

void MainWindow::warnForAliasing(int sampleRate)
{
    for (const Track &track : m_project.tracks) {
        for (const Chunk &chunk : track.chunks) {
            if (!chunk.rest && chunk.frequencyHz >= sampleRate / 2.0) {
                QMessageBox::warning(this, QStringLiteral("Frequency warning"),
                                     QStringLiteral("One or more tones are at or above half the selected sample rate and cannot be reproduced faithfully. Playback or export will continue."));
                return;
            }
        }
    }
}

void MainWindow::pauseOrResume()
{
    if (!m_wasPlaying) {
        return;
    }
    if (m_isPaused) {
        m_player.resume();
        m_isPaused = false;
    } else {
        m_player.pause();
        m_isPaused = true;
    }
    updateTransportIcons();
}

void MainWindow::stopPlayback()
{
    m_player.stop();
    m_playbackTimer->stop();
    m_wasPlaying = false;
    m_isPaused = false;
    setMarkerPosition(0.0);
    updateTransportIcons();
}

void MainWindow::seekTo(double seconds)
{
    const double duration = pieceDurationSeconds(m_project);
    const double target = std::clamp(seconds, 0.0, duration);
    const bool wasPlaying = m_wasPlaying;
    const bool wasPaused = m_isPaused;
    if (wasPlaying) {
        m_player.stop();
        m_playbackTimer->stop();
        m_wasPlaying = false;
        m_isPaused = false;
    }

    setMarkerPosition(target);
    if (target >= duration || !wasPlaying) {
        if (target >= duration) {
            m_player.stop();
            m_playbackTimer->stop();
            m_wasPlaying = false;
            m_isPaused = false;
        }
        updateTransportIcons();
        return;
    }

    play();
    if (m_wasPlaying && wasPaused) {
        m_player.pause();
        m_isPaused = true;
        updateTransportIcons();
    }
}

void MainWindow::seekBy(double seconds)
{
    seekTo(m_positionSeconds + seconds);
}

void MainWindow::setMarkerPosition(double seconds)
{
    m_positionSeconds = std::clamp(seconds, 0.0, pieceDurationSeconds(m_project));
    m_timeline->setPosition(m_positionSeconds);
    if (m_audioInspectionDialog && m_audioInspectionDialog->hasProjectSource()) {
        m_audioInspectionDialog->setPlaybackPosition(m_positionSeconds);
    }
    m_scrollArea->horizontalScrollBar()->setValue(
        m_timeline->positionPixel() - m_scrollArea->viewport()->width() / 2);
    updateStatus();
}

void MainWindow::updateTransportIcons()
{
    for (QPushButton *button : findChildren<QPushButton *>()) {
        const QVariant iconValue = button->property("standardIcon");
        if (!iconValue.isValid()) {
            continue;
        }
        int icon = iconValue.toInt();
        if (button->objectName() == QStringLiteral("pauseButton") && m_isPaused) {
            const QVariant pausedIcon = button->property("pausedStandardIcon");
            if (pausedIcon.isValid()) {
                icon = pausedIcon.toInt();
            }
        }
        button->setIcon(button->style()->standardIcon(static_cast<QStyle::StandardPixmap>(icon), nullptr, button));
    }
}

void MainWindow::updatePlayback()
{
    if (!m_wasPlaying || m_isPaused) {
        return;
    }
    setMarkerPosition(m_player.positionSeconds());
    if (!m_player.isActive()) {
        if (m_project.wholePieceLoop) {
            m_positionSeconds = 0.0;
            play();
        } else {
            m_wasPlaying = false;
            m_playbackTimer->stop();
            setMarkerPosition(m_playbackEndSeconds);
            updateTransportIcons();
        }
    }
}

AudioRenderOptions MainWindow::renderOptions(bool useSelection) const
{
    AudioRenderOptions options;
    options.sampleRate = m_project.sampleRate;
    options.channels = 2;
    options.startSeconds = std::clamp(m_positionSeconds, 0.0, pieceDurationSeconds(m_project));
    options.endSeconds = pieceDurationSeconds(m_project);
    if (useSelection && m_timeline->hasSelection()) {
        const double selectionStart = m_timeline->selectionStartSeconds();
        const double selectionEnd = m_timeline->selectionEndSeconds();
        if (options.startSeconds >= selectionStart && options.startSeconds < selectionEnd) {
            options.endSeconds = selectionEnd;
        }
    }
    if (m_project.sectionRepeatEnabled) {
        options.repeatStartSeconds = m_project.sectionRepeatStartSeconds;
        options.repeatEndSeconds = m_project.sectionRepeatEndSeconds;
        options.repeatTotalPlays = m_project.sectionRepeatTotalPlays;
    }
    return options;
}

void MainWindow::configureRepeatRegion()
{
    const double duration = pieceDurationSeconds(m_project);
    if (duration <= 0.0) {
        QMessageBox::information(this, QStringLiteral("Repeat region"), QStringLiteral("Add content before setting a repeat region."));
        return;
    }
    QDialog dialog(this);
    dialog.setWindowTitle(QStringLiteral("Section repeat"));
    auto *layout = new QVBoxLayout(&dialog);
    auto *form = new QFormLayout;
    auto *enabled = new QCheckBox(QStringLiteral("Enable section repeat"), &dialog);
    enabled->setChecked(m_project.sectionRepeatEnabled);
    auto *start = new QDoubleSpinBox(&dialog);
    auto *end = new QDoubleSpinBox(&dialog);
    start->setRange(0.0, duration);
    end->setRange(0.001, duration);
    start->setDecimals(3);
    end->setDecimals(3);
    start->setSuffix(QStringLiteral(" s"));
    end->setSuffix(QStringLiteral(" s"));
    start->setValue(m_project.sectionRepeatEnabled ? m_project.sectionRepeatStartSeconds : 0.0);
    end->setValue(m_project.sectionRepeatEnabled ? m_project.sectionRepeatEndSeconds : duration);
    auto *count = new QSpinBox(&dialog);
    count->setRange(1, 1000);
    count->setValue(m_project.sectionRepeatTotalPlays);
    form->addRow(enabled);
    form->addRow(QStringLiteral("Start (inclusive)"), start);
    form->addRow(QStringLiteral("End (exclusive)"), end);
    form->addRow(QStringLiteral("Total plays"), count);
    layout->addLayout(form);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
    configureDialogButtons(buttons, QStringLiteral("Apply the repeat-region settings"));
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    layout->addWidget(buttons);
    if (dialog.exec() != QDialog::Accepted) {
        return;
    }
    if (end->value() <= start->value()) {
        QMessageBox::warning(this, QStringLiteral("Invalid repeat region"), QStringLiteral("The end must be after the start."));
        return;
    }
    m_project.sectionRepeatEnabled = enabled->isChecked();
    m_project.sectionRepeatStartSeconds = start->value();
    m_project.sectionRepeatEndSeconds = end->value();
    m_project.sectionRepeatTotalPlays = count->value();
    markChanged();
    statusBar()->showMessage(m_project.sectionRepeatEnabled ? QStringLiteral("Section repeat enabled") : QStringLiteral("Section repeat disabled"), 3000);
}

void MainWindow::updateStatus()
{
    m_counter->setText(QStringLiteral("Position %1 / %2")
                           .arg(displayDuration(m_positionSeconds), displayDuration(pieceDurationSeconds(m_project))));
}

void MainWindow::showAbout()
{
    QMessageBox::about(this, QStringLiteral("About Hertzlocker"),
                       QStringLiteral("<b>Hertzlocker</b><br>Compose and play sine-wave tracks using values in hertz.<br><br>"
                                      "Built with <a href=\"https://www.qt.io/\">Qt 6</a> (LGPL/GPL options; module terms apply). "
                                      "<a href=\"https://github.com/cmbsolver/hertzlocker\">Project repository</a><br>"
                                      "Licensed under GPLv3."));
}

void MainWindow::closeEvent(QCloseEvent *event)
{
    if (confirmUnsavedChanges()) {
        m_player.stop();
        event->accept();
    } else {
        event->ignore();
    }
}