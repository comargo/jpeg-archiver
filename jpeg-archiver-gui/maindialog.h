#ifndef MAINDIALOG_H
#define MAINDIALOG_H

#include <QDialog>
#include "config.h"

#include <file_processor.h>

class ProcessLogModel;

class QLineEdit;
template <class T> class QFutureWatcher;
namespace Ui {
class MainDialog;
}

class MainDialog : public QDialog
{
    Q_OBJECT
public:
    explicit MainDialog(QWidget *parent = nullptr);
    ~MainDialog() override;

    // True from the start of a run until its `finished` has been handled.
    bool isProcessing() const;

    // QDialog interface
public slots:
    // While a run is going, asks to interrupt, cancels it and closes when it
    // has finished; the dialog stays open until then.
    void done(int) override;

signals:
    // The run is over (finished or cancelled) and the controls are enabled.
    void processingFinished();

protected:
    // Reports a problem to the user. The default shows a message box; tests
    // override it.
    virtual void showMessage(const QString &text);
    // Asks whether to interrupt a running job. The default shows a message box.
    virtual bool confirmInterrupt();

    void fromConfig();
    void toConfig();

    void enableControls(bool enable);

protected slots:
    void onOpenFileBrowse();
    void onSaveFileBrowse();
    void onDirBrowse(QLineEdit *lineEdit, const QString &caption, QString *pDir);
    void processFiles();
    void onResultReady(int index);
    void onProcessFinished();

private:
    Ui::MainDialog *ui;
    Config m_config;
    QString m_lastOpenDir;
    QString m_lastSaveDir;
    ProcessLogModel *m_logModel;
    QFutureWatcher<jpeg_archiver::batch::FileReport> *m_futureWatcher;
    bool m_processing = false;
    int m_firstJobKey = 0;
    bool m_closing = false;
    bool m_confirming = false;
    int m_closeCode = 0;
};

#endif // MAINDIALOG_H
