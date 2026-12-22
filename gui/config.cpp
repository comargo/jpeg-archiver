#include "config.h"

Config::Config()
{
    m_options.recompress.target
        = jpeg_archiver::core::defaultTarget(m_quality, m_options.recompress.method);
}

const jpeg_archiver::batch::BatchOptions &Config::options() const
{
    return m_options;
}

Config::Quality Config::quality() const
{
    return m_quality;
}

void Config::setQuality(Quality quality)
{
    m_quality = quality;
    m_options.recompress.target
        = jpeg_archiver::core::defaultTarget(m_quality, m_options.recompress.method);
}

Config::Method Config::method() const
{
    return m_options.recompress.method;
}

void Config::setMethod(Method method)
{
    m_options.recompress.method = method;
    m_options.recompress.target
        = jpeg_archiver::core::defaultTarget(m_quality, m_options.recompress.method);
}

bool Config::strip() const
{
    return m_options.recompress.strip;
}

void Config::setStrip(bool strip)
{
    m_options.recompress.strip = strip;
}

int Config::jpegMin() const
{
    return m_options.recompress.qualityMin;
}

void Config::setJpegMin(int jpegMin)
{
    m_options.recompress.qualityMin = jpegMin;
}

int Config::jpegMax() const
{
    return m_options.recompress.qualityMax;
}

void Config::setJpegMax(int jpegMax)
{
    m_options.recompress.qualityMax = jpegMax;
}

int Config::attempts() const
{
    return m_options.recompress.attempts;
}

void Config::setAttempts(int attempts)
{
    m_options.recompress.attempts = attempts;
}

bool Config::progressive() const
{
    return m_options.recompress.progressive;
}

void Config::setProgressive(bool progressive)
{
    m_options.recompress.progressive = progressive;
}

bool Config::overwrite() const
{
    return m_options.overwrite;
}

void Config::setOverwrite(bool overwrite)
{
    m_options.overwrite = overwrite;
}
