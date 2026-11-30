#include "main_window.hpp"

#include "plot_canvas.hpp"

#include <QAction>
#include <QCloseEvent>
#include <QFile>
#include <QFileDialog>
#include <QKeySequence>
#include <QLabel>
#include <QMenuBar>
#include <QMetaObject>
#include <QProgressBar>
#include <QPushButton>
#include <QStatusBar>
#include <QToolBar>
#include <QVBoxLayout>
#include <QWidget>

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace plotview::ui {

namespace {

// 15 ms per 256-byte chunk stands in for a slow serial port (about 17 KB/s).
constexpr std::chrono::milliseconds kChunkDelay{15};

// Qt parents own their children, so a widget made here is released by its parent.
template <typename T, typename... Args> T* makeChild(QObject* parent, Args&&... args) {
    // NOLINTNEXTLINE(cppcoreguidelines-owning-memory): the QObject tree owns the child.
    return new T(std::forward<Args>(args)..., parent);
}

template <typename T, typename... Args> T* makeWidget(QWidget* parent, Args&&... args) {
    // NOLINTNEXTLINE(cppcoreguidelines-owning-memory): the QObject tree owns the child.
    return new T(std::forward<Args>(args)..., parent);
}

QString errorLine(const CoreErrorInfo& error) {
    return QStringLiteral("Parse error at byte offset %1: %2")
        .arg(error.byte_offset)
        .arg(QString::fromStdString(error.message));
}

} // namespace

MainWindow::MainWindow(QWidget* parent)
    : QMainWindow(parent), stats_label_(makeWidget<QLabel>(this)),
      progress_bar_(makeWidget<QProgressBar>(this)) {
    setWindowTitle(QStringLiteral("plotview"));
    resize(1024, 720);

    auto* central = makeWidget<QWidget>(this);
    auto* layout = makeWidget<QVBoxLayout>(central);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);

    error_banner_ = makeWidget<QLabel>(central);
    error_banner_->setObjectName(QStringLiteral("errorBanner"));
    error_banner_->setWordWrap(true);
    error_banner_->setStyleSheet(
        QStringLiteral("QLabel { background: #fdecea; color: #8c1d18; padding: 8px 12px; "
                       "border-bottom: 1px solid #f5c2c0; }"));
    error_banner_->hide();
    layout->addWidget(error_banner_);

    canvas_ = makeWidget<PlotCanvas>(central);
    canvas_->setObjectName(QStringLiteral("canvas"));
    layout->addWidget(canvas_, 1);
    setCentralWidget(central);

    auto* file_menu = menuBar()->addMenu(QStringLiteral("&File"));
    open_action_ = file_menu->addAction(QStringLiteral("&Open..."), QKeySequence::Open, this,
                                        &MainWindow::onOpenFile);
    open_action_->setObjectName(QStringLiteral("openAction"));
    send_action_ =
        file_menu->addAction(QStringLiteral("&Send to File..."), this, &MainWindow::onSendToFile);
    send_action_->setObjectName(QStringLiteral("sendAction"));
    send_action_->setEnabled(false);
    file_menu->addSeparator();
    file_menu->addAction(QStringLiteral("E&xit"), QKeySequence::Quit, this, &QWidget::close);

    auto* view_menu = menuBar()->addMenu(QStringLiteral("&View"));
    auto* travel_action = view_menu->addAction(QStringLiteral("Show &Travel Moves"));
    travel_action->setObjectName(QStringLiteral("travelAction"));
    travel_action->setCheckable(true);
    travel_action->setChecked(true);
    connect(travel_action, &QAction::toggled, canvas_, &PlotCanvas::setShowTravelMoves);
    auto* fit_action = view_menu->addAction(
        QStringLiteral("&Fit to Window"), QKeySequence(Qt::Key_F), canvas_, &PlotCanvas::fitToView);
    fit_action->setObjectName(QStringLiteral("fitAction"));

    auto* toolbar = addToolBar(QStringLiteral("Main"));
    toolbar->addAction(open_action_);
    toolbar->addAction(send_action_);
    toolbar->addSeparator();
    toolbar->addAction(fit_action);

    progress_bar_->setObjectName(QStringLiteral("progressBar"));
    progress_bar_->setFixedWidth(220);
    progress_bar_->setRange(0, 100);
    progress_bar_->hide();
    cancel_button_ = makeWidget<QPushButton>(this, QStringLiteral("Cancel"));
    cancel_button_->setObjectName(QStringLiteral("cancelButton"));
    cancel_button_->hide();
    connect(cancel_button_, &QPushButton::clicked, this, &MainWindow::cancelSend);
    statusBar()->addPermanentWidget(stats_label_);
    statusBar()->addPermanentWidget(progress_bar_);
    statusBar()->addPermanentWidget(cancel_button_);
    statusBar()->showMessage(QStringLiteral("Ready"));

    connect(canvas_, &PlotCanvas::renderStatsUpdated, this,
            [this](const PlotCanvas::RenderStats& s) {
                stats_label_->setText(QStringLiteral("%1 cut | %2 travel | raster %3 ms")
                                          .arg(s.cut_segments)
                                          .arg(s.travel_segments)
                                          .arg(s.last_raster_ms, 0, 'f', 1));
            });
}

MainWindow::~MainWindow() { send_session_.reset(); }

void MainWindow::showError(const QString& text) {
    error_banner_->setText(text);
    error_banner_->show();
}

void MainWindow::clearError() {
    error_banner_->clear();
    error_banner_->hide();
}

void MainWindow::setSendingUi(bool sending) {
    open_action_->setEnabled(!sending);
    send_action_->setEnabled(!sending && current_job_.has_value());
    progress_bar_->setVisible(sending);
    cancel_button_->setVisible(sending);
    cancel_button_->setEnabled(sending);
    if (sending) {
        progress_bar_->setValue(0);
    }
}

bool MainWindow::openFile(const QString& path) {
    if (isSending()) {
        return false;
    }
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        showError(QStringLiteral("Could not open file: %1").arg(file.errorString()));
        return false;
    }
    const QByteArray bytes = file.readAll();
    const std::vector<std::uint8_t> raw(bytes.begin(), bytes.end());
    auto parsed = PlotJob::parse(raw);
    if (!parsed) {
        current_job_.reset();
        canvas_->clearJob();
        send_action_->setEnabled(false);
        showError(errorLine(parsed.error()));
        statusBar()->showMessage(QStringLiteral("Failed to load %1").arg(path));
        return false;
    }
    clearError();
    current_job_.emplace(std::move(*parsed));
    canvas_->setJob(*current_job_);
    send_action_->setEnabled(true);
    setWindowTitle(QStringLiteral("plotview - %1").arg(path));
    statusBar()->showMessage(QStringLiteral("Loaded %1").arg(path));
    return true;
}

bool MainWindow::sendToFile(const QString& output_path) {
    if (!current_job_ || isSending()) {
        return false;
    }
    const PlotJob& job = *current_job_;
    clearError();
    cancelling_ = false;
    const std::uint64_t generation = ++send_generation_;
    SendCallbacks callbacks;
    // Runs on the worker thread: only queue work for the UI thread, never touch widgets here.
    callbacks.on_progress = [this, generation](const SendProgress& progress) {
        QMetaObject::invokeMethod(
            this,
            [this, generation, progress] {
                if (generation != send_generation_ || cancelling_) {
                    return;
                }
                const int percent =
                    progress.bytes_total == 0
                        ? 100
                        : static_cast<int>(progress.bytes_sent * 100 / progress.bytes_total);
                progress_bar_->setValue(percent);
                statusBar()->showMessage(QStringLiteral("Sending: %1 of %2 bytes (%3 of %4 chunks)")
                                             .arg(progress.bytes_sent)
                                             .arg(progress.bytes_total)
                                             .arg(progress.chunks_sent)
                                             .arg(progress.chunks_total));
            },
            Qt::QueuedConnection);
    };
    callbacks.on_finished = [this, generation](SendOutcome outcome, const std::string& message) {
        QMetaObject::invokeMethod(
            this,
            [this, generation, outcome, text = QString::fromStdString(message)] {
                finishSend(generation, outcome, text);
            },
            Qt::QueuedConnection);
    };
    auto session =
        SendSession::start(job, output_path.toStdString(), kChunkDelay, std::move(callbacks));
    if (!session) {
        showError(
            QStringLiteral("Send failed: %1").arg(QString::fromStdString(session.error().message)));
        return false;
    }
    send_session_.emplace(std::move(*session));
    setSendingUi(true);
    statusBar()->showMessage(QStringLiteral("Sending to the cutter..."));
    return true;
}

void MainWindow::cancelSend() {
    if (!send_session_) {
        return;
    }
    cancelling_ = true;
    cancel_button_->setEnabled(false);
    statusBar()->showMessage(QStringLiteral("Cancelling after the current chunk..."));
    send_session_->request_cancel();
}

void MainWindow::finishSend(std::uint64_t generation, SendOutcome outcome, const QString& message) {
    if (generation != send_generation_) {
        return;
    }
    // The worker has finished its last callback; this joins it.
    send_session_.reset();
    cancelling_ = false;
    setSendingUi(false);
    switch (outcome) {
    case SendOutcome::Completed:
        statusBar()->showMessage(QStringLiteral("Send complete"));
        break;
    case SendOutcome::Cancelled:
        statusBar()->showMessage(QStringLiteral("Send cancelled (knife lifted with PU;)"));
        break;
    case SendOutcome::Failed:
        showError(QStringLiteral("Send failed: %1").arg(message));
        statusBar()->showMessage(QStringLiteral("Send failed"));
        break;
    }
    emit sendFinished(static_cast<int>(outcome));
}

void MainWindow::closeEvent(QCloseEvent* event) {
    if (send_session_) {
        send_session_->request_cancel();
        send_session_.reset();
    }
    QMainWindow::closeEvent(event);
}

void MainWindow::onOpenFile() {
    const QString path =
        QFileDialog::getOpenFileName(this, QStringLiteral("Open Plotter File"), QString(),
                                     QStringLiteral("HPGL files (*.plt *.hpgl);;All files (*)"));
    if (!path.isEmpty()) {
        openFile(path);
    }
}

void MainWindow::onSendToFile() {
    const QString path = QFileDialog::getSaveFileName(
        this, QStringLiteral("Send Job to File (Simulated Cutter)"), QStringLiteral("output.plt"),
        QStringLiteral("HPGL files (*.plt *.hpgl);;All files (*)"));
    if (!path.isEmpty()) {
        sendToFile(path);
    }
}

} // namespace plotview::ui
