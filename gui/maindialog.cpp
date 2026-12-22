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
#include <QSettings>
#include <QStandardPaths>
#include <QtConcurrent/QtConcurrentMap>

#include <algorithm>
#include <filesystem>
#include <functional>
#include <system_error>
#include <utility>

namespace batch = jpeg_archiver::batch;

static const QString LAST_OPEN_DIRECTORY(QStringLiteral("LastOpenDirectory"));
static const QString LAST_SAVE_DIRECTORY(QStringLiteral("LastSaveDirectory"));
static const QString OVERWRITE(QStringLiteral("Overwrite"));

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

    m_futureWatcher = new QFutureWatcher<batch::FileReport>(this);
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
    // The workers do not touch the dialog, but stop them before the watcher goes.
    m_futureWatcher->cancel();
    m_futureWatcher->waitForFinished();
    QSettings settings;
    settings.setValue(LAST_OPEN_DIRECTORY, m_lastOpenDir);
    settings.setValue(LAST_SAVE_DIRECTORY, m_lastSaveDir);
    settings.setValue(OVERWRITE, ui->overwriteCheckBox->isChecked());
    delete ui;
}

bool MainDialog::isProcessing() const
{
    return m_processing;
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

void MainDialog::done(int r)
{
    if (!m_processing)
        return QDialog::done(r);
    if (m_closing || m_confirming)
        return; // already waiting for the workers, or asking

    m_confirming = true;
    const bool interrupt = confirmInterrupt();
    m_confirming = false;
    // The box runs a nested event loop: the run may have finished meanwhile,
    // and no further `finished` will come.
    if (!m_processing) {
        if (interrupt)
            QDialog::done(r);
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
    widgets.append(ui->buttonBox->button(QDialogButtonBox::Ok));

    std::for_each(
        widgets.begin(), widgets.end(),
        std::bind(&QWidget::setEnabled, std::placeholders::_1, enable));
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
    *pDir = selectedDir;
}

void MainDialog::processFiles()
{
    if (m_processing)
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

    batch::ScanResult scan;
    try {
        const std::filesystem::path input = toPath(inText);
        std::error_code ec;
        if (!std::filesystem::exists(input, ec)) {
            showMessage(
                ec && ec != std::errc::no_such_file_or_directory && ec != std::errc::not_a_directory
                    ? tr("Cannot access the input: %1").arg(messageToQString(ec.message()))
                    : tr("The input does not exist: %1").arg(inText));
            return;
        }
        scan = batch::scan(input, toPath(outText));
    } catch (const std::exception &e) {
        showMessage(messageToQString(e.what()));
        return;
    }

    if (scan.jobs.empty()) {
        QStringList lines;
        for (const batch::ScanError &e : scan.errors)
            lines << QStringLiteral("%1: %2").arg(toQString(e.path), messageToQString(e.message));
        showMessage(lines.isEmpty() ? tr("No JPEG files found.") : lines.join('\n'));
        return;
    }

    if (!m_config.overwrite()) {
        for (const batch::Job &job : scan.jobs) {
            std::error_code ec;
            if (job.input.lexically_normal() == job.output.lexically_normal()
                || std::filesystem::equivalent(job.input, job.output, ec)) {
                showMessage(
                    tr("The input and the output are the same. Choose another output or enable "
                       "\"Overwrite existing files\"."));
                return;
            }
        }
    }

    // Scan errors with jobs left: list them as failed entries and go on.
    for (const batch::ScanError &e : scan.errors) {
        batch::FileReport r;
        r.input = e.path;
        r.status = batch::Status::Failed;
        r.message = e.message;
        m_logModel->append(r);
    }

    m_firstJobKey = static_cast<int>(scan.errors.size());
    m_processing = true;
    m_closing = false;
    enableControls(false);
    ui->progressBar->setFormat(QStringLiteral("%v/%m"));
    const batch::BatchOptions options = m_config.options();
    // processFile() runs on worker threads and must not touch the UI or the model.
    m_futureWatcher->setFuture(
        QtConcurrent::mapped(std::move(scan.jobs), [options](const batch::Job &job) {
            return batch::processFile(job, options);
        }));
}

void MainDialog::onResultReady(int index)
{
    // Results arrive in completion order; the key puts them in scan order.
    m_logModel->insertOrdered(m_firstJobKey + index, m_futureWatcher->resultAt(index));
}

void MainDialog::onProcessFinished()
{
    m_processing = false;
    enableControls(true);
    emit processingFinished();
    if (m_closing) {
        m_closing = false;
        QDialog::done(m_closeCode);
    }
}
