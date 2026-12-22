#ifndef MAINDIALOG_H
#define MAINDIALOG_H

#include "config.h"
#include <QDialog>

#include <file_processor.h>

#include <atomic>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <stop_token>

class ProcessLogModel;

class QLineEdit;
class QThreadPool;
class QPushButton;
template<class T>
class QFutureWatcher;
namespace Ui {
class MainDialog;
}

class MainDialog : public QDialog
{
    Q_OBJECT
public:
    explicit MainDialog(QWidget *parent = nullptr);
    ~MainDialog() override;

    // The pool that runs the scans and the file processing. Not Qt's global
    // pool: Qt 6.4's raster painting splits work onto the global pool and
    // waits for it, and a QtConcurrent::mapped thread stays until the whole
    // run ends, so the dialog could not repaint during a run. Owned by the
    // application: like the global pool, it is waited for when the
    // application ends, and a dialog never waits for an abandoned scan.
    static QThreadPool *workerPool();

    // A run goes Idle -> Scanning -> Processing -> Idle. Scanning: scan() and
    // the input checks run on a worker thread; it ends in a refusal (message,
    // back to Idle) or in Processing. A run can be stopped in either state
    // without closing (see stopRun(), the Stop button) or by closing (see
    // done()).
    enum class State { Idle, Scanning, Processing };
    State state() const;
    // True from Start until the run is over: Scanning or Processing.
    bool isRunning() const;

    // QDialog interface
public slots:
    // While scanning, abandons the scan (its result is ignored) and closes at
    // once: nothing has been written yet. While processing, asks to
    // interrupt, cancels it and closes when it has finished; the dialog stays
    // open until then. After Stop, neither asks nor cancels: closes when the
    // running files have finished.
    void done(int) override;
    // The Stop button: asks to interrupt, then stops the run and keeps the
    // dialog open. While scanning, abandons the scan (its result is ignored);
    // while processing, sets the run's stop flag: no new files start, the
    // running ones finish and keep their rows. The controls come back when the run is
    // over. Does nothing when idle, while already stopping or closing, or
    // while a confirmation is open.
    void stopRun();

signals:
    // The scan has ended with jobs and the processing has just started.
    void processingStarted();
    // The run is over (finished, stopped, cancelled, refused or abandoned) and the
    // controls are enabled. When the run ends because the dialog is closing,
    // the dialog is already closed when this is emitted, after QDialog's
    // `finished`.
    void runFinished();

protected:
    // Reports a problem to the user. The default shows a message box; tests
    // override it.
    virtual void showMessage(const QString &text);
    // Asks whether to interrupt a running job. The default shows a message box.
    virtual bool confirmInterrupt();
    // A callable that the scan's worker thread runs before scanning, with the
    // scan's stop token; empty by default. Tests use it to hold a scan and to
    // see that the scan is stopped. It is taken on the main thread at Start;
    // the callable must not touch the dialog or throw.
    virtual std::function<void(const std::stop_token &)> scanHook() const;
    // The same for each file: a callable that a worker runs before it checks
    // the stop flag and processes the file; empty by default. Tests use it to
    // hold files. It is taken on the main thread when the processing starts;
    // the callable must not touch the dialog or throw.
    virtual std::function<void()> jobHook() const;

    void fromConfig();
    void toConfig();

    void enableControls(bool enable);

protected slots:
    void onOpenFileBrowse();
    void onSaveFileBrowse();
    void onDirBrowse(QLineEdit *lineEdit, const QString &caption, QString *pDir);
    void processFiles();
    void onScanFinished();
    void onResultReady(int index);
    void onProcessFinished();

private:
    struct ScanOutcome;
    // Runs on a worker thread: the input checks, scan() and the "input is its
    // own output" check. Once `stop` is requested it does not touch the input
    // any more and returns a stopped result. Touches neither the dialog nor
    // the model.
    static ScanOutcome scanInput(
        const std::filesystem::path &input, const std::filesystem::path &output, bool overwrite,
        const std::stop_token &stop) noexcept;
    // Leaves Scanning for Idle and drops the scan's watcher, so its result
    // never arrives, and requests the scan's stop: its worker ends after the
    // directory entry it is reading. Does not emit runFinished: the caller
    // does, when it is done.
    void abandonScan();
    void startProcessing(ScanOutcome &outcome);
    // Back to Idle with the controls enabled; does not emit runFinished.
    void leaveRun();
    // leaveRun() and runFinished.
    void endRun();

    Ui::MainDialog *ui;
    Config m_config;
    QString m_lastOpenDir;
    QString m_lastSaveDir;
    ProcessLogModel *m_logModel;
    // An empty result: the job was skipped because the run was stopped.
    QFutureWatcher<std::optional<jpeg_archiver::batch::FileReport>> *m_futureWatcher;
    // Set by Stop: the jobs not started yet are skipped. Not cancel(): it
    // would drop the reports of the files still running.
    std::shared_ptr<std::atomic<bool>> m_stopFlag;
    int m_reported = 0; // the files of this run with a row
    // One watcher per scan, so that an abandoned scan cannot deliver its
    // result to a later run.
    QFutureWatcher<ScanOutcome> *m_scanWatcher = nullptr;
    // The current scan's stop: requested when the scan is abandoned or the
    // dialog is destroyed. A new one for each scan.
    std::stop_source m_scanStop;
    State m_state = State::Idle;
    QString m_inputText; // the input field when the run started, for messages
    int m_firstJobKey = 0;
    QPushButton *m_stopButton;
    // Counts the runs started, so that an answer given in a nested event loop
    // does not stop a run started meanwhile.
    unsigned m_runId = 0;
    bool m_closing = false;
    bool m_stopping = false; // Stop accepted, waiting for the running files
    bool m_confirming = false;
    int m_closeCode = 0;
};

#endif // MAINDIALOG_H
