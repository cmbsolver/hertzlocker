#pragma once

#include "project.h"

#include <QWidget>

class TimelineWidget : public QWidget {
    Q_OBJECT

public:
    explicit TimelineWidget(QWidget *parent = nullptr);

    void setProject(const Project &project);
    void setPosition(double seconds);
    void setSelection(double startSeconds, double endSeconds);
    bool hasSelection() const;
    double selectionStartSeconds() const;
    double selectionEndSeconds() const;

signals:
    void positionChanged(double seconds);
    void sectionSelected(double startSeconds, double endSeconds);
    void trackSelected(int trackIndex);
    void newChunkDropped(int trackIndex);
    void chunkEditRequested(int trackIndex, int chunkIndex);
    void chunkDeleteRequested(int trackIndex, int chunkIndex);
    void chunkRepeatToggled(int trackIndex, int chunkIndex);
    void chunkMoved(int fromTrack, int fromChunk, int toTrack, int toChunk);
    void trackAddedRequested();
    void trackDeleteRequested(int trackIndex);
    void trackMuteToggled(int trackIndex);
    void trackSoloToggled(int trackIndex);
    void trackVolumeChanged(int trackIndex, double volumePercent);
    void trackPanChanged(int trackIndex, double pan);

protected:
    void paintEvent(QPaintEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void contextMenuEvent(QContextMenuEvent *event) override;
    void dragEnterEvent(QDragEnterEvent *event) override;
    void dragMoveEvent(QDragMoveEvent *event) override;
    void dropEvent(QDropEvent *event) override;

private:
    struct ChunkRect {
        int trackIndex = -1;
        int chunkIndex = -1;
        QRect rect;
    };

    int trackAt(int y) const;
    int chunkAt(const QPoint &point) const;
    int chunkIndexAt(int trackIndex, int x) const;
    double secondsAt(int x) const;
    void updateSize();
    void openChunkMenu(const QPoint &position, int trackIndex, int chunkIndex);
    void openTrackMenu(const QPoint &position, int trackIndex);

    Project m_project;
    QVector<ChunkRect> m_chunkRects;
    double m_positionSeconds = 0.0;
    double m_selectionStartSeconds = -1.0;
    double m_selectionEndSeconds = -1.0;
    QPoint m_pressPosition;
    double m_selectionAnchorSeconds = -1.0;
    int m_dragTrack = -1;
    int m_dragChunk = -1;
    bool m_draggingChunk = false;
    static constexpr int HeaderHeight = 28;
    static constexpr int RowHeight = 64;
    static constexpr int LabelWidth = 240;
    static constexpr double PixelsPerSecond = 120.0;
};