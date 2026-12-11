#include "Fonts.h"

#include "verity/tools/Fingerprint.h"
#include "verity/tools/Process.h"
#include "verity/tools/Text.h"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <map>
#include <optional>
#include <stdexcept>
#include <string_view>

namespace verity::release::fonts {

const Source kWine{"https://snapshot.debian.org/file/7fc476b0a5fa41b929d1d890d7be9fc48caf5979",
                   "fonts-wine_9.0~repack-4_all.deb",
                   "03b60403a2672d070c330e020540041082e03f711b7f6a17ff739e23e58665af"};
const Source kLiberation{"https://snapshot.debian.org/file/e084722a90e16ede89809ae1e6f164e8c52c2978",
                         "fonts-liberation_2.1.5-3_all.deb",
                         "3d5c47480067b9615f6bf9b0eda6eefcab9d837af609827015445e8e759b5b8c"};
const Source kWineSource{"https://snapshot.debian.org/file/51898f70c42a9ba6d9569213369cdef13f040a56",
                         "wine_9.0~repack.orig.tar.xz",
                         "b956a23e00a5083f46c5c5ce0fbb3428460548a55ec1414cc20c6c21c7c8d0a7"};
const Source kWineDebian{"https://snapshot.debian.org/file/53bce4d5ada06f622ebe26ac9eca4b7ebd61607d",
                         "wine_9.0~repack-4.debian.tar.xz",
                         "aeca4b78be3e8e6d36799172d45f99fe5f22f76c9527857bfafad0c57c3dd53d"};

namespace {

using tools::ReadFile;
using tools::WriteFile;

// fonts/NAME: each file the folder holds verbatim from another project, by its SHA-256. A build that draws the faces
// takes them from the pinned downloads; one that takes the faces from a published Windows tools package takes them
// from its fonts/. LICENSE-Wine-fonts.txt is the LGPL 2.1's text as www.gnu.org/licenses/old-licenses/lgpl-2.1.txt
// serves it, kept in the repository (tools/release/lgpl-2.1.txt) so that no build depends on that site.
constexpr std::pair<const char*, const char*> kVerbatim[] = {
    {"LICENSE-Wine-fonts.txt", "20e50fe7aae3e56378ebf0417d9de904f55a0e61e4df315333e632a4d3555d95"},
    {"LICENSE-Liberation.txt", "f32df582a2aab128c07b2f7e36e7b928dc5f6bd82657b905c04f91459f9e5cf9"},
    {"source/ms_sans_serif.sfd", "d8cc5e8e93d70478e810b9aa3272006da57e819a063c2b34f5cf92a233b0f3f3"},
    {"source/genttf.ff", "9c5b09bf5d92f3e5b36d82707fd127125ab441901cd858f9518753e75067a2da"},
    {"source/sfnt2fon.c", "be2df7f8b6bc18132504a3fb1b1d3c40ae7e794af1db74bd33763d8adc53b1e8"},
    {"source/sfnt2fon-Makefile.in", "833413192a7549b1a7e5fa1dd28d14c98aa8e2bc63b1d562bef44682fef983ca"},
    {"source/Wine-LICENSE", "51433d87540ee2f30e3cff986e00e1477880002bf993106a13775ed60d4e0af4"},
    {"source/Wine-AUTHORS", "6f3dcc621f6d04aa56c8581319c94a5a35e3114c28344902b384c6d13bc515f0"},
    {"source/debian-fstype.patch", "10388b88ce9dbe53f87954489ab33a43910748fe5ef1d8cbca912c262c4b443c"},
};

// source/NAME: the file in the Wine source package that it is.
constexpr std::pair<const char*, const char*> kWineSources[] = {
    {"ms_sans_serif.sfd", "wine-9.0/fonts/ms_sans_serif.sfd"},
    {"genttf.ff", "wine-9.0/fonts/genttf.ff"},
    {"sfnt2fon.c", "wine-9.0/tools/sfnt2fon/sfnt2fon.c"},
    {"sfnt2fon-Makefile.in", "wine-9.0/tools/sfnt2fon/Makefile.in"},
    {"Wine-LICENSE", "wine-9.0/LICENSE"},
    {"Wine-AUTHORS", "wine-9.0/AUTHORS"},
};
constexpr std::pair<const char*, const char*> kDebianPatch = {"debian-fstype.patch",
                                                              "debian/patches/fixes/fstype.patch"};
// source/NAME: this project's conversion programs, by their path in the repository.
constexpr std::pair<const char*, const char*> kConversion[] = {
    {"verity-Fonts.cpp", "tools/release/Fonts.cpp"},
    {"verity-FontGen.cpp", "client/tools/fontgen/FontGen.cpp"},
};

constexpr std::string_view kOriginalFace{"MS Sans Serif\0", 14};
constexpr std::string_view kRenamedFace{"VS Sans Serif\0", 14};
// The face the client asks for = the free font GDI draws it with.
constexpr const char* kFaces[] = {"MS Sans Serif=VS Sans Serif", "Arial=Liberation Sans"};

constexpr std::string_view kReadme = R"TEXT(The fonts EO Verity's page draws its text with

The original client drew its text with Windows' MS Sans Serif and Arial, which may not be redistributed. These
.eofont files hold the same faces, drawn by Windows' GDI as the original drew them, from freely licensed fonts. The
.eofont format is glyph bitmaps: for each of the 256 Windows-1252 characters, its pixels, its advance and its offset,
and the face's cell (height, ascent, underline). No font program is in this folder.

MS_Sans_Serif-*.eofont
  Made from Wine's MS Sans Serif replacement, sserife.fon, as built by Debian (fonts-wine 9.0~repack-4) from Wine
  9.0's fonts/ms_sans_serif.sfd. Copyright (C) 2004 Huw D M Davies, Dmitry Timoshkov, and the Wine project authors
  (source/Wine-AUTHORS). GNU Lesser General Public License 2.1 or later (LICENSE-Wine-fonts.txt). The corresponding
  source is in source/ (source/README.txt says how it builds).
  Changed by EO Verity on 2026-11-27 (each release build repeats the same steps, tools/release/Fonts.cpp):
  1. In sserife.fon, the face name "MS Sans Serif" was replaced by "VS Sans Serif" in every place it appears (the
     font directory, each of the three strikes and the module description), so that Windows draws this font and not
     an installed MS Sans Serif. Nothing else in the file was changed.
  2. That font was drawn by Windows' GDI (CreateFont, non-antialiased, 96 dpi) at every size from 7 to 20 points,
     regular and bold (bold being GDI's own emboldening of the regular strikes), into .eofont glyph bitmaps for
     Windows-1252 characters 0-255.
  3. Each .eofont records the face name "MS Sans Serif", the name the client asks for, and is named after it.

Arial-*.eofont
  Made from Liberation Sans 2.1.5, LiberationSans-Regular.ttf and LiberationSans-Bold.ttf, as packaged by Debian
  (fonts-liberation 1:2.1.5-3). Digitized data copyright (c) 2010 Google Corporation with Reserved Font Arimo, Tinos
  and Cousine; copyright (c) 2012 Red Hat, Inc. with Reserved Font Name Liberation. SIL Open Font License 1.1
  (LICENSE-Liberation.txt). Source: https://github.com/liberationfonts/liberation-fonts (tag 2.1.5).
  Changed by EO Verity on 2026-11-27 (each release build repeats the same steps, tools/release/Fonts.cpp):
  1. The two fonts were drawn by Windows' GDI (CreateFont, non-antialiased, 96 dpi) at every size from 7 to 20
     points, regular and bold, into .eofont glyph bitmaps for Windows-1252 characters 0-255. The font files
     themselves were not changed.
  2. Each face was then moved into Arial's cell at its size: the glyphs' rows were shifted so their baseline sits at
     Arial's ascent, and the cell's height, ascent, underline row and underline thickness were set to Arial's (as
     Windows reports them for Arial at that size). The glyphs' shapes, advances and left offsets were not changed.
  3. Each .eofont records the face name "Arial", the name the client asks for, and is named after it; none uses the
     Reserved Font Names.

The asset step (verity-assets) copies these files into the site's assets/verity/fonts/.
)TEXT";

constexpr std::string_view kSourceReadme =
    R"TEXT(Corresponding source of MS_Sans_Serif-*.eofont (GNU LGPL 2.1 or later: ../LICENSE-Wine-fonts.txt)

From Debian's wine 9.0~repack-4 source package (snapshot.debian.org: wine_9.0~repack.orig.tar.xz, SHA-256
b956a23e00a5083f46c5c5ce0fbb3428460548a55ec1414cc20c6c21c7c8d0a7, and wine_9.0~repack-4.debian.tar.xz, SHA-256
aeca4b78be3e8e6d36799172d45f99fe5f22f76c9527857bfafad0c57c3dd53d), unchanged:

  ms_sans_serif.sfd     Wine's fonts/ms_sans_serif.sfd (a FontForge bitmap font; its UComments name the .fon files
                        built from it: sserife.fon is "-d 129 13,1252,5 16,1252,7 20,1252,8")
  debian-fstype.patch   Debian's patch debian/patches/fixes/fstype.patch, applied before the build (it sets
                        FSType: 0 in ms_sans_serif.sfd, among other fonts)
  genttf.ff             Wine's fonts/genttf.ff: FontForge turns the .sfd into a bitmap-only TrueType file
  sfnt2fon.c            Wine's tools/sfnt2fon/sfnt2fon.c, with sfnt2fon-Makefile.in: turns that file into
                        sserife.fon (sfnt2fon -q -o sserife.fon ms_sans_serif.ttf -d 129 13,1252,5 16,1252,7
                        20,1252,8)
  Wine-LICENSE          Wine's LICENSE
  Wine-AUTHORS          Wine's AUTHORS, the copyright holders

The rest of Wine's build (configure, tools/makedep.c, include/) is in the same source package.

EO Verity's conversion from sserife.fon to the .eofont files (MIT, the EO Verity licence):

  verity-Fonts.cpp      tools/release/Fonts.cpp: renames the face, runs the drawing program, writes these files
  verity-FontGen.cpp    client/tools/fontgen/FontGen.cpp: the drawing program (Windows GDI)
)TEXT";

std::string PathText(const fs::path& path)
{
    const std::u8string text = path.u8string();
    return std::string(text.begin(), text.end());
}

std::int32_t I32At(std::string_view bytes, std::size_t at)
{
    if (at + 4 > bytes.size()) {
        throw std::runtime_error("the .eofont face is cut short");
    }
    std::uint32_t value = 0;
    for (std::size_t i = 4; i-- > 0;) {
        value = value << 8U | static_cast<unsigned char>(bytes[at + i]);
    }
    return static_cast<std::int32_t>(value);
}

void PutI32(std::string& out, std::int32_t value)
{
    const auto bits = static_cast<std::uint32_t>(value);
    for (unsigned shift = 0; shift < 32; shift += 8) {
        out += static_cast<char>((bits >> shift) & 0xFFU);
    }
}

std::size_t Count(std::int32_t value)
{
    if (value < 0) {
        throw std::runtime_error("the .eofont face has a negative glyph size");
    }
    return static_cast<std::size_t>(value);
}

std::vector<Entry> TarOf(const std::string& xz)
{
    return ReadTar(Unxz(xz));
}

} // namespace

const std::map<std::pair<int, bool>, Cell>& ArialCells()
{
    static const std::map<std::pair<int, bool>, Cell> cells = {
        {{7, false}, {12, 9, 10, 1}},   {{7, true}, {11, 9, 10, 1}},    {{8, false}, {14, 11, 12, 1}},
        {{8, true}, {14, 11, 12, 1}},   {{9, false}, {15, 12, 13, 1}},  {{9, true}, {15, 12, 13, 1}},
        {{10, false}, {16, 13, 14, 1}}, {{10, true}, {16, 13, 14, 1}},  {{11, false}, {17, 14, 16, 1}},
        {{11, true}, {18, 14, 16, 2}},  {{12, false}, {18, 15, 17, 1}}, {{12, true}, {19, 15, 17, 2}},
        {{13, false}, {19, 15, 17, 1}}, {{13, true}, {19, 15, 17, 2}},  {{14, false}, {22, 18, 20, 1}},
        {{14, true}, {22, 18, 20, 2}},  {{15, false}, {23, 19, 21, 1}}, {{15, true}, {24, 19, 21, 2}},
        {{16, false}, {24, 19, 21, 2}}, {{16, true}, {24, 19, 21, 2}},  {{17, false}, {26, 21, 23, 2}},
        {{17, true}, {27, 22, 24, 2}},  {{18, false}, {27, 21, 24, 2}}, {{18, true}, {29, 23, 26, 3}},
        {{19, false}, {28, 23, 26, 2}}, {{19, true}, {30, 24, 27, 3}},  {{20, false}, {32, 26, 29, 2}},
        {{20, true}, {32, 25, 28, 3}},
    };
    return cells;
}

std::string Fetch(const Source& source, const fs::path& cache)
{
    const fs::path path = cache / source.name;
    std::error_code error;
    if (fs::is_regular_file(path, error)) {
        std::string cached = ReadFile(path);
        if (tools::Sha256Hex(cached) == source.sha256) {
            return cached;
        }
    }
    const tools::Environment env = tools::CurrentEnvironment();
    if (!tools::FindProgram("curl", env)) {
        throw std::runtime_error(std::string("curl not found: it downloads ") + source.url);
    }
    fs::create_directories(cache);
    const fs::path partial = cache / (std::string(source.name) + ".part");
    tools::RunOptions options;
    options.environment = &env;
    const tools::ProcessOutput curl = tools::CaptureProcess(
        {"curl", "-fsSL", "--retry", "3", "--max-time", "300", "-o", PathText(partial), source.url}, options);
    if (curl.code != 0) {
        fs::remove(partial, error);
        throw std::runtime_error(std::string(source.url) + ": the download failed (curl " + std::to_string(curl.code) +
                                 "): " + tools::Trim(curl.output));
    }
    std::string data = ReadFile(partial);
    fs::remove(partial, error);
    const std::string digest = tools::Sha256Hex(data);
    if (digest != source.sha256) {
        throw std::runtime_error(std::string(source.url) + ": SHA-256 " + digest + ", expected " + source.sha256);
    }
    WriteFile(path, data);
    return data;
}

std::vector<Entry> DebFiles(std::string_view deb)
{
    std::vector<Entry> members;
    try {
        members = ReadAr(deb);
    } catch (const ArchiveError&) {
        throw std::runtime_error("not a .deb");
    }
    for (const Entry& member : members) {
        if (member.name.rfind("data.tar.xz", 0) == 0) {
            return ReadTar(Unxz(member.data));
        }
    }
    throw std::runtime_error("the .deb has no data.tar.xz");
}

std::string Member(const std::vector<Entry>& archive, const std::string& name)
{
    for (auto entry = archive.rbegin(); entry != archive.rend(); ++entry) {
        if (entry->name == name) {
            if (entry->kind != Entry::Kind::File) {
                break;
            }
            return entry->data;
        }
    }
    throw std::runtime_error(name + ": not in the package");
}

std::string RenamedSserife(std::string fon)
{
    if (fon.find(kOriginalFace) == std::string::npos || fon.find(kRenamedFace) != std::string::npos) {
        throw std::runtime_error("sserife.fon: not the expected font");
    }
    for (std::size_t at = fon.find(kOriginalFace); at != std::string::npos; at = fon.find(kOriginalFace, at)) {
        fon.replace(at, kOriginalFace.size(), kRenamedFace);
        at += kRenamedFace.size();
    }
    return fon;
}

std::string InCell(std::string_view face, const Cell& cell)
{
    if (face.size() < 9) {
        throw std::runtime_error("the .eofont face is cut short");
    }
    // the header: "EOFN", the format, the name's length and the name, the point size and bold
    std::size_t at = 9 + static_cast<unsigned char>(face[8]) + 5;
    const std::int32_t oldAscent = I32At(face, at + 4);
    const std::int32_t overhang = I32At(face, at + 16);
    const std::int32_t shift = cell.ascent - oldAscent;
    std::string out(face.substr(0, at));
    for (const std::int32_t value : {cell.height, cell.ascent, cell.underlineTop, cell.underlineThickness, overhang}) {
        PutI32(out, value);
    }
    at += 20;
    const std::size_t height = Count(cell.height);
    for (int glyph = 0; glyph < 256; ++glyph) {
        const std::int32_t advance = I32At(face, at);
        const std::int32_t left = I32At(face, at + 4);
        const std::size_t width = Count(I32At(face, at + 8));
        const std::size_t rows = Count(I32At(face, at + 12));
        at += 16;
        if (at + width * rows > face.size()) {
            throw std::runtime_error("the .eofont face is cut short");
        }
        const std::string_view pixels = face.substr(at, width * rows);
        at += width * rows;
        if (width == 0) {
            for (const std::int32_t value : {advance, 0, 0, 0}) {
                PutI32(out, value);
            }
            continue;
        }
        std::string moved(width * height, '\0');
        for (std::size_t y = 0; y < rows; ++y) {
            const std::string_view line = pixels.substr(y * width, width);
            const std::int64_t to = static_cast<std::int64_t>(y) + shift;
            if (to < 0 || to >= static_cast<std::int64_t>(height)) {
                if (line.find_first_not_of('\0') != std::string_view::npos) {
                    throw std::runtime_error("a glyph's ink falls outside Arial's cell (" +
                                             std::to_string(cell.height) + ", " + std::to_string(cell.ascent) + ", " +
                                             std::to_string(cell.underlineTop) + ", " +
                                             std::to_string(cell.underlineThickness) + ")");
                }
                continue;
            }
            moved.replace(static_cast<std::size_t>(to) * width, width, line);
        }
        for (const std::int32_t value : {advance, left, static_cast<std::int32_t>(width), cell.height}) {
            PutI32(out, value);
        }
        out += moved;
    }
    return out;
}

std::string Verbatim(const std::string& name, std::string bytes)
{
    for (const auto& [file, digest] : kVerbatim) {
        if (name == file) {
            const std::string actual = tools::Sha256Hex(bytes);
            if (actual != digest) {
                std::string message = "fonts/";
                message += name;
                message += ": SHA-256 ";
                message += actual;
                message += ", not the pinned ";
                message += digest;
                throw std::runtime_error(message);
            }
            return bytes;
        }
    }
    throw std::runtime_error("fonts/" + name + ": not a file the fonts folder takes verbatim");
}

void WriteRest(const fs::path& out, const fs::path& repo, const std::function<std::string(const std::string&)>& from)
{
    const fs::path source = out / "source";
    std::error_code error;
    if (fs::exists(source, error)) {
        for (const auto& stale : fs::directory_iterator(source)) {
            fs::remove(stale.path());
        }
    }
    fs::create_directories(source);
    WriteFile(out / "README.txt", kReadme);
    for (const auto& [name, digest] : kVerbatim) {
        WriteFile(out / fs::path(name), Verbatim(name, from(name)));
    }
    for (const auto& [name, path] : kConversion) {
        WriteFile(source / name, ReadFile(repo / path));
    }
    WriteFile(source / "README.txt", kSourceReadme);
}

namespace {

// A verbatim file from the pinned downloads (Debian's source package and fonts-liberation) or the LGPL's text kept in
// the repository (tools/release/lgpl-2.1.txt). `wine` holds the Wine source package once it is read.
std::string FromDownloads(const std::string& name, const fs::path& repo, const fs::path& cache,
                          const std::vector<Entry>& liberation, std::optional<std::vector<Entry>>& wine)
{
    if (name == "LICENSE-Wine-fonts.txt") {
        return ReadFile(repo / "tools" / "release" / "lgpl-2.1.txt");
    }
    if (name == "LICENSE-Liberation.txt") {
        return Member(liberation, "./usr/share/doc/fonts-liberation/copyright");
    }
    const std::string prefix = "source/";
    if (name == prefix + kDebianPatch.first) {
        return Member(TarOf(Fetch(kWineDebian, cache)), kDebianPatch.second);
    }
    for (const auto& [file, path] : kWineSources) {
        if (name == prefix + file) {
            if (!wine) {
                wine = TarOf(Fetch(kWineSource, cache));
            }
            return Member(*wine, path);
        }
    }
    std::string message = "fonts/";
    message += name;
    message += ": no download holds it";
    throw std::runtime_error(message);
}

} // namespace

void Make(const fs::path& out, const fs::path& fontgen, const fs::path& repo,
          const std::function<void(std::string_view)>& say)
{
    std::error_code error;
    if (!fs::is_regular_file(fontgen, error)) {
        throw std::runtime_error(PathText(fontgen) + ": not built (verity-clientdev build native --config Release "
                                                     "--target verity_fontgen)");
    }
    const fs::path cache = repo / "out" / "release-cache";
    const std::vector<Entry> wine = DebFiles(Fetch(kWine, cache));
    const std::vector<Entry> liberation = DebFiles(Fetch(kLiberation, cache));
    const fs::path work = cache / "fonts-work";
    fs::create_directories(work);
    const std::string faces = "./usr/share/fonts/truetype/liberation/";
    const std::vector<std::pair<std::string, std::string>> files = {
        {"sserife-vs.fon", RenamedSserife(Member(wine, "./usr/share/wine/fonts/sserife.fon"))},
        {"LiberationSans-Regular.ttf", Member(liberation, faces + "LiberationSans-Regular.ttf")},
        {"LiberationSans-Bold.ttf", Member(liberation, faces + "LiberationSans-Bold.ttf")},
    };
    for (const auto& [name, data] : files) {
        WriteFile(work / name, data);
    }
    fs::create_directories(out);
    for (const auto& entry : fs::directory_iterator(out)) {
        if (entry.path().extension() == ".eofont") {
            fs::remove(entry.path());
        }
    }
    std::vector<std::string> command = {PathText(fontgen), PathText(out), "nonantialiased"};
    for (const auto& file : files) {
        command.insert(command.end(), {"--font-file", PathText(work / file.first)});
    }
    for (const char* face : kFaces) {
        command.insert(command.end(), {"--face", face});
    }
    tools::RunOptions options;
    options.out = say;
    const int code = tools::RunProcess(command, options);
    if (code != 0) {
        throw std::runtime_error("verity_fontgen failed (" + std::to_string(code) + ")");
    }
    for (const auto& [size, cell] : ArialCells()) {
        const fs::path path = out / ("Arial-" + std::to_string(size.first) + (size.second ? "-bold" : "") + ".eofont");
        WriteFile(path, InCell(ReadFile(path), cell));
    }
    std::optional<std::vector<Entry>> wineSource;
    WriteRest(out, repo,
              [&](const std::string& name) { return FromDownloads(name, repo, cache, liberation, wineSource); });
}

std::vector<std::string> FaceProblems(const fs::path& faces, std::string_view list)
{
    std::map<std::string, std::string> listed;
    for (std::size_t start = 0; start < list.size();) {
        const std::size_t end = std::min(list.find('\n', start), list.size());
        std::string line(list.substr(start, end - start));
        start = end + 1;
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        if (line.empty()) {
            continue;
        }
        const std::size_t gap = line.find("  ");
        if (gap == std::string::npos) {
            throw std::runtime_error("faces.sha256: not \"SHA-256  NAME\": " + line);
        }
        listed[line.substr(gap + 2)] = line.substr(0, gap);
    }
    std::error_code error;
    if (!fs::is_directory(faces, error)) {
        return {PathText(faces) + ": no such folder"};
    }
    std::map<std::string, std::string> found;
    for (const auto& entry : fs::directory_iterator(faces)) {
        if (entry.is_regular_file() && entry.path().extension() == ".eofont") {
            found[PathText(entry.path().filename())] = tools::Sha256Hex(ReadFile(entry.path()));
        }
    }
    std::vector<std::string> problems;
    for (const auto& [name, digest] : found) {
        const auto want = listed.find(name);
        if (want == listed.end()) {
            problems.push_back(name + ": not a face the list names");
        } else if (want->second != digest) {
            std::string problem = name;
            problem.append(": other bytes than the list's (").append(digest).append(")");
            problems.push_back(problem);
        }
    }
    for (const auto& [name, digest] : listed) {
        if (!found.contains(name)) {
            problems.push_back(name + ": missing");
        }
    }
    return problems;
}

void TakeFaces(const fs::path& out, const fs::path& faces, std::string_view list)
{
    const std::vector<std::string> problems = FaceProblems(faces, list);
    if (!problems.empty()) {
        std::string text;
        for (const std::string& problem : problems) {
            text += "\n  " + problem;
        }
        throw std::runtime_error(PathText(faces) + ": not the faces tools/release/faces.sha256 lists:" + text);
    }
    fs::create_directories(out);
    for (const auto& entry : fs::directory_iterator(out)) {
        if (entry.path().extension() == ".eofont") {
            fs::remove(entry.path());
        }
    }
    for (const auto& entry : fs::directory_iterator(faces)) {
        if (entry.is_regular_file() && entry.path().extension() == ".eofont") {
            WriteFile(out / entry.path().filename(), ReadFile(entry.path()));
        }
    }
}

int FontsCommand(const std::vector<std::string>& arguments, const fs::path& repo)
{
    constexpr const char* kUsage = "usage: verity-release fonts OUT [--fontgen EXE | --faces DIR]";
    fs::path out;
    fs::path fontgen = repo / "build" / "client-native-release" / "verity_fontgen.exe";
    fs::path taken;
    bool drawWith = false;
    for (std::size_t i = 0; i < arguments.size(); ++i) {
        if (arguments[i] == "--fontgen" && i + 1 < arguments.size()) {
            fontgen = fs::path(reinterpret_cast<const char8_t*>(arguments[++i].c_str()));
            drawWith = true;
        } else if (arguments[i] == "--faces" && i + 1 < arguments.size()) {
            taken = fs::path(reinterpret_cast<const char8_t*>(arguments[++i].c_str()));
        } else if (out.empty() && arguments[i].rfind('-', 0) != 0) {
            out = fs::path(reinterpret_cast<const char8_t*>(arguments[i].c_str()));
        } else {
            throw std::invalid_argument(kUsage);
        }
    }
    if (out.empty() || (drawWith && !taken.empty())) {
        throw std::invalid_argument(kUsage);
    }
    if (taken.empty()) {
        Make(out, fontgen, repo, [](std::string_view piece) {
            std::fwrite(piece.data(), 1, piece.size(), stdout);
            std::fflush(stdout);
        });
    } else {
        TakeFaces(out, taken, ReadFile(repo / "tools" / "release" / "faces.sha256"));
        WriteRest(out, repo, [&taken](const std::string& name) { return ReadFile(taken / fs::path(name)); });
        std::printf("fonts: the faces of %s, each as tools/release/faces.sha256 lists it\n", PathText(taken).c_str());
    }
    std::size_t faces = 0;
    for (const auto& entry : fs::directory_iterator(out)) {
        if (entry.path().extension() == ".eofont") {
            ++faces;
        }
    }
    std::printf("fonts: %zu faces in %s\n", faces, PathText(out).c_str());
    return 0;
}

} // namespace verity::release::fonts
