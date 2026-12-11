// Test runs on the small-memory build (VERITY_TRACE with VERITY_SMALL_MEMORY): every block of 16 KB or more is
// noted with the code addresses found on the stack when it was asked for, so a heap census (TraceLargeBlocks) can
// say what takes the large blocks. The game's blocks come from operator new (platform Heap.cpp), which asks calloc;
// MacEntry.cpp's calloc wrap calls NoteLarge, and the free wrap here forgets a block. Code addresses are given as a
// CODE resource and an offset into it, which the linker's map turns into functions.
#include <Resources.h>

#include <cstdio>
#include <cstdint>
#include <cstdlib>
#include <string>

#include "MacHost.h"

namespace {

constexpr int kSlots = 96;
constexpr int kCallers = 8;

struct Noted {
    void* block;
    std::size_t size;
    std::uint32_t callers[kCallers];
};
Noted g_noted[kSlots];

struct Segment {
    short id;
    std::uint32_t base;
    std::uint32_t size;
};

// The CODE resources in memory.
int LoadedSegments(Segment* segments, int most)
{
    int count = 0;
    SetResLoad(false);
    const short resources = Count1Resources('CODE');
    for (short index = 1; index <= resources && count < most; ++index) {
        Handle segment = Get1IndResource('CODE', index);
        if (segment == nullptr || *segment == nullptr)
            continue;
        short id;
        ResType type;
        Str255 name;
        GetResInfo(segment, &id, &type, name);
        segments[count++] = {id, reinterpret_cast<std::uint32_t>(StripAddress(*segment)) & 0x00FFFFFF,
                             static_cast<std::uint32_t>(GetHandleSize(segment))};
    }
    SetResLoad(true);
    return count;
}

// A code address as its CODE resource id (top byte) and offset, worked out when the block is asked for: segments
// move and unload, so an address kept until the census would be read against the wrong one.
std::uint32_t Located(const Segment& segment, std::uint32_t address)
{
    return static_cast<std::uint32_t>(segment.id) << 24 | (address - segment.base);
}

int SegmentOf(const Segment* segments, int count, std::uint32_t address)
{
    for (int i = 0; i < count; ++i)
        if (address >= segments[i].base && address < segments[i].base + segments[i].size)
            return i;
    return -1;
}

} // namespace

extern "C" void __real_free(void* block);
extern "C" void __wrap_free(void* block)
{
    if (block != nullptr)
        for (Noted& slot : g_noted)
            if (slot.block == block) {
                slot.block = nullptr;
                break;
            }
    __real_free(block);
}

namespace verity::classic {

void NoteLarge(void* block, std::size_t size)
{
    Noted* free_slot = nullptr;
    for (Noted& slot : g_noted)
        if (slot.block == nullptr) {
            free_slot = &slot;
            break;
        }
    if (free_slot == nullptr)
        return;
    *free_slot = {block, size, {}};
    Segment segments[24];
    const int segment_count = LoadedSegments(segments, 24);
#if defined(VERITY_TRACE_FRAMES)
    // A build with frame pointers (-fno-omit-frame-pointer): the chain of frames, each a saved A6 and the return
    // address above it.
    const auto* frame = static_cast<const std::uint32_t*>(__builtin_frame_address(0));
    for (int found = 0; frame != nullptr && found < kCallers; ++found) {
        const std::uint32_t value = frame[1] & 0x00FFFFFF;
        const int segment = SegmentOf(segments, segment_count, value);
        if (segment < 0)
            break;
        free_slot->callers[found] = Located(segments[segment], value);
        frame = reinterpret_cast<const std::uint32_t*>(frame[0] & 0x00FFFFFF);
    }
#else
    // The stack above this frame: the first return addresses into code (operator new's own among them).
    volatile std::uint32_t here = 0;
    const auto* stack = reinterpret_cast<const volatile std::uint8_t*>(&here);
    int found = 0;
    for (int offset = 0; offset < 4096 && found < kCallers; offset += 2) {
        std::uint32_t value = 0;
        for (int b = 0; b < 4; ++b)
            value = value << 8 | stack[offset + b];
        value &= 0x00FFFFFF;
        const int segment = (value & 1) ? -1 : SegmentOf(segments, segment_count, value);
        if (segment >= 0 && value - segments[segment].base >= 8)
            free_slot->callers[found++] = Located(segments[segment], value);
    }
#endif
}

// The live blocks of 16 KB or more: their size, and the code addresses (CODE id + offset) that asked for them.
void TraceLargeBlocks()
{
    for (const Noted& slot : g_noted) {
        if (slot.block == nullptr)
            continue;
        std::string line = "large: " + std::to_string(slot.size / 1024) + " KB from";
        for (std::uint32_t caller : slot.callers) {
            if (caller == 0)
                break;
            char item[24];
            std::snprintf(item, sizeof item, " %u+%lx", static_cast<unsigned>(caller >> 24),
                          static_cast<unsigned long>(caller & 0xFFFFFF));
            line += item;
        }
        Trace(line);
    }
}

} // namespace verity::classic
