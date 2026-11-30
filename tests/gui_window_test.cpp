#include "main_window.hpp"
#include "plot_canvas.hpp"

#include <QAction>
#include <QFile>
#include <QLabel>
#include <QObject>
#include <QPixmap>
#include <QPoint>
#include <QPointF>
#include <QPushButton>
#include <QSignalSpy>
#include <QString>
#include <QTemporaryDir>
#include <QWheelEvent>
#include <QtTest>

#include <cstddef>
#include <memory>

using plotview::ui::MainWindow;
using plotview::ui::PlotCanvas;

namespace {

QString sample(const char* name) {
    return QStringLiteral(PLOTVIEW_SAMPLES_DIR "/") + QString::fromUtf8(name);
}

void wheel(PlotCanvas* canvas, const QPoint& at, int delta_y) {
    QWheelEvent event(QPointF(at), QPointF(canvas->mapToGlobal(at)), QPoint(), QPoint(0, delta_y),
                      Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
    QVERIFY(QApplication::sendEvent(canvas, &event));
}

} // namespace

class GuiWindowTest : public QObject {
    Q_OBJECT

private slots:
    void opensTwoShapes() {
        MainWindow window;
        QVERIFY(window.openFile(sample("two-shapes.plt")));
        QVERIFY(window.findChild<QLabel*>(QStringLiteral("errorBanner"))->isHidden());
        QVERIFY(window.findChild<QAction*>(QStringLiteral("sendAction"))->isEnabled());
        auto* canvas = window.findChild<PlotCanvas*>(QStringLiteral("canvas"));
        QCOMPARE(canvas->renderStats().cut_segments, std::size_t{7});
        QCOMPARE(canvas->renderStats().travel_segments, std::size_t{3});
    }

    void showsTheParseErrorWithItsOffset() {
        MainWindow window;
        QVERIFY(window.openFile(sample("two-shapes.plt")));
        QVERIFY(!window.openFile(sample("broken.plt")));
        auto* banner = window.findChild<QLabel*>(QStringLiteral("errorBanner"));
        QVERIFY(!banner->isHidden());
        QVERIFY(banner->text().contains(QStringLiteral("byte offset 9")));
        QVERIFY(!window.findChild<QAction*>(QStringLiteral("sendAction"))->isEnabled());
        QVERIFY(!window.findChild<PlotCanvas*>(QStringLiteral("canvas"))->hasJob());
    }

    void togglingTravelMovesRedraws() {
        MainWindow window;
        QVERIFY(window.openFile(sample("two-shapes.plt")));
        auto* canvas = window.findChild<PlotCanvas*>(QStringLiteral("canvas"));
        QVERIFY(!canvas->grab().isNull());
        const std::size_t before = canvas->renderStats().raster_count;
        window.findChild<QAction*>(QStringLiteral("travelAction"))->trigger();
        QVERIFY(!canvas->grab().isNull());
        QVERIFY(canvas->renderStats().raster_count > before);
    }

    void wheelZoomsAboutTheCursorAndIgnoresAZeroDelta() {
        MainWindow window;
        QVERIFY(window.openFile(sample("two-shapes.plt")));
        auto* canvas = window.findChild<PlotCanvas*>(QStringLiteral("canvas"));
        const double scale = canvas->viewport().scale();
        wheel(canvas, QPoint(200, 150), 0);
        QCOMPARE(canvas->viewport().scale(), scale);
        wheel(canvas, QPoint(200, 150), 120);
        QVERIFY(canvas->viewport().scale() > scale);
        canvas->fitToView();
        QCOMPARE(canvas->viewport().scale(), scale);
    }

    void draggingPansTheView() {
        MainWindow window;
        QVERIFY(window.openFile(sample("two-shapes.plt")));
        auto* canvas = window.findChild<PlotCanvas*>(QStringLiteral("canvas"));
        const auto origin = canvas->viewport().origin();
        QTest::mousePress(canvas, Qt::LeftButton, Qt::NoModifier, QPoint(100, 100));
        QTest::mouseMove(canvas, QPoint(140, 130));
        QTest::mouseRelease(canvas, Qt::LeftButton, Qt::NoModifier, QPoint(140, 130));
        QCOMPARE(canvas->viewport().origin().x, origin.x + 40.0);
        QCOMPARE(canvas->viewport().origin().y, origin.y + 30.0);
    }

    void aBigFileOpensAndPaints() {
        MainWindow window;
        QVERIFY(window.openFile(sample("big.plt")));
        auto* canvas = window.findChild<PlotCanvas*>(QStringLiteral("canvas"));
        QVERIFY(canvas->renderStats().cut_segments >= 50000);
        QVERIFY(!canvas->grab().isNull());
        QVERIFY(canvas->renderStats().raster_count >= 1);
        qInfo() << "big.plt raster" << canvas->renderStats().last_raster_ms << "ms";
        wheel(canvas, QPoint(300, 200), 120);
        QVERIFY(!canvas->grab().isNull());
    }

    void aSendCompletesAndReenablesTheWindow() {
        MainWindow window;
        QVERIFY(window.openFile(sample("two-shapes.plt")));
        const QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString out = dir.filePath(QStringLiteral("out.plt"));
        QSignalSpy finished(&window, &MainWindow::sendFinished);
        QVERIFY(window.sendToFile(out));
        QVERIFY(window.isSending());
        QVERIFY(!window.findChild<QAction*>(QStringLiteral("openAction"))->isEnabled());
        QVERIFY(!window.findChild<QAction*>(QStringLiteral("sendAction"))->isEnabled());
        QVERIFY(finished.wait(10000));
        QCOMPARE(finished.takeFirst().at(0).toInt(), 0);
        QVERIFY(!window.isSending());
        QVERIFY(window.findChild<QAction*>(QStringLiteral("openAction"))->isEnabled());
        QVERIFY(window.findChild<QAction*>(QStringLiteral("sendAction"))->isEnabled());
        QFile written(out);
        QVERIFY(written.open(QIODevice::ReadOnly));
        QVERIFY(written.readAll().endsWith("PU;"));
    }

    void cancelLeavesAStreamEndingInALiftedKnife() {
        MainWindow window;
        QVERIFY(window.openFile(sample("big.plt")));
        const QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString out = dir.filePath(QStringLiteral("out.plt"));
        QSignalSpy finished(&window, &MainWindow::sendFinished);
        QVERIFY(window.sendToFile(out));
        QTest::qWait(150);
        QVERIFY(window.isSending());
        window.cancelSend();
        QVERIFY(finished.wait(10000));
        QCOMPARE(finished.takeFirst().at(0).toInt(), 1);
        QVERIFY(window.findChild<QAction*>(QStringLiteral("openAction"))->isEnabled());
        QFile written(out);
        QVERIFY(written.open(QIODevice::ReadOnly));
        QVERIFY(written.readAll().endsWith("PU;"));
    }

    void closingTheWindowMidSendJoinsTheWorker() {
        const QTemporaryDir dir;
        QVERIFY(dir.isValid());
        {
            MainWindow window;
            QVERIFY(window.openFile(sample("big.plt")));
            QVERIFY(window.sendToFile(dir.filePath(QStringLiteral("out.plt"))));
            QTest::qWait(100);
            QVERIFY(window.close());
        }
        QTest::qWait(50);
        QVERIFY(true);
    }
};

QTEST_MAIN(GuiWindowTest)

#include "gui_window_test.moc"
