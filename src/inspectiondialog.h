#pragma once

#include "project.h"
#include "spectrum.h"

#include <QDialog>

#include <atomic>
#include <memory>
#include <optional>

class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QSlider;
class QTabWidget;
class InspectionPlot;

class AudioInspectionDialog final : public QDialog {
    Q_OBJECT

public:
    explicit AudioInspectionDialog(QWidget *parent = nullptr);
    ~AudioInspectionDialog() override;

    void setProjectAudio(const Project &project, int sampleRate, int initialTrack = 0);
    void setAudioBuffer(FloatAudioBuffer buffer, const QString &title);
    void setPlaybackPosition(double seconds);
    void setSelection(double startSeconds, double endSeconds);
    bool hasProjectSource() const;
    bool exportPdfReport(const QString &path, bool fullBuffer, QString *error = nullptr);

signals:
    void seekRequested(double seconds);
    void selectionRequested(double startSeconds, double endSeconds);

private:
    void chooseWavFile();
    void exportPng();
    void choosePdfReportPath();
    void renderSelectedSource();
    void setCurrentBuffer(FloatAudioBuffer buffer, const QString &title);
    void startSpectrogram();
    void rebuildPhaseChoices();
    void renderPhaseSources();
    void updateReadout(double seconds, qint64 sampleIndex, double amplitude,
                       double frequencyHz, double levelDbFs, const QString &channelLabel);
    void cancelTasks();

    std::optional<Project> m_project;
    std::shared_ptr<FloatAudioBuffer> m_buffer;
    std::shared_ptr<FloatAudioBuffer> m_phaseBufferA;
    std::shared_ptr<FloatAudioBuffer> m_phaseBufferB;
    std::shared_ptr<SpectrogramData> m_spectrogramData;
    std::shared_ptr<SpectrogramData> m_spectrogramDataRight;
    std::shared_ptr<std::atomic_bool> m_renderCancellation;
    std::shared_ptr<std::atomic_bool> m_stftCancellation;
    std::shared_ptr<std::atomic_bool> m_phaseCancellation;
    quint64 m_renderRequest = 0;
    quint64 m_stftRequest = 0;
    quint64 m_phaseRequest = 0;
    int m_sampleRate = 48000;
    bool m_renderPending = false;
    bool m_stftPending = false;
    bool m_phasePending = false;

    QComboBox *m_source = nullptr;
    QComboBox *m_channel = nullptr;
    QComboBox *m_fftSize = nullptr;
    QComboBox *m_overlap = nullptr;
    QComboBox *m_window = nullptr;
    QComboBox *m_frequencyScale = nullptr;
    QComboBox *m_palette = nullptr;
    QComboBox *m_phaseSourceA = nullptr;
    QComboBox *m_phaseSourceB = nullptr;
    QDoubleSpinBox *m_minimumHz = nullptr;
    QDoubleSpinBox *m_maximumHz = nullptr;
    QSlider *m_floorDb = nullptr;
    QSlider *m_ceilingDb = nullptr;
    QDoubleSpinBox *m_persistence = nullptr;
    QCheckBox *m_showAxes = nullptr;
    QTabWidget *m_tabs = nullptr;
    InspectionPlot *m_waveform = nullptr;
    InspectionPlot *m_waveformRight = nullptr;
    InspectionPlot *m_spectrogram = nullptr;
    InspectionPlot *m_spectrogramRight = nullptr;
    QLabel *m_waveformChannelLabel = nullptr;
    QLabel *m_waveformRightChannelLabel = nullptr;
    QLabel *m_spectrogramChannelLabel = nullptr;
    QLabel *m_spectrogramRightChannelLabel = nullptr;
    InspectionPlot *m_phase = nullptr;
    QLabel *m_info = nullptr;
    QLabel *m_status = nullptr;
    QLabel *m_readout = nullptr;

    void updateChannelViews();
};