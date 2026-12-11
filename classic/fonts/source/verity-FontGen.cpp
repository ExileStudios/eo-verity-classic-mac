// Asset step: takes the client's fonts from GDI on this machine and writes them as .eofont files
// (platform/include/verity/text/FontLibrary.h has the format, docs/client/SEMANTICS.md #18 the reasoning).
//
// Every glyph is drawn by GDI itself into a memory DIB through a TFont-equivalent LOGFONT (height
// -MulDiv(size, 96, 72), default charset, the TextQuality setting as lfQuality); no window is created.
//
// Usage: verity_fontgen <output folder> [nonantialiased|antialiased|cleartype] [--font-file FILE]...
//                       [--face NAME=SUBSTITUTE]...
//
// By default the faces are the client's own, as installed on this machine (the original's pixels). The release
// packages draw them from freely licensed fonts instead (tools/release/Fonts.cpp): --font-file loads a font file for
// this process only (AddFontResourceEx, FR_PRIVATE; nothing is installed), and --face NAME=SUBSTITUTE draws the
// client's face NAME with SUBSTITUTE, writing it under NAME. A substitute GDI does not resolve to is an error.
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <string>
#include <vector>

namespace {

constexpr int kScreenDpi = 96; // Screen.PixelsPerInch on the original machine
constexpr int kPointsPerInch = 72;
constexpr int kFirstSize = 7; // the client sets 7, 8, 9, 10, 16 and 20 pt; the whole range is cheap
constexpr int kLastSize = 20;
constexpr int kMargin = 16; // room for ink left of the pen and right of the advance
constexpr std::uint32_t kFormatVersion = 1;
constexpr int kCharacterCount = 256;

const char* const kFaces[] = {"MS Sans Serif", "Arial"};

struct Quality {
    const char* name;
    BYTE value;
};
constexpr Quality kQualities[] = {
    {"nonantialiased", NONANTIALIASED_QUALITY},
    {"antialiased", ANTIALIASED_QUALITY},
    {"cleartype", CLEARTYPE_QUALITY},
};

// A top-down 32-bit DIB selected into a memory DC, white ink on black.
class Canvas {
public:
    Canvas(int width, int height) : width_(width), height_(height)
    {
        dc_ = CreateCompatibleDC(nullptr);
        BITMAPINFO info{};
        info.bmiHeader.biSize = sizeof(info.bmiHeader);
        info.bmiHeader.biWidth = width;
        info.bmiHeader.biHeight = -height;
        info.bmiHeader.biPlanes = 1;
        info.bmiHeader.biBitCount = 32;
        info.bmiHeader.biCompression = BI_RGB;
        void* bits = nullptr;
        bitmap_ = CreateDIBSection(dc_, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
        bits_ = static_cast<std::uint32_t*>(bits);
        old_bitmap_ = SelectObject(dc_, bitmap_);
        SetBkMode(dc_, TRANSPARENT);
        SetTextColor(dc_, RGB(255, 255, 255));
        SetTextAlign(dc_, TA_TOP | TA_LEFT | TA_NOUPDATECP);
    }
    ~Canvas()
    {
        SelectObject(dc_, old_bitmap_);
        DeleteObject(bitmap_);
        DeleteDC(dc_);
    }
    Canvas(const Canvas&) = delete;
    Canvas& operator=(const Canvas&) = delete;

    HDC dc() const { return dc_; }
    void Clear()
    {
        GdiFlush();
        std::memset(bits_, 0, static_cast<std::size_t>(width_) * static_cast<std::size_t>(height_) * 4);
    }
    // Ink at a pixel: the channel average (equal channels unless the quality is ClearType).
    std::uint8_t Coverage(int x, int y) const
    {
        const std::uint32_t pixel =
            bits_[static_cast<std::size_t>(y) * static_cast<std::size_t>(width_) + static_cast<std::size_t>(x)];
        const unsigned sum = (pixel & 0xFFU) + ((pixel >> 8) & 0xFFU) + ((pixel >> 16) & 0xFFU);
        return static_cast<std::uint8_t>((sum + 1) / 3);
    }
    int width() const { return width_; }
    int height() const { return height_; }

private:
    int width_;
    int height_;
    HDC dc_ = nullptr;
    HBITMAP bitmap_ = nullptr;
    HGDIOBJ old_bitmap_ = nullptr;
    std::uint32_t* bits_ = nullptr;
};

HFONT MakeFont(const char* face, int size, bool bold, bool underline, BYTE quality)
{
    LOGFONTA font{};
    font.lfHeight = -MulDiv(size, kScreenDpi, kPointsPerInch);
    font.lfWeight = bold ? FW_BOLD : FW_NORMAL;
    font.lfUnderline = underline ? TRUE : FALSE;
    font.lfCharSet = DEFAULT_CHARSET;
    font.lfOutPrecision = OUT_DEFAULT_PRECIS;
    font.lfClipPrecision = CLIP_DEFAULT_PRECIS;
    font.lfQuality = quality;
    font.lfPitchAndFamily = DEFAULT_PITCH;
    std::strncpy(font.lfFaceName, face, LF_FACESIZE - 1);
    return CreateFontIndirectA(&font);
}

int Extent(HDC dc, const char* text, int length)
{
    SIZE size{};
    GetTextExtentPoint32A(dc, text, length, &size);
    return size.cx;
}

// The control characters: 0-31 and 127 (DEL).
bool IsControl(int character)
{
    return character < 32 || character == 127;
}

// A character's pen advance without the once-per-string overhang.
//
// A text extent (extent of two minus extent of one) for every character but the controls. For those, Windows
// answers a text extent from its text processing, which can answer differently from one run to the next on the
// same machine (0, a narrow width, or the missing glyph's), so their advance comes from the font's own tables: a
// TrueType font maps the character through its cmap and takes that glyph's advance at this size (glyph 0, the
// missing glyph, when the cmap does not map it); a raster font's width table gives a character outside its range
// its default character's width, with GDI's emboldening pixel in it as in every other bold advance.
//
// The five bytes Windows-1252 leaves undefined (0x81, 0x8D, 0x8F, 0x90, 0x9D) keep their text extent of 0, which
// every run so far has given; the font's tables would give them the missing glyph's width.
int Advance(HDC dc, int character, bool raster)
{
    const char text[2] = {static_cast<char>(character), static_cast<char>(character)};
    if (!IsControl(character))
        return Extent(dc, text, 2) - Extent(dc, text, 1);
    if (raster) {
        INT width = 0;
        GetCharWidth32A(dc, static_cast<UINT>(character), static_cast<UINT>(character), &width);
        return width;
    }
    WORD glyph = 0;
    if (GetGlyphIndicesA(dc, text, 1, &glyph, GGI_MARK_NONEXISTING_GLYPHS) != 1 || glyph == 0xFFFF)
        glyph = 0;
    ABC abc{};
    GetCharABCWidthsI(dc, glyph, 1, nullptr, &abc);
    return abc.abcA + static_cast<int>(abc.abcB) + abc.abcC;
}

class Writer {
public:
    void Bytes(const void* data, std::size_t count)
    {
        const auto* bytes = static_cast<const std::uint8_t*>(data);
        out_.insert(out_.end(), bytes, bytes + count);
    }
    void Int(int value)
    {
        const auto bits = static_cast<std::uint32_t>(value);
        const std::uint8_t b[4] = {static_cast<std::uint8_t>(bits), static_cast<std::uint8_t>(bits >> 8),
                                   static_cast<std::uint8_t>(bits >> 16), static_cast<std::uint8_t>(bits >> 24)};
        Bytes(b, sizeof(b));
    }
    const std::vector<std::uint8_t>& bytes() const { return out_; }

private:
    std::vector<std::uint8_t> out_;
};

// The rows GDI's underline covers: drawn under a space, so only the underline has ink.
void Underline(const char* face, int size, bool bold, BYTE quality, int height, int& top, int& thickness)
{
    Canvas canvas(64, height);
    HFONT font = MakeFont(face, size, bold, true, quality);
    HGDIOBJ old = SelectObject(canvas.dc(), font);
    canvas.Clear();
    TextOutA(canvas.dc(), 0, 0, "   ", 3);
    GdiFlush();
    SelectObject(canvas.dc(), old);
    DeleteObject(font);
    top = -1;
    thickness = 0;
    for (int y = 0; y < height; ++y)
        if (canvas.Coverage(1, y) != 0) {
            if (top < 0)
                top = y;
            thickness = y - top + 1;
        }
    if (top < 0) {
        top = height - 1;
        thickness = 1;
    }
}

// `name` is the client's face, written in the file; `face` the one GDI draws it with (the same, or a substitute,
// which must resolve exactly).
bool WriteFace(const std::filesystem::path& folder, const char* name, const char* face, int size, bool bold,
               BYTE quality, bool& raster)
{
    const bool substituted = std::strcmp(name, face) != 0;
    HFONT font = MakeFont(face, size, bold, false, quality);
    Canvas probe(1, 1);
    HGDIOBJ old = SelectObject(probe.dc(), font);
    TEXTMETRICA metrics{};
    GetTextMetricsA(probe.dc(), &metrics);
    char actual[LF_FACESIZE] = {};
    GetTextFaceA(probe.dc(), LF_FACESIZE, actual);
    raster = (metrics.tmPitchAndFamily & (TMPF_VECTOR | TMPF_TRUETYPE)) == 0;
    if (_stricmp(actual, face) != 0) {
        std::fprintf(stderr, "%s: %s %d pt resolves to %s\n", substituted ? "error" : "note", face, size, actual);
        if (substituted) {
            SelectObject(probe.dc(), old);
            DeleteObject(font);
            return false;
        }
    }

    std::vector<int> advances(kCharacterCount);
    for (int c = 0; c < kCharacterCount; ++c)
        advances[static_cast<std::size_t>(c)] = Advance(probe.dc(), c, raster);
    SelectObject(probe.dc(), old);

    int max_advance = 0;
    for (const int a : advances)
        max_advance = std::max(max_advance, a);
    Canvas canvas(max_advance + 2 * kMargin + metrics.tmOverhang, metrics.tmHeight);
    old = SelectObject(canvas.dc(), font);

    Writer out;
    out.Bytes("EOFN", 4);
    out.Int(static_cast<int>(kFormatVersion));
    const auto name_length = static_cast<std::uint8_t>(std::strlen(name));
    out.Bytes(&name_length, 1);
    out.Bytes(name, name_length);
    out.Int(size);
    const std::uint8_t bold_byte = bold ? 1 : 0;
    out.Bytes(&bold_byte, 1);
    int underline_top = 0;
    int underline_thickness = 1;
    Underline(face, size, bold, quality, metrics.tmHeight, underline_top, underline_thickness);
    out.Int(metrics.tmHeight);
    out.Int(metrics.tmAscent);
    out.Int(underline_top);
    out.Int(underline_thickness);
    out.Int(metrics.tmOverhang);

    for (int c = 0; c < kCharacterCount; ++c) {
        canvas.Clear();
        const char character = static_cast<char>(c);
        TextOutA(canvas.dc(), kMargin, 0, &character, 1);
        GdiFlush();
        int first = canvas.width();
        int last = -1;
        for (int x = 0; x < canvas.width(); ++x)
            for (int y = 0; y < canvas.height(); ++y)
                if (canvas.Coverage(x, y) != 0) {
                    first = std::min(first, x);
                    last = std::max(last, x);
                }
        const int width = last < first ? 0 : last - first + 1;
        out.Int(advances[static_cast<std::size_t>(c)]);
        out.Int(width == 0 ? 0 : first - kMargin);
        out.Int(width);
        out.Int(width == 0 ? 0 : canvas.height());
        for (int y = 0; width != 0 && y < canvas.height(); ++y)
            for (int x = first; x <= last; ++x) {
                const std::uint8_t value = canvas.Coverage(x, y);
                out.Bytes(&value, 1);
            }
    }
    SelectObject(canvas.dc(), old);
    DeleteObject(font);

    std::string file_name = name;
    for (char& ch : file_name)
        if (ch == ' ')
            ch = '_';
    file_name += "-" + std::to_string(size) + (bold ? "-bold" : "") + ".eofont";
    std::ofstream file(folder / file_name, std::ios::binary);
    file.write(reinterpret_cast<const char*>(out.bytes().data()), static_cast<std::streamsize>(out.bytes().size()));
    return static_cast<bool>(file);
}

} // namespace

int main(int argc, char** argv)
{
    const char* const usage = "usage: verity_fontgen <output folder> [nonantialiased|antialiased|cleartype] "
                              "[--font-file FILE]... [--face NAME=SUBSTITUTE]...\n";
    if (argc < 2) {
        std::fprintf(stderr, "%s", usage);
        return 2;
    }
    std::string quality_name = "nonantialiased";
    std::map<std::string, std::string> substitutes;
    for (int i = 2; i < argc; ++i) {
        const std::string arg = argv[i];
        if ((arg == "--font-file" || arg == "--face") && i + 1 < argc) {
            const std::string value = argv[++i];
            if (arg == "--font-file") {
                const std::wstring path = std::filesystem::path(value).wstring();
                if (AddFontResourceExW(path.c_str(), FR_PRIVATE, nullptr) == 0) {
                    std::fprintf(stderr, "cannot load the font file %s\n", value.c_str());
                    return 1;
                }
            } else {
                const auto equals = value.find('=');
                if (equals == std::string::npos || equals == 0 || equals + 1 == value.size()) {
                    std::fprintf(stderr, "--face wants NAME=SUBSTITUTE, not %s\n", value.c_str());
                    return 2;
                }
                substitutes[value.substr(0, equals)] = value.substr(equals + 1);
            }
        } else if (i == 2 && arg.rfind("--", 0) != 0) {
            quality_name = arg;
        } else {
            std::fprintf(stderr, "%s", usage);
            return 2;
        }
    }
    const Quality* quality = nullptr;
    for (const Quality& q : kQualities)
        if (quality_name == q.name)
            quality = &q;
    if (!quality) {
        std::fprintf(stderr, "unknown TextQuality %s\n", quality_name.c_str());
        return 2;
    }
    const std::filesystem::path folder = argv[1];
    std::filesystem::create_directories(folder);
    int written = 0;
    for (const char* name : kFaces) {
        const auto substitute = substitutes.find(name);
        const char* face = substitute == substitutes.end() ? name : substitute->second.c_str();
        for (int size = kFirstSize; size <= kLastSize; ++size)
            for (const bool bold : {false, true}) {
                bool raster = false;
                if (!WriteFace(folder, name, face, size, bold, quality->value, raster)) {
                    std::fprintf(stderr, "cannot write %s %d\n", name, size);
                    return 1;
                }
                if (size == kFirstSize && !bold)
                    std::printf("%s: %s%s%s\n", name, raster ? "raster" : "TrueType/vector",
                                face == name ? "" : ", drawn with ", face == name ? "" : face);
                ++written;
            }
    }
    std::printf("%d faces written to %s (TextQuality %s)\n", written, folder.string().c_str(), quality->name);
    return 0;
}
