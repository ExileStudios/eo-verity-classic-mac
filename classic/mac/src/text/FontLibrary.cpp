// verity::text's font library for the classic Mac, in place of platform/src/text/FontLibrary.cpp: Verity's code,
// plus faces loaded when the game first asks for them. Natively every .eofont is read at start-up: Verity's 56 faces
// took about 2.9 MB of heap on Mac OS 9, more than an SE has free after its code. Here LoadFile reads only the face's
// header (name, point size, bold) and keeps the path; Find reads the whole face the first time it is asked for, and
// keeps it, so the faces the game draws with are the same, read later. docs/DEVIATIONS.md, "Files". Marked
// "classic:" below.
#include <verity/text/FontLibrary.h>

#include <verity/asset/Assets.h>

#include "../asset/Lz4.h"

#if defined(VERITY_TRACE)
#include "../MacHost.h"
#include <string>
#endif

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <filesystem>

namespace verity::text {

namespace {
constexpr std::size_t kCharacterCount = 256;

constexpr std::uint32_t kFormatVersion = 1;
constexpr int kMaxGlyphSide = 256;

class Reader {
public:
    explicit Reader(std::vector<std::uint8_t> bytes) : bytes_(std::move(bytes)) {}
    bool Bytes(void* out, std::size_t count)
    {
        if (at_ + count > bytes_.size())
            return false;
        std::memcpy(out, bytes_.data() + at_, count);
        at_ += count;
        return true;
    }
    bool Int(int& value)
    {
        std::uint8_t b[4];
        if (!Bytes(b, sizeof(b)))
            return false;
        value = static_cast<int>(static_cast<std::uint32_t>(b[0]) | (static_cast<std::uint32_t>(b[1]) << 8) |
                                 (static_cast<std::uint32_t>(b[2]) << 16) | (static_cast<std::uint32_t>(b[3]) << 24));
        return true;
    }

private:
    std::vector<std::uint8_t> bytes_;
    std::size_t at_ = 0;
};

std::string Lower(std::string text)
{
    std::transform(text.begin(), text.end(), text.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return text;
}

// classic: a face's identity (name, point size, bold), and Verity's whole read of one .eofont split in two: the
// header, then the glyphs.
struct Header {
    std::string name;
    int point_size = 0;
    bool bold = false;
    FaceMetrics metrics;
};

bool ReadHeader(Reader& reader, Header& header)
{
    char magic[4];
    int version = 0;
    std::uint8_t name_length = 0;
    if (!reader.Bytes(magic, sizeof(magic)) || std::memcmp(magic, "EOFN", 4) != 0 || !reader.Int(version) ||
        static_cast<std::uint32_t>(version) != kFormatVersion || !reader.Bytes(&name_length, 1))
        return false;
    header.name.assign(name_length, 0);
    std::uint8_t bold = 0;
    if (!reader.Bytes(header.name.data(), name_length) || !reader.Int(header.point_size) ||
        !reader.Bytes(&bold, 1) || !reader.Int(header.metrics.height) || !reader.Int(header.metrics.ascent) ||
        !reader.Int(header.metrics.underline_top) || !reader.Int(header.metrics.underline_thickness) ||
        !reader.Int(header.metrics.overhang))
        return false;
    header.bold = bold != 0;
    return true;
}

// classic: the faces LoadFile found and Find has not read yet, by (lower-case name, point size, bold).
std::map<std::tuple<std::string, int, bool>, std::string>& Pending()
{
    static std::map<std::tuple<std::string, int, bool>, std::string> pending;
    return pending;
}

// The longest header: magic, version, name length, a 255-byte name, then six ints and the bold byte.
constexpr std::size_t kLongestHeader = 4 + 4 + 1 + 255 + 4 + 1 + 5 * 4;
} // namespace

FontFace::FontFace(FaceMetrics metrics, std::vector<Glyph> glyphs) : metrics_(metrics), glyphs_(std::move(glyphs))
{
    glyphs_.resize(kCharacterCount);
}

int FontFace::Width(const std::string& text) const
{
    if (text.empty())
        return 0;
    int width = metrics_.overhang;
    for (const char c : text)
        width += Get(static_cast<unsigned char>(c)).advance;
    return width;
}

FontLibrary& FontLibrary::Instance()
{
    static FontLibrary library;
    return library;
}

const FontFace* FontLibrary::Find(const std::string& name, int point_size, bool bold) const
{
    const auto key = std::make_tuple(Lower(name), point_size, bold);
    const auto found = faces_.find(key);
    if (found != faces_.end())
        return found->second.get();
    // classic: a face LoadFile only noted is read now, once.
    auto pending = Pending().find(key);
    if (pending == Pending().end())
        return nullptr;
    const std::string path = pending->second;
    Pending().erase(pending);
    std::vector<std::uint8_t> bytes;
    if (!verity::asset::ReadFile(path, bytes))
        return nullptr;
    Reader reader(std::move(bytes));
    Header header;
    if (!ReadHeader(reader, header))
        return nullptr;
    std::vector<Glyph> glyphs(kCharacterCount);
    for (Glyph& glyph : glyphs) {
        if (!reader.Int(glyph.advance) || !reader.Int(glyph.left) || !reader.Int(glyph.width) ||
            !reader.Int(glyph.height) || glyph.width < 0 || glyph.height < 0 || glyph.width > kMaxGlyphSide ||
            glyph.height > kMaxGlyphSide)
            return nullptr;
        glyph.coverage.resize(static_cast<std::size_t>(glyph.width) * static_cast<std::size_t>(glyph.height));
        if (!reader.Bytes(glyph.coverage.data(), glyph.coverage.size()))
            return nullptr;
    }
    auto& library = const_cast<FontLibrary&>(*this); // the faces read so far are a cache, not the library's state
    library.Add(header.name, header.point_size, header.bold,
                std::make_unique<FontFace>(header.metrics, std::move(glyphs)));
#if defined(VERITY_TRACE)
    // Test runs: every face read so far, on one line (which faces the SE's data needs).
    static std::string read_faces;
    read_faces += " " + header.name + "-" + std::to_string(header.point_size) + (header.bold ? "b" : "");
    ::verity::classic::Trace("fonts:" + read_faces);
#endif
    return Find(name, point_size, bold);
}

void FontLibrary::Add(const std::string& name, int point_size, bool bold, std::unique_ptr<FontFace> face)
{
    faces_[{Lower(name), point_size, bold}] = std::move(face);
}

bool FontLibrary::LoadFile(const std::string& path)
{
    // classic: the header only; the glyphs are read when Find first asks for the face.
    std::FILE* file = std::fopen(path.c_str(), "rb");
    if (!file)
        return false;
    std::vector<std::uint8_t> bytes(2 * kLongestHeader);
    bytes.resize(std::fread(bytes.data(), 1, bytes.size(), file));
    std::fclose(file);
    // classic: an 'LZ4F' face (the SE's compact data set) gives its header from its first bytes.
    if (verity::classic::IsLz4File(bytes.data(), bytes.size())) {
        std::vector<std::uint8_t> header_bytes(kLongestHeader);
        header_bytes.resize(verity::classic::Lz4Decode(bytes.data() + verity::classic::kLz4FileHeader,
                                                       bytes.size() - verity::classic::kLz4FileHeader,
                                                       header_bytes.data(), header_bytes.size()));
        bytes.swap(header_bytes);
    } else if (bytes.size() > kLongestHeader) {
        bytes.resize(kLongestHeader);
    }
    Reader reader(std::move(bytes));
    Header header;
    if (!ReadHeader(reader, header))
        return false;
    const auto key = std::make_tuple(Lower(header.name), header.point_size, header.bold);
    if (faces_.find(key) == faces_.end())
        Pending()[key] = path;
    return true;
}

int FontLibrary::LoadFolder(const std::string& folder)
{
    int loaded = 0;
    std::error_code error;
    for (const auto& entry : std::filesystem::directory_iterator(folder, error))
        if (entry.path().extension() == ".eofont" && LoadFile(entry.path().string()))
            ++loaded;
    return loaded;
}

} // namespace verity::text
