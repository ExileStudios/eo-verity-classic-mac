/*
 * PosixStubs.c - the POSIX calls libstdc++'s std::filesystem refers to and Retro68's C library does not have.
 *
 * Verity's code reaches std::filesystem only through compat/core (exists, is_regular_file: stat, which MacFiles.cpp
 * provides) and FontLibrary's folder listing (MacEntry.cpp lists the folder itself). The rest of the library is linked
 * in but never called with a path that needs these; each fails as a POSIX system without the call would (ENOSYS),
 * except mkdir, which makes the folder with the File Manager.
 */
#include <Files.h>

#include <errno.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>

static int unsupported(void)
{
    errno = ENOSYS;
    return -1;
}

int mkdir(const char *path, mode_t mode)
{
    HParamBlockRec pb;
    Str255 name;
    size_t length = strlen(path);
    (void)mode;
    if (length > 255)
        length = 255;
    name[0] = (unsigned char)length;
    memcpy(name + 1, path, length);
    memset(&pb, 0, sizeof pb);
    pb.fileParam.ioNamePtr = name;
    pb.fileParam.ioVRefNum = 0;
    pb.fileParam.ioDirID = 0;
    if (PBDirCreateSync(&pb) != noErr) {
        errno = EEXIST;
        return -1;
    }
    return 0;
}

int chdir(const char *path) { (void)path; return unsupported(); }
char *getcwd(char *buffer, size_t size) { (void)buffer; (void)size; errno = ENOSYS; return 0; }
int symlink(const char *target, const char *path) { (void)target; (void)path; return unsupported(); }
ssize_t readlink(const char *path, char *buffer, size_t size) { (void)path; (void)buffer; (void)size; return unsupported(); }
int truncate(const char *path, off_t length) { (void)path; (void)length; return unsupported(); }
long pathconf(const char *path, int name) { (void)path; (void)name; return unsupported(); }
int fchmod(int fd, mode_t mode) { (void)fd; (void)mode; return unsupported(); }
int fchmodat(int fd, const char *path, mode_t mode, int flags)
{
    (void)fd; (void)path; (void)mode; (void)flags;
    return unsupported();
}
