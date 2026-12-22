#ifndef CONFIG_H
#define CONFIG_H

#include <QMetaType>
#include <QString>

#include <options.h>

// Core options plus the GUI-only settings (overwrite, copy). The quality
// level and the method together give Options::target.
class Config
{
public:
    using Quality = jpeg_archiver::core::Quality;
    using Method = jpeg_archiver::core::Method;

    Config();

    const jpeg_archiver::core::Options &options() const;

    Quality quality() const;
    void setQuality(Quality quality);

    Method method() const;
    void setMethod(Method method);

    bool strip() const;
    void setStrip(bool strip);

    int jpegMin() const;
    void setJpegMin(int jpegMin);

    int jpegMax() const;
    void setJpegMax(int jpegMax);

    int attempts() const;
    void setAttempts(int attempts);

    bool progressive() const;
    void setProgressive(bool progressive);

    // Copy the input to the output when it is not recompressed (already
    // processed, no gain, unsupported); otherwise such a file is an error.
    bool copy() const;
    void setCopy(bool copy);

    bool overwrite() const;
    void setOverwrite(bool overwrite);

private:
    bool m_overwrite = false;
    bool m_copy = true;
    Quality m_quality = Quality::Medium;
    jpeg_archiver::core::Options m_options;
};

Q_DECLARE_METATYPE(jpeg_archiver::core::Quality);
Q_DECLARE_METATYPE(jpeg_archiver::core::Method);

#endif // CONFIG_H
