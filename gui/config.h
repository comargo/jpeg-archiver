#ifndef CONFIG_H
#define CONFIG_H

#include <QMetaType>

#include <batch_options.h>

// A thin wrapper around batch::BatchOptions. The quality level and the method
// together give Options::target.
class Config
{
public:
    using Quality = jpeg_archiver::core::Quality;
    using Method = jpeg_archiver::core::Method;

    Config();

    const jpeg_archiver::batch::BatchOptions &options() const;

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

    bool overwrite() const;
    void setOverwrite(bool overwrite);

private:
    Quality m_quality = Quality::Medium;
    jpeg_archiver::batch::BatchOptions m_options;
};

Q_DECLARE_METATYPE(jpeg_archiver::core::Quality);
Q_DECLARE_METATYPE(jpeg_archiver::core::Method);

#endif // CONFIG_H
