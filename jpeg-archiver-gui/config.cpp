#include "config.h"

Config::Config()
{
    m_options.target = jpeg_archiver::core::defaultTarget(m_quality, m_options.method);
}

const jpeg_archiver::core::Options &Config::options() const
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
    m_options.target = jpeg_archiver::core::defaultTarget(m_quality, m_options.method);
}

Config::Method Config::method() const
{
    return m_options.method;
}

void Config::setMethod(Method method)
{
    m_options.method = method;
    m_options.target = jpeg_archiver::core::defaultTarget(m_quality, m_options.method);
}

bool Config::strip() const
{
    return m_options.strip;
}

void Config::setStrip(bool strip)
{
    m_options.strip = strip;
}

int Config::jpegMin() const
{
    return m_options.qualityMin;
}

void Config::setJpegMin(int jpegMin)
{
    m_options.qualityMin = jpegMin;
}

int Config::jpegMax() const
{
    return m_options.qualityMax;
}

void Config::setJpegMax(int jpegMax)
{
    m_options.qualityMax = jpegMax;
}

int Config::attempts() const
{
    return m_options.attempts;
}

void Config::setAttempts(int attempts)
{
    m_options.attempts = attempts;
}

bool Config::progressive() const
{
    return m_options.progressive;
}

void Config::setProgressive(bool progressive)
{
    m_options.progressive = progressive;
}

bool Config::copy() const
{
    return m_copy;
}

void Config::setCopy(bool copy)
{
    m_copy = copy;
}

bool Config::overwrite() const
{
    return m_overwrite;
}

void Config::setOverwrite(bool overwrite)
{
    m_overwrite = overwrite;
}
