#include "viewport_transform.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <ranges>
#include <vector>

namespace plotview {

namespace {

constexpr double kZoomStep = 1.15;
constexpr double kWheelNotch = 120.0;
constexpr double kDefaultScale = 4.0;
constexpr double kDefaultMargin = 24.0;
constexpr double kZeroSnap = 1e-9;

} // namespace

Vec2 ViewportTransform::world_to_screen(Vec2 mm) const noexcept {
    return {origin_.x + (mm.x * scale_), origin_.y - (mm.y * scale_)};
}

Vec2 ViewportTransform::screen_to_world(Vec2 px) const noexcept {
    return {(px.x - origin_.x) / scale_, (origin_.y - px.y) / scale_};
}

void ViewportTransform::zoom_at(Vec2 cursor_px, double wheel_delta_y) noexcept {
    if (wheel_delta_y == 0.0 || !std::isfinite(wheel_delta_y)) {
        return;
    }
    const Vec2 anchor = screen_to_world(cursor_px);
    scale_ =
        std::clamp(scale_ * std::pow(kZoomStep, wheel_delta_y / kWheelNotch), kMinScale, kMaxScale);
    origin_ = {cursor_px.x - (anchor.x * scale_), cursor_px.y + (anchor.y * scale_)};
}

void ViewportTransform::pan_by(Vec2 delta_px) noexcept {
    origin_.x += delta_px.x;
    origin_.y += delta_px.y;
}

void ViewportTransform::fit_to_bounds(const BoundingBoxMm& bounds, const RectF& plot_rect,
                                      double padding_px) noexcept {
    if (!bounds.valid) {
        scale_ = kDefaultScale;
        origin_ = {plot_rect.left + kDefaultMargin, bottom_of(plot_rect) - kDefaultMargin};
        return;
    }
    const double width_mm = std::max(1.0, bounds.max_x_mm - bounds.min_x_mm);
    const double height_mm = std::max(1.0, bounds.max_y_mm - bounds.min_y_mm);
    const double scale_x = std::max(1.0, plot_rect.width - (2.0 * padding_px)) / width_mm;
    const double scale_y = std::max(1.0, plot_rect.height - (2.0 * padding_px)) / height_mm;
    scale_ = std::clamp(std::min(scale_x, scale_y), kMinScale, kMaxScale);
    const double centre_x = 0.5 * (bounds.min_x_mm + bounds.max_x_mm);
    const double centre_y = 0.5 * (bounds.min_y_mm + bounds.max_y_mm);
    origin_ = {plot_rect.left + (plot_rect.width / 2.0) - (centre_x * scale_),
               plot_rect.top + (plot_rect.height / 2.0) + (centre_y * scale_)};
}

double ViewportTransform::nice_grid_step_mm(double target_px) const noexcept {
    const double raw = target_px / scale_;
    const double decade = std::pow(10.0, std::floor(std::log10(raw)));
    const double mantissa = raw / decade;
    if (mantissa < 1.5) {
        return decade;
    }
    if (mantissa < 3.5) {
        return 2.0 * decade;
    }
    if (mantissa < 7.5) {
        return 5.0 * decade;
    }
    return 10.0 * decade;
}

std::vector<Tick> ViewportTransform::ticks(double world_min, double world_max,
                                           bool horizontal) const {
    if (!std::isfinite(world_min) || !std::isfinite(world_max) || world_max < world_min) {
        return {};
    }
    const double step = nice_grid_step_mm();
    const double first_index = std::ceil(world_min / step);
    const double last_index = std::floor(world_max / step);
    constexpr double kIndexLimit = 1e15;
    if (std::abs(first_index) >= kIndexLimit || std::abs(last_index) >= kIndexLimit) {
        return {};
    }
    const auto first = static_cast<std::int64_t>(first_index);
    const auto last = static_cast<std::int64_t>(last_index);
    if (last < first) {
        return {};
    }
    const std::int64_t count = std::min(last - first + 1, kMaxTicks);
    auto to_tick = [&](std::int64_t index) {
        double value = static_cast<double>(index) * step;
        if (std::abs(value) < step * kZeroSnap) {
            value = 0.0;
        }
        const Vec2 screen =
            horizontal ? world_to_screen({value, 0.0}) : world_to_screen({0.0, value});
        return Tick{.value_mm = value,
                    .screen_pos = horizontal ? screen.x : screen.y,
                    .is_zero = index == 0};
    };
    auto view = std::views::iota(first, first + count) | std::views::transform(to_tick);
    std::vector<Tick> result;
    result.reserve(static_cast<std::size_t>(count));
    std::ranges::copy(view, std::back_inserter(result));
    return result;
}

std::vector<Tick> ViewportTransform::x_ticks(const RectF& plot_rect) const {
    return ticks(screen_to_world({plot_rect.left, 0.0}).x,
                 screen_to_world({right_of(plot_rect), 0.0}).x, true);
}

std::vector<Tick> ViewportTransform::y_ticks(const RectF& plot_rect) const {
    return ticks(screen_to_world({0.0, bottom_of(plot_rect)}).y,
                 screen_to_world({0.0, plot_rect.top}).y, false);
}

} // namespace plotview
