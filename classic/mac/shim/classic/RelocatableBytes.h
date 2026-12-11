// RelocatableBytes: a byte array kept in a relocatable Memory Manager block (a handle) instead of a fixed one, for
// the small-memory build's mono surfaces and bitmaps (verity/gfx/PixelBuffer.h). The Memory Manager may move it to
// gather free memory into one piece when a block is asked for, so the large ones never split the heap the way
// fixed blocks do. Its address is read again at every use (data()); nothing may keep one across a call that can
// allocate memory. classic/docs/DEVIATIONS.md, "Memory".
#pragma once

#include <cstddef>
#include <cstdint>

namespace classic {

class RelocatableBytes {
public:
    RelocatableBytes() = default;
    ~RelocatableBytes();
    RelocatableBytes(const RelocatableBytes& other);
    RelocatableBytes& operator=(const RelocatableBytes& other);
    RelocatableBytes(RelocatableBytes&& other) noexcept : handle_(other.handle_), size_(other.size_)
    {
        other.handle_ = nullptr;
        other.size_ = 0;
    }
    RelocatableBytes& operator=(RelocatableBytes&& other) noexcept;

    // `size` bytes of `value` (std::bad_alloc when there is no room).
    void assign(std::size_t size, std::uint8_t value);
    std::uint8_t* data() const { return handle_ ? *handle_ : nullptr; }
    std::size_t size() const { return size_; }

private:
    std::uint8_t** handle_ = nullptr;
    std::size_t size_ = 0;
};

} // namespace classic
