#include "plot_canvas.hpp"

#include <QColor>
#include <QElapsedTimer>
#include <QFont>
#include <QLineF>
#include <QMouseEvent>
#include <QPaintEvent>
#include <QPainter>
#include <QPen>
#include <QResizeEvent>
#include <QString>
#include <QTransform>
#include <QWheelEvent>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <iterator>
#include <ranges>

namespace plotview::ui {

namespace {

constexpr double kRulerSize = 28.0;
constexpr std::size_t kChunkPoints = 256;
// Jobs above this many segments get a quick scaled preview while zooming and a crisp redraw after
// the wheel stops; smaller jobs are redrawn on every step.
constexpr std::size_t kPreviewThreshold = 2000;
constexpr int kSettleMs = 60;

const QColor kBackground(250, 250, 252);
const QColor kGridColor(230, 234, 240);
const QColor kAxisColor(185, 195, 210);
const QColor kCutColor(20, 35, 65);
const QColor kTravelColor(140, 150, 165);
const QColor kBoxColor(215, 75, 45);
const QColor kRulerFill(238, 240, 244);
const QColor kRulerText(70, 75, 85);

QRectF toQRect(const RectF& rect) { return {rect.left, rect.top, rect.width, rect.height}; }

QString formatValue(double value) { return QString::number(value, 'g', 6); }

} // namespace

PlotCanvas::PlotCanvas(QWidget* parent) : QWidget(parent) {
    setMinimumSize(400, 300);
    setFocusPolicy(Qt::StrongFocus);
    settle_timer_.setSingleShot(true);
    settle_timer_.setInterval(kSettleMs);
    connect(&settle_timer_, &QTimer::timeout, this, [this] {
        zoom_pending_ = false;
        cache_dirty_ = true;
        update();
    });
}

RectF PlotCanvas::plotRect() const {
    return {kRulerSize, kRulerSize, std::max(1.0, width() - kRulerSize),
            std::max(1.0, height() - kRulerSize)};
}

ViewportTransform PlotCanvas::liveView() const {
    ViewportTransform view = viewport_;
    view.pan_by({drag_offset_.x(), drag_offset_.y()});
    return view;
}

void PlotCanvas::markDirty() {
    cache_dirty_ = true;
    update();
}

void PlotCanvas::setJob(const PlotJob& job) {
    cut_chunks_.clear();
    travel_lines_.clear();
    const auto paths = job.cut_paths();
    std::ranges::for_each(paths, [this](const PolylineSpan& path) {
        // Consecutive chunks share one point so the polyline stays connected.
        const std::size_t segments = path.points.empty() ? 0 : path.points.size() - 1;
        constexpr std::size_t kStep = kChunkPoints - 1;
        const std::size_t chunk_count = (segments + kStep - 1) / kStep;
        const auto starts = std::views::iota(std::size_t{0}, chunk_count) |
                            std::views::transform([](std::size_t index) { return index * kStep; });
        std::ranges::for_each(starts, [&](std::size_t start) {
            const auto count = std::min(kChunkPoints, path.points.size() - start);
            Chunk chunk;
            chunk.line.reserve(static_cast<qsizetype>(count));
            std::ranges::for_each(path.points.subspan(start, count), [&chunk](const PointMm& p) {
                chunk.line.append(QPointF(p.x_mm, p.y_mm));
            });
            chunk.bounds = chunk.line.boundingRect();
            cut_chunks_.push_back(std::move(chunk));
        });
    });
    const auto moves = job.travel_moves();
    travel_lines_.reserve(moves.size());
    std::ranges::transform(moves, std::back_inserter(travel_lines_), [](const SegmentMm& move) {
        return QLineF(move.start.x_mm, move.start.y_mm, move.end.x_mm, move.end.y_mm);
    });
    bounds_ = job.bounding_box();
    stats_.cut_segments = job.cut_segment_count();
    stats_.travel_segments = job.travel_segment_count();
    has_job_ = true;
    fitToView();
}

void PlotCanvas::clearJob() {
    cut_chunks_.clear();
    travel_lines_.clear();
    bounds_ = BoundingBoxMm{};
    stats_ = RenderStats{};
    has_job_ = false;
    fitToView();
}

void PlotCanvas::setShowTravelMoves(bool show) {
    if (show_travel_ != show) {
        show_travel_ = show;
        markDirty();
    }
}

void PlotCanvas::fitToView() {
    panning_ = false;
    drag_offset_ = QPointF();
    zoom_pending_ = false;
    settle_timer_.stop();
    viewport_.fit_to_bounds(bounds_, plotRect());
    markDirty();
}

void PlotCanvas::drawGeometry(QPainter& painter, const ViewportTransform& view,
                              const QRectF& visible) const {
    painter.save();
    QTransform transform;
    transform.translate(view.origin().x, view.origin().y);
    transform.scale(view.scale(), -view.scale());
    painter.setTransform(transform, true);
    painter.setBrush(Qt::NoBrush);
    if (show_travel_ && !travel_lines_.empty()) {
        QPen pen(kTravelColor, 1.0, Qt::DashLine);
        pen.setCosmetic(true);
        painter.setPen(pen);
        std::ranges::for_each(travel_lines_, [&](const QLineF& line) {
            if (QRectF(line.p1(), line.p2()).normalized().intersects(visible)) {
                painter.drawLine(line);
            }
        });
    }
    QPen cut_pen(kCutColor, 1.4, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
    cut_pen.setCosmetic(true);
    painter.setPen(cut_pen);
    std::ranges::for_each(cut_chunks_, [&](const Chunk& chunk) {
        if (chunk.bounds.intersects(visible)) {
            painter.drawPolyline(chunk.line);
        }
    });
    painter.restore();
}

void PlotCanvas::rebuildCache() {
    QElapsedTimer timer;
    timer.start();
    const qreal dpr = devicePixelRatioF();
    const QSize physical(static_cast<int>(std::lround(width() * dpr)),
                         static_cast<int>(std::lround(height() * dpr)));
    if (physical.isEmpty()) {
        return;
    }
    cache_ = QPixmap(physical);
    cache_.setDevicePixelRatio(dpr);
    cache_.fill(Qt::transparent);
    cache_view_ = viewport_;
    cache_dpr_ = dpr;
    if (has_job_) {
        QPainter painter(&cache_);
        painter.setRenderHint(QPainter::Antialiasing, true);
        const RectF plot = plotRect();
        painter.setClipRect(toQRect(plot));
        const Vec2 top_left = viewport_.screen_to_world({plot.left, plot.top});
        const Vec2 bottom_right = viewport_.screen_to_world({right_of(plot), bottom_of(plot)});
        const QRectF visible(QPointF(top_left.x, bottom_right.y),
                             QPointF(bottom_right.x, top_left.y));
        drawGeometry(painter, viewport_, visible.normalized());
    }
    cache_dirty_ = false;
    stats_.last_raster_ms = static_cast<double>(timer.nsecsElapsed()) / 1e6;
    ++stats_.raster_count;
    emit renderStatsUpdated(stats_);
}

void PlotCanvas::drawGrid(QPainter& painter, const ViewportTransform& view, const RectF& plot) {
    painter.save();
    painter.setClipRect(toQRect(plot));
    const QPen grid_pen(kGridColor, 1.0);
    const QPen axis_pen(kAxisColor, 1.2);
    std::ranges::for_each(view.x_ticks(plot), [&](const Tick& tick) {
        painter.setPen(tick.is_zero ? axis_pen : grid_pen);
        painter.drawLine(QPointF(tick.screen_pos, plot.top),
                         QPointF(tick.screen_pos, bottom_of(plot)));
    });
    std::ranges::for_each(view.y_ticks(plot), [&](const Tick& tick) {
        painter.setPen(tick.is_zero ? axis_pen : grid_pen);
        painter.drawLine(QPointF(plot.left, tick.screen_pos),
                         QPointF(right_of(plot), tick.screen_pos));
    });
    painter.restore();
}

void PlotCanvas::drawBoundingBox(QPainter& painter, const ViewportTransform& view,
                                 const RectF& plot) const {
    if (!bounds_.valid) {
        return;
    }
    const Vec2 top_left = view.world_to_screen({bounds_.min_x_mm, bounds_.max_y_mm});
    const Vec2 bottom_right = view.world_to_screen({bounds_.max_x_mm, bounds_.min_y_mm});
    const QRectF box(QPointF(top_left.x, top_left.y), QPointF(bottom_right.x, bottom_right.y));
    painter.save();
    painter.setClipRect(toQRect(plot));
    painter.setPen(QPen(kBoxColor, 1.2, Qt::DashDotLine));
    painter.setBrush(Qt::NoBrush);
    painter.drawRect(box);
    const QString label = QStringLiteral("%1 x %2 mm")
                              .arg(bounds_.max_x_mm - bounds_.min_x_mm, 0, 'f', 1)
                              .arg(bounds_.max_y_mm - bounds_.min_y_mm, 0, 'f', 1);
    // Keep the label below the top ruler even when the box is scrolled up.
    const double label_y = std::max(box.top() - 6.0, plot.top + 14.0);
    painter.setPen(kBoxColor.darker(130));
    painter.drawText(QPointF(std::max(box.left() + 4.0, plot.left + 4.0), label_y), label);
    painter.restore();
}

void PlotCanvas::drawRulers(QPainter& painter, const ViewportTransform& view,
                            const RectF& plot) const {
    painter.save();
    painter.fillRect(QRectF(0, 0, width(), kRulerSize), kRulerFill);
    painter.fillRect(QRectF(0, 0, kRulerSize, height()), kRulerFill);
    painter.setPen(kAxisColor);
    painter.drawLine(QPointF(0, kRulerSize), QPointF(width(), kRulerSize));
    painter.drawLine(QPointF(kRulerSize, 0), QPointF(kRulerSize, height()));
    QFont font = painter.font();
    font.setPointSize(8);
    painter.setFont(font);
    painter.setPen(kRulerText);
    std::ranges::for_each(view.x_ticks(plot), [&](const Tick& tick) {
        painter.drawLine(QPointF(tick.screen_pos, kRulerSize - 6),
                         QPointF(tick.screen_pos, kRulerSize));
        painter.drawText(QPointF(tick.screen_pos + 3, kRulerSize - 8), formatValue(tick.value_mm));
    });
    std::ranges::for_each(view.y_ticks(plot), [&](const Tick& tick) {
        painter.drawLine(QPointF(kRulerSize - 6, tick.screen_pos),
                         QPointF(kRulerSize, tick.screen_pos));
        painter.save();
        painter.translate(kRulerSize - 10, tick.screen_pos - 3);
        painter.rotate(-90);
        painter.drawText(QPointF(0, 0), formatValue(tick.value_mm));
        painter.restore();
    });
    painter.fillRect(QRectF(0, 0, kRulerSize, kRulerSize), kRulerFill.darker(105));
    painter.drawText(QRectF(0, 0, kRulerSize, kRulerSize), Qt::AlignCenter, QStringLiteral("mm"));
    painter.restore();
}

void PlotCanvas::paintEvent(QPaintEvent* /*event*/) {
    if (!zoom_pending_ && (cache_dirty_ || !qFuzzyCompare(cache_dpr_, devicePixelRatioF()))) {
        rebuildCache();
    }
    QPainter painter(this);
    painter.fillRect(rect(), kBackground);
    const ViewportTransform live = liveView();
    const RectF plot = plotRect();
    drawGrid(painter, live, plot);
    if (!cache_.isNull()) {
        // Move and scale the cached geometry from the view it was drawn for to the live view.
        const double ratio = live.scale() / cache_view_.scale();
        painter.save();
        painter.setClipRect(toQRect(plot));
        painter.translate(live.origin().x, live.origin().y);
        painter.scale(ratio, ratio);
        painter.translate(-cache_view_.origin().x, -cache_view_.origin().y);
        painter.drawPixmap(QPointF(0, 0), cache_);
        painter.restore();
    }
    drawBoundingBox(painter, live, plot);
    drawRulers(painter, live, plot);
}

void PlotCanvas::resizeEvent(QResizeEvent* event) {
    QWidget::resizeEvent(event);
    cache_dirty_ = true;
}

void PlotCanvas::wheelEvent(QWheelEvent* event) {
    const double delta = event->angleDelta().y();
    if (delta == 0.0) {
        event->ignore();
        return;
    }
    const QPointF position = event->position();
    viewport_.zoom_at({position.x(), position.y()}, delta);
    if (stats_.cut_segments + stats_.travel_segments > kPreviewThreshold) {
        zoom_pending_ = true;
        settle_timer_.start();
        update();
    } else {
        markDirty();
    }
    event->accept();
}

void PlotCanvas::mousePressEvent(QMouseEvent* event) {
    if (event->button() == Qt::LeftButton || event->button() == Qt::MiddleButton) {
        panning_ = true;
        last_mouse_ = event->pos();
        drag_offset_ = QPointF();
        setCursor(Qt::ClosedHandCursor);
    }
}

void PlotCanvas::mouseMoveEvent(QMouseEvent* event) {
    if (panning_) {
        drag_offset_ += QPointF(event->pos() - last_mouse_);
        last_mouse_ = event->pos();
        update();
    }
}

void PlotCanvas::mouseReleaseEvent(QMouseEvent* event) {
    const bool pan_button =
        event->button() == Qt::LeftButton || event->button() == Qt::MiddleButton;
    if (panning_ && pan_button) {
        viewport_.pan_by({drag_offset_.x(), drag_offset_.y()});
        drag_offset_ = QPointF();
        panning_ = false;
        unsetCursor();
        markDirty();
    }
}

} // namespace plotview::ui
