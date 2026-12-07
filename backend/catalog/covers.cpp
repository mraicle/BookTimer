#include "catalog/covers.hpp"
#include "auth/security.hpp"

#include <png.h>
#include <zlib.h>

#include <cstdint>
#include <fstream>
#include <vector>

namespace booktimer::catalog {
namespace {

constexpr std::string_view signature = "\x89PNG\r\n\x1a\n";
constexpr std::uint32_t max_dimension = 2048;
constexpr std::size_t max_normalized_size = 20u * 1024 * 1024;

std::uint32_t big_endian(std::string_view bytes) {
    std::uint32_t result = 0;
    for (const unsigned char byte : bytes) result = (result << 8) | byte;
    return result;
}

// Validate framing and retain only pixel data, palette and transparency. This
// keeps compressed metadata away from the decoder even when the PNG is valid.
std::string pixel_chunks(std::string_view source, std::size_t limit) {
    if (source.size() > limit || !source.starts_with(signature)) throw InvalidCover("Choose a valid PNG within the permitted size.");
    std::string pixels(signature);
    bool first = true;
    bool idat = false;
    bool idat_ended = false;
    for (std::size_t offset = signature.size(); source.size() - offset >= 12;) {
        const auto length = big_endian(source.substr(offset, 4));
        if (length > source.size() - offset - 12) break;
        const auto type = source.substr(offset + 4, 4);
        const auto data = source.substr(offset + 8, length);
        const auto crc = crc32(0, reinterpret_cast<const Bytef*>(source.data() + offset + 4), length + 4);
        if (crc != big_endian(source.substr(offset + 8 + length, 4))) break;
        for (const char c : type) {
            if ((c < 'A' || c > 'Z') && (c < 'a' || c > 'z')) throw InvalidCover("The PNG structure is invalid.");
        }
        if (type[2] < 'A' || type[2] > 'Z' || first != (type == "IHDR")) break;
        if (first) {
            if (length != 13) break;
            const auto width = big_endian(data.substr(0, 4));
            const auto height = big_endian(data.substr(4, 4));
            if (!width || !height || width > max_dimension || height > max_dimension) {
                throw InvalidCover("Cover dimensions must be between 1 and 2048 pixels on each side.");
            }
        }
        if (type == "acTL" || type == "fcTL" || type == "fdAT") throw InvalidCover("Choose a still PNG. Animated PNGs are unsupported.");
        const bool known = first || type == "PLTE" || type == "tRNS" || type == "IDAT" || type == "IEND";
        if (!known && type.front() <= 'Z') break;
        if (type == "IDAT") {
            if (idat_ended) break;
            idat = true;
        } else if (idat) idat_ended = true;
        if (known) pixels.append(source.substr(offset, length + 12));
        offset += length + 12;
        if (type == "IEND") {
            if (length == 0 && idat && offset == source.size()) return pixels;
            break;
        }
        first = false;
    }
    throw InvalidCover("The PNG is malformed or contains extra data.");
}

struct PngImage {
    png_image value{};
    PngImage() { value.version = PNG_IMAGE_VERSION; }
    ~PngImage() { png_image_free(&value); }
};

bool plain_directory(const std::filesystem::path& directory) {
    std::error_code error;
    return std::filesystem::is_directory(std::filesystem::symlink_status(directory, error));
}

std::vector<png_byte> decode(PngImage& decoder, std::string_view source, std::size_t limit) {
    const auto chunks = pixel_chunks(source, limit);
    auto& image = decoder.value;
    if (!png_image_begin_read_from_memory(&image, chunks.data(), chunks.size()) || image.warning_or_error ||
        image.width > max_dimension || image.height > max_dimension) throw InvalidCover("The PNG could not be decoded.");
    image.format = PNG_FORMAT_RGBA;
    std::vector<png_byte> rgba(PNG_IMAGE_SIZE(image));
    if (!png_image_finish_read(&image, nullptr, rgba.data(), 0, nullptr) || image.warning_or_error) {
        throw InvalidCover("The PNG pixel data is invalid.");
    }
    return rgba;
}

}

void validate_stored_cover(std::string_view png) {
    PngImage decoder;
    decode(decoder, png, max_normalized_size);
}

std::string normalize_cover(std::string_view source) {
    PngImage decoder;
    const auto rgba = decode(decoder, source, max_cover_upload);
    const auto& image = decoder.value;
    PngImage encoder;
    auto& output = encoder.value;
    output.width = image.width;
    output.height = image.height;
    output.format = PNG_FORMAT_RGBA;
    png_alloc_size_t size = 0;
    if (!png_image_write_to_memory(&output, nullptr, &size, 0, rgba.data(), 0, nullptr) || size > max_normalized_size) {
        throw std::runtime_error("Could not size normalized cover");
    }
    std::string png(size, '\0');
    if (!png_image_write_to_memory(&output, png.data(), &size, 0, rgba.data(), 0, nullptr)) {
        throw std::runtime_error("Could not write normalized cover");
    }
    png.resize(size);
    return png;
}

std::optional<std::string> read_cover(const std::filesystem::path& root, std::string_view token) {
    if (!auth::valid_token(token) || !plain_directory(root) || !plain_directory(root / token)) return std::nullopt;
    const auto file = root / token / "cover.png";
    std::error_code error;
    if (!std::filesystem::is_regular_file(std::filesystem::symlink_status(file, error))) return std::nullopt;
    const auto size = std::filesystem::file_size(file, error);
    if (error || size < signature.size() || size > max_normalized_size) return std::nullopt;
    std::string png(static_cast<std::size_t>(size), '\0');
    std::ifstream stream(file, std::ios::binary);
    if (!stream.read(png.data(), static_cast<std::streamsize>(png.size())) || !png.starts_with(signature)) return std::nullopt;
    return png;
}

void discard_cover(const std::filesystem::path& root, std::string_view token) noexcept {
    try {
        if (!auth::valid_token(token) || !plain_directory(root) || !plain_directory(root / token)) return;
        std::error_code error;
        std::filesystem::remove(root / token / "cover.png", error);
        if (!error) std::filesystem::remove(root / token, error);
    } catch (...) {
        // Cleanup must not obscure a committed operation or the original failure.
    }
}

StagedCover::StagedCover(const std::filesystem::path& root, std::string_view png)
    : root_(root), token_(auth::new_session_token()) {
    std::filesystem::create_directories(root_);
    if (!plain_directory(root_) || !std::filesystem::create_directory(root_ / token_)) {
        throw std::runtime_error("Could not create a private cover slot");
    }
    try {
        std::ofstream stream(root_ / token_ / "cover.png", std::ios::binary);
        stream.exceptions(std::ios::failbit | std::ios::badbit);
        stream.write(png.data(), static_cast<std::streamsize>(png.size()));
        stream.close();
    } catch (...) {
        discard_cover(root_, token_);
        throw;
    }
}

StagedCover::~StagedCover() { if (!keep_) discard_cover(root_, token_); }

}
