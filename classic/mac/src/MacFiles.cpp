// Files on a classic Mac, for the paths Verity's code writes the Windows way ("gfx\gfx001.egf", "maps/00005.emf").
//
// - compat::ResolvePath and the fopen/remove/access it backs (compat/Paths.h), in place of compat/core's Paths.cpp,
//   which walks folders with std::filesystem: here a path becomes an HFS partial pathname (":gfx:gfx001.egf"),
//   relative to the default directory, which MacEntry.cpp sets to the game's data folder. HFS already ignores case,
//   so no folder walk is needed.
// - open(), which Retro68's asks for write access to every file with, and stat() and fstat(), which it leaves
//   unimplemented (they always fail): std::filesystem's exists and is_regular_file call them (compat/core's
//   FileExists). Retro68's own three are renamed out of the way (CMakeLists.txt).
// - The font folder's listing, which std::filesystem::directory_iterator cannot make here (no opendir).
// docs/DEVIATIONS.md, "Files".
#include <compat/Paths.h>

#include "MacFiles.h"
#include "MacSystem.h"

#include <Files.h>

#include <cerrno>
#include <fcntl.h>
#include <cstdio>
#include <cstring>
#include <sys/stat.h>

namespace {

// A C string as a Pascal one (cut at 255 bytes, the File Manager's limit).
void ToPascal(const std::string& text, Str255 out)
{
    const std::size_t length = text.size() > 255 ? 255 : text.size();
    out[0] = static_cast<unsigned char>(length);
    std::memcpy(out + 1, text.data(), length);
}

// The catalog entry for a partial pathname. False when there is none.
bool CatalogInfo(const char* path, CInfoPBRec& info, Str255 name)
{
    ToPascal(path, name);
    std::memset(&info, 0, sizeof info);
    info.hFileInfo.ioNamePtr = name;
    info.hFileInfo.ioVRefNum = 0;
    info.hFileInfo.ioFDirIndex = 0;
    info.hFileInfo.ioDirID = 0;
    return PBGetCatInfoSync(&info) == noErr;
}

// A path as the File Manager takes it. Verity's code opens some files with the C library or a std::ofstream
// directly, not through compat's PathFopen: the downloaded map and pub files ("./maps/00192.emf", "./pub/dat001.eif"),
// the chat log, screenshots. Those reach open() and stat() with '/' or '\' in them, which HFS takes as part of one
// name: a downloaded map went to a file named "./maps/00192.emf" in the data folder, and the game then read the old
// map (or, for a pub file it had just deleted, none). A path with no ':' and a '/' or '\' is the Windows or POSIX form
// and becomes the HFS partial pathname compat::ResolvePath makes; any other is the File Manager's already.
std::string MacPath(const char* path);

} // namespace

namespace compat {

std::string ResolvePath(const std::string& path)
{
    if (path.empty())
        return path;
    // An HFS partial pathname starts with ':' and separates with ':'; '..' is one more ':'.
    std::string result;
    std::string part;
    auto flush = [&] {
        if (part == "..")
            result += ':';
        else if (!part.empty() && part != ".")
            result += ':' + part;
        part.clear();
    };
    for (const char c : path) {
        if (c == '/' || c == '\\')
            flush();
        else
            part += c;
    }
    flush();
    return result.empty() ? std::string(":") : result;
}

std::FILE* PathFopen(const char* path, const char* mode)
{
    return std::fopen(ResolvePath(path).c_str(), mode);
}

int PathRemove(const char* path)
{
    return std::remove(ResolvePath(path).c_str());
}

int PathAccess(const char* path, int)
{
    CInfoPBRec info;
    Str255 name;
    if (CatalogInfo(ResolvePath(path).c_str(), info, name))
        return 0;
    errno = ENOENT;
    return -1;
}

} // namespace compat

namespace {

std::string MacPath(const char* path)
{
    const std::string text = path;
    if (text.find(':') == std::string::npos && text.find_first_of("/\\") != std::string::npos)
        return compat::ResolvePath(text);
    return text;
}

} // namespace

extern "C" {

int _stat_r(struct _reent*, const char* path, struct stat* buffer)
{
    CInfoPBRec info;
    Str255 name;
    if (!CatalogInfo(MacPath(path).c_str(), info, name)) {
        errno = ENOENT;
        return -1;
    }
    std::memset(buffer, 0, sizeof *buffer);
    const bool folder = (info.hFileInfo.ioFlAttrib & ioDirMask) != 0;
    buffer->st_mode = folder ? (S_IFDIR | 0755) : (S_IFREG | 0644);
    buffer->st_size = folder ? 0 : info.hFileInfo.ioFlLgLen;
    buffer->st_nlink = 1;
    buffer->st_blksize = 1024; // newlib's stdio sizes its buffers from this
    buffer->st_ino = static_cast<ino_t>(folder ? info.dirInfo.ioDrDirID : info.hFileInfo.ioDirID);
    return 0;
}

// Retro68 numbers an open file's descriptor from its File Manager reference number plus this offset (syscalls.c).
constexpr int kMacRefNumOffset = 10;

// open(): Retro68's asks for read and write access whatever the flags say, so every file on a locked disk, a CD or
// a write-protected floppy fails to open. This one asks for what the flags ask for.
int _open_r(struct _reent*, const char* path, int flags, int)
{
    Str255 name;
    ToPascal(MacPath(path), name);
    SInt8 permission = fsRdPerm;
    switch (flags & O_ACCMODE) {
    case O_WRONLY:
        permission = fsWrPerm;
        break;
    case O_RDWR:
        permission = fsRdWrPerm;
        break;
    default:
        break;
    }
    if (flags & O_CREAT) {
        const OSErr created = HCreate(0, 0, name, '????', 'TEXT');
        if (created == dupFNErr && (flags & O_EXCL)) {
            errno = EEXIST;
            return -1;
        }
        if (created != noErr && created != dupFNErr) {
            errno = EACCES;
            return -1;
        }
    }
    // PBHOpenDF (the data fork, never a driver of the same name) is System 7's; System 6 has HOpen alone.
    short reference = 0;
    OSErr error = paramErr;
    if (verity::classic::System().open_data_fork)
        error = HOpenDF(0, 0, name, permission, &reference);
    if (error == paramErr)
        error = HOpen(0, 0, name, permission, &reference);
    if (error != noErr) {
        errno = error == fnfErr || error == dirNFErr ? ENOENT : EACCES;
        return -1;
    }
    if (flags & O_TRUNC)
        SetEOF(reference, 0);
    if (flags & O_APPEND) {
        long end = 0;
        GetEOF(reference, &end);
        SetFPos(reference, fsFromStart, end);
    }
    return reference + kMacRefNumOffset;
}

int _fstat_r(struct _reent*, int fd, struct stat* buffer)
{
    std::memset(buffer, 0, sizeof *buffer);
    if (fd < kMacRefNumOffset) {
        buffer->st_mode = S_IFCHR | 0600; // the console
        return 0;
    }
    long length = 0;
    if (GetEOF(static_cast<short>(fd - kMacRefNumOffset), &length) != noErr) {
        errno = EBADF;
        return -1;
    }
    buffer->st_mode = S_IFREG | 0644;
    buffer->st_size = length;
    buffer->st_nlink = 1;
    buffer->st_blksize = 1024; // newlib's stdio sizes its buffers from this
    return 0;
}

// unlink() (remove() on a file): Retro68's always fails, so the game's deletes did nothing: the old map and pub
// files it deletes before a download stayed. HDelete deletes a file, or an empty folder.
int _unlink_r(struct _reent*, const char* path)
{
    Str255 name;
    ToPascal(MacPath(path), name);
    const OSErr error = HDelete(0, 0, name);
    if (error == noErr)
        return 0;
    errno = error == fnfErr || error == dirNFErr ? ENOENT : EACCES;
    return -1;
}

} // extern "C"

namespace verity::classic {

std::vector<std::string> FilesInFolder(const std::string& folder)
{
    std::vector<std::string> names;
    CInfoPBRec info;
    Str255 name;
    const std::string mac_folder = compat::ResolvePath(folder);
    if (!CatalogInfo(mac_folder.c_str(), info, name) || !(info.hFileInfo.ioFlAttrib & ioDirMask))
        return names;
    const long folder_id = info.dirInfo.ioDrDirID;
    for (short index = 1;; ++index) {
        std::memset(&info, 0, sizeof info);
        name[0] = 0;
        info.hFileInfo.ioNamePtr = name;
        info.hFileInfo.ioVRefNum = 0;
        info.hFileInfo.ioFDirIndex = index;
        info.hFileInfo.ioDirID = folder_id;
        if (PBGetCatInfoSync(&info) != noErr)
            break;
        if (info.hFileInfo.ioFlAttrib & ioDirMask)
            continue;
        names.push_back(folder + "/" + std::string(reinterpret_cast<const char*>(name + 1), name[0]));
    }
    return names;
}

bool EnterDataFolder(const std::string& folder)
{
    CInfoPBRec info;
    Str255 name;
    if (!CatalogInfo(compat::ResolvePath(folder).c_str(), info, name) || !(info.hFileInfo.ioFlAttrib & ioDirMask))
        return false;
    // HSetVol: the default volume (0), the folder's directory ID.
    WDPBRec volume;
    std::memset(&volume, 0, sizeof volume);
    volume.ioNamePtr = nullptr;
    volume.ioVRefNum = 0;
    volume.ioWDDirID = info.dirInfo.ioDrDirID;
    return PBHSetVolSync(&volume) == noErr;
}

} // namespace verity::classic
