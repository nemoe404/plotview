#pragma once

#include "core_bridge.hpp"

#include <QMainWindow>
#include <QString>

#include <cstdint>
#include <optional>

class QCloseEvent;
class QLabel;
class QProgressBar;
class QPushButton;
class QAction;

namespace plotview::ui {

class PlotCanvas;

// The application window: open a file, inspect it, send it to a simulated cutter.
//
// Child widgets and actions carry object names (errorBanner, openAction, sendAction, cancelButton,
// progressBar, canvas) so tests can find them.
class MainWindow : public QMainWindow {
    Q_OBJECT

public:
    explicit MainWindow(QWidget* parent = nullptr);
    MainWindow(const MainWindow&) = delete;
    MainWindow& operator=(const MainWindow&) = delete;
    MainWindow(MainWindow&&) = delete;
    MainWindow& operator=(MainWindow&&) = delete;
    ~MainWindow() override;

    // Opens and shows a file; returns false when it could not be read or parsed (the reason is
    // shown in the window).
    bool openFile(const QString& path);
    // Starts sending the open job to a file on a worker thread. Returns false if nothing is open or
    // a send is already running.
    bool sendToFile(const QString& output_path);
    void cancelSend();
    [[nodiscard]] bool isSending() const { return send_session_.has_value(); }

signals:
    // Emitted on the UI thread when a send ends, with the SendOutcome value.
    void sendFinished(int outcome);

protected:
    void closeEvent(QCloseEvent* event) override;

private:
    void onOpenFile();
    void onSendToFile();
    void showError(const QString& text);
    void clearError();
    void setSendingUi(bool sending);
    void finishSend(std::uint64_t generation, SendOutcome outcome, const QString& message);

    PlotCanvas* canvas_{nullptr};
    QLabel* error_banner_{nullptr};
    QLabel* stats_label_{nullptr};
    QProgressBar* progress_bar_{nullptr};
    QPushButton* cancel_button_{nullptr};
    QAction* open_action_{nullptr};
    QAction* send_action_{nullptr};

    std::uint64_t send_generation_{0};
    bool cancelling_{false};
    // Declared in this order on purpose: the session is destroyed first, so the send thread is
    // joined before the job it reads is released.
    std::optional<PlotJob> current_job_;
    std::optional<SendSession> send_session_;
};

} // namespace plotview::ui
