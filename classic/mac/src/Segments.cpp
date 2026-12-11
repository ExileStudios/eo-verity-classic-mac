#include "Segments.h"

#include <Memory.h>
#include <OSUtils.h>
#include <Resources.h>
#include <SegLoad.h>

#include <cstdint>
#include <cstring>

#if defined(VERITY_TRACE)
#include "MacHost.h"

#include <cstdio>
#include <string>

extern "C" std::uint8_t _sdata; // the start of the globals (Retro68's link script)
#endif

namespace verity::classic {

namespace {

// Whether the segment named `name` (segments.map) may be unloaded. A segment's code moves when it is purged and
// loaded again, and a pointer the program kept to a function in it then leads into freed memory: Retro68 routes
// calls and the data's code pointers (vtables) through the jump table, but an address taken inside a segment (a
// callback, a std::function's handlers) points into the segment itself. On the SE, unloading every segment ended
// in "unimplemented trap" once the map's loading needed the room (and so did unloading the start-up segment: the
// form's generated code binds its events with std::functions made there). Only segments nothing keeps such a
// pointer into are unloaded: the C++ library's streams, locales and demangler.
bool Unloadable(ConstStr255Param name)
{
    static const char* const kNames[] = {"libstdc++ streams and locales", "libstdc++ locale", "libstdc++ locale-inst",
                                         "libstdc++ wlocale-inst", "libstdc++ cp-demangle"};
    for (const char* candidate : kNames) {
        const std::size_t length = std::strlen(candidate);
        if (name[0] == length && std::memcmp(name + 1, candidate, length) == 0)
            return true;
    }
    return false;
}

} // namespace

void UnloadPhaseSegments()
{
#if !defined(__powerpc__) && !defined(__ppc__)
    // Retro68's CODE resources: a 40-byte header whose far jump table entries start at A5 + 32 + farEntryOffset
    // (libretrocrt's MultiSegApp.c). A loaded segment's entries are JMPs (0x4EF9) tagged with the segment's id;
    // Retro68's UnloadSeg takes the address of any one of them and turns them all back into loader calls.
    constexpr std::uint16_t kJmp = 0x4EF9;
    std::uint8_t* const a5 = reinterpret_cast<std::uint8_t*>(SetCurrentA5());
    SetResLoad(false);
    const short count = Count1Resources('CODE');
    for (short index = 1; index <= count; ++index) {
        Handle segment = Get1IndResource('CODE', index);
        if (segment == nullptr || *segment == nullptr || (HGetState(segment) & 0x80) == 0)
            continue; // not loaded, or already unloaded
        short id;
        ResType type;
        Str255 name;
        GetResInfo(segment, &id, &type, name);
        if (id <= 2 || !Unloadable(name))
            continue; // the jump table, the runtime, Main, and segments a stored pointer may reach
        const std::uint8_t* header = reinterpret_cast<const std::uint8_t*>(StripAddress(*segment));
        std::uint32_t far_offset;
        std::uint32_t far_count;
        std::memcpy(&far_offset, header + 12, sizeof far_offset);
        std::memcpy(&far_count, header + 16, sizeof far_count);
        std::uint8_t* entry = a5 + 32 + far_offset;
        for (std::uint32_t i = 0; i < far_count; ++i, entry += 8) {
            std::int16_t entry_id;
            std::uint16_t opcode;
            std::memcpy(&entry_id, entry, sizeof entry_id);
            std::memcpy(&opcode, entry + 2, sizeof opcode);
            if (opcode == kJmp && entry_id == id) {
                UnloadSeg(entry + 2);
                break;
            }
        }
    }
    SetResLoad(true);
#endif
}

#if defined(VERITY_TRACE)
void TraceSegmentPointers()
{
#if !defined(__powerpc__) && !defined(__ppc__)
    // The unloadable segments in memory: their code from `base`, `size` bytes with the 40-byte header.
    struct Loaded {
        short id;
        std::uint32_t base;
        std::uint32_t size;
    };
    Loaded loaded[8];
    int loaded_count = 0;
    SetResLoad(false);
    const short count = Count1Resources('CODE');
    for (short index = 1; index <= count && loaded_count < 8; ++index) {
        Handle segment = Get1IndResource('CODE', index);
        if (segment == nullptr || *segment == nullptr || (HGetState(segment) & 0x80) == 0)
            continue;
        short id;
        ResType type;
        Str255 name;
        GetResInfo(segment, &id, &type, name);
        if (id <= 2 || !Unloadable(name))
            continue;
        loaded[loaded_count++] = {id, reinterpret_cast<std::uint32_t>(StripAddress(*segment)) & 0x00FFFFFF,
                                  static_cast<std::uint32_t>(GetHandleSize(segment))};
    }
    SetResLoad(true);
    if (loaded_count == 0)
        return;
    constexpr int kMaxLines = 16;
    int lines = 0;
    // Every even address from `from` to `to`; `where` and the offset from `origin` say where the pointer is kept,
    // and the trace gives the offset into the segment it points at (past the header: code).
    auto scan = [&](const std::uint8_t* from, const std::uint8_t* to, const char* where, const std::uint8_t* origin) {
        for (const std::uint8_t* p = from; p + 4 <= to && lines < kMaxLines; p += 2) {
            std::uint32_t value;
            std::memcpy(&value, p, sizeof value);
            value &= 0x00FFFFFF;
            const std::uint32_t at = reinterpret_cast<std::uint32_t>(p) & 0x00FFFFFF;
            for (int i = 0; i < loaded_count; ++i) {
                const Loaded& segment = loaded[i];
                if (value < segment.base + 40 || value >= segment.base + segment.size ||
                    (at >= segment.base && at < segment.base + segment.size))
                    continue;
                char line[128];
                std::snprintf(line, sizeof line, "kept: seg %d code+0x%lx at %s%+ld", segment.id,
                              static_cast<unsigned long>(value - segment.base - 40), where,
                              static_cast<long>(p - origin));
                Trace(line);
                ++lines;
            }
        }
    };
    // The heap's blocks in use (a 24-bit zone, as TraceHeapBlocks walks it).
    THz zone = ApplicationZone();
    const auto* block = reinterpret_cast<const std::uint8_t*>(&zone->heapData);
    const auto* const limit = reinterpret_cast<const std::uint8_t*>(zone->bkLim);
    while (block < limit && lines < kMaxLines) {
        std::uint32_t header;
        std::memcpy(&header, block, sizeof header);
        const std::uint32_t size = header & 0x00FFFFFF;
        const unsigned tag = (header >> 30) & 3;
        if (size < 12)
            break;
        if (tag != 0) {
            char where[48];
            std::snprintf(where, sizeof where, "heap %c%lu@%lx", tag == 1 ? 'n' : 'r', static_cast<unsigned long>(size),
                          static_cast<unsigned long>(reinterpret_cast<std::uint32_t>(block) & 0x00FFFFFF));
            scan(block + 8, block + size, where, block + 8);
        }
        block += size;
    }
    // The stack, from here up to its base (CurStackBase), and the globals above it up to the jump table (A5 + 32).
    const std::uint8_t* const stack_base = *reinterpret_cast<const std::uint8_t* const*>(0x908);
    const std::uint8_t here = 0;
    scan(&here, stack_base, "stack", &here);
    scan(stack_base, reinterpret_cast<const std::uint8_t*>(SetCurrentA5()) + 32, "globals(_sdata)", &_sdata);
    if (lines == 0)
        Trace("kept: none");
#endif
}
#endif

} // namespace verity::classic
