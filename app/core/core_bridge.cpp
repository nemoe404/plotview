#include "core_bridge.hpp"

#include "plotview_core.h"

#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <functional>
#include <memory>
#include <numeric>
#include <span>
#include <stop_token>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace plotview {

namespace {

// The views handed out by the C API are read through the C++ types of the same shape.
static_assert(sizeof(PointMm) == sizeof(::PlotPoint));
static_assert(alignof(PointMm) == alignof(::PlotPoint));
static_assert(sizeof(SegmentMm) == sizeof(::PlotSegment));

struct JobDeleter {
    void operator()(::PlotJob* job) const noexcept { plot_job_free(job); }
};

struct TokenDeleter {
    void operator()(::PlotCancelToken* token) const noexcept { plot_cancel_token_free(token); }
};

class ScopedError {
public:
    ScopedError() = default;
    ScopedError(const ScopedError&) = delete;
    ScopedError& operator=(const ScopedError&) = delete;
    ScopedError(ScopedError&&) = delete;
    ScopedError& operator=(ScopedError&&) = delete;
    ~ScopedError() { plot_error_free(&raw_); }

    // The slot a C call fills in on failure.
    [[nodiscard]] ::PlotError* get() noexcept { return &raw_; }

    [[nodiscard]] CoreErrorInfo info() const {
        return CoreErrorInfo{.code = map_code(raw_.code),
                             .byte_offset = raw_.byte_offset,
                             .message = raw_.message != nullptr ? raw_.message : ""};
    }

    static CoreErrorCode map_code(::PlotErrorCode code) {
        switch (code) {
        case PLOT_ERR_NONE:
            return CoreErrorCode::None;
        case PLOT_ERR_UNKNOWN_COMMAND:
            return CoreErrorCode::UnknownCommand;
        case PLOT_ERR_ODD_COORDINATE_COUNT:
            return CoreErrorCode::OddCoordinateCount;
        case PLOT_ERR_NUMBER_OUT_OF_RANGE:
            return CoreErrorCode::NumberOutOfRange;
        case PLOT_ERR_MISSING_SEMICOLON:
            return CoreErrorCode::MissingSemicolon;
        case PLOT_ERR_INVALID_SYNTAX:
            return CoreErrorCode::InvalidSyntax;
        case PLOT_ERR_IO:
            return CoreErrorCode::Io;
        case PLOT_ERR_INVALID_ARGUMENT:
            return CoreErrorCode::InvalidArgument;
        case PLOT_ERR_INTERNAL:
            return CoreErrorCode::Internal;
        }
        return CoreErrorCode::Internal;
    }

private:
    ::PlotError raw_{PLOT_ERR_NONE, 0, nullptr};
};

constexpr std::chrono::milliseconds kProgressInterval{40};

} // namespace

// ---- PlotJob ---------------------------------------------------------------------------------

struct PlotJob::Impl {
    std::unique_ptr<::PlotJob, JobDeleter> handle;
    std::size_t cut_segments{0};
};

PlotJob::PlotJob(std::unique_ptr<Impl> impl) noexcept : impl_(std::move(impl)) {}
PlotJob::PlotJob(PlotJob&& other) noexcept = default;
PlotJob& PlotJob::operator=(PlotJob&& other) noexcept = default;
PlotJob::~PlotJob() = default;

std::expected<PlotJob, CoreErrorInfo> PlotJob::parse(std::span<const std::uint8_t> bytes) {
    ScopedError error;
    std::unique_ptr<::PlotJob, JobDeleter> handle(
        plot_parse_hpgl(bytes.data(), bytes.size(), error.get()));
    if (!handle) {
        return std::unexpected(error.info());
    }
    auto impl = std::make_unique<Impl>();
    impl->handle = std::move(handle);
    std::size_t count = 0;
    const ::PlotPolylineView* views = plot_job_cut_paths(impl->handle.get(), &count);
    const std::span<const ::PlotPolylineView> paths(views, count);
    impl->cut_segments = std::accumulate(
        paths.begin(), paths.end(), std::size_t{0},
        [](std::size_t sum, const ::PlotPolylineView& path) { return sum + path.len - 1; });
    return PlotJob(std::move(impl));
}

std::vector<PolylineSpan> PlotJob::cut_paths() const {
    std::size_t count = 0;
    const ::PlotPolylineView* views = plot_job_cut_paths(impl_->handle.get(), &count);
    const std::span<const ::PlotPolylineView> paths(views, count);
    std::vector<PolylineSpan> result;
    result.reserve(count);
    for (const auto& path : paths) {
        // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast): same layout, checked above.
        const auto* points = reinterpret_cast<const PointMm*>(path.points);
        result.push_back(
            PolylineSpan{.points = std::span<const PointMm>(points, path.len), .pen = path.pen});
    }
    return result;
}

std::span<const SegmentMm> PlotJob::travel_moves() const noexcept {
    std::size_t count = 0;
    const ::PlotSegment* moves = plot_job_travel_moves(impl_->handle.get(), &count);
    // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast): same layout, checked above.
    return {reinterpret_cast<const SegmentMm*>(moves), count};
}

BoundingBoxMm PlotJob::bounding_box() const noexcept {
    const ::PlotBoundingBox box = plot_job_bounding_box(impl_->handle.get());
    return BoundingBoxMm{.min_x_mm = box.min_x_mm,
                         .min_y_mm = box.min_y_mm,
                         .max_x_mm = box.max_x_mm,
                         .max_y_mm = box.max_y_mm,
                         .valid = box.valid};
}

std::size_t PlotJob::cut_segment_count() const noexcept { return impl_->cut_segments; }

std::size_t PlotJob::travel_segment_count() const noexcept { return travel_moves().size(); }

// ---- SendSession -----------------------------------------------------------------------------

namespace {

// Everything a send thread shares with its session. Plain data; the functions below act on it.
struct SendState {
    std::unique_ptr<::PlotCancelToken, TokenDeleter> token;
    std::string path;
    std::chrono::milliseconds delay{0};
    SendCallbacks callbacks;
    std::chrono::steady_clock::time_point last_progress;
    // Declared last: destroyed first, so the thread is joined before anything it reads goes away.
    std::jthread worker;
};

// cppcheck-suppress passedByValueCallback ; the C ABI passes the progress struct by value
void reportProgress(::PlotSendProgress progress, void* user_data) noexcept {
    auto* state = static_cast<SendState*>(user_data);
    const auto now = std::chrono::steady_clock::now();
    const bool last_chunk = progress.chunks_sent == progress.chunks_total;
    if (!last_chunk && now - state->last_progress < kProgressInterval) {
        return;
    }
    state->last_progress = now;
    if (state->callbacks.on_progress) {
        state->callbacks.on_progress(SendProgress{.bytes_sent = progress.bytes_sent,
                                                  .bytes_total = progress.bytes_total,
                                                  .chunks_sent = progress.chunks_sent,
                                                  .chunks_total = progress.chunks_total});
    }
}

void runSend(SendState& state, const std::stop_token& stop, const ::PlotJob* job) {
    // A stop request, including one made before this thread started, trips the cancel token.
    const std::stop_callback on_stop(
        stop, [raw = state.token.get()]() noexcept { plot_cancel_token_cancel(raw); });
    ScopedError error;
    const ::PlotSendStatus status = plot_job_send_to_file(
        job, state.path.c_str(), static_cast<std::uint32_t>(state.delay.count()), state.token.get(),
        &reportProgress, &state, error.get());
    SendOutcome outcome = SendOutcome::Failed;
    std::string message;
    if (status == PLOT_SEND_OK) {
        outcome = SendOutcome::Completed;
    } else if (status == PLOT_SEND_CANCELLED) {
        outcome = SendOutcome::Cancelled;
    } else {
        message = error.info().message;
    }
    if (state.callbacks.on_finished) {
        state.callbacks.on_finished(outcome, std::move(message));
    }
}

} // namespace

struct SendSession::Impl : SendState {};

SendSession::SendSession(std::unique_ptr<Impl> impl) noexcept : impl_(std::move(impl)) {}
SendSession::SendSession(SendSession&& other) noexcept = default;
SendSession& SendSession::operator=(SendSession&& other) noexcept = default;
SendSession::~SendSession() {
    if (impl_) {
        impl_->worker.request_stop();
    }
}

std::expected<SendSession, CoreErrorInfo> SendSession::start(const PlotJob& job,
                                                             std::string output_path,
                                                             std::chrono::milliseconds chunk_delay,
                                                             SendCallbacks callbacks) {
    std::unique_ptr<::PlotCancelToken, TokenDeleter> token(plot_cancel_token_new());
    if (!token) {
        return std::unexpected(CoreErrorInfo{.code = CoreErrorCode::Internal,
                                             .byte_offset = 0,
                                             .message = "could not create a cancel token"});
    }
    auto impl = std::make_unique<Impl>();
    impl->token = std::move(token);
    impl->path = std::move(output_path);
    impl->delay = chunk_delay;
    impl->callbacks = std::move(callbacks);
    Impl* const raw = impl.get();
    const ::PlotJob* const handle = job.impl_->handle.get();
    impl->worker =
        std::jthread([raw, handle](const std::stop_token& stop) { runSend(*raw, stop, handle); });
    return SendSession(std::move(impl));
}

void SendSession::request_cancel() noexcept {
    if (impl_) {
        impl_->worker.request_stop();
    }
}

} // namespace plotview
