#pragma once

#include "audio.h"
#include "project.h"
#include "theme.h"

#include <QMainWindow>
#include <QPointer>

class QCheckBox;
class QComboBox;
class QLabel;
class QPushButton;
class QScrollArea;
class QSpinBox;
class QDoubleSpinBox;
class QTimer;
class TimelineWidget;
class SpectrumDialog;
class AudioInspectionDialog;

class MainWindow : public QMainWindow {
    Q_OBJECT

public:
    explicit MainWindow(ThemeController &themeController, QWidget *parent = nullptr);
    ~MainWindow() override;

protected:
    void closeEvent(QCloseEvent *event) override;

private:
    void createMenus();
    void createUi();
    void connectTimeline();
    void refreshUi();
    void markChanged();
    bool confirmUnsavedChanges();
    bool saveToPath(const QString &path);
    bool saveProjectAs();
    void openProject();
    void openSpectrumAnalyzer();
    void openAudioInspection();
    void importCsv();
    void newProject();
    void exportAudio();
    void addTrack();
    void deleteTrack(int trackIndex);
    void renameTrack(int trackIndex);
    void addChunk(int trackIndex);
    void editChunk(int trackIndex, int chunkIndex);
    void deleteChunk(int trackIndex, int chunkIndex);
    void moveChunk(int fromTrack, int fromChunk, int toTrack, int toChunk);
    void toggleChunkRepeat(int trackIndex, int chunkIndex);
    void toggleTrackMute(int trackIndex);
    void toggleTrackSolo(int trackIndex);
    void setTrackVolume(int trackIndex, double volumePercent);
    void setTrackPan(int trackIndex, double pan);
    void play();
    void warnForAliasing(int sampleRate);
    void pauseOrResume();
    void stopPlayback();
    void seekTo(double seconds);
    void seekBy(double seconds);
    void setMarkerPosition(double seconds);
    void updateTransportIcons();
    void updatePlayback();
    AudioRenderOptions renderOptions(bool useSelection) const;
    void configureRepeatRegion();
    void updateStatus();
    void showAbout();

    Project m_project;
    ThemeController &m_themeController;
    AudioPlayer m_player;
    QString m_filePath;
    bool m_modified = false;
    bool m_isPaused = false;
    bool m_wasPlaying = false;
    double m_positionSeconds = 0.0;
    double m_playbackEndSeconds = 0.0;
    int m_selectedTrack = 0;

    TimelineWidget *m_timeline = nullptr;
    QPointer<SpectrumDialog> m_spectrumDialog;
    QPointer<AudioInspectionDialog> m_audioInspectionDialog;
    QScrollArea *m_scrollArea = nullptr;
    QDoubleSpinBox *m_tempo = nullptr;
    QSpinBox *m_numerator = nullptr;
    QComboBox *m_denominator = nullptr;
    QComboBox *m_sampleRate = nullptr;
    QCheckBox *m_loopCheck = nullptr;
    QLabel *m_counter = nullptr;
    QTimer *m_playbackTimer = nullptr;
    QTimer *m_inspectionRefreshTimer = nullptr;
};