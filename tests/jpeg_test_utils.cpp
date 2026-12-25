#include "jpeg_test_utils.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <numbers>
#include <regex>
#include <stdexcept>

#include <jpeglib.h>

#ifndef _WIN32
#include <sys/wait.h>
#endif

namespace testutil {

namespace {

unsigned char clampByte(double v)
{
    if (v < 0)
        return 0;
    if (v > 255)
        return 255;
    return static_cast<unsigned char>(v);
}

// Small LCG so that the noise does not depend on the C library's rand().
struct Lcg
{
    std::uint32_t state;
    int next(int range)
    {
        state = state * 1664525u + 1013904223u;
        return static_cast<int>((state >> 8) % static_cast<std::uint32_t>(range));
    }
};

[[noreturn]] void throwingErrorExit(j_common_ptr cinfo)
{
    char buffer[JMSG_LENGTH_MAX];
    (*cinfo->err->format_message)(cinfo, buffer);
    throw std::runtime_error(buffer);
}

} // namespace

// Random field smoothed by a few box-blur passes, per channel.
Image makeBlurred(int width, int height, std::uint32_t seed)
{
    Lcg rng{seed};
    const size_t n = static_cast<size_t>(width) * height;
    std::vector<double> field(n * 3);
    for (double &v : field)
        v = rng.next(256);

    std::vector<double> tmp(field.size());
    const int radius = 3;
    for (int pass = 0; pass < 3; ++pass) {
        for (int horizontal = 1; horizontal >= 0; --horizontal) {
            for (int y = 0; y < height; ++y) {
                for (int x = 0; x < width; ++x) {
                    for (int c = 0; c < 3; ++c) {
                        double sum = 0;
                        int count = 0;
                        for (int d = -radius; d <= radius; ++d) {
                            const int sx = horizontal ? x + d : x;
                            const int sy = horizontal ? y : y + d;
                            if (sx < 0 || sy < 0 || sx >= width || sy >= height)
                                continue;
                            sum += field[(static_cast<size_t>(sy) * width + sx) * 3 + c];
                            ++count;
                        }
                        tmp[(static_cast<size_t>(y) * width + x) * 3 + c] = sum / count;
                    }
                }
            }
            field.swap(tmp);
        }
    }

    Image img;
    img.width = width;
    img.height = height;
    img.rgb.resize(n * 3);
    for (size_t i = 0; i < field.size(); ++i)
        img.rgb[i] = clampByte(128 + (field[i] - 128) * 6); // restore contrast
    return img;
}

// Flat 8x8 blocks keep only DC coefficients, so the search goes well below
// the input quality; with a gradient on top it lands in between.
Image makeBlocks(int width, int height, std::uint32_t seed, bool gradient)
{
    const int bs = 8;
    const int cols = width / bs + 1;
    Lcg rng{seed};
    std::vector<int> levels(static_cast<size_t>(cols) * (height / bs + 1) * 3);
    for (int &v : levels)
        v = rng.next(256);

    Image img;
    img.width = width;
    img.height = height;
    img.rgb.resize(static_cast<size_t>(width) * height * 3);
    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            for (int c = 0; c < 3; ++c) {
                double v = levels[(static_cast<size_t>(y / bs) * cols + x / bs) * 3 + c];
                if (gradient)
                    v = 0.5 * v + 0.5 * (255.0 * x / width);
                img.rgb[(static_cast<size_t>(y) * width + x) * 3 + c] = clampByte(v);
            }
        }
    }
    return img;
}

Image makeImage(Pattern pattern, int width, int height, std::uint32_t seed)
{
    if (pattern == Pattern::Blurred)
        return makeBlurred(width, height, seed);
    if (pattern == Pattern::Blocks || pattern == Pattern::BlocksOnGradient)
        return makeBlocks(width, height, seed, pattern == Pattern::BlocksOnGradient);

    Image img;
    img.width = width;
    img.height = height;
    img.rgb.resize(static_cast<size_t>(width) * height * 3);
    Lcg rng{seed};
    const double pi = std::numbers::pi;

    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            const double fx = static_cast<double>(x) / width;
            const double fy = static_cast<double>(y) / height;
            double r = 255 * fx;
            double g = 255 * fy;
            double b = 128 + 100 * std::sin(2 * pi * (fx + fy));

            if (pattern == Pattern::Texture) {
                r += rng.next(61) - 30;
                g += rng.next(61) - 30;
                b += rng.next(61) - 30;
            } else if (pattern == Pattern::Shapes) {
                const double cx = fx - 0.5, cy = fy - 0.5;
                if (cx * cx + cy * cy < 0.06) {
                    r = 230;
                    g = 40;
                    b = 40;
                }
                if ((x / 24 + y / 24) % 7 == 0) {
                    r = 20;
                    g = 20;
                    b = 160;
                }
                if (std::abs(x - y) < 3) {
                    r = g = b = 250;
                }
            }

            unsigned char *p = &img.rgb[(static_cast<size_t>(y) * width + x) * 3];
            p[0] = clampByte(r);
            p[1] = clampByte(g);
            p[2] = clampByte(b);
        }
    }
    return img;
}

Bytes encodeJpeg(const Image &image, int quality, const std::vector<Marker> &markers)
{
    EncodeOptions options;
    options.quality = quality;
    options.markers = markers;
    return encodeJpeg(image, options);
}

Bytes encodeJpeg(const Image &image, const EncodeOptions &options)
{
    int components = 3;
    J_COLOR_SPACE inColorSpace = JCS_RGB;
    Bytes pixels;
    const size_t count = static_cast<size_t>(image.width) * image.height;
    switch (options.colorSpace) {
    case ColorSpace::Rgb:
        pixels = image.rgb;
        break;
    case ColorSpace::Gray:
        components = 1;
        inColorSpace = JCS_GRAYSCALE;
        pixels.resize(count);
        for (size_t i = 0; i < count; ++i)
            pixels[i] = image.rgb[i * 3];
        break;
    case ColorSpace::Cmyk:
        components = 4;
        inColorSpace = JCS_CMYK;
        pixels.resize(count * 4);
        for (size_t i = 0; i < count; ++i) {
            for (int c = 0; c < 3; ++c)
                pixels[i * 4 + c] = static_cast<unsigned char>(255 - image.rgb[i * 3 + c]);
            pixels[i * 4 + 3] = 0;
        }
        break;
    }

    jpeg_compress_struct cinfo{};
    jpeg_error_mgr jerr{};
    cinfo.err = jpeg_std_error(&jerr);
    jerr.error_exit = throwingErrorExit;

    unsigned char *buffer = nullptr;
    unsigned long size = 0;
    Bytes result;
    try {
        jpeg_create_compress(&cinfo);
        jpeg_mem_dest(&cinfo, &buffer, &size);
        cinfo.image_width = static_cast<JDIMENSION>(image.width);
        cinfo.image_height = static_cast<JDIMENSION>(image.height);
        cinfo.input_components = components;
        cinfo.in_color_space = inColorSpace;
        jpeg_set_defaults(&cinfo);
        jpeg_set_quality(&cinfo, options.quality, TRUE);
        cinfo.density_unit = static_cast<UINT8>(options.densityUnit);
        cinfo.X_density = static_cast<UINT16>(options.xDensity);
        cinfo.Y_density = static_cast<UINT16>(options.yDensity);
        if (options.adobeMarker)
            cinfo.write_Adobe_marker = TRUE;
        if (options.progressive)
            jpeg_simple_progression(&cinfo);
        jpeg_start_compress(&cinfo, TRUE);
        for (const Marker &m : options.markers)
            jpeg_write_marker(&cinfo, m.code, m.data.data(), static_cast<unsigned int>(m.data.size()));
        const size_t stride = static_cast<size_t>(image.width) * components;
        while (cinfo.next_scanline < cinfo.image_height) {
            JSAMPROW row = &pixels[static_cast<size_t>(cinfo.next_scanline) * stride];
            jpeg_write_scanlines(&cinfo, &row, 1);
        }
        jpeg_finish_compress(&cinfo);
        result.assign(buffer, buffer + size);
    } catch (...) {
        jpeg_destroy_compress(&cinfo);
        std::free(buffer);
        throw;
    }
    jpeg_destroy_compress(&cinfo);
    std::free(buffer);
    return result;
}

JpegInfo inspectJpeg(const Bytes &jpeg)
{
    jpeg_decompress_struct dinfo{};
    jpeg_error_mgr jerr{};
    dinfo.err = jpeg_std_error(&jerr);
    jerr.error_exit = throwingErrorExit;

    JpegInfo info;
    try {
        jpeg_create_decompress(&dinfo);
        jpeg_save_markers(&dinfo, JPEG_COM, 0xFFFF);
        for (int i = 0; i < 16; ++i)
            jpeg_save_markers(&dinfo, JPEG_APP0 + i, 0xFFFF);
        jpeg_mem_src(&dinfo, jpeg.data(), static_cast<unsigned long>(jpeg.size()));
        jpeg_read_header(&dinfo, TRUE);
        for (jpeg_saved_marker_ptr m = dinfo.marker_list; m; m = m->next)
            info.markers.push_back({m->marker, Bytes(m->data, m->data + m->data_length)});

        info.jpegColorSpace = dinfo.jpeg_color_space;
        info.densityUnit = dinfo.density_unit;
        info.xDensity = dinfo.X_density;
        info.yDensity = dinfo.Y_density;
        info.progressive = dinfo.progressive_mode;
        jpeg_start_decompress(&dinfo);
        info.width = static_cast<int>(dinfo.output_width);
        info.height = static_cast<int>(dinfo.output_height);
        info.components = dinfo.output_components;
        Bytes row(static_cast<size_t>(dinfo.output_width) * dinfo.output_components);
        while (dinfo.output_scanline < dinfo.output_height) {
            JSAMPROW p = row.data();
            jpeg_read_scanlines(&dinfo, &p, 1);
        }
        jpeg_finish_decompress(&dinfo);
    } catch (...) {
        jpeg_destroy_decompress(&dinfo);
        throw;
    }
    jpeg_destroy_decompress(&dinfo);
    return info;
}

Bytes makeExifPayload(std::uint16_t orientation)
{
    // "Exif\0\0" + little-endian TIFF header + IFD0 with one Orientation entry.
    // clang-format off: one row per EXIF field
    return Bytes{
        'E', 'x', 'i', 'f', 0, 0,
        'I', 'I', 0x2A, 0x00, 0x08, 0x00, 0x00, 0x00,  // TIFF header, IFD0 at 8
        0x01, 0x00,                                    // 1 entry
        0x12, 0x01, 0x03, 0x00, 0x01, 0x00, 0x00, 0x00,  // tag 0x0112, SHORT, count 1
        static_cast<unsigned char>(orientation & 0xFF),
        static_cast<unsigned char>(orientation >> 8), 0x00, 0x00,
        0x00, 0x00, 0x00, 0x00,  // no next IFD
    };
    // clang-format on
}

Bytes readFile(const std::filesystem::path &path)
{
    std::ifstream f(path, std::ios::binary);
    if (!f)
        throw std::runtime_error("cannot open " + path.string());
    return {std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>()};
}

void writeFile(const std::filesystem::path &path, const Bytes &data)
{
    std::ofstream f(path, std::ios::binary);
    if (!f)
        throw std::runtime_error("cannot create " + path.string());
    f.write(reinterpret_cast<const char *>(data.data()), static_cast<std::streamsize>(data.size()));
}

RunResult runCli(
    const std::filesystem::path &in, const std::filesystem::path &out,
    const std::filesystem::path &workDir, int attempts)
{
    return runCli(in, out, workDir, attempts > 0 ? std::to_string(attempts) : std::string());
}

RunResult runCli(
    const std::filesystem::path &in, const std::filesystem::path &out,
    const std::filesystem::path &workDir, const std::string &attemptsArg)
{
    const std::filesystem::path errPath = workDir / "stderr.txt";
    // The command is built from native path strings (UTF-16 on Windows, run
    // with _wsystem) so that names outside the ANSI code page reach the CLI.
    using String = std::filesystem::path::string_type;
    const String q(1, '"');
    auto quote = [&q](const std::filesystem::path &p) { return q + p.native() + q; };
    const String space(1, ' ');
    String cmd = quote(JPEG_ARCHIVER_CLI) + space + quote(in) + space + quote(out);
    if (!attemptsArg.empty())
        cmd += space + quote(attemptsArg);
    cmd += std::filesystem::path(" 2> ").native() + quote(errPath);
#ifdef _WIN32
    cmd = q + cmd + q; // cmd.exe strips the outer quotes
#endif

    RunResult result;
#ifdef _WIN32
    const int status = _wsystem(cmd.c_str());
#else
    // NOLINTNEXTLINE(bugprone-command-processor): runs the CLI under test
    const int status = std::system(cmd.c_str());
#endif
#ifdef _WIN32
    result.exitCode = status;
#else
    result.exitCode = WIFEXITED(status) ? WEXITSTATUS(status) : -1;
#endif
    if (std::filesystem::exists(errPath)) {
        const Bytes err = readFile(errPath);
        result.stderrText.assign(err.begin(), err.end());
    }
    return result;
}

int parseQuality(const std::string &text)
{
    std::smatch m;
    static const std::regex re("q=([0-9]+)");
    if (std::regex_search(text, m, re))
        return std::stoi(m[1].str());
    return -1;
}

} // namespace testutil
