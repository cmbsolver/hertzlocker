#include "inspectiondialog.h"

#include "audio.h"
#include "buttonicons.h"

#include <QCheckBox>
#include <QColor>
#include <QComboBox>
#include <QApplication>
#include <QCoreApplication>
#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QFont>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QImage>
#include <QInputDialog>
#include <QLabel>
#include <QMetaObject>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPageLayout>
#include <QPageSize>
#include <QPen>
#include <QPdfWriter>
#include <QPointer>
#include <QPushButton>
#include <QProgressDialog>
#include <QRunnable>
#include <QResizeEvent>
#include <QSaveFile>
#include <QSignalBlocker>
#include <QSlider>
#include <QTabWidget>
#include <QThreadPool>
#include <QVBoxLayout>
#include <QWheelEvent>

#include <algorithm>
#include <cmath>
#include <functional>
#include <numbers>
#include <QStringList>
#include <utility>

namespace {

constexpr int MaximumRenderBytes = 512 * 1024 * 1024;
constexpr double MinimumLevelDb = -120.0;

QString displayDuration(double seconds)
{
    return QStringLiteral("%1 s").arg(seconds, 0, 'f', 3);
}

bool renderSnapshot(Project project, int sampleRate, int sourceTrack,
                    const std::shared_ptr<std::atomic_bool> &cancelled,
                    FloatAudioBuffer *buffer, QString *error, int outputChannels = 2)
{
    const double duration = pieceDurationSeconds(project);
    if (!std::isfinite(duration) || duration < 0.0 || sampleRate <= 0) {
        if (error) {
            *error = QStringLiteral("The project timeline is invalid.");
        }
        return false;
    }
    if (sourceTrack >= 0) {
        if (sourceTrack >= project.tracks.size()) {
            if (error) {
                *error = QStringLiteral("The selected track no longer exists.");
            }
            return false;
        }
        for (int index = 0; index < project.tracks.size(); ++index) {
            Track &track = project.tracks[index];
            track.muted = track.muted || index != sourceTrack;
            track.solo = false;
        }
    }

    const qint64 maximumSamples = MaximumRenderBytes / static_cast<qint64>(sizeof(float));
    if (outputChannels <= 0 || duration > static_cast<double>(maximumSamples / outputChannels) / sampleRate) {
        if (error) {
            *error = QStringLiteral("This project is too large to inspect in memory (maximum 512 MiB per render).");
        }
        return false;
    }
    const qint64 frames = static_cast<qint64>(std::ceil(duration * sampleRate));
    if (cancelled->load()) {
        return false;
    }
    AudioRenderOptions options;
    options.endSeconds = duration;
    options.sampleRate = sampleRate;
    options.channels = outputChannels;
    QVector<float> samples = renderAudio(project, options,
        [&cancelled](qint64, qint64) { return !cancelled->load(); });
    if (cancelled->load()) {
        return false;
    }
    if (frames > 0 && samples.isEmpty()) {
        if (error) {
            *error = QStringLiteral("The project audio could not be rendered.");
        }
        return false;
    }
    buffer->sampleRate = sampleRate;
    buffer->channels = outputChannels;
    buffer->samples = std::move(samples);
    return true;
}

double safeDb(double amplitude)
{
    return amplitude > 0.0 ? std::max(MinimumLevelDb, 20.0 * std::log10(amplitude)) : MinimumLevelDb;
}

} // namespace

class InspectionPlot final : public QWidget {
public:
    enum class Kind {
        Waveform,
        Spectrogram,
        Phase
    };

    using Readout = std::function<void(double, qint64, double, double, double)>;
    using Seek = std::function<void(double)>;
    using Select = std::function<void(double, double)>;
    using ViewChanged = std::function<void(double, double)>;

    explicit InspectionPlot(Kind kind, QWidget *parent = nullptr)
        : QWidget(parent), m_kind(kind)
    {
        setMinimumSize(520, kind == Kind::Phase ? 300 : 160);
        setMouseTracking(true);
        setFocusPolicy(Qt::StrongFocus);
        setAutoFillBackground(true);
    }

    void setCallbacks(Readout readout, Seek seek, Select select)
    {
        m_readout = std::move(readout);
        m_seek = std::move(seek);
        m_select = std::move(select);
    }

    void setViewChanged(ViewChanged viewChanged)
    {
        m_viewChanged = std::move(viewChanged);
    }

    void setBuffer(std::shared_ptr<FloatAudioBuffer> buffer)
    {
        m_buffer = std::move(buffer);
        m_viewStart = 0.0;
        m_visibleSeconds = std::max(0.001, duration());
        m_selectionStart = -1.0;
        m_selectionEnd = -1.0;
        update();
    }

    void setSpectrogram(std::shared_ptr<SpectrogramData> spectrogram)
    {
        m_spectrogramData = std::move(spectrogram);
        m_heatmapDirty = true;
        update();
    }

    void setPhaseSources(std::shared_ptr<FloatAudioBuffer> sourceA, int channelA,
                         std::shared_ptr<FloatAudioBuffer> sourceB, int channelB)
    {
        m_phaseA = std::move(sourceA);
        m_phaseB = std::move(sourceB);
        m_phaseChannelA = channelA;
        m_phaseChannelB = channelB;
        update();
    }

    void setPhaseLabels(const QString &labelA, const QString &labelB)
    {
        m_phaseLabelA = labelA;
        m_phaseLabelB = labelB;
        update();
    }

    void setChannel(int channel)
    {
        m_channel = std::max(0, channel);
        update();
    }

    void setPlaybackPosition(double seconds)
    {
        if (!m_projectSync) {
            return;
        }
        m_playbackPosition = std::max(0.0, seconds);
        update();
    }

    void setProjectSync(bool enabled)
    {
        m_projectSync = enabled;
        if (!enabled) {
            m_playbackPosition = 0.0;
        }
        update();
    }

    void setSelection(double startSeconds, double endSeconds)
    {
        m_selectionStart = startSeconds;
        m_selectionEnd = endSeconds;
        update();
    }

    void setAxesEnabled(bool enabled)
    {
        m_axesEnabled = enabled;
        update();
    }

    void setViewRange(double start, double span)
    {
        setView(start, span);
        update();
    }

    QPair<double, double> viewRange(bool fullBuffer) const
    {
        return fullBuffer ? QPair<double, double>(0.0, std::max(0.001, duration()))
                          : QPair<double, double>(m_viewStart, m_visibleSeconds);
    }

    void setPersistence(double seconds)
    {
        m_persistenceSeconds = std::clamp(seconds, 0.001, 5.0);
        update();
    }

    void setFrequencyView(bool logarithmic, double minimumHz, double maximumHz,
                          double floorDb, double ceilingDb, int palette)
    {
        m_logarithmic = logarithmic;
        const double nyquistFrequency = nyquist();
        const double binSpacing = std::min(nyquistFrequency, m_spectrogramData && m_spectrogramData->fftSize > 0
            ? static_cast<double>(m_spectrogramData->sampleRate) / m_spectrogramData->fftSize : 1.0);
        m_minimumHz = std::clamp(minimumHz, 0.0, std::max(0.0, nyquistFrequency - binSpacing));
        m_maximumHz = std::clamp(maximumHz, m_minimumHz + binSpacing, nyquistFrequency);
        m_floorDb = std::clamp(floorDb, -160.0, 0.0);
        m_ceilingDb = std::clamp(ceilingDb, m_floorDb + 1.0, 20.0);
        m_palette = palette;
        m_heatmapDirty = true;
        update();
    }

    QImage renderImage(bool fullBuffer, bool axes, const QSize &requestedSize = {})
    {
        const QSize imageSize = requestedSize.isValid()
            ? requestedSize : QSize(std::max(width(), 1600), std::max(height(), 900));
        QImage image(imageSize, QImage::Format_ARGB32_Premultiplied);
        image.fill(palette().color(QPalette::Base));
        QPainter painter(&image);
        drawPlot(painter, QRectF(image.rect()), axes, fullBuffer);
        return image;
    }

    QString viewSummary(bool fullBuffer) const
    {
        const double span = fullBuffer ? std::max(0.001, duration()) : m_visibleSeconds;
        const double start = fullBuffer ? 0.0 : m_viewStart;
        const double end = std::min(duration(), start + span);
        if (m_kind == Kind::Waveform) {
            return QStringLiteral("Time range: %1–%2 s; amplitude zoom: %3×; vertical offset: %4")
                .arg(start, 0, 'f', 3).arg(end, 0, 'f', 3)
                .arg(m_amplitudeZoom, 0, 'g', 4).arg(m_amplitudeOffset, 0, 'f', 3);
        }
        if (m_kind == Kind::Spectrogram) {
            const QString scale = m_logarithmic ? QStringLiteral("logarithmic") : QStringLiteral("linear");
            return QStringLiteral("Time range: %1–%2 s; %3 frequency range: %4–%5 Hz; dBFS: %6–%7")
                .arg(start, 0, 'f', 3).arg(end, 0, 'f', 3).arg(scale)
                .arg(m_minimumHz, 0, 'f', 1).arg(m_maximumHz, 0, 'f', 1)
                .arg(m_floorDb, 0, 'f', 0).arg(m_ceilingDb, 0, 'f', 0);
        }
        const double phaseStart = std::max(0.0, m_playbackPosition - m_persistenceSeconds / 2.0);
        const double phaseEnd = std::min(duration(), m_playbackPosition + m_persistenceSeconds / 2.0);
        return QStringLiteral("X: %1; Y: %2; persistence: %3 s; time window: %4–%5 s")
            .arg(m_phaseLabelA, m_phaseLabelB)
            .arg(m_persistenceSeconds, 0, 'f', 3)
            .arg(phaseStart, 0, 'f', 3).arg(phaseEnd, 0, 'f', 3);
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        drawPlot(painter, QRectF(rect()), m_axesEnabled, false);
    }

    void resizeEvent(QResizeEvent *event) override
    {
        QWidget::resizeEvent(event);
        m_heatmapDirty = true;
    }

    void mousePressEvent(QMouseEvent *event) override
    {
        if (event->button() == Qt::MiddleButton) {
            m_panning = true;
            m_panOrigin = event->position().toPoint();
            m_panStart = m_viewStart;
            m_panVisible = m_visibleSeconds;
            m_panMinimumHz = m_minimumHz;
            m_panMaximumHz = m_maximumHz;
            m_panAmplitudeOffset = m_amplitudeOffset;
            event->accept();
            return;
        }
        if (event->button() == Qt::LeftButton && m_kind != Kind::Phase) {
            m_selectionAnchor = timeAt(event->position().x(), QRectF(rect()), false);
            m_draggingSelection = true;
            event->accept();
            return;
        }
        QWidget::mousePressEvent(event);
    }

    void mouseMoveEvent(QMouseEvent *event) override
    {
        const QRectF plot = plotRect(QRectF(rect()), m_axesEnabled);
        if (m_panning && (event->buttons() & Qt::MiddleButton)) {
            const QPoint delta = event->position().toPoint() - m_panOrigin;
            if (event->modifiers() & Qt::ShiftModifier) {
                if (m_kind == Kind::Waveform) {
                    m_amplitudeOffset = m_panAmplitudeOffset
                        + delta.y() * 2.0 / std::max(1.0, plot.height()) / m_amplitudeZoom;
                } else if (m_kind == Kind::Spectrogram) {
                    const double ratio = std::pow(10.0, delta.y() * 2.0 / std::max(1.0, plot.height()));
                    const double center = std::sqrt(std::max(1.0, m_panMinimumHz)
                                                    * std::max(1.0, m_panMaximumHz));
                    const double halfRange = (m_panMaximumHz - m_panMinimumHz) * ratio / 2.0;
                    m_minimumHz = std::max(0.0, center - halfRange);
                    m_maximumHz = std::min(nyquist(), center + halfRange);
                    m_heatmapDirty = true;
                }
            } else {
                const double timeDelta = -delta.x() * m_panVisible / std::max(1.0, plot.width());
                setView(m_panStart + timeDelta, m_panVisible);
            }
            update();
            if (m_viewChanged) {
                m_viewChanged(m_viewStart, m_visibleSeconds);
            }
            event->accept();
            return;
        }
        if (m_draggingSelection && (event->buttons() & Qt::LeftButton)) {
            const double current = timeAt(event->position().x(), QRectF(rect()), false);
            m_selectionStart = std::min(m_selectionAnchor, current);
            m_selectionEnd = std::max(m_selectionAnchor, current);
            update();
        }
        sendReadout(event->position(), plot);
        QWidget::mouseMoveEvent(event);
    }

    void mouseReleaseEvent(QMouseEvent *event) override
    {
        if (event->button() == Qt::MiddleButton && m_panning) {
            m_panning = false;
            event->accept();
            return;
        }
        if (event->button() == Qt::LeftButton && m_draggingSelection) {
            m_draggingSelection = false;
            const double end = timeAt(event->position().x(), QRectF(rect()), false);
            if (std::abs(end - m_selectionAnchor) * plotRect(QRectF(rect()), m_axesEnabled).width()
                / std::max(0.001, m_visibleSeconds) < 4.0) {
                m_selectionStart = -1.0;
                m_selectionEnd = -1.0;
                m_playbackPosition = end;
                if (m_select) {
                    m_select(-1.0, -1.0);
                }
                if (m_seek) {
                    m_seek(end);
                }
            } else {
                m_selectionStart = std::min(m_selectionAnchor, end);
                m_selectionEnd = std::max(m_selectionAnchor, end);
                if (m_select) {
                    m_select(m_selectionStart, m_selectionEnd);
                }
            }
            update();
            event->accept();
            return;
        }
        QWidget::mouseReleaseEvent(event);
    }

    void wheelEvent(QWheelEvent *event) override
    {
        const double steps = event->angleDelta().y() / 120.0;
        if (std::abs(steps) < 0.01) {
            event->ignore();
            return;
        }
        const QRectF plot = plotRect(QRectF(rect()), m_axesEnabled);
        if (event->modifiers() & Qt::ShiftModifier) {
            if (m_kind == Kind::Waveform) {
                m_amplitudeZoom = std::clamp(m_amplitudeZoom * std::pow(1.2, steps), 0.1, 100.0);
            } else if (m_kind == Kind::Spectrogram) {
                zoomFrequency(std::pow(1.2, steps), event->position().y(), plot);
            }
        } else {
            const double anchor = timeAt(event->position().x(), QRectF(rect()), false);
            const double newVisible = std::clamp(m_visibleSeconds / std::pow(1.2, steps),
                                                  minimumVisibleSeconds(), maximumVisibleSeconds());
            const double fraction = (anchor - m_viewStart) / std::max(0.001, m_visibleSeconds);
            setView(anchor - fraction * newVisible, newVisible);
        }
        update();
        if (!(event->modifiers() & Qt::ShiftModifier) && m_viewChanged) {
            m_viewChanged(m_viewStart, m_visibleSeconds);
        }
        event->accept();
    }

private:
    static QRectF plotRect(const QRectF &bounds, bool axes)
    {
        return axes ? QRectF(bounds.left() + 72.0, bounds.top() + 20.0,
                             std::max(1.0, bounds.width() - 92.0),
                             std::max(1.0, bounds.height() - 62.0))
                    : QRectF(bounds.left() + 8.0, bounds.top() + 8.0,
                             std::max(1.0, bounds.width() - 16.0),
                             std::max(1.0, bounds.height() - 16.0));
    }

    double duration() const
    {
        return m_buffer && m_buffer->sampleRate > 0
            ? static_cast<double>(m_buffer->frameCount()) / m_buffer->sampleRate : 0.0;
    }

    double maximumVisibleSeconds() const
    {
        return std::max(0.001, duration());
    }

    double minimumVisibleSeconds() const
    {
        const int sampleRate = m_buffer ? m_buffer->sampleRate : 1;
        return std::min(1.0 / std::max(1, sampleRate), maximumVisibleSeconds());
    }

    double nyquist() const
    {
        return m_buffer && m_buffer->sampleRate > 0 ? m_buffer->sampleRate / 2.0 : 24000.0;
    }

    void setView(double start, double span)
    {
        const double total = duration();
        m_visibleSeconds = std::clamp(span, minimumVisibleSeconds(), maximumVisibleSeconds());
        m_viewStart = std::clamp(start, 0.0, std::max(0.0, total - m_visibleSeconds));
    }

    double timeAt(double x, const QRectF &bounds, bool full) const
    {
        const QRectF plot = plotRect(bounds, m_axesEnabled);
        const double span = full ? std::max(0.001, duration()) : m_visibleSeconds;
        const double start = full ? 0.0 : m_viewStart;
        const double fraction = std::clamp((x - plot.left()) / plot.width(), 0.0, 1.0);
        return std::clamp(start + fraction * span, 0.0, duration());
    }

    double frequencyAt(double y, const QRectF &plot) const
    {
        const double fraction = 1.0 - std::clamp((y - plot.top()) / plot.height(), 0.0, 1.0);
        if (m_logarithmic) {
            const double low = std::max(1.0, m_minimumHz);
            return low * std::pow(std::max(low, m_maximumHz) / low, fraction);
        }
        return m_minimumHz + fraction * (m_maximumHz - m_minimumHz);
    }

    void zoomFrequency(double factor, double y, const QRectF &plot)
    {
        const double anchor = frequencyAt(y, plot);
        const double lowAnchor = std::max(0.0, anchor - m_minimumHz);
        const double highAnchor = std::max(0.0, m_maximumHz - anchor);
        double newMinimum = anchor - lowAnchor / factor;
        double newMaximum = anchor + highAnchor / factor;
        const double nyquistFrequency = nyquist();
        const double minimumSpan = m_buffer && m_buffer->sampleRate > 0
            ? static_cast<double>(m_buffer->sampleRate) / std::max(1, m_spectrogramData ? m_spectrogramData->fftSize : 1)
            : 1.0;
        if (newMaximum - newMinimum < minimumSpan) {
            newMinimum = std::max(0.0, anchor - minimumSpan / 2.0);
            newMaximum = std::min(nyquistFrequency, newMinimum + minimumSpan);
        }
        if (newMinimum < 0.0) {
            newMaximum = std::min(nyquistFrequency, newMaximum - newMinimum);
            newMinimum = 0.0;
        }
        if (newMaximum > nyquistFrequency) {
            newMinimum = std::max(0.0, newMinimum - (newMaximum - nyquistFrequency));
            newMaximum = nyquistFrequency;
        }
        m_minimumHz = newMinimum;
        m_maximumHz = newMaximum;
        m_heatmapDirty = true;
    }

    QColor colorForLevel(double level) const
    {
        const double amount = std::clamp((level - m_floorDb) / (m_ceilingDb - m_floorDb), 0.0, 1.0);
        if (m_palette == 0) {
            const int gray = qRound(amount * 255.0);
            return QColor(gray, gray, gray);
        }
        const QVector<QColor> stops = m_palette == 1
            ? QVector<QColor>{QColor(QStringLiteral("#440154")), QColor(QStringLiteral("#3b528b")),
                              QColor(QStringLiteral("#21918c")), QColor(QStringLiteral("#5ec962")),
                              QColor(QStringLiteral("#fde725"))}
            : QVector<QColor>{QColor(QStringLiteral("#000004")), QColor(QStringLiteral("#51127c")),
                              QColor(QStringLiteral("#b73779")), QColor(QStringLiteral("#fc8961")),
                              QColor(QStringLiteral("#fcfdbf"))};
        const double position = amount * (stops.size() - 1);
        const int index = std::min(static_cast<int>(stops.size()) - 2, static_cast<int>(position));
        return QColor::fromRgbF(
            stops.at(index).redF() + (stops.at(index + 1).redF() - stops.at(index).redF()) * (position - index),
            stops.at(index).greenF() + (stops.at(index + 1).greenF() - stops.at(index).greenF()) * (position - index),
            stops.at(index).blueF() + (stops.at(index + 1).blueF() - stops.at(index).blueF()) * (position - index));
    }

    void buildHeatmap(const QSize &targetSize)
    {
        if (!m_heatmapDirty || !m_spectrogramData || m_spectrogramData->columns <= 0
            || m_spectrogramData->bins <= 0) {
            return;
        }
        const int imageWidth = std::min(2048, m_spectrogramData->columns);
        const int imageHeight = std::clamp(targetSize.height(), 1, 900);
        m_heatmap = QImage(imageWidth, imageHeight, QImage::Format_RGB32);
        const double low = m_logarithmic ? std::max(1.0, m_minimumHz) : m_minimumHz;
        const double high = std::max(low + 1.0, m_maximumHz);
        const double logRange = std::log(high / low);
        for (int y = 0; y < imageHeight; ++y) {
            const double fraction = 1.0 - static_cast<double>(y) / std::max(1, imageHeight - 1);
            const double frequency = m_logarithmic
                ? low * std::exp(logRange * fraction)
                : m_minimumHz + (m_maximumHz - m_minimumHz) * fraction;
            const int bin = std::clamp(qRound(frequency * m_spectrogramData->fftSize
                                               / m_spectrogramData->sampleRate), 0,
                                       m_spectrogramData->bins - 1);
            QRgb *line = reinterpret_cast<QRgb *>(m_heatmap.scanLine(y));
            for (int x = 0; x < imageWidth; ++x) {
                const int sourceColumn = std::min(m_spectrogramData->columns - 1,
                    static_cast<int>(static_cast<qint64>(x) * m_spectrogramData->columns / imageWidth));
                line[x] = colorForLevel(m_spectrogramData->levelAt(sourceColumn, bin)).rgb();
            }
        }
        m_heatmapDirty = false;
    }

    void drawAxes(QPainter &painter, const QRectF &plot, double start, double span)
    {
        const QColor grid = palette().color(QPalette::Mid);
        painter.setPen(QPen(grid, 1));
        for (int index = 0; index <= 4; ++index) {
            const double x = plot.left() + plot.width() * index / 4.0;
            painter.drawLine(QPointF(x, plot.top()), QPointF(x, plot.bottom()));
            const double time = start + span * index / 4.0;
            painter.setPen(palette().color(QPalette::Text));
            painter.drawText(QRectF(x - 35.0, plot.bottom() + 5.0, 70.0, 20.0), Qt::AlignHCenter | Qt::AlignTop,
                             displayDuration(time));
            painter.setPen(QPen(grid, 1));
        }
        painter.setPen(QPen(palette().color(QPalette::Mid), 1));
        painter.drawRect(plot);
    }

    void drawWaveform(QPainter &painter, const QRectF &plot, double start, double span, bool axes)
    {
        if (!m_buffer || m_buffer->channels <= 0 || m_buffer->frameCount() == 0) {
            painter.setPen(palette().color(QPalette::Text));
            painter.drawText(plot, Qt::AlignCenter, QStringLiteral("No audio buffer is loaded"));
            return;
        }
        const int channel = std::min(m_channel, m_buffer->channels - 1);
        const double amplitudeRange = 2.0 / m_amplitudeZoom;
        const auto yForAmplitude = [&](double value) {
            return plot.center().y() - (value - m_amplitudeOffset) * plot.height() / amplitudeRange;
        };
        if (axes) {
            for (int index = 0; index <= 4; ++index) {
                const double amplitude = m_amplitudeOffset + 1.0 / m_amplitudeZoom
                    - index * 0.5 / m_amplitudeZoom;
                const double y = yForAmplitude(amplitude);
                painter.setPen(QPen(palette().color(QPalette::Mid), 1,
                                    index == 2 ? Qt::SolidLine : Qt::DotLine));
                painter.drawLine(QPointF(plot.left(), y), QPointF(plot.right(), y));
                painter.setPen(palette().color(QPalette::Text));
                painter.drawText(QRectF(0.0, y - 9.0, plot.left() - 8.0, 18.0), Qt::AlignRight | Qt::AlignVCenter,
                                 QString::number(amplitude, 'f', 1));
            }
            drawAxes(painter, plot, start, span);
        } else {
            painter.setPen(QPen(palette().color(QPalette::Mid), 1));
            painter.drawLine(QPointF(plot.left(), yForAmplitude(0.0)), QPointF(plot.right(), yForAmplitude(0.0)));
        }

        const qint64 totalFrames = m_buffer->frameCount();
        const qint64 firstFrame = std::clamp<qint64>(static_cast<qint64>(start * m_buffer->sampleRate), 0, totalFrames - 1);
        const qint64 endFrame = std::clamp<qint64>(static_cast<qint64>((start + span) * m_buffer->sampleRate), firstFrame + 1, totalFrames);
        const qint64 framesPerPixel = std::max<qint64>(1, (endFrame - firstFrame) / std::max(1, static_cast<int>(plot.width())));
        QPen waveformPen(palette().color(QPalette::Highlight), 1.0);
        painter.setPen(waveformPen);
        for (int x = 0; x < static_cast<int>(plot.width()); ++x) {
            const qint64 segmentStart = firstFrame + static_cast<qint64>(x) * (endFrame - firstFrame) / std::max(1, static_cast<int>(plot.width()));
            const qint64 segmentEnd = std::min(endFrame, std::max(segmentStart + 1, segmentStart + framesPerPixel + 1));
            const qint64 stride = std::max<qint64>(1, (segmentEnd - segmentStart) / 8192);
            double minimum = 1.0;
            double maximum = -1.0;
            for (qint64 frame = segmentStart; frame < segmentEnd; frame += stride) {
                const double sample = m_buffer->samples.at(frame * m_buffer->channels + channel);
                minimum = std::min(minimum, sample);
                maximum = std::max(maximum, sample);
            }
            const double px = plot.left() + x;
            painter.drawLine(QPointF(px, yForAmplitude(minimum)), QPointF(px, yForAmplitude(maximum)));
        }
        drawTimeOverlays(painter, plot, start, span);
    }

    void drawSpectrogram(QPainter &painter, const QRectF &plot, double start, double span, bool axes)
    {
        if (!m_buffer || !m_spectrogramData || m_spectrogramData->columns == 0) {
            painter.setPen(palette().color(QPalette::Text));
            painter.drawText(plot, Qt::AlignCenter, QStringLiteral("Computing spectrogram…"));
            return;
        }
        buildHeatmap(plot.size().toSize());
        const double total = std::max(0.001, duration());
        const double xStart = std::clamp(start / total, 0.0, 1.0) * m_heatmap.width();
        const double xEnd = std::clamp((start + span) / total, 0.0, 1.0) * m_heatmap.width();
        if (xEnd > xStart) {
            painter.drawImage(plot, m_heatmap, QRectF(xStart, 0.0, xEnd - xStart, m_heatmap.height()));
        }
        if (axes) {
            drawAxes(painter, plot, start, span);
            for (int index = 0; index <= 4; ++index) {
                const double fraction = index / 4.0;
                const double frequency = m_logarithmic
                    ? std::max(1.0, m_minimumHz) * std::pow(m_maximumHz / std::max(1.0, m_minimumHz), 1.0 - fraction)
                    : m_maximumHz - (m_maximumHz - m_minimumHz) * fraction;
                const double y = plot.top() + plot.height() * fraction;
                painter.setPen(palette().color(QPalette::Text));
                painter.drawText(QRectF(0.0, y - 9.0, plot.left() - 8.0, 18.0), Qt::AlignRight | Qt::AlignVCenter,
                                 QStringLiteral("%1 Hz").arg(frequency, 0, 'g', 4));
            }
        }
        drawTimeOverlays(painter, plot, start, span);
    }

    void drawTimeOverlays(QPainter &painter, const QRectF &plot, double start, double span)
    {
        if (m_selectionStart >= 0.0 && m_selectionEnd > m_selectionStart) {
            const double left = plot.left() + (m_selectionStart - start) / span * plot.width();
            const double right = plot.left() + (m_selectionEnd - start) / span * plot.width();
            QColor selectionColor = palette().color(QPalette::Highlight);
            selectionColor.setAlpha(72);
            painter.fillRect(QRectF(std::max(plot.left(), left), plot.top(),
                                    std::max(0.0, std::min(plot.right(), right) - std::max(plot.left(), left)),
                                    plot.height()), selectionColor);
        }
        if (m_projectSync && m_playbackPosition >= start && m_playbackPosition <= start + span) {
            const double x = plot.left() + (m_playbackPosition - start) / span * plot.width();
            painter.setPen(QPen(palette().color(QPalette::Highlight), 1.5));
            painter.drawLine(QPointF(x, plot.top()), QPointF(x, plot.bottom()));
        }
    }

    double sampleAt(const FloatAudioBuffer *buffer, int channel, qint64 frame) const
    {
        if (!buffer || buffer->channels <= 0 || frame < 0 || frame >= buffer->frameCount()) {
            return 0.0;
        }
        const int selectedChannel = std::clamp(channel, 0, buffer->channels - 1);
        return buffer->samples.at(frame * buffer->channels + selectedChannel);
    }

    void drawPhase(QPainter &painter, const QRectF &plot, bool axes)
    {
        if (!m_phaseA || !m_phaseB || m_phaseA->frameCount() == 0 || m_phaseB->frameCount() == 0) {
            painter.setPen(palette().color(QPalette::Text));
            painter.drawText(plot, Qt::AlignCenter, QStringLiteral("Select two channels or tracks for the X–Y scope"));
            return;
        }
        const auto xForSample = [&](double value) { return plot.center().x() + value * plot.width() / 2.0; };
        const auto yForSample = [&](double value) { return plot.center().y() - value * plot.height() / 2.0; };
        if (axes) {
            painter.setPen(QPen(palette().color(QPalette::Mid), 1, Qt::DotLine));
            painter.drawLine(QPointF(plot.left(), plot.center().y()), QPointF(plot.right(), plot.center().y()));
            painter.drawLine(QPointF(plot.center().x(), plot.top()), QPointF(plot.center().x(), plot.bottom()));
            painter.setPen(palette().color(QPalette::Text));
            painter.drawText(QRectF(plot.left(), plot.bottom() + 5.0, plot.width(), 18.0), Qt::AlignCenter,
                             QStringLiteral("%1 (amplitude)").arg(m_phaseLabelA));
            painter.save();
            painter.translate(16.0, plot.center().y());
            painter.rotate(-90.0);
            painter.drawText(QRectF(-plot.height() / 2.0, -8.0, plot.height(), 18.0), Qt::AlignCenter,
                             QStringLiteral("%1 (amplitude)").arg(m_phaseLabelB));
            painter.restore();
            painter.setPen(QPen(palette().color(QPalette::Mid), 1));
            painter.drawRect(plot);
        }
        const int sampleRate = m_phaseA->sampleRate;
        const qint64 center = static_cast<qint64>(m_playbackPosition * sampleRate);
        const qint64 halfWindow = std::max<qint64>(1, static_cast<qint64>(m_persistenceSeconds * sampleRate / 2.0));
        const qint64 start = std::max<qint64>(0, center - halfWindow);
        const qint64 end = std::min({m_phaseA->frameCount(), m_phaseB->frameCount(), center + halfWindow});
        const qint64 count = std::max<qint64>(0, end - start);
        const qint64 stride = std::max<qint64>(1, count / 100000);
        QPainterPath path;
        bool started = false;
        for (qint64 frame = start; frame < end; frame += stride) {
            const QPointF point(xForSample(sampleAt(m_phaseA.get(), m_phaseChannelA, frame)),
                                yForSample(sampleAt(m_phaseB.get(), m_phaseChannelB, frame)));
            if (!started) {
                path.moveTo(point);
                started = true;
            } else {
                path.lineTo(point);
            }
        }
        painter.setPen(QPen(palette().color(QPalette::Highlight), 1.2));
        painter.drawPath(path);
    }

    void drawPlot(QPainter &painter, const QRectF &bounds, bool axes, bool fullBuffer)
    {
        painter.fillRect(bounds, palette().color(QPalette::Base));
        const QRectF plot = plotRect(bounds, axes);
        const double span = fullBuffer ? std::max(0.001, duration()) : m_visibleSeconds;
        const double start = fullBuffer ? 0.0 : m_viewStart;
        if (m_kind == Kind::Waveform) {
            drawWaveform(painter, plot, start, span, axes);
        } else if (m_kind == Kind::Spectrogram) {
            drawSpectrogram(painter, plot, start, span, axes);
        } else {
            drawPhase(painter, plot, axes);
        }
    }

    void sendReadout(const QPointF &position, const QRectF &plot)
    {
        if (!m_readout || !m_buffer || m_buffer->sampleRate <= 0 || m_buffer->frameCount() == 0
            || !plot.contains(position)) {
            return;
        }
        const double seconds = timeAt(position.x(), QRectF(rect()), false);
        const qint64 frame = std::clamp<qint64>(static_cast<qint64>(seconds * m_buffer->sampleRate),
                                                0, m_buffer->frameCount() - 1);
        const double amplitude = sampleAt(m_buffer.get(), m_channel, frame);
        double frequency = 0.0;
        double level = safeDb(std::abs(amplitude));
        if (m_kind == Kind::Spectrogram && m_spectrogramData && m_spectrogramData->columns > 0) {
            frequency = frequencyAt(position.y(), plot);
            const int column = std::clamp(static_cast<int>(seconds / std::max(0.001, duration())
                                                            * m_spectrogramData->columns),
                                          0, m_spectrogramData->columns - 1);
            const int bin = std::clamp(qRound(frequency * m_spectrogramData->fftSize
                                              / m_spectrogramData->sampleRate), 0,
                                       m_spectrogramData->bins - 1);
            level = m_spectrogramData->levelAt(column, bin);
        } else if (m_kind == Kind::Waveform) {
            qint64 previous = -1;
            qint64 next = -1;
            const qint64 searchRadius = std::min<qint64>(m_buffer->sampleRate / 10, 20000);
            const qint64 searchStart = std::max<qint64>(1, frame - searchRadius);
            const qint64 searchEnd = std::min(m_buffer->frameCount() - 1, frame + searchRadius);
            for (qint64 candidate = searchStart; candidate <= searchEnd; ++candidate) {
                const double before = sampleAt(m_buffer.get(), m_channel, candidate - 1);
                const double after = sampleAt(m_buffer.get(), m_channel, candidate);
                if ((before <= 0.0 && after > 0.0) || (before >= 0.0 && after < 0.0)) {
                    if (candidate <= frame) {
                        previous = candidate;
                    } else if (next < 0) {
                        next = candidate;
                    }
                }
            }
            if (previous >= 0 && next > previous) {
                frequency = m_buffer->sampleRate / (2.0 * (next - previous));
            }
        }
        m_readout(seconds, frame, amplitude, frequency, level);
    }

    Kind m_kind;
    std::shared_ptr<FloatAudioBuffer> m_buffer;
    std::shared_ptr<FloatAudioBuffer> m_phaseA;
    std::shared_ptr<FloatAudioBuffer> m_phaseB;
    std::shared_ptr<SpectrogramData> m_spectrogramData;
    QImage m_heatmap;
    Readout m_readout;
    Seek m_seek;
    Select m_select;
    ViewChanged m_viewChanged;
    double m_viewStart = 0.0;
    double m_visibleSeconds = 1.0;
    double m_playbackPosition = 0.0;
    double m_selectionStart = -1.0;
    double m_selectionEnd = -1.0;
    double m_selectionAnchor = 0.0;
    double m_amplitudeZoom = 1.0;
    double m_amplitudeOffset = 0.0;
    double m_persistenceSeconds = 0.05;
    double m_minimumHz = 0.0;
    double m_maximumHz = 24000.0;
    double m_floorDb = -100.0;
    double m_ceilingDb = 0.0;
    double m_panStart = 0.0;
    double m_panVisible = 1.0;
    double m_panMinimumHz = 0.0;
    double m_panMaximumHz = 24000.0;
    double m_panAmplitudeOffset = 0.0;
    QPoint m_panOrigin;
    int m_channel = 0;
    int m_phaseChannelA = 0;
    int m_phaseChannelB = 0;
    QString m_phaseLabelA = QStringLiteral("Track A");
    QString m_phaseLabelB = QStringLiteral("Track B");
    int m_palette = 1;
    bool m_logarithmic = false;
    bool m_heatmapDirty = true;
    bool m_axesEnabled = true;
    bool m_projectSync = false;
    bool m_panning = false;
    bool m_draggingSelection = false;
};

AudioInspectionDialog::AudioInspectionDialog(QWidget *parent)
    : QDialog(parent)
{
    setWindowTitle(QStringLiteral("Audio inspection"));
    setObjectName(QStringLiteral("audioInspectionDialog"));
    resize(1100, 780);

    auto *layout = new QVBoxLayout(this);
    auto *sourceRow = new QHBoxLayout;
    sourceRow->addWidget(new QLabel(QStringLiteral("Source"), this));
    m_source = new QComboBox(this);
    m_source->setObjectName(QStringLiteral("inspectionSourceCombo"));
    sourceRow->addWidget(m_source);
    sourceRow->addWidget(new QLabel(QStringLiteral("Channel"), this));
    m_channel = new QComboBox(this);
    m_channel->setObjectName(QStringLiteral("inspectionChannelCombo"));
    m_channel->addItem(QStringLiteral("Left / mono"), 0);
    m_channel->addItem(QStringLiteral("Right"), 1);
    sourceRow->addWidget(m_channel);
    auto *openButton = new QPushButton(this);
    openButton->setObjectName(QStringLiteral("openInspectionWavButton"));
    configureButton(openButton, ButtonIcon::OpenFile, QStringLiteral("Open a WAV file for inspection"),
                    QStringLiteral("Open WAV"));
    sourceRow->addWidget(openButton);
    auto *exportButton = new QPushButton(this);
    exportButton->setObjectName(QStringLiteral("exportInspectionPngButton"));
    configureButton(exportButton, ButtonIcon::ExportPng, QStringLiteral("Export the current inspection view as a PNG image"),
                    QStringLiteral("Export PNG"));
    sourceRow->addWidget(exportButton);
    auto *reportButton = new QPushButton(this);
    reportButton->setObjectName(QStringLiteral("exportInspectionPdfButton"));
    configureButton(reportButton, ButtonIcon::ExportPdf, QStringLiteral("Export a PDF report with the current settings and plots"),
                    QStringLiteral("Export PDF report"));
    sourceRow->addWidget(reportButton);
    m_showAxes = new QCheckBox(QStringLiteral("Axes"), this);
    m_showAxes->setObjectName(QStringLiteral("inspectionAxesCheckBox"));
    m_showAxes->setChecked(true);
    sourceRow->addWidget(m_showAxes);
    layout->addLayout(sourceRow);

    auto *settings = new QGridLayout;
    m_fftSize = new QComboBox(this);
    m_fftSize->setObjectName(QStringLiteral("inspectionFftSizeCombo"));
    for (const int size : {256, 512, 1024, 2048, 4096}) {
        m_fftSize->addItem(QString::number(size), size);
    }
    m_fftSize->setCurrentIndex(m_fftSize->findData(1024));
    m_overlap = new QComboBox(this);
    m_overlap->setObjectName(QStringLiteral("inspectionOverlapCombo"));
    for (const double overlap : {50.0, 62.5, 75.0, 87.5}) {
        m_overlap->addItem(QStringLiteral("%1%").arg(overlap, 0, 'g', 4), overlap);
    }
    m_overlap->setCurrentIndex(m_overlap->findData(75.0));
    m_window = new QComboBox(this);
    m_window->setObjectName(QStringLiteral("inspectionWindowCombo"));
    m_window->addItem(QStringLiteral("Hann"), static_cast<int>(StftWindow::Hann));
    m_window->addItem(QStringLiteral("Hamming"), static_cast<int>(StftWindow::Hamming));
    m_window->addItem(QStringLiteral("Blackman-Harris"), static_cast<int>(StftWindow::BlackmanHarris));
    m_frequencyScale = new QComboBox(this);
    m_frequencyScale->setObjectName(QStringLiteral("inspectionFrequencyScaleCombo"));
    m_frequencyScale->addItem(QStringLiteral("Linear"), 0);
    m_frequencyScale->addItem(QStringLiteral("Logarithmic"), 1);
    m_palette = new QComboBox(this);
    m_palette->setObjectName(QStringLiteral("inspectionPaletteCombo"));
    m_palette->addItem(QStringLiteral("Grayscale"), 0);
    m_palette->addItem(QStringLiteral("Viridis"), 1);
    m_palette->addItem(QStringLiteral("Magma"), 2);
    m_minimumHz = new QDoubleSpinBox(this);
    m_minimumHz->setObjectName(QStringLiteral("inspectionMinimumHz"));
    m_minimumHz->setRange(0.0, 1000000.0);
    m_minimumHz->setDecimals(1);
    m_minimumHz->setSuffix(QStringLiteral(" Hz"));
    m_maximumHz = new QDoubleSpinBox(this);
    m_maximumHz->setObjectName(QStringLiteral("inspectionMaximumHz"));
    m_maximumHz->setRange(1.0, 1000000.0);
    m_maximumHz->setDecimals(1);
    m_maximumHz->setSuffix(QStringLiteral(" Hz"));
    m_maximumHz->setValue(24000.0);
    m_floorDb = new QSlider(Qt::Horizontal, this);
    m_floorDb->setObjectName(QStringLiteral("inspectionFloorDb"));
    m_floorDb->setRange(-160, -1);
    m_floorDb->setSingleStep(1);
    m_floorDb->setPageStep(10);
    m_floorDb->setTickInterval(20);
    m_floorDb->setTickPosition(QSlider::TicksBelow);
    m_floorDb->setToolTip(QStringLiteral("Spectrogram dynamic-range floor in dBFS"));
    m_floorDb->setValue(-100.0);
    m_ceilingDb = new QSlider(Qt::Horizontal, this);
    m_ceilingDb->setObjectName(QStringLiteral("inspectionCeilingDb"));
    m_ceilingDb->setRange(-119, 20);
    m_ceilingDb->setSingleStep(1);
    m_ceilingDb->setPageStep(10);
    m_ceilingDb->setTickInterval(20);
    m_ceilingDb->setTickPosition(QSlider::TicksBelow);
    m_ceilingDb->setToolTip(QStringLiteral("Spectrogram dynamic-range ceiling in dBFS"));
    m_ceilingDb->setValue(0.0);

    const auto addSetting = [settings](int row, int column, const QString &label, QWidget *control) {
        settings->addWidget(new QLabel(label), row, column * 2);
        settings->addWidget(control, row, column * 2 + 1);
    };
    addSetting(0, 0, QStringLiteral("FFT"), m_fftSize);
    addSetting(0, 1, QStringLiteral("Overlap"), m_overlap);
    addSetting(0, 2, QStringLiteral("Window"), m_window);
    addSetting(0, 3, QStringLiteral("Frequency"), m_frequencyScale);
    addSetting(0, 4, QStringLiteral("Palette"), m_palette);
    addSetting(1, 0, QStringLiteral("Min"), m_minimumHz);
    addSetting(1, 1, QStringLiteral("Max"), m_maximumHz);
    addSetting(1, 2, QStringLiteral("Floor"), m_floorDb);
    addSetting(1, 3, QStringLiteral("Ceiling"), m_ceilingDb);
    layout->addLayout(settings);

    auto *phaseControls = new QWidget(this);
    auto *phaseRow = new QHBoxLayout(phaseControls);
    phaseRow->setContentsMargins(0, 0, 0, 0);
    phaseRow->addWidget(new QLabel(QStringLiteral("X source"), this));
    m_phaseSourceA = new QComboBox(this);
    m_phaseSourceA->setObjectName(QStringLiteral("inspectionPhaseSourceA"));
    phaseRow->addWidget(m_phaseSourceA);
    phaseRow->addWidget(new QLabel(QStringLiteral("Y source"), this));
    m_phaseSourceB = new QComboBox(this);
    m_phaseSourceB->setObjectName(QStringLiteral("inspectionPhaseSourceB"));
    phaseRow->addWidget(m_phaseSourceB);
    phaseRow->addWidget(new QLabel(QStringLiteral("Persistence"), this));
    m_persistence = new QDoubleSpinBox(this);
    m_persistence->setObjectName(QStringLiteral("inspectionPersistence"));
    m_persistence->setRange(0.001, 5.0);
    m_persistence->setDecimals(3);
    m_persistence->setSingleStep(0.01);
    m_persistence->setSuffix(QStringLiteral(" s"));
    m_persistence->setValue(0.05);
    phaseRow->addWidget(m_persistence);
    phaseRow->addStretch();
    layout->addWidget(phaseControls);

    m_tabs = new QTabWidget(this);
    m_tabs->setObjectName(QStringLiteral("inspectionViews"));
    const auto makeChannelPanel = [this](InspectionPlot::Kind kind, const QString &title,
                                         const QString &plotName, InspectionPlot **plot, QLabel **channelLabel) {
        auto *panel = new QWidget(m_tabs);
        auto *panelLayout = new QVBoxLayout(panel);
        panelLayout->setContentsMargins(2, 2, 2, 2);
        *channelLabel = new QLabel(title, panel);
        (*channelLabel)->setAlignment(Qt::AlignCenter);
        panelLayout->addWidget(*channelLabel);
        *plot = new InspectionPlot(kind, panel);
        (*plot)->setObjectName(plotName);
        panelLayout->addWidget(*plot, 1);
        return panel;
    };
    auto *waveformPage = new QWidget(m_tabs);
    auto *waveformLayout = new QVBoxLayout(waveformPage);
    waveformLayout->setContentsMargins(0, 0, 0, 0);
    waveformLayout->addWidget(makeChannelPanel(InspectionPlot::Kind::Waveform, QStringLiteral("Left channel"),
                                                QStringLiteral("waveformPlot"), &m_waveform, &m_waveformChannelLabel));
    waveformLayout->addWidget(makeChannelPanel(InspectionPlot::Kind::Waveform, QStringLiteral("Right channel"),
                                                QStringLiteral("waveformRightPlot"), &m_waveformRight,
                                                &m_waveformRightChannelLabel));
    auto *spectrogramPage = new QWidget(m_tabs);
    auto *spectrogramLayout = new QVBoxLayout(spectrogramPage);
    spectrogramLayout->setContentsMargins(0, 0, 0, 0);
    spectrogramLayout->addWidget(makeChannelPanel(InspectionPlot::Kind::Spectrogram, QStringLiteral("Left channel"),
                                                   QStringLiteral("spectrogramPlot"), &m_spectrogram,
                                                   &m_spectrogramChannelLabel));
    spectrogramLayout->addWidget(makeChannelPanel(InspectionPlot::Kind::Spectrogram, QStringLiteral("Right channel"),
                                                   QStringLiteral("spectrogramRightPlot"), &m_spectrogramRight,
                                                   &m_spectrogramRightChannelLabel));
    m_phase = new InspectionPlot(InspectionPlot::Kind::Phase, this);
    m_phase->setObjectName(QStringLiteral("phasePlot"));
    m_tabs->addTab(waveformPage, QStringLiteral("Waveform"));
    m_tabs->addTab(spectrogramPage, QStringLiteral("Spectrogram"));
    m_tabs->addTab(m_phase, QStringLiteral("X–Y phase"));
    layout->addWidget(m_tabs, 1);

    m_info = new QLabel(QStringLiteral("Open a project buffer or WAV file to inspect audio."), this);
    m_info->setObjectName(QStringLiteral("inspectionInfoLabel"));
    m_status = new QLabel(QStringLiteral("Wheel: zoom time; Shift+wheel: amplitude/frequency zoom; middle-drag: pan."), this);
    m_status->setObjectName(QStringLiteral("inspectionStatusLabel"));
    m_readout = new QLabel(QStringLiteral("Move over a view for sample and level readout."), this);
    m_readout->setObjectName(QStringLiteral("inspectionReadoutLabel"));
    layout->addWidget(m_info);
    layout->addWidget(m_status);
    layout->addWidget(m_readout);

    const auto readoutFor = [this](bool right) {
        return [this, right](double time, qint64 sample, double amplitude, double frequency, double db) {
            const QString channelLabel = right ? QStringLiteral("Right channel")
                : m_channel->currentData().toInt() == -2 ? QStringLiteral("Left channel")
                                                         : m_channel->currentText();
            updateReadout(time, sample, amplitude, frequency, db, channelLabel);
        };
    };
    const auto seek = [this](double seconds) {
        if (m_project) {
            emit seekRequested(seconds);
        }
    };
    const auto select = [this](double start, double end) {
        setSelection(start, end);
        if (m_project) {
            emit selectionRequested(start, end);
        }
    };
    m_waveform->setCallbacks(readoutFor(false), seek, select);
    m_waveformRight->setCallbacks(readoutFor(true), seek, select);
    m_spectrogram->setCallbacks(readoutFor(false), seek, select);
    m_spectrogramRight->setCallbacks(readoutFor(true), seek, select);
    m_phase->setCallbacks([this](double time, qint64 sample, double amplitude, double frequency, double db) {
        updateReadout(time, sample, amplitude, frequency, db, QStringLiteral("X–Y phase"));
    }, seek, select);
    m_waveform->setViewChanged([this](double start, double span) {
        m_waveformRight->setViewRange(start, span);
    });
    m_waveformRight->setViewChanged([this](double start, double span) {
        m_waveform->setViewRange(start, span);
    });
    m_spectrogram->setViewChanged([this](double start, double span) {
        m_spectrogramRight->setViewRange(start, span);
    });
    m_spectrogramRight->setViewChanged([this](double start, double span) {
        m_spectrogram->setViewRange(start, span);
    });

    connect(openButton, &QPushButton::clicked, this, &AudioInspectionDialog::chooseWavFile);
    connect(exportButton, &QPushButton::clicked, this, &AudioInspectionDialog::exportPng);
    connect(reportButton, &QPushButton::clicked, this, &AudioInspectionDialog::choosePdfReportPath);
    connect(m_source, qOverload<int>(&QComboBox::currentIndexChanged), this,
            [this] { renderSelectedSource(); });
    connect(m_channel, qOverload<int>(&QComboBox::currentIndexChanged), this, [this](int index) {
        if (index < 0) {
            return;
        }
        updateChannelViews();
        startSpectrogram();
    });
    const auto stftChanged = [this] { startSpectrogram(); };
    connect(m_fftSize, qOverload<int>(&QComboBox::currentIndexChanged), this, stftChanged);
    connect(m_overlap, qOverload<int>(&QComboBox::currentIndexChanged), this, stftChanged);
    connect(m_window, qOverload<int>(&QComboBox::currentIndexChanged), this, stftChanged);
    const auto viewChanged = [this] {
        if (m_floorDb->value() >= m_ceilingDb->value()) {
            const QSignalBlocker blocker(m_floorDb);
            m_floorDb->setValue(m_ceilingDb->value() - 1.0);
            m_floorDb->setToolTip(QStringLiteral("Spectrogram dynamic-range floor: %1 dBFS")
                                      .arg(m_floorDb->value()));
        }
        if (m_minimumHz->value() >= m_maximumHz->value()) {
            const QSignalBlocker blocker(m_minimumHz);
            m_minimumHz->setValue(std::max(0.0, m_maximumHz->value() - 1.0));
        }
        const bool logarithmic = m_frequencyScale->currentData().toInt() != 0;
        m_floorDb->setToolTip(QStringLiteral("Spectrogram dynamic-range floor: %1 dBFS")
                                  .arg(m_floorDb->value()));
        m_ceilingDb->setToolTip(QStringLiteral("Spectrogram dynamic-range ceiling: %1 dBFS")
                                    .arg(m_ceilingDb->value()));
        for (InspectionPlot *plot : {m_spectrogram, m_spectrogramRight}) {
            plot->setFrequencyView(logarithmic, m_minimumHz->value(), m_maximumHz->value(),
                                   m_floorDb->value(), m_ceilingDb->value(), m_palette->currentData().toInt());
        }
    };
    connect(m_frequencyScale, qOverload<int>(&QComboBox::currentIndexChanged), this, viewChanged);
    connect(m_palette, qOverload<int>(&QComboBox::currentIndexChanged), this, viewChanged);
    connect(m_minimumHz, qOverload<double>(&QDoubleSpinBox::valueChanged), this, viewChanged);
    connect(m_maximumHz, qOverload<double>(&QDoubleSpinBox::valueChanged), this, viewChanged);
    connect(m_floorDb, &QSlider::valueChanged, this, viewChanged);
    connect(m_ceilingDb, &QSlider::valueChanged, this, viewChanged);
    connect(m_showAxes, &QCheckBox::toggled, this, [this](bool checked) {
        for (InspectionPlot *plot : {m_waveform, m_waveformRight, m_spectrogram, m_spectrogramRight, m_phase}) {
            plot->setAxesEnabled(checked);
        }
    });
    connect(m_persistence, qOverload<double>(&QDoubleSpinBox::valueChanged), this,
            [this](double seconds) { m_phase->setPersistence(seconds); });
    connect(m_phaseSourceA, qOverload<int>(&QComboBox::currentIndexChanged), this,
            [this] { renderPhaseSources(); });
    connect(m_phaseSourceB, qOverload<int>(&QComboBox::currentIndexChanged), this,
            [this] { renderPhaseSources(); });
    connect(m_tabs, &QTabWidget::currentChanged, this, [this, phaseControls](int index) {
        phaseControls->setVisible(index == 2);
        if (index == 2) {
            renderPhaseSources();
        }
    });
    phaseControls->setVisible(false);
    m_spectrogram->setFrequencyView(false, 0.0, 24000.0, -100.0, 0.0, 1);
    m_spectrogramRight->setFrequencyView(false, 0.0, 24000.0, -100.0, 0.0, 1);
    m_phase->setPersistence(m_persistence->value());
    updateChannelViews();
}

AudioInspectionDialog::~AudioInspectionDialog()
{
    cancelTasks();
}

void AudioInspectionDialog::updateChannelViews()
{
    const int selectedChannel = m_channel->currentData().toInt();
    const bool showBoth = m_buffer && m_buffer->channels > 1 && selectedChannel == -2;
    const int leftChannel = showBoth ? 0 : std::clamp(selectedChannel, 0, std::max(0, m_buffer ? m_buffer->channels - 1 : 0));
    const int rightChannel = showBoth ? 1 : leftChannel;
    const QString selectedLabel = showBoth ? QStringLiteral("Left channel") : m_channel->currentText();
    for (InspectionPlot *plot : {m_waveform, m_spectrogram}) {
        plot->setChannel(leftChannel);
    }
    for (InspectionPlot *plot : {m_waveformRight, m_spectrogramRight}) {
        plot->setChannel(rightChannel);
        plot->parentWidget()->setVisible(showBoth);
    }
    m_waveformChannelLabel->setText(selectedLabel);
    m_spectrogramChannelLabel->setText(selectedLabel);
    m_waveformRightChannelLabel->setText(QStringLiteral("Right channel"));
    m_spectrogramRightChannelLabel->setText(QStringLiteral("Right channel"));
}

void AudioInspectionDialog::cancelTasks()
{
    for (const auto &token : {m_renderCancellation, m_stftCancellation, m_phaseCancellation}) {
        if (token) {
            token->store(true);
        }
    }
    m_renderPending = false;
    m_stftPending = false;
    m_phasePending = false;
}

void AudioInspectionDialog::setProjectAudio(const Project &project, int sampleRate, int initialTrack)
{
    cancelTasks();
    m_project = project;
    m_sampleRate = sampleRate;
    for (InspectionPlot *plot : {m_waveform, m_waveformRight, m_spectrogram, m_spectrogramRight, m_phase}) {
        plot->setProjectSync(true);
    }
    m_source->setEnabled(true);
    m_source->blockSignals(true);
    m_source->clear();
    m_source->addItem(QStringLiteral("Master mix"), -1);
    for (int index = 0; index < project.tracks.size(); ++index) {
        const QString name = project.tracks.at(index).name.isEmpty()
            ? QStringLiteral("Track %1").arg(index + 1) : project.tracks.at(index).name;
        m_source->addItem(name, index);
    }
    const int trackIndex = initialTrack >= 0 && initialTrack < project.tracks.size()
        ? initialTrack + 1 : 0;
    m_source->setCurrentIndex(trackIndex);
    m_source->blockSignals(false);
    rebuildPhaseChoices();
    renderSelectedSource();
}

void AudioInspectionDialog::setAudioBuffer(FloatAudioBuffer buffer, const QString &title)
{
    cancelTasks();
    ++m_renderRequest;
    m_project.reset();
    for (InspectionPlot *plot : {m_waveform, m_waveformRight, m_spectrogram, m_spectrogramRight, m_phase}) {
        plot->setProjectSync(false);
    }
    m_source->blockSignals(true);
    m_source->clear();
    m_source->addItem(title.isEmpty() ? QStringLiteral("Audio buffer") : title, -1);
    m_source->setEnabled(false);
    m_source->blockSignals(false);
    rebuildPhaseChoices();
    setCurrentBuffer(std::move(buffer), title);
}

void AudioInspectionDialog::setPlaybackPosition(double seconds)
{
    if (!m_project) {
        return;
    }
    for (InspectionPlot *plot : {m_waveform, m_waveformRight, m_spectrogram, m_spectrogramRight, m_phase}) {
        plot->setPlaybackPosition(seconds);
    }
}

void AudioInspectionDialog::setSelection(double startSeconds, double endSeconds)
{
    for (InspectionPlot *plot : {m_waveform, m_waveformRight, m_spectrogram, m_spectrogramRight, m_phase}) {
        plot->setSelection(startSeconds, endSeconds);
    }
}

bool AudioInspectionDialog::hasProjectSource() const
{
    return m_project.has_value();
}

void AudioInspectionDialog::renderSelectedSource()
{
    if (!m_project || m_source->currentIndex() < 0) {
        return;
    }
    if (m_renderCancellation) {
        m_renderCancellation->store(true);
    }
    auto cancelled = std::make_shared<std::atomic_bool>(false);
    m_renderCancellation = cancelled;
    m_renderPending = true;
    const quint64 request = ++m_renderRequest;
    const Project project = *m_project;
    const int sourceTrack = m_source->currentData().toInt();
    const int sampleRate = m_sampleRate;
    const QPointer<AudioInspectionDialog> receiver(this);
    m_status->setText(QStringLiteral("Rendering project audio in the background…"));
    QThreadPool::globalInstance()->start(QRunnable::create(
        [receiver, cancelled, request, project, sourceTrack, sampleRate] {
            FloatAudioBuffer buffer;
            QString error;
            const bool success = renderSnapshot(project, sampleRate, sourceTrack, cancelled, &buffer, &error);
            if (cancelled->load()) {
                return;
            }
            QMetaObject::invokeMethod(QCoreApplication::instance(),
                [receiver, cancelled, request, success, buffer = std::move(buffer), error]() mutable {
                    if (!receiver || cancelled->load() || request != receiver->m_renderRequest) {
                        return;
                    }
                    receiver->m_renderPending = false;
                    if (!success) {
                        receiver->m_status->setText(error);
                        return;
                    }
                    receiver->setCurrentBuffer(std::move(buffer), receiver->m_source->currentText());
                }, Qt::QueuedConnection);
        }));
}

void AudioInspectionDialog::setCurrentBuffer(FloatAudioBuffer buffer, const QString &title)
{
    if (m_stftCancellation) {
        m_stftCancellation->store(true);
    }
    if (m_phaseCancellation) {
        m_phaseCancellation->store(true);
    }
    m_stftPending = false;
    m_phasePending = false;
    m_buffer = std::make_shared<FloatAudioBuffer>(std::move(buffer));
    if (!m_project) {
        rebuildPhaseChoices();
    }
    m_spectrogramData.reset();
    m_spectrogramDataRight.reset();
    m_phaseBufferA.reset();
    m_phaseBufferB.reset();
    m_waveform->setBuffer(m_buffer);
    m_waveformRight->setBuffer(m_buffer);
    m_spectrogram->setBuffer(m_buffer);
    m_spectrogramRight->setBuffer(m_buffer);
    m_spectrogram->setSpectrogram(nullptr);
    m_spectrogramRight->setSpectrogram(nullptr);
    m_phase->setBuffer(m_buffer);
    m_phase->setPhaseSources(nullptr, 0, nullptr, 0);
    {
        const QSignalBlocker blocker(m_channel);
        m_channel->clear();
        for (int channel = 0; channel < m_buffer->channels; ++channel) {
            QString label;
            if (m_buffer->channels == 1) {
                label = QStringLiteral("Mono channel");
            } else if (channel == 0) {
                label = QStringLiteral("Left channel");
            } else if (channel == 1) {
                label = QStringLiteral("Right channel");
            } else {
                label = QStringLiteral("Channel %1").arg(channel + 1);
            }
            m_channel->addItem(label, channel);
        }
        if (m_buffer->channels > 1) {
            m_channel->addItem(QStringLiteral("Both channels"), -2);
        }
        if (m_channel->count() > 0) {
            m_channel->setCurrentIndex(0);
        }
    }
    updateChannelViews();
    const double nyquist = std::max(1.0, m_buffer->sampleRate / 2.0);
    {
        const QSignalBlocker minBlocker(m_minimumHz);
        const QSignalBlocker maxBlocker(m_maximumHz);
        m_minimumHz->setRange(0.0, std::max(0.0, nyquist - 1.0));
        m_maximumHz->setRange(1.0, nyquist);
        m_minimumHz->setValue(0.0);
        m_maximumHz->setValue(nyquist);
    }
    const double duration = m_buffer->sampleRate > 0
        ? static_cast<double>(m_buffer->frameCount()) / m_buffer->sampleRate : 0.0;
    m_info->setText(QStringLiteral("%1 | %2 Hz | %3 channel(s) | %4 frames | %5")
        .arg(title.isEmpty() ? QStringLiteral("Audio buffer") : title)
        .arg(m_buffer->sampleRate)
        .arg(m_buffer->channels)
        .arg(m_buffer->frameCount())
        .arg(displayDuration(duration)));
    m_spectrogram->setFrequencyView(m_frequencyScale->currentData().toInt() != 0,
        m_minimumHz->value(), m_maximumHz->value(), m_floorDb->value(), m_ceilingDb->value(),
        m_palette->currentData().toInt());
    m_spectrogramRight->setFrequencyView(m_frequencyScale->currentData().toInt() != 0,
        m_minimumHz->value(), m_maximumHz->value(), m_floorDb->value(), m_ceilingDb->value(),
        m_palette->currentData().toInt());
    if (m_buffer->samples.isEmpty()) {
        m_status->setText(QStringLiteral("The audio buffer contains no samples."));
        return;
    }
    startSpectrogram();
    renderPhaseSources();
}

void AudioInspectionDialog::startSpectrogram()
{
    if (!m_buffer || m_buffer->samples.isEmpty()) {
        return;
    }
    if (m_stftCancellation) {
        m_stftCancellation->store(true);
    }
    auto cancelled = std::make_shared<std::atomic_bool>(false);
    m_stftCancellation = cancelled;
    m_stftPending = true;
    const quint64 request = ++m_stftRequest;
    const auto buffer = m_buffer;
    const bool analyzeBoth = m_channel->currentData().toInt() == -2;
    const StftOptions options{m_fftSize->currentData().toInt(), m_overlap->currentData().toDouble(),
                              static_cast<StftWindow>(m_window->currentData().toInt()),
                              analyzeBoth ? 0 : m_channel->currentData().toInt()};
    StftOptions rightOptions = options;
    rightOptions.channel = 1;
    const QPointer<AudioInspectionDialog> receiver(this);
    m_spectrogramData.reset();
    m_spectrogramDataRight.reset();
    m_spectrogram->setSpectrogram(nullptr);
    m_spectrogramRight->setSpectrogram(nullptr);
    m_status->setText(QStringLiteral("Computing short-time Fourier transform…"));
    QThreadPool::globalInstance()->start(QRunnable::create(
        [receiver, cancelled, request, buffer, options, rightOptions, analyzeBoth] {
            SpectrogramData data;
            QString error;
            const bool success = computeSpectrogram(*buffer, options, &data, &error,
                [cancelled](qint64, qint64) { return !cancelled->load(); });
            if (cancelled->load()) {
                return;
            }
            SpectrogramData rightData;
            bool rightSuccess = true;
            if (success && analyzeBoth) {
                rightSuccess = computeSpectrogram(*buffer, rightOptions, &rightData, &error,
                    [cancelled](qint64, qint64) { return !cancelled->load(); });
            }
            if (cancelled->load()) {
                return;
            }
            QMetaObject::invokeMethod(QCoreApplication::instance(),
                [receiver, cancelled, request, success, rightSuccess, analyzeBoth,
                 data = std::move(data), rightData = std::move(rightData), error]() mutable {
                    if (!receiver || cancelled->load() || request != receiver->m_stftRequest) {
                        return;
                    }
                    receiver->m_stftPending = false;
                    if (!success || !rightSuccess) {
                        receiver->m_status->setText(error);
                        return;
                    }
                    receiver->m_spectrogramData = std::make_shared<SpectrogramData>(std::move(data));
                    receiver->m_spectrogram->setSpectrogram(receiver->m_spectrogramData);
                    if (analyzeBoth) {
                        receiver->m_spectrogramDataRight =
                            std::make_shared<SpectrogramData>(std::move(rightData));
                        receiver->m_spectrogramRight->setSpectrogram(receiver->m_spectrogramDataRight);
                    }
                    receiver->m_status->setText(QStringLiteral("STFT ready. Wheel zooms time; Shift+wheel zooms frequency."));
                }, Qt::QueuedConnection);
        }));
}

void AudioInspectionDialog::rebuildPhaseChoices()
{
    for (QComboBox *combo : {m_phaseSourceA, m_phaseSourceB}) {
        combo->blockSignals(true);
        combo->clear();
        const int channelCount = m_project ? 2 : (m_buffer ? m_buffer->channels : 1);
        for (int channel = 0; channel < channelCount; ++channel) {
            QString label;
            if (channelCount == 1) {
                label = QStringLiteral("Mono channel");
            } else if (channel == 0) {
                label = QStringLiteral("Left channel");
            } else if (channel == 1) {
                label = QStringLiteral("Right channel");
            } else {
                label = QStringLiteral("Channel %1").arg(channel + 1);
            }
            combo->addItem(label, -(channel + 1));
        }
        if (m_project) {
            for (int index = 0; index < m_project->tracks.size(); ++index) {
                const QString name = m_project->tracks.at(index).name.isEmpty()
                    ? QStringLiteral("Track %1").arg(index + 1) : m_project->tracks.at(index).name;
                combo->addItem(name, index);
            }
        }
        combo->setCurrentIndex(0);
        combo->blockSignals(false);
    }
}

void AudioInspectionDialog::renderPhaseSources()
{
    if (!m_buffer) {
        return;
    }
    if (m_phaseCancellation) {
        m_phaseCancellation->store(true);
    }
    m_phasePending = false;
    const quint64 request = ++m_phaseRequest;
    const int sourceA = m_phaseSourceA->currentData().toInt();
    const int sourceB = m_phaseSourceB->currentData().toInt();
    if (!m_project || (sourceA < 0 && sourceB < 0)) {
        const int channelA = sourceA < 0 ? -sourceA - 1 : 0;
        const int channelB = sourceB < 0 ? -sourceB - 1 : 0;
        m_phase->setPhaseSources(m_buffer, channelA, m_buffer, channelB);
        m_phase->setPhaseLabels(m_phaseSourceA->currentText(), m_phaseSourceB->currentText());
        return;
    }
    auto cancelled = std::make_shared<std::atomic_bool>(false);
    m_phaseCancellation = cancelled;
    m_phasePending = true;
    m_phaseBufferA.reset();
    m_phaseBufferB.reset();
    m_phase->setPhaseSources(nullptr, 0, nullptr, 0);
    const Project project = *m_project;
    const int sampleRate = m_sampleRate;
    const QString labelA = m_phaseSourceA->currentText();
    const QString labelB = m_phaseSourceB->currentText();
    const bool renderA = sourceA >= 0;
    const bool renderB = sourceB >= 0;
    const auto liveBuffer = m_buffer;
    const QPointer<AudioInspectionDialog> receiver(this);
    QThreadPool::globalInstance()->start(QRunnable::create(
        [receiver, cancelled, request, project, sampleRate, sourceA, sourceB, renderA, renderB,
         liveBuffer, labelA, labelB] {
            auto bufferA = std::make_shared<FloatAudioBuffer>();
            auto bufferB = std::make_shared<FloatAudioBuffer>();
            QString error;
            bool success = true;
            if (renderA) {
                success = renderSnapshot(project, sampleRate, sourceA, cancelled, bufferA.get(), &error, 1);
            } else {
                bufferA = liveBuffer;
            }
            if (success && renderB && !cancelled->load()) {
                success = renderSnapshot(project, sampleRate, sourceB, cancelled, bufferB.get(), &error, 1);
            } else if (!renderB) {
                bufferB = liveBuffer;
            }
            if (cancelled->load()) {
                return;
            }
            QMetaObject::invokeMethod(QCoreApplication::instance(),
                [receiver, cancelled, request, success, sourceA, sourceB, bufferA, bufferB,
                 labelA, labelB, error]() {
                    if (!receiver || cancelled->load() || request != receiver->m_phaseRequest) {
                        return;
                    }
                    receiver->m_phasePending = false;
                    if (!success) {
                        receiver->m_status->setText(error);
                        return;
                    }
                    receiver->m_phaseBufferA = sourceA >= 0 ? bufferA : nullptr;
                    receiver->m_phaseBufferB = sourceB >= 0 ? bufferB : nullptr;
                    const auto selectedBuffer = [receiver](int source, const std::shared_ptr<FloatAudioBuffer> &trackBuffer) {
                        return source >= 0 ? trackBuffer : receiver->m_buffer;
                    };
                    const auto selectedChannel = [receiver](int source) {
                        return source < 0 ? std::clamp(-source - 1, 0, receiver->m_buffer->channels - 1) : 0;
                    };
                    receiver->m_phase->setPhaseSources(selectedBuffer(sourceA, bufferA), selectedChannel(sourceA),
                                                       selectedBuffer(sourceB, bufferB), selectedChannel(sourceB));
                    receiver->m_phase->setPhaseLabels(labelA, labelB);
                }, Qt::QueuedConnection);
        }));
}

void AudioInspectionDialog::chooseWavFile()
{
    const QString path = QFileDialog::getOpenFileName(this, QStringLiteral("Open WAV audio"), QString(),
                                                       QStringLiteral("WAV files (*.wav);;All files (*)"));
    if (path.isEmpty()) {
        return;
    }
    if (m_renderCancellation) {
        m_renderCancellation->store(true);
    }
    if (m_stftCancellation) {
        m_stftCancellation->store(true);
    }
    if (m_phaseCancellation) {
        m_phaseCancellation->store(true);
    }
    m_project.reset();
    for (InspectionPlot *plot : {m_waveform, m_spectrogram, m_phase}) {
        plot->setProjectSync(false);
    }
    m_source->blockSignals(true);
    m_source->clear();
    m_source->addItem(QFileInfo(path).fileName(), -1);
    m_source->setEnabled(false);
    m_source->blockSignals(false);
    setCurrentBuffer({}, QFileInfo(path).fileName());
    rebuildPhaseChoices();
    auto cancelled = std::make_shared<std::atomic_bool>(false);
    m_renderCancellation = cancelled;
    m_renderPending = true;
    const quint64 request = ++m_renderRequest;
    const QPointer<AudioInspectionDialog> receiver(this);
    m_status->setText(QStringLiteral("Decoding WAV into float PCM…"));
    QThreadPool::globalInstance()->start(QRunnable::create([receiver, cancelled, request, path] {
        FloatAudioBuffer buffer;
        QString error;
        const bool success = loadWavPcm(path, &buffer, &error,
            [cancelled](qint64, qint64) { return !cancelled->load(); });
        if (cancelled->load()) {
            return;
        }
        QMetaObject::invokeMethod(QCoreApplication::instance(),
            [receiver, cancelled, request, path, success, buffer = std::move(buffer), error]() mutable {
                if (!receiver || cancelled->load() || request != receiver->m_renderRequest) {
                    return;
                }
                receiver->m_renderPending = false;
                if (!success) {
                    receiver->m_status->setText(error.isEmpty() ? QStringLiteral("WAV loading failed.") : error);
                    return;
                }
                receiver->setCurrentBuffer(std::move(buffer), QFileInfo(path).fileName());
            }, Qt::QueuedConnection);
    }));
}

void AudioInspectionDialog::exportPng()
{
    auto *plot = static_cast<InspectionPlot *>(m_tabs->currentWidget());
    if (!plot) {
        return;
    }
    const QStringList choices{QStringLiteral("Current zoom"), QStringLiteral("Full buffer")};
    bool accepted = false;
    const QString choice = QInputDialog::getItem(this, QStringLiteral("Export inspection view"),
                                                  QStringLiteral("Image range"), choices, 0, false, &accepted);
    if (!accepted) {
        return;
    }
    const QString path = QFileDialog::getSaveFileName(this, QStringLiteral("Export PNG image"), QString(),
                                                       QStringLiteral("PNG image (*.png)"));
    if (path.isEmpty()) {
        return;
    }
    QString outputPath = path;
    if (!outputPath.endsWith(QStringLiteral(".png"), Qt::CaseInsensitive)) {
        outputPath += QStringLiteral(".png");
    }
    const QImage image = plot->renderImage(choice == QStringLiteral("Full buffer"), m_showAxes->isChecked());
    if (!image.save(outputPath, "PNG")) {
        m_status->setText(QStringLiteral("Unable to write the PNG image."));
        return;
    }
    m_status->setText(QStringLiteral("Exported %1").arg(QFileInfo(outputPath).fileName()));
}

void AudioInspectionDialog::choosePdfReportPath()
{
    const QStringList choices{QStringLiteral("Current zoom"), QStringLiteral("Full buffer")};
    bool accepted = false;
    const QString choice = QInputDialog::getItem(this, QStringLiteral("Export audio inspection report"),
                                                  QStringLiteral("Plot range"), choices, 0, false, &accepted);
    if (!accepted) {
        return;
    }
    const QString path = QFileDialog::getSaveFileName(this, QStringLiteral("Export PDF report"), QString(),
                                                       QStringLiteral("PDF report (*.pdf)"));
    if (path.isEmpty()) {
        return;
    }
    QString outputPath = path;
    if (!outputPath.endsWith(QStringLiteral(".pdf"), Qt::CaseInsensitive)) {
        outputPath += QStringLiteral(".pdf");
    }
    QString error;
    if (!exportPdfReport(outputPath, choice == QStringLiteral("Full buffer"), &error)) {
        m_status->setText(error);
        return;
    }
    m_status->setText(QStringLiteral("Exported %1").arg(QFileInfo(outputPath).fileName()));
}

bool AudioInspectionDialog::exportPdfReport(const QString &path, bool fullBuffer, QString *error)
{
    const auto fail = [error](const QString &message) {
        if (error) {
            *error = message;
        }
        return false;
    };
    if (error) {
        error->clear();
    }
    if (path.isEmpty()) {
        return fail(QStringLiteral("No PDF output path was provided."));
    }
    const int selectedChannel = m_channel->currentData().toInt();
    const bool bothSelected = selectedChannel == -2;
    if (m_renderPending || m_stftPending || m_phasePending || !m_spectrogramData
        || (bothSelected && !m_spectrogramDataRight)) {
        return fail(QStringLiteral("Wait for source rendering, spectrogram analysis, and phase rendering to finish before exporting."));
    }
    if (!m_buffer || m_buffer->channels <= 0 || m_buffer->sampleRate <= 0 || m_buffer->frameCount() <= 0) {
        return fail(QStringLiteral("There is no audio buffer to include in the PDF report."));
    }
    if (m_spectrogramData->channel != (bothSelected ? 0 : selectedChannel)
        || (bothSelected && m_spectrogramDataRight->channel != 1)) {
        return fail(QStringLiteral("The spectrogram does not match the selected channel; wait for analysis to finish."));
    }

    const std::shared_ptr<FloatAudioBuffer> buffer = m_buffer;
    const QString sourceInfo = m_info->text();
    const QString selectedChannelText = m_channel->currentText();
    const bool axes = m_showAxes->isChecked();
    const double minimumHz = m_minimumHz->value();
    const double maximumHz = m_maximumHz->value();
    const double floorDb = m_floorDb->value();
    const double ceilingDb = m_ceilingDb->value();
    const auto spectrogramRange = m_spectrogram->viewRange(fullBuffer);

    QVector<int> fftSizes;
    for (int index = 0; index < m_fftSize->count(); ++index) {
        fftSizes.append(m_fftSize->itemData(index).toInt());
    }
    QVector<double> overlaps;
    for (int index = 0; index < m_overlap->count(); ++index) {
        overlaps.append(m_overlap->itemData(index).toDouble());
    }
    QVector<StftWindow> windows;
    QStringList windowLabels;
    for (int index = 0; index < m_window->count(); ++index) {
        windows.append(static_cast<StftWindow>(m_window->itemData(index).toInt()));
        windowLabels.append(m_window->itemText(index));
    }
    const QStringList scaleLabels{QStringLiteral("Linear"), QStringLiteral("Logarithmic")};
    const QVector<bool> logarithmicScales{false, true};
    const QList<QPair<QString, int>> palettes{
        {QStringLiteral("Grayscale"), 0}, {QStringLiteral("Viridis"), 1}, {QStringLiteral("Magma"), 2}
    };
    const int configurationsPerChannel = fftSizes.size() * overlaps.size() * windows.size();
    const int totalConfigurations = buffer->channels * configurationsPerChannel;
    const double duration = static_cast<double>(buffer->frameCount()) / buffer->sampleRate;
    const auto channelLabel = [buffer](int channel) {
        if (buffer->channels == 1) {
            return QStringLiteral("Mono channel");
        }
        if (channel == 0) {
            return QStringLiteral("Left channel");
        }
        if (channel == 1) {
            return QStringLiteral("Right channel");
        }
        return QStringLiteral("Channel %1").arg(channel + 1);
    };
    QStringList permutationLabels;
    for (const QString &scale : scaleLabels) {
        for (const auto &palette : palettes) {
            permutationLabels.append(QStringLiteral("%1 / %2").arg(scale, palette.first));
        }
    }
    const QString settings = QStringList{
        QStringLiteral("Audio inspection report"),
        QStringLiteral("Source: %1").arg(sourceInfo),
        QStringLiteral("Selected view: %1").arg(selectedChannelText),
        QStringLiteral("All source channels included in permutation report: %1").arg(buffer->channels),
        QStringLiteral("Sample rate: %1 Hz").arg(buffer->sampleRate),
        QStringLiteral("Channels: %1; frames: %2; duration: %3 s")
            .arg(buffer->channels).arg(buffer->frameCount()).arg(duration, 0, 'f', 3),
        QStringLiteral("Plot range: %1").arg(fullBuffer ? QStringLiteral("Full buffer") : QStringLiteral("Current zoom")),
        QStringLiteral("Axes: %1").arg(axes ? QStringLiteral("shown") : QStringLiteral("hidden")),
        QStringLiteral("FFT sizes: %1").arg([&fftSizes] {
            QStringList values;
            for (int value : fftSizes) values.append(QString::number(value));
            return values.join(QStringLiteral(", "));
        }()),
        QStringLiteral("Overlap choices: %1").arg([this] {
            QStringList values;
            for (int index = 0; index < m_overlap->count(); ++index) values.append(m_overlap->itemText(index));
            return values.join(QStringLiteral(", "));
        }()),
        QStringLiteral("Window choices: %1").arg(windowLabels.join(QStringLiteral(", "))),
        QStringLiteral("Scale/palette views per STFT: %1").arg(permutationLabels.join(QStringLiteral("; "))),
        QStringLiteral("Frequency limits held across permutations: %1–%2 Hz; dBFS limits: %3–%4")
            .arg(minimumHz, 0, 'f', 1).arg(maximumHz, 0, 'f', 1).arg(floorDb).arg(ceilingDb),
        QStringLiteral("Permutation report: %1 grouped pages; %2 individual views per channel")
            .arg(totalConfigurations)
            .arg(configurationsPerChannel * static_cast<int>(palettes.size() * scaleLabels.size())),
        QStringLiteral("Phase X/Y: %1 / %2; persistence: %3 s")
            .arg(m_phaseSourceA->currentText(), m_phaseSourceB->currentText())
            .arg(m_persistence->value(), 0, 'f', 3),
        QStringLiteral("Waveform view: %1").arg(m_waveform->viewSummary(fullBuffer)),
        QStringLiteral("Spectrogram view: %1").arg(m_spectrogram->viewSummary(fullBuffer)),
        QStringLiteral("Phase view: %1").arg(m_phase->viewSummary(fullBuffer)),
        QStringLiteral("Readout: %1").arg(m_readout->text())
    }.join(QLatin1Char('\n'));

    const QImage waveformLeftImage = m_waveform->renderImage(fullBuffer, axes, QSize(1400, 900));
    const QImage waveformRightImage = bothSelected
        ? m_waveformRight->renderImage(fullBuffer, axes, QSize(1400, 900)) : QImage();
    const QImage spectrogramLeftImage = m_spectrogram->renderImage(fullBuffer, axes, QSize(1400, 900));
    const QImage spectrogramRightImage = bothSelected
        ? m_spectrogramRight->renderImage(fullBuffer, axes, QSize(1400, 900)) : QImage();
    const QImage phaseImage = m_phase->renderImage(fullBuffer, axes, QSize(1400, 900));
    if (waveformLeftImage.isNull() || spectrogramLeftImage.isNull() || phaseImage.isNull()
        || (bothSelected && (waveformRightImage.isNull() || spectrogramRightImage.isNull()))) {
        return fail(QStringLiteral("Unable to snapshot the current plots for the PDF report."));
    }

    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly)) {
        return fail(QStringLiteral("Unable to create the PDF report: %1").arg(file.errorString()));
    }
    QProgressDialog progress(QStringLiteral("Preparing all channel and analysis permutations…"),
                             QStringLiteral("Cancel"), 0, totalConfigurations * 100, this);
    progress.setObjectName(QStringLiteral("inspectionPdfProgressDialog"));
    progress.setWindowTitle(QStringLiteral("Export PDF report"));
    progress.setWindowModality(Qt::WindowModal);
    progress.setMinimumDuration(0);
    progress.setAutoClose(false);
    progress.setAutoReset(false);
    progress.show();
    QApplication::processEvents();
    if (progress.wasCanceled()) {
        file.cancelWriting();
        return fail(QStringLiteral("PDF report export was canceled."));
    }

    QString renderError;
    {
        QPdfWriter writer(&file);
        writer.setResolution(150);
        writer.setPageSize(QPageSize(QPageSize::A4));
        writer.setPageOrientation(QPageLayout::Landscape);
        writer.setTitle(QStringLiteral("Audio inspection report"));
        writer.setCreator(QStringLiteral("Hertzlocker"));
        QPainter painter(&writer);
        if (!painter.isActive()) {
            renderError = QStringLiteral("Unable to initialize the PDF report writer.");
        } else {
            const double pageWidth = writer.width();
            const double pageHeight = writer.height();
            QFont titleFont = painter.font();
            titleFont.setPointSizeF(18.0);
            titleFont.setBold(true);
            painter.setFont(titleFont);
            painter.drawText(QRectF(60.0, 40.0, pageWidth - 120.0, 42.0),
                             Qt::AlignLeft | Qt::AlignVCenter, QStringLiteral("Audio inspection report"));
            QFont bodyFont = painter.font();
            bodyFont.setPointSizeF(10.0);
            bodyFont.setBold(false);
            painter.setFont(bodyFont);
            painter.drawText(QRectF(60.0, 100.0, pageWidth - 120.0, pageHeight - 160.0),
                             Qt::AlignLeft | Qt::AlignTop | Qt::TextWordWrap, settings);

            const auto renderPage = [&](const QString &title, const QList<QPair<QString, QImage>> &plots) {
                if (!writer.newPage()) {
                    renderError = QStringLiteral("Unable to add a plot page to the PDF report.");
                    return false;
                }
                painter.setFont(titleFont);
                painter.drawText(QRectF(60.0, 40.0, pageWidth - 120.0, 42.0),
                                 Qt::AlignLeft | Qt::AlignVCenter, title);
                const QRectF available(60.0, 100.0, pageWidth - 120.0, pageHeight - 160.0);
                const double cellWidth = available.width() / plots.size();
                for (int index = 0; index < plots.size(); ++index) {
                    const QImage &image = plots.at(index).second;
                    if (image.isNull()) {
                        renderError = QStringLiteral("Unable to render a plot for the PDF report.");
                        return false;
                    }
                    const QRectF cell(available.left() + index * cellWidth, available.top(), cellWidth, available.height());
                    if (plots.size() > 1) {
                        painter.setFont(bodyFont);
                        painter.drawText(QRectF(cell.left(), cell.top(), cell.width(), 24.0),
                                         Qt::AlignCenter, plots.at(index).first);
                    }
                    const QRectF plotArea = plots.size() > 1 ? cell.adjusted(0.0, 26.0, 0.0, 0.0) : cell;
                    const QSize imageSize = image.size().scaled(plotArea.size().toSize(), Qt::KeepAspectRatio);
                    const QRectF imageRect(QPointF(plotArea.center().x() - imageSize.width() / 2.0,
                                                   plotArea.center().y() - imageSize.height() / 2.0),
                                           QSizeF(imageSize));
                    painter.drawImage(imageRect, image);
                }
                return true;
            };

            QList<QPair<QString, QImage>> waveformPlots{{channelLabel(0), waveformLeftImage}};
            if (bothSelected) {
                waveformPlots.append({channelLabel(1), waveformRightImage});
            }
            QList<QPair<QString, QImage>> spectrogramPlots{{channelLabel(bothSelected ? 0 : selectedChannel),
                                                             spectrogramLeftImage}};
            if (bothSelected) {
                spectrogramPlots.append({channelLabel(1), spectrogramRightImage});
            }
            if (!renderPage(QStringLiteral("Waveform"), waveformPlots)
                || !renderPage(QStringLiteral("Selected spectrogram"), spectrogramPlots)
                || !renderPage(QStringLiteral("X–Y phase"), {{QStringLiteral("X–Y phase"), phaseImage}})) {
                painter.end();
            } else {
                InspectionPlot permutationPlot(InspectionPlot::Kind::Spectrogram);
                permutationPlot.setBuffer(buffer);
                permutationPlot.setViewRange(spectrogramRange.first, spectrogramRange.second);
                int completedConfigurations = 0;
                for (int channel = 0; channel < buffer->channels && renderError.isEmpty(); ++channel) {
                    for (int fftSize : fftSizes) {
                        for (int overlapIndex = 0; overlapIndex < overlaps.size(); ++overlapIndex) {
                            for (int windowIndex = 0; windowIndex < windows.size(); ++windowIndex) {
                                if (progress.wasCanceled()) {
                                    renderError = QStringLiteral("PDF report export was canceled.");
                                    break;
                                }
                                StftOptions options{fftSize, overlaps.at(overlapIndex), windows.at(windowIndex), channel};
                                SpectrogramData data;
                                QString analysisError;
                                const int progressBase = completedConfigurations * 100;
                                const bool analyzed = computeSpectrogram(*buffer, options, &data, &analysisError,
                                    [&progress, progressBase](qint64 done, qint64 total) {
                                        if (progress.wasCanceled()) {
                                            return false;
                                        }
                                        const int fraction = total > 0
                                            ? static_cast<int>(std::clamp<qint64>(done * 99 / total, 0, 99)) : 99;
                                        progress.setValue(progressBase + fraction);
                                        QApplication::processEvents();
                                        return !progress.wasCanceled();
                                    });
                                if (!analyzed) {
                                    renderError = progress.wasCanceled()
                                        ? QStringLiteral("PDF report export was canceled.")
                                        : (analysisError.isEmpty()
                                            ? QStringLiteral("A spectrogram permutation could not be calculated.")
                                            : analysisError);
                                    break;
                                }
                                const auto spectrum = std::make_shared<SpectrogramData>(std::move(data));
                                permutationPlot.setChannel(channel);
                                permutationPlot.setSpectrogram(spectrum);
                                const QString configurationTitle = QStringLiteral("%1 | %2-point FFT | %3 overlap | %4 window")
                                    .arg(channelLabel(channel)).arg(fftSize)
                                    .arg(overlaps.at(overlapIndex) * 100.0, 0, 'g', 4)
                                    .arg(windowLabels.at(windowIndex));
                                if (!writer.newPage()) {
                                    renderError = QStringLiteral("Unable to add a permutation page to the PDF report.");
                                    break;
                                }
                                painter.setFont(titleFont);
                                painter.drawText(QRectF(60.0, 40.0, pageWidth - 120.0, 42.0),
                                                 Qt::AlignLeft | Qt::AlignVCenter, configurationTitle);
                                const double pageTop = 100.0;
                                const double pageBottom = pageHeight - 50.0;
                                const double cellWidth = (pageWidth - 120.0) / 3.0;
                                const double cellHeight = (pageBottom - pageTop) / 2.0;
                                int viewIndex = 0;
                                for (int scaleIndex = 0; scaleIndex < logarithmicScales.size(); ++scaleIndex) {
                                    for (const auto &palette : palettes) {
                                        const int column = viewIndex % 3;
                                        const int row = viewIndex / 3;
                                        const QRectF cell(60.0 + column * cellWidth, pageTop + row * cellHeight,
                                                          cellWidth, cellHeight);
                                        painter.setFont(bodyFont);
                                        painter.drawText(QRectF(cell.left(), cell.top(), cell.width(), 22.0),
                                            Qt::AlignCenter,
                                            QStringLiteral("%1 / %2").arg(scaleLabels.at(scaleIndex), palette.first));
                                        permutationPlot.setFrequencyView(logarithmicScales.at(scaleIndex), minimumHz,
                                            maximumHz, floorDb, ceilingDb, palette.second);
                                        const QImage image = permutationPlot.renderImage(fullBuffer, axes, QSize(800, 450));
                                        if (image.isNull()) {
                                            renderError = QStringLiteral("Unable to render a spectrogram permutation.");
                                            break;
                                        }
                                        const QRectF imageArea = cell.adjusted(8.0, 24.0, -8.0, -6.0);
                                        const QSize imageSize = image.size().scaled(imageArea.size().toSize(), Qt::KeepAspectRatio);
                                        const QRectF imageRect(QPointF(imageArea.center().x() - imageSize.width() / 2.0,
                                                                       imageArea.center().y() - imageSize.height() / 2.0),
                                                               QSizeF(imageSize));
                                        painter.drawImage(imageRect, image);
                                        ++viewIndex;
                                    }
                                    if (!renderError.isEmpty()) {
                                        break;
                                    }
                                }
                                if (!renderError.isEmpty()) {
                                    break;
                                }
                                ++completedConfigurations;
                                progress.setValue(completedConfigurations * 100);
                                QApplication::processEvents();
                                if (progress.wasCanceled()) {
                                    renderError = QStringLiteral("PDF report export was canceled.");
                                    break;
                                }
                            }
                            if (!renderError.isEmpty()) {
                                break;
                            }
                        }
                        if (!renderError.isEmpty()) {
                            break;
                        }
                    }
                }
                painter.end();
            }
        }
    }
    if (!renderError.isEmpty()) {
        file.cancelWriting();
        return fail(renderError);
    }
    if (!file.commit()) {
        return fail(QStringLiteral("Unable to finish writing the PDF report: %1").arg(file.errorString()));
    }
    return true;
}

void AudioInspectionDialog::updateReadout(double seconds, qint64 sampleIndex, double amplitude,
                                          double frequencyHz, double levelDbFs, const QString &channelLabel)
{
    const QString frequency = frequencyHz > 0.0
        ? QStringLiteral("%1 Hz / %2 dBFS").arg(frequencyHz, 0, 'g', 5).arg(levelDbFs, 0, 'f', 1)
        : QStringLiteral("— Hz / %1 dBFS").arg(levelDbFs, 0, 'f', 1);
    m_readout->setText(QStringLiteral("%1 | t=%2 ms | sample %3 | amplitude %4 | %5")
        .arg(channelLabel)
        .arg(seconds * 1000.0, 0, 'f', 3)
        .arg(sampleIndex)
        .arg(amplitude, 0, 'f', 6)
        .arg(frequency));
}