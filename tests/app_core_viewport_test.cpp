#include "viewport_transform.hpp"

#include <QObject>
#include <QtTest>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <vector>

using plotview::BoundingBoxMm;
using plotview::RectF;
using plotview::Vec2;
using plotview::ViewportTransform;

class AppCoreViewportTest : public QObject {
    Q_OBJECT

private slots:
    void screenYGrowsDownWhileWorldYGrowsUp() {
        const ViewportTransform view;
        const Vec2 low = view.world_to_screen({10.0, 0.0});
        const Vec2 high = view.world_to_screen({10.0, 10.0});
        QVERIFY(high.y < low.y);
        const Vec2 back = view.screen_to_world(high);
        QCOMPARE(back.x, 10.0);
        QCOMPARE(back.y, 10.0);
    }

    void zoomKeepsTheMillimetreUnderTheCursor() {
        ViewportTransform view;
        const Vec2 cursor{300.0, 200.0};
        const Vec2 before = view.screen_to_world(cursor);
        view.zoom_at(cursor, 240.0);
        const Vec2 after = view.screen_to_world(cursor);
        QVERIFY(std::abs(after.x - before.x) < 1e-9);
        QVERIFY(std::abs(after.y - before.y) < 1e-9);
        QVERIFY(view.scale() > 4.0);
    }

    void zoomClampsToTheScaleLimits() {
        ViewportTransform view;
        view.zoom_at({0.0, 0.0}, 1.0e6);
        QCOMPARE(view.scale(), ViewportTransform::kMaxScale);
        view.zoom_at({0.0, 0.0}, -1.0e6);
        QCOMPARE(view.scale(), ViewportTransform::kMinScale);
    }

    void aZeroOrBrokenWheelDeltaChangesNothing() {
        ViewportTransform view;
        const Vec2 origin = view.origin();
        view.zoom_at({50.0, 50.0}, 0.0);
        view.zoom_at({50.0, 50.0}, std::numeric_limits<double>::quiet_NaN());
        QCOMPARE(view.scale(), 4.0);
        QCOMPARE(view.origin().x, origin.x);
        QCOMPARE(view.origin().y, origin.y);
    }

    void panMovesTheOrigin() {
        ViewportTransform view;
        const Vec2 origin = view.origin();
        view.pan_by({15.0, -5.0});
        QCOMPARE(view.origin().x, origin.x + 15.0);
        QCOMPARE(view.origin().y, origin.y - 5.0);
    }

    void fitCentresTheBox() {
        ViewportTransform view;
        const BoundingBoxMm box{0.0, 0.0, 100.0, 100.0, true};
        const RectF plot{0.0, 0.0, 800.0, 600.0};
        view.fit_to_bounds(box, plot);
        QVERIFY(std::abs(view.scale() - 5.2) < 1e-9);
        const Vec2 centre = view.world_to_screen({50.0, 50.0});
        QVERIFY(std::abs(centre.x - 400.0) < 1e-9);
        QVERIFY(std::abs(centre.y - 300.0) < 1e-9);
    }

    void fitHandlesADegenerateLineAndAnInvalidBox() {
        ViewportTransform view;
        const RectF plot{0.0, 0.0, 800.0, 600.0};
        view.fit_to_bounds(BoundingBoxMm{0.0, 5.0, 100.0, 5.0, true}, plot);
        QVERIFY(std::isfinite(view.scale()));
        QVERIFY(view.scale() >= ViewportTransform::kMinScale);
        QVERIFY(view.scale() <= ViewportTransform::kMaxScale);
        view.fit_to_bounds(BoundingBoxMm{}, plot);
        QCOMPARE(view.scale(), 4.0);
    }

    void gridStepFollowsAOneTwoFiveSequence() {
        ViewportTransform view;
        QCOMPARE(view.nice_grid_step_mm(), 20.0);
        view.zoom_at({0.0, 0.0}, 120.0 * 5.0);
        const double step = view.nice_grid_step_mm();
        const double decade = std::pow(10.0, std::floor(std::log10(step)));
        const double mantissa = step / decade;
        QVERIFY(mantissa == 1.0 || mantissa == 2.0 || mantissa == 5.0);
    }

    void ticksAreCappedAndNeverNegativeZero() {
        ViewportTransform view;
        view.zoom_at({0.0, 0.0}, -1.0e6);
        const auto many = view.x_ticks(RectF{0.0, 0.0, 1.0e6, 1.0e6});
        QCOMPARE(many.size(), static_cast<std::size_t>(ViewportTransform::kMaxTicks));

        ViewportTransform centred;
        centred.pan_by({-60.0, -400.0});
        const RectF plot{0.0, 0.0, 800.0, 600.0};
        const auto ticks = centred.x_ticks(plot);
        QVERIFY(!ticks.empty());
        const auto zero = std::ranges::find_if(ticks, [](const auto& t) { return t.is_zero; });
        QVERIFY(zero != ticks.end());
        QVERIFY(!std::signbit(zero->value_mm));
        QCOMPARE(zero->screen_pos, centred.world_to_screen({0.0, 0.0}).x);
        QVERIFY(!centred.y_ticks(plot).empty());
    }
};

QTEST_APPLESS_MAIN(AppCoreViewportTest)

#include "app_core_viewport_test.moc"
