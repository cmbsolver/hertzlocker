#include "spectrumdialog.h"

#include "buttonicons.h"

#include <QApplication>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QLabel>
#include <QPainter>
#include <QPainterPath>
#include <QPalette>
#include <QProgressDialog>
#include <QPushButton>
#include <QVBoxLayout>
#include <QWidget>

#include <algorithm>
#include <cmath>

namespace {

QString displayFrequency(double frequency)
{
    if (frequency >= 1000.0) {
        return QStringLiteral("%1 kHz").arg(frequency / 1000.0, 0, 'g', 4);
    }
    return QStringLiteral("%1 Hz").arg(frequency, 0, 'g', 4);
}

class SpectrumPlot final : public QWidget {
public:
    explicit SpectrumPlot(QWidget *parent = nullptr)
        : QWidget(parent)
    {
        setObjectName(QStringLiteral("spectrumPlot"));
        setMinimumSize(500, 300);
        setAutoFillBackground(true);
    }

    void setSpectrum(const SpectrumData &spectrum)
    {
        m_spectrum = spectrum;
        update();
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.fillRect(rect(), palette().color(QPalette::Base));
        const QRectF plotRect(72.0, 16.0, std::max(1, width() - 96), std::max(1, height() - 68));
        const QColor gridColor = palette().color(QPalette::Mid);
        painter.setPen(QPen(gridColor, 1));
        for (int level = 0; level >= -120; level -= 20) {
            const double y = plotRect.bottom() - (level + 120.0) / 120.0 * plotRect.height();
            painter.drawLine(QPointF(plotRect.left(), y), QPointF(plotRect.right(), y));
            painter.setPen(palette().color(QPalette::Text));
            painter.drawText(QRectF(0.0, y - 10.0, plotRect.left() - 10.0, 20.0), Qt::AlignRight | Qt::AlignVCenter,
                             QStringLiteral("%1 dBFS").arg(level));
            painter.setPen(QPen(gridColor, 1));
        }

        const double nyquist = m_spectrum.sampleRate > 0 ? m_spectrum.sampleRate / 2.0 : 24000.0;
        const double minimumFrequency = std::min(20.0, nyquist / 10.0);
        const double logMinimum = std::log10(std::max(1.0, minimumFrequency));
        const double logMaximum = std::log10(std::max(minimumFrequency * 10.0, nyquist));
        const auto xForFrequency = [&](double frequency) {
            const double fraction = (std::log10(std::max(minimumFrequency, frequency)) - logMinimum)
                / (logMaximum - logMinimum);
            return plotRect.left() + fraction * plotRect.width();
        };
        const auto yForLevel = [&](double level) {
            return plotRect.bottom() - (std::clamp(level, -120.0, 0.0) + 120.0) / 120.0 * plotRect.height();
        };

        QVector<double> ticks{20.0, 100.0, 1000.0, 10000.0, nyquist};
        std::sort(ticks.begin(), ticks.end());
        double previousTick = -1.0;
        for (const double tick : ticks) {
            if (tick < minimumFrequency || tick > nyquist || std::abs(tick - previousTick) < 0.1) {
                continue;
            }
            previousTick = tick;
            const double x = xForFrequency(tick);
            painter.setPen(QPen(gridColor, 1));
            painter.drawLine(QPointF(x, plotRect.top()), QPointF(x, plotRect.bottom()));
            painter.setPen(palette().color(QPalette::Text));
            painter.drawText(QRectF(x - 36.0, plotRect.bottom() + 5.0, 72.0, 20.0), Qt::AlignHCenter | Qt::AlignTop,
                             displayFrequency(tick));
        }

        if (m_spectrum.levelsDbFs.isEmpty()) {
            painter.setPen(palette().color(QPalette::Text));
            painter.drawText(plotRect, Qt::AlignCenter, QStringLiteral("Open a WAV file to view its spectrum"));
        } else {
            QPainterPath path;
            bool started = false;
            for (qsizetype index = 0; index < m_spectrum.levelsDbFs.size(); ++index) {
                const double frequency = m_spectrum.frequenciesHz.at(index);
                if (frequency < minimumFrequency || frequency > nyquist) {
                    continue;
                }
                const QPointF point(xForFrequency(frequency), yForLevel(m_spectrum.levelsDbFs.at(index)));
                if (!started) {
                    path.moveTo(point);
                    started = true;
                } else {
                    path.lineTo(point);
                }
            }
            QPen spectrumPen(palette().color(QPalette::Highlight), 1.5);
            painter.setPen(spectrumPen);
            painter.drawPath(path);
            painter.setPen(QPen(palette().color(QPalette::Highlight), 1, Qt::DashLine));
            const double peakX = xForFrequency(m_spectrum.peakFrequencyHz);
            painter.drawLine(QPointF(peakX, plotRect.top()), QPointF(peakX, plotRect.bottom()));
            painter.setPen(palette().color(QPalette::Text));
            painter.drawText(QRectF(plotRect.left(), height() - 23.0, plotRect.width(), 18.0), Qt::AlignCenter,
                             QStringLiteral("Frequency (log scale)   Peak %1 at %2 dBFS")
                                 .arg(displayFrequency(m_spectrum.peakFrequencyHz))
                                 .arg(m_spectrum.peakLevelDbFs, 0, 'f', 1));
        }
        painter.setPen(QPen(palette().color(QPalette::Mid), 1));
        painter.drawRect(plotRect);
    }

private:
    SpectrumData m_spectrum;
};

} // namespace

SpectrumDialog::SpectrumDialog(QWidget *parent)
    : QDialog(parent)
{
    setWindowTitle(QStringLiteral("Spectrum analyzer"));
    setObjectName(QStringLiteral("spectrumAnalyzerDialog"));
    resize(900, 560);

    auto *layout = new QVBoxLayout(this);
    auto *toolbar = new QHBoxLayout;
    auto *openButton = new QPushButton(this);
    openButton->setObjectName(QStringLiteral("openSpectrumWavButton"));
    configureButton(openButton, ButtonIcon::OpenFile, QStringLiteral("Open a WAV file for spectrum analysis"),
                    QStringLiteral("Open WAV"));
    toolbar->addWidget(openButton);
    m_info = new QLabel(QStringLiteral("Open an uncompressed WAV file to analyze its frequency content."), this);
    m_info->setObjectName(QStringLiteral("spectrumInfoLabel"));
    m_info->setWordWrap(true);
    toolbar->addWidget(m_info, 1);
    layout->addLayout(toolbar);

    auto *plot = new SpectrumPlot(this);
    m_plot = plot;
    layout->addWidget(m_plot, 1);
    m_status = new QLabel(QStringLiteral("Supports PCM and IEEE float WAV files."), this);
    m_status->setObjectName(QStringLiteral("spectrumStatusLabel"));
    layout->addWidget(m_status);

    connect(openButton, &QPushButton::clicked, this, &SpectrumDialog::chooseFile);
}

bool SpectrumDialog::analyzeFile(const QString &path)
{
    QProgressDialog progressDialog(QStringLiteral("Reading and analyzing WAV audio…"),
                                   QStringLiteral("Cancel"), 0, 100, this);
    progressDialog.setWindowTitle(QStringLiteral("Spectrum analysis"));
    configureProgressDialogCancelButton(&progressDialog);
    progressDialog.setWindowModality(Qt::ApplicationModal);
    progressDialog.setMinimumDuration(0);
    progressDialog.setAutoClose(false);
    progressDialog.setAutoReset(false);
    progressDialog.show();
    QApplication::processEvents();

    SpectrumData result;
    QString error;
    const bool success = analyzeWavSpectrum(path, &result, &error,
        [&progressDialog](qint64 completed, qint64 total) {
            if (progressDialog.wasCanceled()) {
                return false;
            }
            const int percent = total > 0 ? static_cast<int>(completed * 100 / total) : 0;
            progressDialog.setValue(percent);
            QApplication::processEvents();
            return !progressDialog.wasCanceled();
        });
    const bool canceled = progressDialog.wasCanceled();
    progressDialog.close();
    if (!success) {
        if (canceled) {
            m_status->setText(QStringLiteral("Analysis cancelled; the previous spectrum is unchanged."));
        } else {
            m_status->setText(error.isEmpty() ? QStringLiteral("Unable to analyze this WAV file.") : error);
        }
        return false;
    }

    m_spectrum = std::move(result);
    m_loadedFilePath = path;
    static_cast<SpectrumPlot *>(m_plot)->setSpectrum(m_spectrum);
    const double duration = static_cast<double>(m_spectrum.frameCount) / m_spectrum.sampleRate;
    m_info->setText(QStringLiteral("%1 | %2 Hz | %3 channel(s) | %4 s | %5 Hz/bin | Nyquist %6 Hz")
        .arg(QFileInfo(path).fileName())
        .arg(m_spectrum.sampleRate)
        .arg(m_spectrum.channels)
        .arg(duration, 0, 'f', 2)
        .arg(static_cast<double>(m_spectrum.sampleRate) / m_spectrum.fftSize, 0, 'f', 2)
        .arg(m_spectrum.sampleRate / 2));
    m_status->setText(m_spectrum.peakLevelDbFs <= -120.0
        ? QStringLiteral("Analysis complete. No measurable signal was found.")
        : QStringLiteral("Analysis complete. Peak: %1 at %2 dBFS.")
              .arg(displayFrequency(m_spectrum.peakFrequencyHz))
              .arg(m_spectrum.peakLevelDbFs, 0, 'f', 1));
    return true;
}

const SpectrumData &SpectrumDialog::spectrum() const
{
    return m_spectrum;
}

QString SpectrumDialog::loadedFilePath() const
{
    return m_loadedFilePath;
}

void SpectrumDialog::chooseFile()
{
    const QString path = QFileDialog::getOpenFileName(this, QStringLiteral("Open WAV file"), QString(),
                                                      QStringLiteral("WAV audio (*.wav *.wave);;All files (*)"));
    if (!path.isEmpty()) {
        analyzeFile(path);
    }
}