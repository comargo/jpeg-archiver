#include "maindialog.h"
#include "processlogmodel.h"
#include "ui_maindialog.h"

#include "pathconv.h"

#include <file_processor.h>
#include <scanner.h>

#include <QDir>
#include <QFileDialog>
#include <QFutureWatcher>
#include <QMessageBox>
#include <QPushButton>
#include <QSettings>
#include <QStandardPaths>
#include <QThreadPool>
#include <QtConcurrent/QtConcurrentMap>
#include <QtConcurrent/QtConcurrentRun>

#include <exception>
#include <filesystem>
#include <functional>
#include <stop_token>
#include <string>
#include <system_error>
#include <utility>

namespace batch = jpeg_archiver::batch;

// What the scan thread hands back: the jobs, or why the run must not start.
// Plain data: the messages are put together on the main thread.
struct MainDialog::ScanOutcome
{
    enum class Refusal {
        None,
        InputMissing,
        InputInaccessible, // `message`: the error code's text
        Failed,            // `message`: an exception's what()
        SameFile,          // a job's input is its output without overwrite
    };
    batch::ScanResult scan;
    Refusal refusal = Refusal::None;
    std::string message;
};

// Every step here may block on a slow drive, so none of it runs on the main thread.
MainDialog::ScanOutcome MainDialog::scanInput(
    const std::filesystem::path &input, const std::filesystem::path &output, bool overwrite,
    const std::stop_token &stop) noexcept
{
    using Refusal = ScanOutcome::Refusal;
    ScanOutcome outcome;
    // An abandoned scan touches the input no more: it may be on a stalled drive.
    // Nobody takes this result, but never hand back jobs that skipped a check.
    const auto stopped = [&outcome] {
        outcome.scan = {};
        outcome.scan.stopped = true;
        return outcome;
    };
    if (stop.stop_requested())
        return stopped(); // abandoned while queued or held
    try {
        std::error_code ec;
        if (!std::filesystem::exists(input, ec)) {
            if (ec && ec != std::errc::no_such_file_or_directory
                && ec != std::errc::not_a_directory) {
                outcome.refusal = Refusal::InputInaccessible;
                outcome.message = ec.message();
            } else {
                outcome.refusal = Refusal::InputMissing;
            }
            return outcome;
        }
        outcome.scan = batch::scan(input, output, stop);
        if (!overwrite) {
            for (const batch::Job &job : outcome.scan.jobs) {
                if (stop.stop_requested())
                    return stopped();
                if (job.input.lexically_normal() == job.output.lexically_normal()
                    || std::filesystem::equivalent(job.input, job.output, ec)) {
                    outcome.refusal = Refusal::SameFile;
                    return outcome;
                }
            }
        }
    } catch (const std::exception &e) {
        outcome = {};
        outcome.refusal = Refusal::Failed;
        try {
            outcome.message = e.what();
        } catch (...) { // NOLINT(bugprone-empty-catch): out of memory; the refusal stands
        }
    }
    return outcome;
}

static constexpr QLatin1StringView LAST_OPEN_DIRECTORY("LastOpenDirectory");
static constexpr QLatin1StringView LAST_SAVE_DIRECTORY("LastSaveDirectory");
static constexpr QLatin1StringView OVERWRITE("Overwrite");

MainDialog::MainDialog(QWidget *parent)
    : QDialog(parent)
    , ui(new Ui::MainDialog)
{
    Q_INIT_RESOURCE(jpeg_archiver); // the icons live in a static library
    ui->setupUi(this);
    ui->qualityComboBox->addItem(tr("Low"), QVariant::fromValue(Config::Quality::Low));
    ui->qualityComboBox->addItem(tr("Medium"), QVariant::fromValue(Config::Quality::Medium));
    ui->qualityComboBox->addItem(tr("High"), QVariant::fromValue(Config::Quality::High));
    ui->qualityComboBox->addItem(tr("Very high"), QVariant::fromValue(Config::Quality::VeryHigh));

    ui->progressBar->setValue(0);
    ui->progressBar->setMaximum(1);
    ui->progressBar->setDisabled(true);

    connect(ui->btnInputFileBrowse, &QPushButton::clicked, this, &MainDialog::onOpenFileBrowse);
    connect(ui->btnInputDirBrowse, &QPushButton::clicked, this, [this] {
        onDirBrowse(ui->inputLineEdit, tr("Select input directory"), &m_lastOpenDir);
    });
    connect(ui->btnOutputFileBrowse, &QPushButton::clicked, this, &MainDialog::onSaveFileBrowse);
    connect(ui->btnOutputDirBrowse, &QPushButton::clicked, this, [this] {
        onDirBrowse(ui->outputLineEdit, tr("Select output directory"), &m_lastSaveDir);
    });

    connect(ui->buttonBox, &QDialogButtonBox::accepted, this, &MainDialog::processFiles);
    // Shown in place of Ok during a run (enableControls()). ActionRole: it
    // must neither accept nor reject the dialog.
    m_stopButton = ui->buttonBox->addButton(tr("Stop"), QDialogButtonBox::ActionRole);
    m_stopButton->setObjectName(QStringLiteral("stopButton"));
    m_stopButton->setIcon(QIcon(QStringLiteral(":/icons/cross-circle.png")));
    m_stopButton->setVisible(false);
    connect(m_stopButton, &QPushButton::clicked, this, &MainDialog::stopRun);

    QSettings settings;
    auto standardPicturesLocations = QStandardPaths::standardLocations(
        QStandardPaths::StandardLocation::PicturesLocation);
    if (!standardPicturesLocations.empty()) {
        m_lastOpenDir = standardPicturesLocations.first();
    }
    m_lastOpenDir = settings.value(LAST_OPEN_DIRECTORY, m_lastOpenDir).toString();

    m_lastSaveDir
        = QDir(QStandardPaths::writableLocation(QStandardPaths::StandardLocation::PicturesLocation))
              .filePath("Compressed");
    m_lastSaveDir = settings.value(LAST_SAVE_DIRECTORY, m_lastSaveDir).toString();

    m_config.setOverwrite(settings.value(OVERWRITE, false).toBool());

    fromConfig();

    m_logModel = new ProcessLogModel(this);
    ui->logView->setModel(m_logModel);

    m_futureWatcher = new QFutureWatcher<std::optional<batch::FileReport>>(this);
    connect(m_futureWatcher, &QFutureWatcherBase::resultReadyAt, this, &MainDialog::onResultReady);
    connect(m_futureWatcher, &QFutureWatcherBase::finished, this, &MainDialog::onProcessFinished);
    connect(
        m_futureWatcher, &QFutureWatcherBase::progressRangeChanged, ui->progressBar,
        &QProgressBar::setRange);
    connect(
        m_futureWatcher, &QFutureWatcherBase::progressValueChanged, ui->progressBar,
        &QProgressBar::setValue);
}

MainDialog::~MainDialog()
{
    // A scan still going is not waited for: it touches nothing of the dialog
    // and its watcher goes with the dialog; it is only told to stop, so that
    // the process can exit soon. The processing workers do not touch the
    // dialog either, but stop them before the watcher goes.
    if (m_state == State::Scanning)
        m_scanStop.request_stop();
    m_futureWatcher->cancel();
    m_futureWatcher->waitForFinished();
    QSettings settings;
    settings.setValue(LAST_OPEN_DIRECTORY, m_lastOpenDir);
    settings.setValue(LAST_SAVE_DIRECTORY, m_lastSaveDir);
    settings.setValue(OVERWRITE, ui->overwriteCheckBox->isChecked());
    delete ui;
}

MainDialog::State MainDialog::state() const
{
    return m_state;
}

bool MainDialog::isRunning() const
{
    return m_state != State::Idle;
}

void MainDialog::showMessage(const QString &text)
{
    QMessageBox::warning(this, QString(), text);
}

bool MainDialog::confirmInterrupt()
{
    return QMessageBox::warning(
               this, QString(), tr("Do you really want to interrupt?"),
               QMessageBox::Yes | QMessageBox::No, QMessageBox::No)
           == QMessageBox::Yes;
}

QThreadPool *MainDialog::workerPool()
{
    // First called on the main thread with the application alive; the pool
    // goes with it.
    Q_ASSERT(QCoreApplication::instance() != nullptr);
    static auto *const pool = new QThreadPool(QCoreApplication::instance());
    return pool;
}

std::function<void(const std::stop_token &)> MainDialog::scanHook() const
{
    return {};
}

std::function<void()> MainDialog::jobHook() const
{
    return {};
}

void MainDialog::done(int r)
{
    if (m_state == State::Idle)
        return QDialog::done(r);
    if (m_state == State::Scanning) {
        abandonScan();
        // Close before telling anyone: a runFinished handler may start a run.
        QDialog::done(r);
        emit runFinished();
        return;
    }
    if (m_closing || m_confirming)
        return; // already waiting for the workers, or asking
    if (m_stopping) {
        // Already stopped with Stop: no need to ask again, close when the
        // running files have finished.
        m_closing = true;
        m_closeCode = r;
        return;
    }

    m_confirming = true;
    const bool interrupt = confirmInterrupt();
    m_confirming = false;
    // The box runs a nested event loop: the run may have finished meanwhile,
    // and no further `finished` will come; a runFinished handler may even
    // have started a new run, which is then abandoned like any scan.
    if (m_state != State::Processing) {
        if (interrupt)
            done(r);
        return;
    }
    if (interrupt) {
        // Close from onProcessFinished(); waiting here would block the
        // main thread that delivers the results.
        m_closing = true;
        m_closeCode = r;
        ui->progressBar->setFormat(tr("Finishing..."));
        m_futureWatcher->cancel();
    }
}

void MainDialog::stopRun()
{
    if (m_state == State::Idle || m_closing || m_stopping || m_confirming)
        return;
    const unsigned run = m_runId;
    m_confirming = true;
    const bool interrupt = confirmInterrupt();
    m_confirming = false;
    // The box runs a nested event loop: the run may have finished meanwhile
    // (a runFinished handler may even have started another one), the scan may
    // have turned into processing, or the dialog may be closing.
    if (!interrupt || run != m_runId || m_closing || m_stopping)
        return;
    switch (m_state) {
    case State::Idle:
        return;
    case State::Scanning:
        abandonScan();
        ui->progressBar->setFormat(tr("Cancelled"));
        emit runFinished();
        return;
    case State::Processing:
        // The jobs not started yet are skipped; the controls come back from
        // onProcessFinished(). Waiting here would block the main thread that
        // delivers the results.
        m_stopping = true;
        m_stopButton->setEnabled(false);
        ui->progressBar->setFormat(tr("Finishing..."));
        m_stopFlag->store(true);
        return;
    }
}

void MainDialog::fromConfig()
{
    ui->qualityComboBox->setCurrentIndex(
        ui->qualityComboBox->findData(QVariant::fromValue(m_config.quality())));
    ui->stripMetadataCheckBox->setChecked(m_config.strip());
    ui->overwriteCheckBox->setChecked(m_config.overwrite());
}

void MainDialog::toConfig()
{
    m_config.setQuality(ui->qualityComboBox->currentData().value<Config::Quality>());
    m_config.setStrip(ui->stripMetadataCheckBox->checkState() == Qt::CheckState::Checked);
    m_config.setOverwrite(ui->overwriteCheckBox->isChecked());
}

void MainDialog::enableControls(bool enable)
{
    std::function<QWidgetList(QLayoutItem * layoutItem)> getWidgetsFromLayoutItem =
        [&getWidgetsFromLayoutItem](QLayoutItem *layoutItem) {
            if (layoutItem == nullptr)
                return QWidgetList{};
            if (layoutItem->widget())
                return QWidgetList{layoutItem->widget()};
            if (layoutItem->layout()) {
                QWidgetList widgets{};
                for (int i = 0; i < layoutItem->layout()->count(); ++i) {
                    widgets.append(getWidgetsFromLayoutItem(layoutItem->layout()->itemAt(i)));
                }
                return widgets;
            }
            return QWidgetList{};
        };

    QWidgetList widgets{};
    widgets.append(getWidgetsFromLayoutItem(ui->formLayout));
    QPushButton *ok = ui->buttonBox->button(QDialogButtonBox::Ok);
    widgets.append(ok);

    for (QWidget *widget : std::as_const(widgets))
        widget->setEnabled(enable);
    // During a run Stop takes Ok's place.
    ok->setVisible(enable);
    m_stopButton->setEnabled(!enable);
    m_stopButton->setVisible(!enable);
    ui->progressBar->setDisabled(enable);
}

void MainDialog::onOpenFileBrowse()
{
    QString file = QFileDialog::getOpenFileName(
        this, QString(), m_lastOpenDir, "JPEG files (*.jpg *.jpeg *.JPG *.JPEG)");
    if (file.isNull())
        return;
    QFileInfo fileInfo{file};
    m_lastOpenDir = fileInfo.dir().absolutePath();
    ui->inputLineEdit->setText(QDir::toNativeSeparators(file));
}

void MainDialog::onSaveFileBrowse()
{
    QString file
        = QFileDialog::getSaveFileName(this, QString(), m_lastSaveDir, "JPEG files (*.jpg)");
    if (file.isEmpty())
        return;
    m_lastSaveDir = QFileInfo(file).dir().absolutePath();
    ui->outputLineEdit->setText(QDir::toNativeSeparators(file));
}

void MainDialog::onDirBrowse(QLineEdit *lineEdit, const QString &caption, QString *pDir)
{
    QString selectedDir = QFileDialog::getExistingDirectory(this, caption, *pDir);
    if (selectedDir.isNull())
        return;
    lineEdit->setText(QDir::toNativeSeparators(selectedDir));
    *pDir = std::move(selectedDir);
}

void MainDialog::processFiles()
{
    if (m_state != State::Idle)
        return;
    toConfig();
    // A refused attempt must not leave the previous run's rows looking like its result.
    m_logModel->clear();

    const QString inText = ui->inputLineEdit->text().trimmed();
    const QString outText = ui->outputLineEdit->text().trimmed();
    if (inText.isEmpty()) {
        showMessage(tr("Specify the input file or directory."));
        return;
    }
    if (outText.isEmpty()) {
        showMessage(tr("Specify the output file or directory."));
        return;
    }

    std::filesystem::path input;
    std::filesystem::path output;
    try {
        input = toPath(inText);
        output = toPath(outText);
    } catch (const std::exception &e) {
        showMessage(messageToQString(e.what()));
        return;
    }

    m_inputText = inText;
    m_state = State::Scanning;
    ++m_runId;
    m_closing = false;
    m_stopping = false;
    enableControls(false);
    ui->progressBar->setRange(0, 0); // busy: the number of files is not known yet
    ui->progressBar->setFormat(tr("Scanning..."));

    m_scanStop = std::stop_source();
    m_scanWatcher = new QFutureWatcher<ScanOutcome>(this);
    connect(m_scanWatcher, &QFutureWatcherBase::finished, this, &MainDialog::onScanFinished);
    m_scanWatcher->setFuture(
        QtConcurrent::run(
            workerPool(),
            [input = std::move(input), output = std::move(output), overwrite = m_config.overwrite(),
             hook = scanHook(), stop = m_scanStop.get_token()] {
                if (hook)
                    hook(stop);
                return scanInput(input, output, overwrite, stop);
            }));
}

void MainDialog::onScanFinished()
{
    // Only the current scan's watcher is connected; an abandoned one is gone.
    Q_ASSERT(m_state == State::Scanning && m_scanWatcher != nullptr);
    // Take, not copy: the job list may be huge.
    ScanOutcome outcome = m_scanWatcher->future().takeResult();
    Q_ASSERT(!outcome.scan.stopped); // only an abandoned scan is stopped
    m_scanWatcher->deleteLater();
    m_scanWatcher = nullptr;

    using Refusal = ScanOutcome::Refusal;
    QString refusal;
    switch (outcome.refusal) {
    case Refusal::None:
        break;
    case Refusal::InputMissing:
        refusal = tr("The input does not exist: %1").arg(m_inputText);
        break;
    case Refusal::InputInaccessible:
        refusal = tr("Cannot access the input: %1").arg(messageToQString(outcome.message));
        break;
    case Refusal::Failed:
        refusal = outcome.message.empty() ? tr("The scan failed.")
                                          : messageToQString(outcome.message);
        break;
    case Refusal::SameFile:
        refusal = tr(
            "The input and the output are the same. Choose another output or enable "
            "\"Overwrite existing files\".");
        break;
    }
    if (refusal.isEmpty() && outcome.scan.jobs.empty()) {
        QStringList lines;
        for (const batch::ScanError &e : outcome.scan.errors)
            lines << QStringLiteral("%1: %2").arg(toQString(e.path), messageToQString(e.message));
        refusal = lines.isEmpty() ? tr("No JPEG files found.") : lines.join('\n');
    }
    if (!refusal.isEmpty()) {
        // Back to Idle before the message: its box runs an event loop.
        endRun();
        showMessage(refusal);
        return;
    }
    startProcessing(outcome);
}

void MainDialog::abandonScan()
{
    Q_ASSERT(m_state == State::Scanning);
    // The worker ends soon; its result, if any, is ignored.
    m_scanStop.request_stop();
    // Disconnect first: a `finished` already queued must not arrive.
    m_scanWatcher->disconnect(this);
    m_scanWatcher->deleteLater();
    m_scanWatcher = nullptr;
    leaveRun();
}

void MainDialog::startProcessing(ScanOutcome &outcome)
{
    // Scan errors with jobs left: list them as failed entries and go on.
    for (const batch::ScanError &e : outcome.scan.errors) {
        batch::FileReport r;
        r.input = e.path;
        r.status = batch::Status::Failed;
        r.message = e.message;
        m_logModel->append(r);
    }

    m_firstJobKey = static_cast<int>(outcome.scan.errors.size());
    m_state = State::Processing;
    ui->progressBar->setFormat(QStringLiteral("%v/%m"));
    m_reported = 0;
    m_stopFlag = std::make_shared<std::atomic<bool>>(false);
    const batch::BatchOptions options = m_config.options();
    // processFile() runs on worker threads and must not touch the UI or the model.
    m_futureWatcher->setFuture(
        QtConcurrent::mapped(
            workerPool(), std::move(outcome.scan.jobs),
            [options, stop = m_stopFlag,
             hook = jobHook()](const batch::Job &job) -> std::optional<batch::FileReport> {
                if (hook)
                    hook();
                if (stop->load())
                    return std::nullopt;
                return batch::processFile(job, options);
            }));
    emit processingStarted();
}

void MainDialog::onResultReady(int index)
{
    const std::optional<batch::FileReport> report = m_futureWatcher->resultAt(index);
    if (!report)
        return; // skipped after Stop
    ++m_reported;
    // Results arrive in completion order; the key puts them in scan order.
    m_logModel->insertOrdered(m_firstJobKey + index, *report);
}

void MainDialog::onProcessFinished()
{
    // Stopped with jobs skipped: the progress counts them too, so show the
    // files done. Otherwise every file was processed, also when Stop or
    // closing came too late to skip any: a plain finished run, which must not
    // keep "Finishing...".
    if (m_stopping && m_reported < ui->progressBar->maximum()) {
        ui->progressBar->setValue(m_reported);
        ui->progressBar->setFormat(
            tr("Cancelled: %1/%2").arg(m_reported).arg(ui->progressBar->maximum()));
    } else {
        ui->progressBar->setFormat(QStringLiteral("%v/%m"));
    }
    m_stopping = false;
    leaveRun();
    // Close before telling anyone: a runFinished handler may start a run,
    // which resets m_closing.
    if (m_closing) {
        m_closing = false;
        QDialog::done(m_closeCode);
    }
    emit runFinished();
}

void MainDialog::endRun()
{
    leaveRun();
    emit runFinished();
}

void MainDialog::leaveRun()
{
    m_state = State::Idle;
    if (ui->progressBar->maximum() == 0) { // still busy: no processing started
        ui->progressBar->setRange(0, 1);
        ui->progressBar->setValue(0);
        ui->progressBar->setFormat(QStringLiteral("%v/%m"));
    }
    enableControls(true);
}
