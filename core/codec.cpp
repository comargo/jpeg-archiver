#include "codec.h"

#include <climits>
#include <cstdint>
#include <cstring>

namespace jpeg_archiver::core {

namespace {

[[noreturn]] void throwMessage(j_common_ptr cinfo)
{
    char buffer[JMSG_LENGTH_MAX];
    (*cinfo->err->format_message)(cinfo, buffer);
    // jpeg_destroy_* is left to the RAII owner.
    throw JpegException(buffer);
}

void errorExit(j_common_ptr cinfo)
{
    throwMessage(cinfo);
}

// Warnings that do not mean the pixels are wrong.
bool isHarmlessWarning(int code)
{
    switch (code) {
    case JWRN_EXTRANEOUS_DATA: // junk bytes before a marker
    case JWRN_JFIF_MAJOR:      // unknown JFIF major version
    case JWRN_ADOBE_XFORM:     // unknown Adobe transform value
        return true;
    default:
        return false;
    }
}

void emitMessage(j_common_ptr cinfo, int msgLevel)
{
    if (msgLevel >= 0)
        return; // trace messages
    cinfo->err->num_warnings++;
    if (!isHarmlessWarning(cinfo->err->msg_code))
        throwMessage(cinfo);
}

// Destination manager that writes into a std::vector, so the output is freed
// on every path, including exceptions.
struct VectorDestination : jpeg_destination_mgr
{
    std::vector<unsigned char> *out = nullptr;

    static void init(j_compress_ptr cinfo)
    {
        auto *self = static_cast<VectorDestination *>(cinfo->dest);
        self->out->resize(std::size_t{64} * 1024);
        self->next_output_byte = self->out->data();
        self->free_in_buffer = self->out->size();
    }

    static boolean empty(j_compress_ptr cinfo)
    {
        auto *self = static_cast<VectorDestination *>(cinfo->dest);
        const std::size_t used = self->out->size();
        self->out->resize(used * 2);
        self->next_output_byte = self->out->data() + used;
        self->free_in_buffer = self->out->size() - used;
        return TRUE;
    }

    static void term(j_compress_ptr cinfo)
    {
        auto *self = static_cast<VectorDestination *>(cinfo->dest);
        self->out->resize(self->out->size() - self->free_in_buffer);
    }

    explicit VectorDestination(std::vector<unsigned char> &output)
        : jpeg_destination_mgr{}
        , out(&output)
    {
        init_destination = &init;
        empty_output_buffer = &empty;
        term_destination = &term;
    }
};

void setSource(jpeg_decompress_struct &dinfo, std::span<const unsigned char> jpeg)
{
    if (jpeg.size() > ULONG_MAX)
        throw JpegException("Input is too large");
    jpeg_mem_src(&dinfo, jpeg.data(), static_cast<unsigned long>(jpeg.size()));
}

} // namespace

ErrorManager::ErrorManager()
    : jpeg_error_mgr{}
{
    jpeg_std_error(this);
    error_exit = &errorExit;
    emit_message = &emitMessage;
}

DecompressStruct::DecompressStruct()
    : jpeg_decompress_struct{}
{
    err = &errorManager_;
    try {
        jpeg_create_decompress(this);
    } catch (...) {
        // The destructor does not run for a failed constructor; free what
        // libjpeg allocated before it failed (a no-op without a memory manager).
        jpeg_destroy_decompress(this);
        throw;
    }
}

DecompressStruct::~DecompressStruct()
{
    jpeg_destroy_decompress(this);
}

CompressStruct::CompressStruct()
    : jpeg_compress_struct{}
{
    err = &errorManager_;
    try {
        jpeg_create_compress(this);
    } catch (...) {
        jpeg_destroy_compress(this); // see DecompressStruct
        throw;
    }
}

CompressStruct::~CompressStruct()
{
    jpeg_destroy_compress(this);
}

SourceInfo readHeader(std::span<const unsigned char> jpeg)
{
    DecompressStruct dinfo;
    jpeg_save_markers(&dinfo, JPEG_COM, 0xFFFF);
    for (int i = 0; i < 16; ++i)
        jpeg_save_markers(&dinfo, JPEG_APP0 + i, 0xFFFF);
    setSource(dinfo, jpeg);
    jpeg_read_header(&dinfo, TRUE);

    SourceInfo info;
    info.width = static_cast<int>(dinfo.image_width);
    info.height = static_cast<int>(dinfo.image_height);
    info.dataPrecision = dinfo.data_precision;
    info.colorSpace = dinfo.jpeg_color_space;
    info.sawJfif = dinfo.saw_JFIF_marker;
    info.densityUnit = dinfo.density_unit;
    info.xDensity = dinfo.X_density;
    info.yDensity = dinfo.Y_density;
    info.sawAdobe = dinfo.saw_Adobe_marker;
    for (jpeg_saved_marker_ptr m = dinfo.marker_list; m != nullptr; m = m->next) {
        Marker marker{m->marker, {}};
        if (m->data_length > 0)
            marker.data.assign(m->data, m->data + m->data_length);
        info.markers.push_back(std::move(marker));
    }
    return info;
}

Pixels decode(std::span<const unsigned char> jpeg, J_COLOR_SPACE outColorSpace)
{
    DecompressStruct dinfo;
    setSource(dinfo, jpeg);
    jpeg_read_header(&dinfo, TRUE);
    dinfo.out_color_space = outColorSpace;
    jpeg_start_decompress(&dinfo);

    Pixels pixels;
    pixels.width = static_cast<int>(dinfo.output_width);
    pixels.height = static_cast<int>(dinfo.output_height);
    pixels.components = dinfo.output_components;
    const std::size_t rowStride = std::size_t{dinfo.output_width}
                                  * static_cast<std::size_t>(dinfo.output_components);
    // JDIMENSION is up to 65500, so the size can exceed SIZE_MAX on 32-bit.
    if (dinfo.output_height != 0 && rowStride > SIZE_MAX / dinfo.output_height)
        throw JpegException("Image is too large");
    pixels.data.resize(rowStride * dinfo.output_height);
    while (dinfo.output_scanline < dinfo.output_height) {
        JSAMPROW row = pixels.data.data() + std::size_t{dinfo.output_scanline} * rowStride;
        jpeg_read_scanlines(&dinfo, &row, 1);
    }
    jpeg_finish_decompress(&dinfo);
    return pixels;
}

std::vector<unsigned char> encode(const Pixels &pixels, const EncodeSettings &settings)
{
    std::vector<unsigned char> output;
    VectorDestination destination(output); // outlives cinfo
    CompressStruct cinfo;
    cinfo.dest = &destination;

    cinfo.image_width = static_cast<JDIMENSION>(pixels.width);
    cinfo.image_height = static_cast<JDIMENSION>(pixels.height);
    cinfo.input_components = pixels.components;
    cinfo.in_color_space = pixels.components == 1 ? JCS_GRAYSCALE : JCS_RGB;
    jpeg_set_defaults(&cinfo);
    if (settings.progressive)
        jpeg_simple_progression(&cinfo);
    jpeg_set_quality(&cinfo, settings.quality, TRUE);
    if (settings.source) {
        cinfo.density_unit = settings.source->densityUnit;
        cinfo.X_density = settings.source->xDensity;
        cinfo.Y_density = settings.source->yDensity;
        cinfo.write_Adobe_marker = settings.source->sawAdobe;
    }

    jpeg_start_compress(&cinfo, TRUE);
    for (const Marker &marker : settings.markers)
        jpeg_write_marker(
            &cinfo, marker.code, marker.data.data(), static_cast<unsigned int>(marker.data.size()));
    const std::size_t rowStride = static_cast<std::size_t>(pixels.width)
                                  * static_cast<std::size_t>(pixels.components);
    while (cinfo.next_scanline < cinfo.image_height) {
        // libjpeg does not write through the row pointers.
        auto row = const_cast<JSAMPROW>(
            pixels.data.data() + std::size_t{cinfo.next_scanline} * rowStride);
        jpeg_write_scanlines(&cinfo, &row, 1);
    }
    jpeg_finish_compress(&cinfo);
    return output;
}

} // namespace jpeg_archiver::core
