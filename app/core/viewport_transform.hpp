#pragma once

#include "core_bridge.hpp"

#include <cstdint>
#include <vector>

namespace plotview {

struct Vec2 {
    double x{0.0};
    double y{0.0};
};

// A rectangle in screen pixels.
struct RectF {
    double left{0.0};
    double top{0.0};
    double width{0.0};
    double height{0.0};
};

[[nodiscard]] inline double right_of(const RectF& rect) noexcept { return rect.left + rect.width; }
[[nodiscard]] inline double bottom_of(const RectF& rect) noexcept { return rect.top + rect.height; }

// A grid line or ruler mark: its value in millimetres and its position on the screen axis.
struct Tick {
    double value_mm;
    double screen_pos;
    bool is_zero;
};

// Maps millimetres (HPGL, Y up) to screen pixels (Y down). Pure value type: no Qt, no I/O.
class ViewportTransform {
public:
    static constexpr double kMinScale = 0.05;
    static constexpr double kMaxScale = 500.0;
    static constexpr std::int64_t kMaxTicks = 2000;

    [[nodiscard]] Vec2 world_to_screen(Vec2 mm) const noexcept;
    [[nodiscard]] Vec2 screen_to_world(Vec2 px) const noexcept;

    // Zooms about a screen point so the millimetre under it stays put. A zero delta changes
    // nothing.
    void zoom_at(Vec2 cursor_px, double wheel_delta_y) noexcept;
    void pan_by(Vec2 delta_px) noexcept;
    // Centres the bounding box in the plot area; an invalid box restores the default view.
    void fit_to_bounds(const BoundingBoxMm& bounds, const RectF& plot_rect,
                       double padding_px = 40.0) noexcept;

    [[nodiscard]] double scale() const noexcept { return scale_; }
    [[nodiscard]] Vec2 origin() const noexcept { return origin_; }

    // A 1-2-5 step in millimetres that is about target_px wide on the screen.
    [[nodiscard]] double nice_grid_step_mm(double target_px = 64.0) const noexcept;
    // Grid and ruler marks across the plot area, at most kMaxTicks, never negative zero.
    [[nodiscard]] std::vector<Tick> x_ticks(const RectF& plot_rect) const;
    [[nodiscard]] std::vector<Tick> y_ticks(const RectF& plot_rect) const;

private:
    [[nodiscard]] std::vector<Tick> ticks(double world_min, double world_max,
                                          bool horizontal) const;

    double scale_{4.0};
    Vec2 origin_{60.0, 400.0};
};

} // namespace plotview
