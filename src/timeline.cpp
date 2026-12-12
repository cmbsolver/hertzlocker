#include "timeline.h"

#include <QContextMenuEvent>
#include <QApplication>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QMimeData>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QStyle>

#include <algorithm>
#include <cmath>

TimelineWidget::TimelineWidget(QWidget *parent)
    : QWidget(parent)
{
    setMouseTracking(true);
    setMinimumSize(900, 200);
    setContextMenuPolicy(Qt::DefaultContextMenu);
    setAcceptDrops(true);
}

void TimelineWidget::setProject(const Project &project)
{
    m_project = project;
    updateSize();
    update();
}

void TimelineWidget::setPosition(double seconds)
{
    m_positionSeconds = std::max(0.0, seconds);
    update();
}

void TimelineWidget::setSelection(double startSeconds, double endSeconds)
{
    if (endSeconds > startSeconds) {
        m_selectionStartSeconds = startSeconds;
        m_selectionEndSeconds = endSeconds;
    } else {
        m_selectionStartSeconds = -1.0;
        m_selectionEndSeconds = -1.0;
    }
    update();
}

bool TimelineWidget::hasSelection() const
{
    return m_selectionStartSeconds >= 0.0 && m_selectionEndSeconds > m_selectionStartSeconds;
}

double TimelineWidget::selectionStartSeconds() const
{
    return m_selectionStartSeconds;
}

double TimelineWidget::selectionEndSeconds() const
{
    return m_selectionEndSeconds;
}

void TimelineWidget::updateSize()
{
    const double duration = pieceDurationSeconds(m_project);
    const int width = std::max(1000, LabelWidth + static_cast<int>(std::ceil(duration * PixelsPerSecond)) + 40);
    const int height = std::max(150, HeaderHeight + static_cast<int>(m_project.tracks.size()) * RowHeight);
    setMinimumSize(width, height);
    resize(width, height);
}

void TimelineWidget::paintEvent(QPaintEvent *)
{
    QPainter painter(this);
    painter.fillRect(rect(), palette().base());
    m_chunkRects.clear();

    painter.fillRect(QRect(0, 0, width(), HeaderHeight), palette().alternateBase());
    painter.setPen(palette().mid().color());
    painter.drawLine(LabelWidth, 0, LabelWidth, height());
    const double duration = std::max(1.0, pieceDurationSeconds(m_project));
    for (int second = 0; second <= static_cast<int>(std::ceil(duration)); ++second) {
        const int x = LabelWidth + static_cast<int>(second * PixelsPerSecond);
        painter.setPen(QPen(palette().mid().color(), 1, Qt::DotLine));
        painter.drawLine(x, HeaderHeight, x, height());
        painter.setPen(palette().text().color());
        painter.drawText(x + 4, 19, QStringLiteral("%1 s").arg(second));
    }

    for (int trackIndex = 0; trackIndex < m_project.tracks.size(); ++trackIndex) {
        const Track &track = m_project.tracks.at(trackIndex);
        const int top = HeaderHeight + trackIndex * RowHeight;
        const QRect row(0, top, width(), RowHeight);
        painter.fillRect(row, trackIndex % 2 == 0 ? palette().base() : palette().alternateBase());
        painter.setPen(palette().mid().color());
        painter.drawLine(0, top + RowHeight - 1, width(), top + RowHeight - 1);
        painter.setPen(palette().text().color());
        painter.drawText(QRect(8, top + 5, LabelWidth - 16, 20), Qt::AlignLeft | Qt::AlignVCenter,
                         track.name.isEmpty() ? QStringLiteral("Track %1").arg(trackIndex + 1) : track.name);
        painter.drawText(8, top + 43, QStringLiteral("V"));
        painter.setPen(palette().mid().color());
        painter.drawLine(25, top + 45, 85, top + 45);
        painter.drawLine(100, top + 45, 155, top + 45);
        painter.setPen(palette().highlight().color());
        painter.drawLine(25, top + 45, 25 + static_cast<int>(track.volumePercent * 0.6), top + 45);
        painter.drawLine(100, top + 45, 100 + static_cast<int>((track.pan + 1.0) * 27.5), top + 45);
        painter.setPen(palette().text().color());
        painter.drawText(88, top + 43, QStringLiteral("P"));
        painter.drawText(166, top + 43, track.muted ? QStringLiteral("M* ") : QStringLiteral("M"));
        painter.drawText(205, top + 43, track.solo ? QStringLiteral("S* ") : QStringLiteral("S"));

        double cursor = 0.0;
        for (int chunkIndex = 0; chunkIndex < track.chunks.size(); ++chunkIndex) {
            const Chunk &chunk = track.chunks.at(chunkIndex);
            const double start = cursor;
            const double end = cursor + beatsToSeconds(chunk.beats, m_project.tempoBpm);
            const int left = LabelWidth + static_cast<int>(std::floor(start * PixelsPerSecond));
            const int right = LabelWidth + static_cast<int>(std::ceil(end * PixelsPerSecond));
            QRect chunkRect(left + 2, top + 10, std::max(6, right - left - 4), RowHeight - 20);
            const bool darkAppearance = palette().color(QPalette::Window).lightness() < 128;
            const QColor color = chunk.rest
                ? (darkAppearance ? QColor(95, 105, 119) : QColor(91, 100, 112))
                : (darkAppearance ? QColor(47, 118, 170) : QColor(42, 101, 154));
            painter.setBrush(color);
            painter.setPen(QPen(color.darker(135), 1));
            painter.drawRoundedRect(chunkRect, 4, 4);
            if (!chunk.rest) {
                painter.setPen(QPen(Qt::white, 1));
                const int centerY = chunkRect.center().y();
                const int amplitude = std::max(2, chunkRect.height() / 4);
                for (int x = chunkRect.left() + 4; x < chunkRect.right() - 3; x += 2) {
                    const double phase = (x - chunkRect.left()) * 0.16;
                    const int y = centerY + static_cast<int>(std::sin(phase) * amplitude);
                    painter.drawPoint(x, y);
                }
            }
            painter.setPen(Qt::white);
            const QString label = chunk.rest ? QStringLiteral("Rest · %1 beats").arg(chunk.beats, 0, 'g', 4)
                : QStringLiteral("%1 Hz · %2 beats").arg(chunk.frequencyHz, 0, 'f', 2).arg(chunk.beats, 0, 'g', 4);
            painter.drawText(chunkRect.adjusted(6, 0, -4, 0), Qt::AlignVCenter | Qt::AlignLeft, label);
            if (chunk.repeatUntilEnd) {
                painter.drawText(chunkRect.adjusted(0, 0, -5, 0), Qt::AlignRight | Qt::AlignVCenter, QStringLiteral("↻"));
            }
            m_chunkRects.append({trackIndex, chunkIndex, chunkRect});
            cursor = end;
        }
    }

    if (hasSelection()) {
        const int left = LabelWidth + static_cast<int>(m_selectionStartSeconds * PixelsPerSecond);
        const int right = LabelWidth + static_cast<int>(m_selectionEndSeconds * PixelsPerSecond);
        QColor selectionColor = palette().color(QPalette::Highlight);
        selectionColor.setAlpha(70);
        painter.fillRect(QRect(left, HeaderHeight, std::max(1, right - left), height() - HeaderHeight), selectionColor);
    }
    const int markerX = LabelWidth + static_cast<int>(m_positionSeconds * PixelsPerSecond);
    painter.fillRect(QRect(markerX - 1, HeaderHeight, 3, height() - HeaderHeight), QColor(220, 55, 55, 190));
}

int TimelineWidget::trackAt(int y) const
{
    const int index = (y - HeaderHeight) / RowHeight;
    return y >= HeaderHeight && index >= 0 && index < m_project.tracks.size() ? index : -1;
}

int TimelineWidget::chunkAt(const QPoint &point) const
{
    for (int index = 0; index < m_chunkRects.size(); ++index) {
        if (m_chunkRects.at(index).rect.contains(point)) {
            return index;
        }
    }
    return -1;
}

int TimelineWidget::chunkIndexAt(int trackIndex, int x) const
{
    for (const ChunkRect &chunk : m_chunkRects) {
        if (chunk.trackIndex == trackIndex && x < chunk.rect.center().x()) {
            return chunk.chunkIndex;
        }
    }
    return trackIndex >= 0 && trackIndex < m_project.tracks.size()
        ? m_project.tracks.at(trackIndex).chunks.size() : 0;
}

double TimelineWidget::secondsAt(int x) const
{
    return std::max(0.0, static_cast<double>(x - LabelWidth) / PixelsPerSecond);
}

void TimelineWidget::mousePressEvent(QMouseEvent *event)
{
    const QPoint point = event->position().toPoint();
    if (event->button() == Qt::RightButton) {
        const int chunkRectIndex = chunkAt(point);
        if (chunkRectIndex >= 0) {
            const ChunkRect chunk = m_chunkRects.at(chunkRectIndex);
            openChunkMenu(point, chunk.trackIndex, chunk.chunkIndex);
            return;
        }
        const int trackIndex = trackAt(point.y());
        if (trackIndex >= 0) {
            openTrackMenu(point, trackIndex);
            return;
        }
    }
    if (event->button() != Qt::LeftButton) {
        return;
    }

    const int trackIndex = trackAt(point.y());
    if (trackIndex >= 0 && point.x() < LabelWidth) {
        const int rowTop = HeaderHeight + trackIndex * RowHeight;
        if (point.y() >= rowTop + 29 && point.y() <= rowTop + 52) {
            if (point.x() >= 25 && point.x() < 85) {
                const double volume = std::clamp((point.x() - 25) / 60.0, 0.0, 1.0) * 100.0;
                emit trackVolumeChanged(trackIndex, volume);
            } else if (point.x() >= 100 && point.x() < 155) {
                const double pan = std::clamp((point.x() - 127.5) / 27.5, -1.0, 1.0);
                emit trackPanChanged(trackIndex, pan);
            } else if (point.x() >= 160 && point.x() < 200) {
                emit trackMuteToggled(trackIndex);
            } else if (point.x() >= 200) {
                emit trackSoloToggled(trackIndex);
            }
            return;
        }
        emit trackSelected(trackIndex);
        return;
    }

    m_pressPosition = point;
    const int chunkRectIndex = chunkAt(point);
    if (chunkRectIndex >= 0) {
        const ChunkRect chunk = m_chunkRects.at(chunkRectIndex);
        m_dragTrack = chunk.trackIndex;
        m_dragChunk = chunk.chunkIndex;
        m_draggingChunk = false;
    } else {
        m_dragTrack = -1;
        m_dragChunk = -1;
        m_draggingChunk = false;
        m_selectionAnchorSeconds = secondsAt(point.x());
        m_selectionStartSeconds = m_selectionAnchorSeconds;
        m_selectionEndSeconds = m_selectionStartSeconds;
        if (trackIndex >= 0) {
            emit trackSelected(trackIndex);
        }
    }
}

void TimelineWidget::mouseMoveEvent(QMouseEvent *event)
{
    if (!(event->buttons() & Qt::LeftButton)) {
        return;
    }
    const QPoint point = event->position().toPoint();
    if (m_dragTrack >= 0 && (point - m_pressPosition).manhattanLength() > QApplication::startDragDistance()) {
        m_draggingChunk = true;
    }
    if (m_dragTrack < 0 || !m_draggingChunk) {
        const double current = secondsAt(point.x());
        m_selectionStartSeconds = std::min(m_selectionAnchorSeconds, current);
        m_selectionEndSeconds = std::max(m_selectionAnchorSeconds, current);
        update();
    }
}

void TimelineWidget::mouseReleaseEvent(QMouseEvent *event)
{
    if (event->button() != Qt::LeftButton) {
        return;
    }
    const QPoint point = event->position().toPoint();
    if (m_dragTrack >= 0 && m_draggingChunk) {
        const int targetTrack = trackAt(point.y());
        if (targetTrack >= 0) {
            emit chunkMoved(m_dragTrack, m_dragChunk, targetTrack, chunkIndexAt(targetTrack, point.x()));
        }
    } else if (m_dragTrack >= 0) {
        m_selectionStartSeconds = -1.0;
        m_selectionEndSeconds = -1.0;
        emit positionChanged(secondsAt(point.x()));
    } else if (std::abs(point.x() - m_pressPosition.x()) >= 5) {
        const double start = std::min(m_selectionAnchorSeconds, secondsAt(point.x()));
        const double end = std::max(m_selectionAnchorSeconds, secondsAt(point.x()));
        m_selectionStartSeconds = start;
        m_selectionEndSeconds = end;
        if (end > start) {
            emit sectionSelected(start, end);
        }
    } else {
        m_selectionStartSeconds = -1.0;
        m_selectionEndSeconds = -1.0;
        emit positionChanged(secondsAt(point.x()));
    }
    const int selectedTrack = trackAt(point.y());
    if (selectedTrack >= 0) {
        emit trackSelected(selectedTrack);
    }
    m_dragTrack = -1;
    m_dragChunk = -1;
    m_draggingChunk = false;
    update();
}

void TimelineWidget::dragEnterEvent(QDragEnterEvent *event)
{
    if (event->mimeData()->hasFormat(QStringLiteral("application/x-hertzlocker-new-chunk"))) {
        event->acceptProposedAction();
    }
}

void TimelineWidget::dragMoveEvent(QDragMoveEvent *event)
{
    if (event->mimeData()->hasFormat(QStringLiteral("application/x-hertzlocker-new-chunk"))
        && trackAt(event->position().toPoint().y()) >= 0) {
        event->acceptProposedAction();
    }
}

void TimelineWidget::dropEvent(QDropEvent *event)
{
    const int trackIndex = trackAt(event->position().toPoint().y());
    if (trackIndex >= 0 && event->mimeData()->hasFormat(QStringLiteral("application/x-hertzlocker-new-chunk"))) {
        emit trackSelected(trackIndex);
        emit newChunkDropped(trackIndex);
        event->acceptProposedAction();
    }
}

void TimelineWidget::contextMenuEvent(QContextMenuEvent *event)
{
    const QPoint point = event->pos();
    const int chunkRectIndex = chunkAt(point);
    if (chunkRectIndex >= 0) {
        const ChunkRect chunk = m_chunkRects.at(chunkRectIndex);
        openChunkMenu(point, chunk.trackIndex, chunk.chunkIndex);
        return;
    }
    const int trackIndex = trackAt(point.y());
    if (trackIndex >= 0) {
        openTrackMenu(point, trackIndex);
    }
}

void TimelineWidget::openChunkMenu(const QPoint &position, int trackIndex, int chunkIndex)
{
    if (trackIndex < 0 || trackIndex >= m_project.tracks.size()
        || chunkIndex < 0 || chunkIndex >= m_project.tracks.at(trackIndex).chunks.size()) {
        return;
    }
    QMenu menu(this);
    QAction *edit = menu.addAction(QStringLiteral("Edit chunk…"));
    QAction *repeat = menu.addAction(m_project.tracks.at(trackIndex).chunks.at(chunkIndex).repeatUntilEnd
                                         ? QStringLiteral("Stop repeating to piece end")
                                         : QStringLiteral("Repeat until piece end"));
    QAction *remove = menu.addAction(QStringLiteral("Delete chunk"));
    QAction *chosen = menu.exec(mapToGlobal(position));
    if (chosen == edit) {
        emit chunkEditRequested(trackIndex, chunkIndex);
    } else if (chosen == repeat) {
        emit chunkRepeatToggled(trackIndex, chunkIndex);
    } else if (chosen == remove) {
        emit chunkDeleteRequested(trackIndex, chunkIndex);
    }
}

void TimelineWidget::openTrackMenu(const QPoint &position, int trackIndex)
{
    QMenu menu(this);
    QAction *add = menu.addAction(QStringLiteral("Add track"));
    QAction *remove = menu.addAction(QStringLiteral("Delete track…"));
    QAction *chosen = menu.exec(mapToGlobal(position));
    if (chosen == add) {
        emit trackAddedRequested();
    } else if (chosen == remove) {
        emit trackDeleteRequested(trackIndex);
    }
}