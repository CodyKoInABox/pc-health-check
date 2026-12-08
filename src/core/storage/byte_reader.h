// Bounds-checked little-endian reads from a byte buffer, for the storage structure parsers.
#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>

namespace pchc::storage {

class ByteReader {
public:
    explicit ByteReader(std::span<const std::uint8_t> bytes) : b_(bytes) {}

    std::size_t size() const { return b_.size(); }
    bool has(std::size_t offset, std::size_t count) const { return offset <= b_.size() && count <= b_.size() - offset; }

    std::optional<std::uint8_t> u8(std::size_t off) const {
        if (!has(off, 1)) return std::nullopt;
        return b_[off];
    }
    std::optional<std::uint16_t> u16(std::size_t off) const {
        if (!has(off, 2)) return std::nullopt;
        return static_cast<std::uint16_t>(b_[off] | (b_[off + 1] << 8));
    }
    std::optional<std::uint32_t> u32(std::size_t off) const {
        if (!has(off, 4)) return std::nullopt;
        return static_cast<std::uint32_t>(*u16(off)) | (static_cast<std::uint32_t>(*u16(off + 2)) << 16);
    }
    std::optional<std::uint64_t> u64(std::size_t off) const {
        if (!has(off, 8)) return std::nullopt;
        return static_cast<std::uint64_t>(*u32(off)) | (static_cast<std::uint64_t>(*u32(off + 4)) << 32);
    }
    std::span<const std::uint8_t> bytes(std::size_t off, std::size_t count) const {
        if (!has(off, count)) return {};
        return b_.subspan(off, count);
    }

private:
    std::span<const std::uint8_t> b_;
};

}  // namespace pchc::storage
