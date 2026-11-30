#pragma once

#include "core_bridge.hpp"
#include "viewport_transform.hpp"

#include <QPixmap>
#include <QPointF>
#include <QPolygonF>
#include <QRectF>
#include <QTimer>
#include <QWidget>

#include <cstddef>
#include <vector>

class QMouseEvent;
class QPaintEvent;
class QResizeEvent;
class QWheelEvent;

namespace plotview::ui {

// Draws a job with QPainter: solid cut paths, dashed travel moves, a millimetre grid, rulers and
// the bounding box with its size. The geometry is kept as chunked polylines in millimetres and
// drawn into a pixmap sized for the device pixel ratio; the grid and rulers are drawn live on top,
// so panning and zooming only move or scale the cached pixmap until the view settles.
class PlotCanvas : public QWidget {
    Q_OBJECT

public:
    struct RenderStats {
        std::size_t cut_segments{0};
        std::size_t travel_segments{0};
        double last_raster_ms{0.0};
        std::size_t raster_count{0};
    };

    explicit PlotCanvas(QWidget* parent = nullptr);

    // Copies the geometry into Qt structures; the job does not have to outlive the call.
    void setJob(const PlotJob& job);
    void clearJob();
    void setShowTravelMoves(bool show);
    void fitToView();

    [[nodiscard]] const RenderStats& renderStats() const { return stats_; }
    [[nodiscard]] const ViewportTransform& viewport() const { return viewport_; }
    [[nodiscard]] bool hasJob() const { return has_job_; }

signals:
    void renderStatsUpdated(const PlotCanvas::RenderStats& stats);

protected:
    void paintEvent(QPaintEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;

private:
    struct Chunk {
        QPolygonF line;
        QRectF bounds;
    };

    [[nodiscard]] RectF plotRect() const;
    [[nodiscard]] ViewportTransform liveView() const;
    void rebuildCache();
    void drawGeometry(QPainter& painter, const ViewportTransform& view,
                      const QRectF& visible) const;
    static void drawGrid(QPainter& painter, const ViewportTransform& view, const RectF& plot);
    void drawBoundingBox(QPainter& painter, const ViewportTransform& view, const RectF& plot) const;
    void drawRulers(QPainter& painter, const ViewportTransform& view, const RectF& plot) const;
    void markDirty();

    std::vector<Chunk> cut_chunks_;
    std::vector<QLineF> travel_lines_;
    BoundingBoxMm bounds_;
    RenderStats stats_;
    bool has_job_{false};
    bool show_travel_{true};

    ViewportTransform viewport_;
    ViewportTransform cache_view_;
    QPixmap cache_;
    bool cache_dirty_{true};
    bool zoom_pending_{false};
    qreal cache_dpr_{1.0};
    QTimer settle_timer_;

    bool panning_{false};
    QPoint last_mouse_;
    QPointF drag_offset_;
};

} // namespace plotview::ui
