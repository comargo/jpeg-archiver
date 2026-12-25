#ifndef PROCESSLOGMODEL_H
#define PROCESSLOGMODEL_H

#include <file_processor.h>

#include <QAbstractTableModel>
#include <QList>

// One row per processed file, kept as a batch::FileReport. Only the main
// thread touches the model: results from the workers arrive through
// QFutureWatcher::resultReadyAt.
class ProcessLogModel : public QAbstractTableModel
{
    Q_OBJECT

public:
    enum Column {
        File = 0,
        Status,
        Quality,
        InSize,
        OutSize,
        Ratio,
        Message,
        ColumnCount,
    };

    explicit ProcessLogModel(QObject *parent = nullptr);

    // Header:
    QVariant headerData(
        int section, Qt::Orientation orientation, int role = Qt::DisplayRole) const override;

    // Basic functionality:
    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    int columnCount(const QModelIndex &parent = QModelIndex()) const override;

    QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;

    // Adds a row after the last one.
    void append(const jpeg_archiver::batch::FileReport &report);
    // Adds a row at the place its key gives (rows are sorted by key, equal
    // keys in insertion order), so that results arriving out of order still
    // read in scan order.
    void insertOrdered(int key, const jpeg_archiver::batch::FileReport &report);
    void clear();

    const jpeg_archiver::batch::FileReport &report(int row) const;

    // "DONE", "COPY" or "ERR", as the CLI prints them.
    static QString statusText(jpeg_archiver::batch::Status status);
    // Bytes below 1 KiB, KB below 1 MiB, MB from there on (1024-based).
    static QString sizeToString(std::uintmax_t size);

private:
    QList<jpeg_archiver::batch::FileReport> m_reports;
    QList<int> m_keys; // parallel to m_reports, ascending
};

#endif // PROCESSLOGMODEL_H
