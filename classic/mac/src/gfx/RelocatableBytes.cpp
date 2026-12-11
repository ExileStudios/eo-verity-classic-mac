// classic::RelocatableBytes (shim/classic/RelocatableBytes.h): a byte array in a Memory Manager handle.
#include <classic/RelocatableBytes.h>

#include <Memory.h>

#include <cstring>
#include <new>

namespace classic {

namespace {
// As operator new does: a request the heap cannot meet calls the new handler (the small-memory build's cushion,
// MacHost.cpp) and asks again, and throws only when there is none.
std::uint8_t** NewBlock(std::size_t size)
{
    for (;;) {
        if (Handle handle = NewHandle(static_cast<Size>(size)))
            return reinterpret_cast<std::uint8_t**>(handle);
        const std::new_handler handler = std::get_new_handler();
        if (!handler)
            throw std::bad_alloc();
        handler();
    }
}
} // namespace

RelocatableBytes::~RelocatableBytes()
{
    if (handle_)
        DisposeHandle(reinterpret_cast<Handle>(handle_));
}

RelocatableBytes::RelocatableBytes(const RelocatableBytes& other) : size_(other.size_)
{
    if (other.handle_) {
        handle_ = NewBlock(size_);
        std::memcpy(*handle_, *other.handle_, size_);
    }
}

RelocatableBytes& RelocatableBytes::operator=(const RelocatableBytes& other)
{
    if (this != &other) {
        RelocatableBytes copy(other);
        *this = static_cast<RelocatableBytes&&>(copy);
    }
    return *this;
}

RelocatableBytes& RelocatableBytes::operator=(RelocatableBytes&& other) noexcept
{
    if (this != &other) {
        if (handle_)
            DisposeHandle(reinterpret_cast<Handle>(handle_));
        handle_ = other.handle_;
        size_ = other.size_;
        other.handle_ = nullptr;
        other.size_ = 0;
    }
    return *this;
}

void RelocatableBytes::assign(std::size_t size, std::uint8_t value)
{
    if (handle_ == nullptr || size != size_) {
        std::uint8_t** handle = NewBlock(size);
        if (handle_)
            DisposeHandle(reinterpret_cast<Handle>(handle_));
        handle_ = handle;
        size_ = size;
    }
    std::memset(*handle_, value, size_);
}

} // namespace classic
