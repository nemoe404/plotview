#pragma once

#include "core_error.hpp"

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <functional>
#include <memory>
#include <span>
#include <string>
#include <vector>

// RAII and std::expected wrappers over the C ABI of the Rust core. Nothing here exposes a C type,
// so code that includes this header never sees the C header.
namespace plotview {

struct PointMm {
    double x_mm;
    double y_mm;
};

struct SegmentMm {
    PointMm start;
    PointMm end;
};

struct BoundingBoxMm {
    double min_x_mm{0.0};
    double min_y_mm{0.0};
    double max_x_mm{0.0};
    double max_y_mm{0.0};
    bool valid{false};
};

// One pen-down polyline. The points are borrowed from the job that returned this view.
struct PolylineSpan {
    std::span<const PointMm> points;
    std::int32_t pen;
};

struct SendProgress {
    std::size_t bytes_sent;
    std::size_t bytes_total;
    std::size_t chunks_sent;
    std::size_t chunks_total;
};

enum class SendOutcome : std::uint8_t { Completed, Cancelled, Failed };

// A parsed job. Move-only; the views it hands out are valid until it is destroyed or moved from.
class PlotJob {
public:
    PlotJob(PlotJob&& other) noexcept;
    PlotJob& operator=(PlotJob&& other) noexcept;
    PlotJob(const PlotJob&) = delete;
    PlotJob& operator=(const PlotJob&) = delete;
    ~PlotJob();

    // Parses HPGL bytes; a failure carries the byte offset and reason.
    [[nodiscard]] static std::expected<PlotJob, CoreErrorInfo>
    parse(std::span<const std::uint8_t> bytes);

    [[nodiscard]] std::vector<PolylineSpan> cut_paths() const;
    [[nodiscard]] std::span<const SegmentMm> travel_moves() const noexcept;
    [[nodiscard]] BoundingBoxMm bounding_box() const noexcept;
    [[nodiscard]] std::size_t cut_segment_count() const noexcept;
    [[nodiscard]] std::size_t travel_segment_count() const noexcept;

private:
    struct Impl;
    friend class SendSession;
    explicit PlotJob(std::unique_ptr<Impl> impl) noexcept;
    std::unique_ptr<Impl> impl_;
};

// Callbacks run on the worker thread and must not throw.
struct SendCallbacks {
    // Throttled to one call per ~40 ms; the final chunk is always reported.
    std::function<void(const SendProgress&)> on_progress;
    // Called once; the message is empty unless the send failed.
    std::function<void(SendOutcome, std::string)> on_finished;
};

// A send running on its own thread. Move-only. Destroying it cancels the send and joins the
// thread, so the job passed to `start` must outlive the session.
class SendSession {
public:
    SendSession(SendSession&& other) noexcept;
    SendSession& operator=(SendSession&& other) noexcept;
    SendSession(const SendSession&) = delete;
    SendSession& operator=(const SendSession&) = delete;
    ~SendSession();

    [[nodiscard]] static std::expected<SendSession, CoreErrorInfo>
    start(const PlotJob& job, std::string output_path, std::chrono::milliseconds chunk_delay,
          SendCallbacks callbacks);

    // Asks the send to stop after the current chunk; the stream then ends with "PU;".
    void request_cancel() noexcept;

private:
    struct Impl;
    explicit SendSession(std::unique_ptr<Impl> impl) noexcept;
    std::unique_ptr<Impl> impl_;
};

} // namespace plotview
