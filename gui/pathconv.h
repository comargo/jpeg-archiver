// Conversion between QString and std::filesystem::path (UTF-16 on Windows, the file name codec elsewhere), so that
// non-ASCII names survive on Windows. Never use toStdString(), toLocal8Bit()
// or path::string() for paths.
#pragma once

#include <QByteArray>
#include <QFile>
#include <QString>

#include <filesystem>
#include <string>

// Windows: UTF-16 as is. POSIX: the file system's bytes through Qt's file name
// codec, so that a name that is not valid UTF-8 does not throw. Undecodable
// bytes show as U+FFFD and cannot be typed back into the fields (jobs from
// scan() keep their std::filesystem paths, so those names still work).
inline std::filesystem::path toPath(const QString &text)
{
#ifdef _WIN32
    return std::filesystem::path(text.toStdU16String());
#else
    return std::filesystem::path(QFile::encodeName(text).toStdString());
#endif
}

inline QString toQString(const std::filesystem::path &path) noexcept
{
#ifdef _WIN32
    return QString::fromStdWString(path.native());
#else
    return QFile::decodeName(QByteArray::fromStdString(path.native()));
#endif
}

// A message from batch or the standard library: the native narrow encoding
// (ANSI code page on Windows, where MSVC localises system messages), UTF-8
// elsewhere.
inline QString messageToQString(const std::string &message)
{
    const auto size = static_cast<qsizetype>(message.size());
#ifdef _WIN32
    return QString::fromLocal8Bit(message.data(), size);
#else
    return QString::fromUtf8(message.data(), size);
#endif
}
