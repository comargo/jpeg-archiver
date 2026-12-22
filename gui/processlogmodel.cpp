#include "processlogmodel.h"
#include "pathconv.h"

#include <QIcon>

#include <algorithm>
#include <utility>

namespace batch = jpeg_archiver::batch;

ProcessLogModel::ProcessLogModel(QObject *parent)
    : QAbstractTableModel(parent)
{}

QVariant ProcessLogModel::headerData(int section, Qt::Orientation orientation, int role) const
{
    if (role != Qt::DisplayRole)
        return QVariant{};
    if (Qt::Orientation::Horizontal != orientation)
        return section;
    switch (section) {
    case File:
        return tr("File name");
    case Status:
        return tr("Status");
    case Quality:
        return tr("Quality");
    case InSize:
        return tr("Original size");
    case OutSize:
        return tr("New file size");
    case Ratio:
        return tr("Compression ratio");
    case Message:
        return tr("Message");
    default:
        return QVariant{};
    }
}

int ProcessLogModel::rowCount(const QModelIndex &parent) const
{
    if (parent.isValid())
        return 0;
    return static_cast<int>(m_reports.size());
}

int ProcessLogModel::columnCount(const QModelIndex &parent) const
{
    if (parent.isValid())
        return 0;
    return ColumnCount;
}

QVariant ProcessLogModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() >= m_reports.size())
        return {};

    const batch::FileReport &r = m_reports.at(index.row());
    if (Qt::DisplayRole == role) {
        switch (index.column()) {
        case File:
            return toQString(r.input);
        case Status:
            return statusText(r.status);
        case Quality:
            if (r.status == batch::Status::Recompressed)
                return QString::number(r.quality);
            return QVariant{};
        case InSize:
            if (r.inSize != 0)
                return sizeToString(r.inSize);
            return QVariant{};
        case OutSize:
            if (r.status != batch::Status::Failed)
                return sizeToString(r.outSize);
            return QVariant{};
        case Ratio:
            if (r.status != batch::Status::Failed && r.inSize != 0 && r.outSize != 0)
                return QString::number(100 * r.outSize / r.inSize) + "%";
            return QVariant{};
        case Message:
            return messageToQString(r.message);
        default:
            return QVariant{};
        }
    }

    if (index.column() == File) {
        if (Qt::DecorationRole == role) {
            switch (r.status) {
            case batch::Status::Recompressed:
                return QIcon(":/icons/tick-circle.png");
            case batch::Status::Copied:
                return QIcon(":/icons/exclamation-circle.png");
            case batch::Status::Failed:
                return QIcon(":/icons/cross-circle.png");
            }
        }
        if (Qt::ToolTipRole == role && !r.message.empty())
            return messageToQString(r.message);
    }
    return {};
}

void ProcessLogModel::append(const batch::FileReport &report)
{
    insertOrdered(m_keys.isEmpty() ? 0 : m_keys.last() + 1, report);
}

void ProcessLogModel::insertOrdered(int key, const batch::FileReport &report)
{
    const auto row = static_cast<int>(
        std::ranges::upper_bound(std::as_const(m_keys), key) - m_keys.cbegin());
    beginInsertRows(QModelIndex(), row, row);
    m_reports.insert(row, report);
    m_keys.insert(row, key);
    endInsertRows();
}

void ProcessLogModel::clear()
{
    beginResetModel();
    m_reports.clear();
    m_keys.clear();
    endResetModel();
}

const batch::FileReport &ProcessLogModel::report(int row) const
{
    return m_reports.at(row);
}

QString ProcessLogModel::statusText(batch::Status status)
{
    switch (status) {
    case batch::Status::Recompressed:
        return QStringLiteral("DONE");
    case batch::Status::Copied:
        return QStringLiteral("COPY");
    case batch::Status::Failed:
        break;
    }
    return QStringLiteral("ERR");
}

QString ProcessLogModel::sizeToString(std::uintmax_t size)
{
    constexpr std::uintmax_t KiB = 1024;
    constexpr std::uintmax_t MiB = 1024 * KiB;
    // The unit is chosen after rounding: 1 MiB - 1 byte reads "1.00 MB", not "1024.00 KB".
    const double kb = static_cast<double>(size) / static_cast<double>(KiB);
    if (size >= MiB || (size >= KiB && QString::number(kb, 'f', 2).toDouble() >= 1024.0))
        return QString("%1 MB").arg(static_cast<double>(size) / static_cast<double>(MiB), 0, 'f', 2);
    if (size >= KiB)
        return QString("%1 KB").arg(kb, 0, 'f', 2);
    return QString("%1 bytes").arg(size);
}
