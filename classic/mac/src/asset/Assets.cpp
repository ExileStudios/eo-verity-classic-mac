// verity::asset for the classic Mac, in place of platform/src/asset/Assets.cpp. Natively Verity reads a graphics
// library whole (LoadLibraryA, legacy/Win32.cpp): the gfx folder is 127 MB and one file 25 MB, more than a classic
// Mac's partition. Here a .egf is a bitmap library (Assets.h, IsBitmapLibrary), the hook the browser build uses: its
// resource directory is read once, by seeking, and each bitmap the game asks for is read from the disk then. The
// directory walk follows res/PeResources.cpp's (the first language of each integer id). Every other file is read
// whole, its size taken first. docs/DEVIATIONS.md, "Files".
//
// The small-memory build (VERITY_MONO_SURFACES) reads the SE data pack instead where there is one: gfxNNN.e1p beside
// gfxNNN.egf, the library's bitmaps already dithered to 1 bit with their masks (classic/tools/egf1bit.py pack). A
// bitmap comes back as an 'E1B1' blob, which the 1-bit bitmap loader takes as it is (gfx/MonoBitmap.h).
#include <verity/asset/Assets.h>

#include "Lz4.h"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <map>
#include <optional>

namespace verity::asset {

namespace {

// PE/COFF layout (as res/PeResources.cpp).
constexpr std::size_t kDosHeaderSize = 64;
constexpr std::uint16_t kDosMagic = 0x5A4D; // "MZ"
constexpr std::size_t kPeOffsetField = 0x3C;
constexpr std::uint32_t kPeSignature = 0x00004550; // "PE\0\0"
constexpr std::size_t kCoffHeaderSize = 20;
constexpr std::uint16_t kPe32Magic = 0x10B;
constexpr std::uint16_t kPe32PlusMagic = 0x20B;
constexpr std::size_t kPe32DataDirectories = 96;
constexpr std::size_t kPe32PlusDataDirectories = 112;
constexpr std::size_t kResourceDirectoryIndex = 2;
constexpr std::size_t kSectionHeaderSize = 40;
constexpr std::size_t kResourceDirectoryHeaderSize = 16;
constexpr std::size_t kResourceDirectoryEntrySize = 8;
constexpr std::uint32_t kHighBit = 0x80000000U;
constexpr std::size_t kDataEntrySize = 16;
constexpr int kLanguageLevel = 2;
constexpr int kMaxLevel = 3;
constexpr std::uint16_t kResourceTypeBitmap = 2; // RT_BITMAP

std::uint16_t Read16(const std::uint8_t* bytes)
{
    return static_cast<std::uint16_t>(bytes[0] | (bytes[1] << 8));
}

std::uint32_t Read32(const std::uint8_t* bytes)
{
    return static_cast<std::uint32_t>(bytes[0]) | (static_cast<std::uint32_t>(bytes[1]) << 8) |
           (static_cast<std::uint32_t>(bytes[2]) << 16) | (static_cast<std::uint32_t>(bytes[3]) << 24);
}

// A file read at offsets.
class File {
public:
    explicit File(const std::string& path) : file_(std::fopen(path.c_str(), "rb"))
    {
        if (file_ && std::fseek(file_, 0, SEEK_END) == 0) {
            const long size = std::ftell(file_);
            size_ = size > 0 ? static_cast<std::size_t>(size) : 0;
        }
    }
    ~File()
    {
        if (file_)
            std::fclose(file_);
    }
    File(const File&) = delete;
    File& operator=(const File&) = delete;

    bool open() const { return file_ != nullptr; }
    std::size_t size() const { return size_; }

    bool ReadAt(std::size_t offset, std::size_t count, std::uint8_t* out)
    {
        if (!file_ || offset > size_ || count > size_ - offset)
            return false;
        return std::fseek(file_, static_cast<long>(offset), SEEK_SET) == 0 &&
               std::fread(out, 1, count, file_) == count;
    }

private:
    std::FILE* file_;
    std::size_t size_ = 0;
};

// Where each bitmap of a library is in its file.
struct Library {
    struct Bitmap {
        std::uint16_t id;
        std::uint32_t offset;
        std::uint32_t size;
        std::uint16_t width;  // pack bitmaps only
        std::uint16_t height; // pack bitmaps only
    };
    bool valid = false;
    std::vector<Bitmap> bitmaps; // by id
    // The data pack read instead of the library, when there is one. Its index stays on disk (its entries are read
    // as bitmaps are): in memory only the ids, in the index's order, and not even those when they run without a gap
    // from pack_first_id (most libraries), where an id's place is its distance from the first. A library of 4,000
    // bitmaps kept 64 KB of index in memory; the SE ran out of room entering the game.
    std::string pack;
    std::uint16_t pack_first_id = 0;
    std::size_t pack_count = 0;
    std::vector<std::uint16_t> pack_ids; // empty when the ids have no gap
    bool pack_lz4 = false;               // 'E1PZ': each bitmap one LZ4 block, not PackBits rows
};

struct Section {
    std::uint32_t virtual_address;
    std::uint32_t virtual_size;
    std::uint32_t raw_offset;
    std::uint32_t raw_size;
};

class Indexer {
public:
    Indexer(File& file, Library& library) : file_(file), library_(library) {}

    bool Run()
    {
        std::uint8_t dos[kDosHeaderSize];
        if (!file_.ReadAt(0, sizeof dos, dos) || Read16(dos) != kDosMagic)
            return false;
        const std::size_t pe = Read32(dos + kPeOffsetField);
        std::uint8_t coff[4 + kCoffHeaderSize];
        if (!file_.ReadAt(pe, sizeof coff, coff) || Read32(coff) != kPeSignature)
            return false;
        const std::uint16_t section_count = Read16(coff + 4 + 2);
        const std::uint16_t optional_size = Read16(coff + 4 + 16);
        std::vector<std::uint8_t> optional(optional_size);
        if (optional_size < 2 || !file_.ReadAt(pe + sizeof coff, optional_size, optional.data()))
            return false;
        std::size_t directories = 0;
        if (Read16(optional.data()) == kPe32Magic)
            directories = kPe32DataDirectories;
        else if (Read16(optional.data()) == kPe32PlusMagic)
            directories = kPe32PlusDataDirectories;
        else
            return false;
        const std::size_t resource_entry = directories + kResourceDirectoryIndex * 8;
        if (resource_entry + 8 > optional_size)
            return false;
        const std::uint32_t resource_rva = Read32(optional.data() + resource_entry);
        const std::uint32_t resource_size = Read32(optional.data() + resource_entry + 4);
        std::vector<std::uint8_t> table(static_cast<std::size_t>(section_count) * kSectionHeaderSize);
        if (!file_.ReadAt(pe + sizeof coff + optional_size, table.size(), table.data()))
            return false;
        for (std::uint16_t i = 0; i < section_count; ++i) {
            const std::uint8_t* header = table.data() + static_cast<std::size_t>(i) * kSectionHeaderSize;
            sections_.push_back({Read32(header + 12), Read32(header + 8), Read32(header + 20), Read32(header + 16)});
        }
        if (resource_rva == 0 || resource_size == 0 ||
            !RvaToOffset(resource_rva, kResourceDirectoryHeaderSize, resource_offset_))
            return false;
        resource_size_ = std::min<std::size_t>(resource_size, file_.size() - resource_offset_);
#if defined(__powerpc__) || defined(__ppc__)
        // EGF resource directories cluster at the front. Avoid three File Manager seeks per bitmap.
        prefix_.resize(std::min<std::size_t>(resource_size_, 256 * 1024));
        if (!file_.ReadAt(resource_offset_, prefix_.size(), prefix_.data()))
            return false;
#endif
        if (!ReadDirectory(0, 0, 0, 0))
            return false;
        std::stable_sort(library_.bitmaps.begin(), library_.bitmaps.end(),
                         [](const Library::Bitmap& a, const Library::Bitmap& b) { return a.id < b.id; });
        return true;
    }

private:
    bool RvaToOffset(std::uint32_t rva, std::uint32_t size, std::size_t& offset) const
    {
        for (const Section& section : sections_) {
            const std::uint32_t extent = std::max(section.virtual_size, section.raw_size);
            if (rva >= section.virtual_address && rva - section.virtual_address < extent) {
                const std::size_t candidate = section.raw_offset + (rva - section.virtual_address);
                if (candidate + size > file_.size())
                    return false;
                offset = candidate;
                return true;
            }
        }
        return false;
    }

    bool DirectoryBytes(std::size_t offset, std::size_t count, std::uint8_t* out)
    {
#if defined(__powerpc__) || defined(__ppc__)
        if (offset <= prefix_.size() && count <= prefix_.size() - offset) {
            if (count)
                std::memcpy(out, prefix_.data() + offset, count);
            return true;
        }
#endif
        return file_.ReadAt(resource_offset_ + offset, count, out);
    }

    bool ReadDirectory(std::uint32_t directory_offset, int level, std::uint16_t type, std::uint16_t id)
    {
        if (level >= kMaxLevel || directory_offset + kResourceDirectoryHeaderSize > resource_size_)
            return false;
        std::uint8_t header[kResourceDirectoryHeaderSize];
        if (!DirectoryBytes(directory_offset, sizeof header, header))
            return false;
        const std::size_t named = Read16(header + 12);
        const std::size_t ids = Read16(header + 14);
        if (directory_offset + kResourceDirectoryHeaderSize + (named + ids) * kResourceDirectoryEntrySize >
            resource_size_)
            return false;
        const auto entry_count = named + ids;
        const auto entry_bytes = entry_count * kResourceDirectoryEntrySize;
        std::uint8_t single[kResourceDirectoryEntrySize];
        std::vector<std::uint8_t> table;
        if (entry_count > 1)
            table.resize(entry_bytes);
        auto* entries = entry_count > 1 ? table.data() : single;
        if (!DirectoryBytes(directory_offset + kResourceDirectoryHeaderSize, entry_bytes, entries))
            return false;
        for (std::size_t i = named; i < named + ids; ++i) {
            const std::uint8_t* entry = entries + i * kResourceDirectoryEntrySize;
            const auto key = static_cast<std::uint16_t>(Read32(entry) & 0xFFFFU);
            const std::uint32_t target = Read32(entry + 4);
            const bool is_directory = (target & kHighBit) != 0;
            const std::uint32_t offset = target & ~kHighBit;
            if (level < kLanguageLevel) {
                if (!is_directory)
                    return false;
                // Only the bitmaps are kept; the other types' entries are not read.
                if (level == 0 && key != kResourceTypeBitmap)
                    continue;
                if (!ReadDirectory(offset, level + 1, level == 0 ? key : type, level == 1 ? key : id))
                    return false;
            } else {
                if (is_directory || offset + kDataEntrySize > resource_size_)
                    return false;
                std::uint8_t data[kDataEntrySize];
                if (!DirectoryBytes(offset, sizeof data, data))
                    return false;
                const std::uint32_t size = Read32(data + 4);
                std::size_t file_offset = 0;
                if (RvaToOffset(Read32(data), size, file_offset))
                    library_.bitmaps.push_back({id, static_cast<std::uint32_t>(file_offset), size, 0, 0});
                break; // the first language, as FindResource returns for a neutral lookup
            }
        }
        return true;
    }

    File& file_;
    Library& library_;
    std::vector<Section> sections_;
#if defined(__powerpc__) || defined(__ppc__)
    std::vector<std::uint8_t> prefix_;
#endif
    std::size_t resource_offset_ = 0;
    std::size_t resource_size_ = 0;
};

bool EndsWithEgf(const std::string& path)
{
    if (path.size() < 4)
        return false;
    std::string end = path.substr(path.size() - 4);
    std::transform(end.begin(), end.end(), end.begin(), [](char c) { return static_cast<char>(c | 0x20); });
    return end == ".egf";
}

#if defined(VERITY_MONO_SURFACES)
std::uint16_t ReadBig16(const std::uint8_t* bytes)
{
    return static_cast<std::uint16_t>((bytes[0] << 8) | bytes[1]);
}

std::uint32_t ReadBig32(const std::uint8_t* bytes)
{
    return (static_cast<std::uint32_t>(bytes[0]) << 24) | (static_cast<std::uint32_t>(bytes[1]) << 16) |
           (static_cast<std::uint32_t>(bytes[2]) << 8) | static_cast<std::uint32_t>(bytes[3]);
}

constexpr std::size_t kPackEntrySize = 14; // id, width, height (2 each), offset, length (4 each)

constexpr std::size_t kPackHeaderSize = 6;  // 'E1PK' or 'E1PZ', the entry count

// A pack's index ('E1PK' or 'E1PZ', count, then the entries in id order; egf1bit.py's pack_library): the ids, read a
// few hundred entries at a time, kept only when they have gaps (Library::pack_ids).
bool ReadPackIndex(const std::string& pack, Library& library)
{
    File file(pack);
    std::uint8_t header[kPackHeaderSize];
    if (!file.open() || !file.ReadAt(0, sizeof header, header))
        return false;
    const bool lz4 = std::memcmp(header, "E1PZ", 4) == 0;
    if (!lz4 && std::memcmp(header, "E1PK", 4) != 0)
        return false;
    const std::size_t count = ReadBig16(header + 4);
    std::vector<std::uint16_t> ids;
    ids.reserve(count);
    constexpr std::size_t kChunk = 256;
    std::uint8_t entries[kChunk * kPackEntrySize];
    for (std::size_t first = 0; first < count; first += kChunk) {
        const std::size_t n = std::min(kChunk, count - first);
        if (!file.ReadAt(kPackHeaderSize + first * kPackEntrySize, n * kPackEntrySize, entries))
            return false;
        for (std::size_t i = 0; i < n; ++i)
            ids.push_back(ReadBig16(entries + i * kPackEntrySize));
    }
    if (!std::is_sorted(ids.begin(), ids.end()))
        return false; // not the pack format's id order
    library.pack = pack;
    library.pack_lz4 = lz4;
    library.pack_count = count;
    library.pack_first_id = ids.empty() ? 0 : ids.front();
    bool gaps = false;
    for (std::size_t i = 0; i < count && !gaps; ++i)
        gaps = ids[i] != library.pack_first_id + i;
    if (gaps) {
        ids.shrink_to_fit();
        library.pack_ids = std::move(ids);
    }
    return true;
}

struct PackReader {
    const Library* library = nullptr;
    std::optional<File> file;
    static constexpr std::size_t kEntries = 32;
    std::uint8_t entries[kEntries * kPackEntrySize];
    std::size_t first = 0;
    std::size_t count = 0;
};

// Index() owns stable map nodes. Limit open files and cached index pages even on a very large map.
PackReader& Reader(const Library& library)
{
    static PackReader readers[3];
    static unsigned next = 0;
    for (auto& reader : readers)
        if (reader.library == &library)
            return reader;
    auto& reader = readers[next];
    next = (next + 1) % 3;
    reader.file.emplace(library.pack);
    reader.library = reader.file->open() ? &library : nullptr;
    reader.count = 0;
    return reader;
}

bool ReadPackEntry(PackReader& reader, std::uint16_t id, Library::Bitmap& bitmap)
{
    if (!reader.library)
        return false;
    const Library& library = *reader.library;
    std::size_t place = 0;
    if (library.pack_ids.empty()) {
        if (id < library.pack_first_id || id - library.pack_first_id >= library.pack_count)
            return false;
        place = id - library.pack_first_id;
    } else {
        const auto found = std::lower_bound(library.pack_ids.begin(), library.pack_ids.end(), id);
        if (found == library.pack_ids.end() || *found != id)
            return false;
        place = static_cast<std::size_t>(found - library.pack_ids.begin());
    }
    if (place < reader.first || place - reader.first >= reader.count) {
        reader.first = place / PackReader::kEntries * PackReader::kEntries;
        reader.count = 0;
        const auto count = std::min(PackReader::kEntries, library.pack_count - reader.first);
        if (!reader.file->ReadAt(kPackHeaderSize + reader.first * kPackEntrySize, count * kPackEntrySize,
                                 reader.entries))
            return false;
        reader.count = count;
    }
    const auto* entry = reader.entries + (place - reader.first) * kPackEntrySize;
    if (ReadBig16(entry) != id)
        return false;
    bitmap = {id, ReadBig32(entry + 6), ReadBig32(entry + 10), ReadBig16(entry + 2), ReadBig16(entry + 4)};
    return true;
}

// PackBits, as the Toolbox's UnpackBits: one row of `count` bytes from `in`; false if the data runs out.
bool UnpackRow(const std::uint8_t*& in, const std::uint8_t* end, std::uint8_t* out, std::size_t count)
{
    std::size_t done = 0;
    while (done < count) {
        if (in >= end)
            return false;
        const int flag = static_cast<std::int8_t>(*in++);
        if (flag >= 0) {
            const std::size_t length = static_cast<std::size_t>(flag) + 1;
            if (length > count - done || static_cast<std::size_t>(end - in) < length)
                return false;
            std::memcpy(out + done, in, length);
            in += length;
            done += length;
        } else if (flag != -128) {
            const std::size_t length = static_cast<std::size_t>(1 - flag);
            if (length > count - done || in >= end)
                return false;
            std::memset(out + done, *in++, length);
            done += length;
        }
    }
    return true;
}

// A pack bitmap as an 'E1B1' blob: magic, width, height, rowBytes, flags (1: a mask follows), the image rows, the
// mask rows (egf1bit.py's format). In an 'E1PZ' pack the two planes are one LZ4 block; in an 'E1PK' pack, PackBits
// rows.
bool ReadPackBitmap(File& file, const Library::Bitmap& bitmap, bool lz4, std::vector<std::uint8_t>& bytes)
{
    static std::uint8_t scratch[2048];
    std::vector<std::uint8_t> large;
    if (bitmap.size > sizeof scratch)
        large.resize(bitmap.size);
    auto* packed = large.empty() ? scratch : large.data();
    if (!file.ReadAt(bitmap.offset, bitmap.size, packed))
        return false;
    const std::size_t row_bytes = (static_cast<std::size_t>(bitmap.width) + 15) / 16 * 2;
    const std::size_t plane = row_bytes * bitmap.height;
    bytes.assign(12 + 2 * plane, 0);
    std::memcpy(bytes.data(), "E1B1", 4);
    const std::uint16_t header[4] = {bitmap.width, bitmap.height, static_cast<std::uint16_t>(row_bytes), 1};
    for (int i = 0; i < 4; ++i) {
        bytes[4 + 2 * i] = static_cast<std::uint8_t>(header[i] >> 8);
        bytes[5 + 2 * i] = static_cast<std::uint8_t>(header[i] & 0xFF);
    }
    if (lz4)
        return verity::classic::Lz4Decode(packed, bitmap.size, bytes.data() + 12, 2 * plane) == 2 * plane;
    const std::uint8_t* in = packed;
    const std::uint8_t* end = in + bitmap.size;
    for (std::size_t row = 0; row < 2U * bitmap.height; ++row)
        if (!UnpackRow(in, end, bytes.data() + 12 + row * row_bytes, row_bytes))
            return false;
    return true;
}
#endif

// The libraries' indexes, made on first use and kept, as Windows kept a mapped library.
const Library& Index(const std::string& path)
{
    static std::map<std::string, Library> libraries;
    auto found = libraries.find(path);
    if (found != libraries.end())
        return found->second;
    Library& library = libraries[path];
#if defined(VERITY_MONO_SURFACES)
    if (ReadPackIndex(path.substr(0, path.size() - 4) + ".e1p", library)) {
        library.valid = true;
        library.bitmaps.shrink_to_fit();
        return library;
    }
#endif
    File file(path);
    if (file.open()) {
        library.valid = Indexer(file, library).Run();
        if (!library.valid)
            library.bitmaps.clear();
    }
    library.bitmaps.shrink_to_fit();
    return library;
}

} // namespace

bool ReadFile(const std::string& path, std::vector<std::uint8_t>& bytes)
{
    bytes.clear();
    File file(path);
    if (!file.open())
        return false;
    bytes.resize(file.size());
    if (!bytes.empty() && !file.ReadAt(0, bytes.size(), bytes.data())) {
        bytes.clear();
        return false;
    }
    // An 'LZ4F' file (egf1bit.py lz4: the SE's fonts) reads as what it holds.
    if (verity::classic::IsLz4File(bytes.data(), bytes.size())) {
        std::vector<std::uint8_t> decoded(verity::classic::Lz4FileSize(bytes.data()));
        const std::size_t done =
            verity::classic::Lz4Decode(bytes.data() + verity::classic::kLz4FileHeader,
                                       bytes.size() - verity::classic::kLz4FileHeader, decoded.data(), decoded.size());
        if (done != decoded.size()) {
            bytes.clear();
            return false;
        }
        bytes.swap(decoded);
    }
    return true;
}

void StartFetch(const std::string&)
{
}

Fetched TakeFetched(const std::string& path, std::vector<std::uint8_t>& bytes)
{
    return ReadFile(path, bytes) ? Fetched::kHere : Fetched::kFailed;
}

bool IsBitmapLibrary(const std::string& path)
{
    return EndsWithEgf(path) && Index(path).valid;
}

bool ReadBitmap(const std::string& path, std::uint16_t id, std::vector<std::uint8_t>& bytes)
{
    bytes.clear();
    const Library& library = Index(path);
#if defined(VERITY_MONO_SURFACES)
    if (!library.pack.empty()) {
        Library::Bitmap bitmap;
        auto& reader = Reader(library);
        if (!ReadPackEntry(reader, id, bitmap) || !ReadPackBitmap(*reader.file, bitmap, library.pack_lz4, bytes)) {
            bytes.clear();
            return false;
        }
        return true;
    }
#endif
    const auto found =
        std::lower_bound(library.bitmaps.begin(), library.bitmaps.end(), id,
                         [](const Library::Bitmap& bitmap, std::uint16_t key) { return bitmap.id < key; });
    if (found == library.bitmaps.end() || found->id != id)
        return false;
#if defined(__powerpc__) || defined(__ppc__)
    // Index() keeps its map nodes stable. Hold only the most recent libraries open, not all 25 EGF files.
    struct Reader {
        const Library* library = nullptr;
        std::optional<File> file;
    };
    static Reader readers[6];
    static unsigned next = 0;
    auto* reader = std::find_if(std::begin(readers), std::end(readers),
                                [&](const Reader& cached) { return cached.library == &library; });
    if (reader == std::end(readers)) {
        reader = &readers[next];
        next = (next + 1) % std::size(readers);
        reader->file.emplace(path);
        reader->library = reader->file->open() ? &library : nullptr;
    }
    File& file = *reader->file;
#else
    File file(path);
#endif
    bytes.resize(found->size);
    if (!file.ReadAt(found->offset, found->size, bytes.data())) {
        bytes.clear();
        return false;
    }
    return true;
}

void PrefetchBitmaps(const std::string&, const std::vector<std::uint16_t>&)
{
}

void WaitForBitmaps()
{
}

void PrefetchMaps(const std::vector<int>&)
{
}

} // namespace verity::asset
