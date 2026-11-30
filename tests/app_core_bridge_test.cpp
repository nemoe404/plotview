#include "core_bridge.hpp"

#include <QObject>
#include <QString>
#include <QTemporaryDir>
#include <QtTest>

#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <fstream>
#include <future>
#include <iterator>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace {

std::vector<std::uint8_t> readBytes(const std::string& path) {
    std::ifstream stream(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>()};
}

std::vector<std::uint8_t> readSample(const char* name) {
    return readBytes(std::string(PLOTVIEW_SAMPLES_DIR) + "/" + name);
}

// Sets a promise once, however many times it is called, from any thread.
class Latch {
public:
    void release() {
        if (!done_.test_and_set()) {
            promise_.set_value();
        }
    }
    [[nodiscard]] bool waitFor(std::chrono::seconds limit) {
        return promise_.get_future().wait_for(limit) == std::future_status::ready;
    }

private:
    std::atomic_flag done_;
    std::promise<void> promise_;
};

} // namespace

class AppCoreBridgeTest : public QObject {
    Q_OBJECT

private slots:
    void parsesTheSquare() {
        const auto bytes = readSample("square.plt");
        auto job = plotview::PlotJob::parse(bytes);
        QVERIFY(job.has_value());
        QCOMPARE(job->cut_paths().size(), std::size_t{1});
        QCOMPARE(job->cut_paths().front().points.size(), std::size_t{5});
        QCOMPARE(job->cut_paths().front().pen, std::int32_t{1});
        QCOMPARE(job->cut_segment_count(), std::size_t{4});
        QCOMPARE(job->travel_segment_count(), std::size_t{0});
        const auto box = job->bounding_box();
        QVERIFY(box.valid);
        QCOMPARE(box.max_x_mm - box.min_x_mm, 100.0);
        QCOMPARE(box.max_y_mm - box.min_y_mm, 100.0);
    }

    void parsesTwoShapesWithTravel() {
        auto job = plotview::PlotJob::parse(readSample("two-shapes.plt"));
        QVERIFY(job.has_value());
        QCOMPARE(job->cut_paths().size(), std::size_t{2});
        QCOMPARE(job->travel_moves().size(), std::size_t{3});
        QCOMPARE(job->cut_segment_count(), std::size_t{7});
    }

    void rejectsTheBrokenSampleWithAnOffset() {
        auto job = plotview::PlotJob::parse(readSample("broken.plt"));
        QVERIFY(!job.has_value());
        QCOMPARE(job.error().code, plotview::CoreErrorCode::OddCoordinateCount);
        QCOMPARE(job.error().byte_offset, std::size_t{9});
        QVERIFY(!job.error().message.empty());
    }

    void parsesTheBigSample() {
        auto job = plotview::PlotJob::parse(readSample("big.plt"));
        QVERIFY(job.has_value());
        QVERIFY(job->cut_segment_count() >= 50000);
    }

    void emptyInputIsAJobWithoutABox() {
        auto job = plotview::PlotJob::parse({});
        QVERIFY(job.has_value());
        QVERIFY(!job->bounding_box().valid);
        QVERIFY(job->cut_paths().empty());
        QVERIFY(job->travel_moves().empty());
    }

    void aFullSendWritesAStreamThatParsesBack() {
        const QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const std::string out = dir.filePath(QStringLiteral("out.plt")).toStdString();
        auto job = plotview::PlotJob::parse(readSample("two-shapes.plt"));
        QVERIFY(job.has_value());
        std::promise<plotview::SendOutcome> finished;
        plotview::SendCallbacks callbacks;
        callbacks.on_finished = [&finished](plotview::SendOutcome outcome, const std::string&) {
            finished.set_value(outcome);
        };
        auto session = plotview::SendSession::start(*job, out, std::chrono::milliseconds{0},
                                                    std::move(callbacks));
        QVERIFY(session.has_value());
        auto result = finished.get_future();
        QVERIFY(result.wait_for(std::chrono::seconds{10}) == std::future_status::ready);
        QCOMPARE(static_cast<int>(result.get()),
                 static_cast<int>(plotview::SendOutcome::Completed));
        auto reparsed = plotview::PlotJob::parse(readBytes(out));
        QVERIFY(reparsed.has_value());
        QCOMPARE(reparsed->cut_segment_count(), job->cut_segment_count());
    }

    void cancelMidSendLeavesALiftedKnife() {
        const QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const std::string out = dir.filePath(QStringLiteral("out.plt")).toStdString();
        auto job = plotview::PlotJob::parse(readSample("big.plt"));
        QVERIFY(job.has_value());
        Latch started;
        std::promise<plotview::SendOutcome> finished;
        plotview::SendCallbacks callbacks;
        callbacks.on_progress = [&started](const plotview::SendProgress&) { started.release(); };
        callbacks.on_finished = [&finished](plotview::SendOutcome outcome, const std::string&) {
            finished.set_value(outcome);
        };
        auto session = plotview::SendSession::start(*job, out, std::chrono::milliseconds{2},
                                                    std::move(callbacks));
        QVERIFY(session.has_value());
        QVERIFY(started.waitFor(std::chrono::seconds{10}));
        session->request_cancel();
        auto result = finished.get_future();
        QVERIFY(result.wait_for(std::chrono::seconds{10}) == std::future_status::ready);
        QCOMPARE(static_cast<int>(result.get()),
                 static_cast<int>(plotview::SendOutcome::Cancelled));
        const auto written = readBytes(out);
        QVERIFY(written.size() >= 3);
        QCOMPARE(std::string(written.end() - 3, written.end()), std::string("PU;"));
        QVERIFY(plotview::PlotJob::parse(written).has_value());
    }

    void destroyingASessionMidSendCancelsAndJoins() {
        const QTemporaryDir dir;
        QVERIFY(dir.isValid());
        auto job = plotview::PlotJob::parse(readSample("big.plt"));
        QVERIFY(job.has_value());
        Latch started;
        plotview::SendCallbacks callbacks;
        callbacks.on_progress = [&started](const plotview::SendProgress&) { started.release(); };
        {
            auto session = plotview::SendSession::start(
                *job, dir.filePath(QStringLiteral("out.plt")).toStdString(),
                std::chrono::milliseconds{5}, std::move(callbacks));
            QVERIFY(session.has_value());
            QVERIFY(started.waitFor(std::chrono::seconds{10}));
        }
        QVERIFY(true);
    }

    void aSendToAnUnwritablePathFails() {
        auto job = plotview::PlotJob::parse(readSample("square.plt"));
        QVERIFY(job.has_value());
        std::promise<std::pair<plotview::SendOutcome, std::string>> finished;
        plotview::SendCallbacks callbacks;
        callbacks.on_finished = [&finished](plotview::SendOutcome outcome, std::string message) {
            finished.set_value({outcome, std::move(message)});
        };
        auto session = plotview::SendSession::start(
            *job, "/nonexistent-dir/out.plt", std::chrono::milliseconds{0}, std::move(callbacks));
        QVERIFY(session.has_value());
        auto result = finished.get_future();
        QVERIFY(result.wait_for(std::chrono::seconds{10}) == std::future_status::ready);
        const auto [outcome, message] = result.get();
        QCOMPARE(static_cast<int>(outcome), static_cast<int>(plotview::SendOutcome::Failed));
        QVERIFY(!message.empty());
    }
};

QTEST_APPLESS_MAIN(AppCoreBridgeTest)

#include "app_core_bridge_test.moc"
