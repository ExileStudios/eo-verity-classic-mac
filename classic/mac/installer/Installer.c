/*
 * Installer.c - "Verity Installer": puts EO Verity Classic Mac together on a small Mac's hard disk from the 800K disk
 * set (classic/tools/se_diskset.py). The app is 2.4 MB, more than a disk holds, so the set carries it as numbered
 * parts; the data comes in folders named "Verity Data 1", "Verity Data 2", ... that each hold part of the data
 * folder's tree.
 *
 * Launched from disk 1, it copies the app parts and any new or changed assets to the selected hard-drive folder.
 * Plain C with the Macintosh Toolbox; System 6 and later.
 */
#include <Dialogs.h>
#include <Events.h>
#include <Files.h>
#include <Memory.h>
#include <Menus.h>
#include <StandardFile.h>
#include <TextEdit.h>
#include <TextUtils.h>
#include <Windows.h>

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

enum { kBufferSize = 16 * 1024, kMacBinaryHeader = 128, kVolumeRoot = 2, kDiskEvent = 256, kProgressTicks = 30 };

static short g_volume;
static long g_folder;
static int g_system7;
static int g_app_only;
static WindowPtr g_window;
static char g_message[256];
static const char *g_hint;
static Str255 g_copy_name;
static long g_copy_index, g_copy_total, g_copy_drawn;
static unsigned long g_copy_tick;

static void ToPascal(const char *text, Str255 out)
{
    size_t length = strlen(text);
    if (length > 255)
        length = 255;
    out[0] = (unsigned char)length;
    memcpy(out + 1, text, length);
}

static void DrawCopyProgress(void)
{
    Rect progress = {44, 16, 82, 416};
    Str255 count;
    char text[48];
    SetPort(g_window);
    EraseRect(&progress);
    sprintf(text, "File %ld of %ld", g_copy_index, g_copy_total);
    ToPascal(text, count);
    MoveTo(16, 58);
    DrawString(count);
    MoveTo(16, 75);
    DrawString(g_copy_name);
    g_copy_drawn = g_copy_index;
    g_copy_tick = TickCount();
}

static void RefreshCopyProgress(void)
{
    if (g_copy_index != g_copy_drawn && (!g_copy_drawn || TickCount() - g_copy_tick >= kProgressTicks))
        DrawCopyProgress();
}

static void VisitDiskFile(ConstStr255Param name, int counting)
{
    if (counting) {
        ++g_copy_total;
    } else {
        ++g_copy_index;
        memcpy(g_copy_name, name, name[0] + 1);
        RefreshCopyProgress();
    }
}

static void DrawStatus(void)
{
    Rect message = {16, 16, 100, 416};
    SetPort(g_window);
    EraseRect(&g_window->portRect);
    TETextBox(g_message, strlen(g_message), &message, teJustLeft);
    if (g_copy_index)
        DrawCopyProgress();
    if (g_hint) {
        Str255 hint;
        ToPascal(g_hint, hint);
        MoveTo(16, 115);
        DrawString(hint);
    }
}

static void ShowStatus(const char *format, ...)
{
    va_list args;
    g_copy_index = g_copy_total = g_copy_drawn = 0;
    va_start(args, format);
    vsnprintf(g_message, sizeof g_message, format, args);
    va_end(args);
    DrawStatus();
}

static unsigned WaitForInput(void)
{
    EventRecord event;
    SystemTask();
    if (!WaitNextEvent(keyDownMask | diskMask | updateMask, &event, 12, NULL))
        return 0;
    if (event.what == updateEvt && (WindowPtr)event.message == g_window) {
        BeginUpdate(g_window);
        DrawStatus();
        EndUpdate(g_window);
    }
    if (event.what == diskEvt)
        return kDiskEvent;
    return event.what == keyDown ? event.message & charCodeMask : 0;
}

static void WaitToQuit(void)
{
    g_hint = "Press Return to quit.";
    DrawStatus();
    while (WaitForInput() != '\r')
        ;
}

static OSErr Catalog(short volume, long folder, short index, Str255 name, CInfoPBRec *info)
{
    memset(info, 0, sizeof *info);
    info->hFileInfo.ioNamePtr = name;
    info->hFileInfo.ioVRefNum = volume;
    info->hFileInfo.ioDirID = folder;
    info->hFileInfo.ioFDirIndex = index;
    return PBGetCatInfoSync(info);
}

/* The folder `name` in `directory`, made if it is not there. 0 when it cannot be had. */
static long Folder(long directory, Str255 name)
{
    CInfoPBRec info;
    HParamBlockRec create;
    OSErr error = Catalog(g_volume, directory, 0, name, &info);
    if (error == noErr)
        return info.dirInfo.ioFlAttrib & ioDirMask ? info.dirInfo.ioDrDirID : 0;
    if (error != fnfErr)
        return 0;
    memset(&create, 0, sizeof create);
    create.fileParam.ioNamePtr = name;
    create.fileParam.ioVRefNum = g_volume;
    create.fileParam.ioDirID = directory;
    return PBDirCreateSync(&create) == noErr ? create.fileParam.ioDirID : 0;
}

static long NamedFolder(long directory, const char *name)
{
    Str255 pascal_name;
    ToPascal(name, pascal_name);
    return Folder(directory, pascal_name);
}

static OSErr Volume(short index, short reference, Str255 name, HParamBlockRec *info)
{
    memset(info, 0, sizeof *info);
    info->volumeParam.ioNamePtr = name;
    info->volumeParam.ioVolIndex = index;
    info->volumeParam.ioVRefNum = reference;
    return PBHGetVInfoSync(info);
}

static int WritableTarget(const HVolumeParam *volume)
{
    return volume->ioVDrvInfo && volume->ioVAlBlkSiz > 0 &&
           volume->ioVNmAlBlks > (1440L * 1024) / volume->ioVAlBlkSiz && !(volume->ioVAtrb & 0x8080);
}

/* Use the System 6 Standard File browser to choose its current directory, not a filename. */
static pascal short ChooseFolder(short item, DialogPtr dialog)
{
    if (item == -1) {
        short type;
        Handle button;
        Rect bounds;
        Str255 select;
        ToPascal("Select", select);
        GetDialogItem(dialog, putSave, &type, &button, &bounds);
        SetControlTitle((ControlHandle)button, select);
        HideDialogItem(dialog, putName);
    } else if (item == putSave) {
        g_volume = -LMGetSFSaveDisk();
        g_folder = LMGetCurDirStore();
        return putCancel;
    }
    return item;
}

static int SelectTarget(void)
{
    Str255 prompt, name, dummy;
    Point position = {60, 100};
    ToPascal("Select a target folder:", prompt);
    ToPascal("VerityClassic", dummy);
    for (;;) {
        SFReply reply;
        HParamBlockRec volume;
        WDPBRec target;
        g_folder = 0;
        SFPutFile(position, prompt, dummy, NewDlgHookUPP(ChooseFolder), &reply);
        if (!g_folder)
            return 0;
        if (Volume(0, g_volume, name, &volume) != noErr || !WritableTarget(&volume.volumeParam)) {
            ShowStatus("Select a folder on a writable hard drive, not a floppy.");
            continue;
        }
        memset(&target, 0, sizeof target);
        target.ioVRefNum = g_volume;
        target.ioWDDirID = g_folder;
        if (PBHSetVolSync(&target) == noErr)
            return 1;
        ShowStatus("Could not open the target folder.");
    }
}

static void DiskName(short number, short count, Str255 name)
{
    char text[32];
    sprintf(text, "Verity %d of %d", number, count);
    ToPascal(text, name);
}

static short DiskCount(ConstStr255Param name)
{
    const char prefix[] = "Verity 1 of ";
    short count = 0;
    unsigned i;
    if (name[0] < sizeof prefix || name[0] > sizeof prefix + 1 || memcmp(name + 1, prefix, sizeof prefix - 1))
        return 0;
    for (i = sizeof prefix; i <= name[0]; ++i) {
        if (name[i] < '0' || name[i] > '9')
            return 0;
        count = count * 10 + name[i] - '0';
    }
    return count;
}

static short FindDisk(ConstStr255Param expected)
{
    short index;
    for (index = 1;; ++index) {
        HParamBlockRec info;
        Str255 name;
        if (Volume(index, 0, name, &info) != noErr)
            return 0;
        if (info.volumeParam.ioVDrvInfo && name[0] == expected[0] && !memcmp(name + 1, expected + 1, name[0]))
            return info.volumeParam.ioVRefNum;
    }
}

static int DiskFormat(short volume);

static short NextDisk(OSErr eject_error, short number, short count)
{
    Str255 expected;
    short volume;
    DiskName(number, count, expected);
    volume = FindDisk(expected);
    if (volume && DiskFormat(volume))
        return volume;
    g_hint = "Press Q to cancel.";
    if (volume)
        ShowStatus("Remove the older disk and insert %.*s from this set.", (int)expected[0],
                   (const char *)expected + 1);
    else if (eject_error == noErr)
        ShowStatus("Insert %.*s.", (int)expected[0], (const char *)expected + 1);
    else
        ShowStatus("Could not eject the previous disk (error %d).\rSwap it manually and insert %.*s.", eject_error,
                   (int)expected[0], (const char *)expected + 1);
    for (;;) {
        const unsigned key = WaitForInput();
        if (key == 'q' || key == 'Q') {
            ShowStatus("Installation cancelled.");
            return 0;
        }
        volume = FindDisk(expected);
        if (volume && DiskFormat(volume)) {
            g_hint = NULL;
            return volume;
        }
        if (key == kDiskEvent && volume)
            ShowStatus("Remove the older disk and insert %.*s from this set.", (int)expected[0],
                       (const char *)expected + 1);
        else if (key == kDiskEvent)
            ShowStatus("Remove the wrong floppy and insert %.*s.", (int)expected[0], (const char *)expected + 1);
    }
}

/* ---- 1. the app from its parts ---- */

typedef struct {
    short part;      /* the part open now (1, 2, ...) */
    short reference; /* its file's reference number, 0 when none is open */
} Parts;

static int OpenPart(Parts *parts)
{
    char name[64];
    Str255 pascal_name;
    if (parts->reference) {
        FSClose(parts->reference);
        parts->reference = 0;
    }
    parts->part++;
    sprintf(name, "VerityClassic.part%d", parts->part);
    ToPascal(name, pascal_name);
    return HOpen(g_volume, g_folder, pascal_name, fsRdPerm, &parts->reference) == noErr;
}

/* `count` bytes of the parts' stream into `buffer` (NULL: skipped); 0 if the parts end first. */
static int ReadParts(Parts *parts, char *buffer, long count)
{
    while (count > 0) {
        long chunk = count;
        OSErr error;
        if (!parts->reference && !OpenPart(parts))
            return 0;
        error = FSRead(parts->reference, &chunk, buffer);
        if (chunk > 0) {
            if (buffer)
                buffer += chunk;
            count -= chunk;
        }
        if (error == eofErr || (error == noErr && chunk == 0)) {
            FSClose(parts->reference);
            parts->reference = 0;
            if (count > 0 && !OpenPart(parts))
                return 0;
        } else if (error != noErr) {
            return 0;
        }
    }
    return 1;
}

static long Big32(const unsigned char *bytes)
{
    return (long)(((unsigned long)bytes[0] << 24) | ((unsigned long)bytes[1] << 16) |
                  ((unsigned long)bytes[2] << 8) | bytes[3]);
}

/* ---- 'LZ4C': a file the disk set stores compressed: the magic, the whole size (4 bytes, big-endian), then chunks
 * of at most 32 KB, each its size, its stored size (high bit set: stored as it is) and an LZ4 block. */

enum { kChunk = 32 * 1024, kPackedChunk = 33 * 1024 };

/* An LZ4 block into `out` (the format as mac/src/asset/Lz4.h decodes it). The bytes written. */
static long Lz4Decode(const unsigned char *in, long in_size, unsigned char *out, long out_size)
{
    const unsigned char *in_end = in + in_size;
    long done = 0;
    while (in < in_end && done < out_size) {
        unsigned token = *in++;
        long literals = token >> 4, match, offset, i;
        if (literals == 15) {
            unsigned more;
            do {
                if (in >= in_end)
                    return done;
                more = *in++;
                literals += more;
            } while (more == 255);
        }
        if (literals > in_end - in)
            literals = in_end - in;
        if (literals > out_size - done)
            literals = out_size - done;
        memcpy(out + done, in, literals);
        in += literals;
        done += literals;
        if (in + 2 > in_end || done >= out_size)
            break;
        offset = in[0] | ((long)in[1] << 8);
        in += 2;
        if (offset == 0 || offset > done)
            break;
        match = (token & 15) + 4;
        if ((token & 15) == 15) {
            unsigned more;
            do {
                if (in >= in_end)
                    return done;
                more = *in++;
                match += more;
            } while (more == 255);
        }
        if (match > out_size - done)
            match = out_size - done;
        for (i = 0; i < match; ++i)
            out[done + i] = out[done + i - offset];
        done += match;
    }
    return done;
}

typedef struct {
    int (*read)(void *context, char *buffer, long count); /* exactly count bytes, or 0 */
    void *context;
    unsigned char *raw, *packed; /* kChunk and kPackedChunk bytes */
    long raw_length, raw_position, left; /* the chunk decoded now, where in it, what of the whole is to come */
} Lz4Stream;

/* Opens an 'LZ4C' stream on `read`: 0 when it does not start with the magic. */
static int StreamOpen(Lz4Stream *stream)
{
    unsigned char header[8];
    if (!stream->read(stream->context, (char *)header, 8) || memcmp(header, "LZ4C", 4) != 0)
        return 0;
    stream->left = Big32(header + 4);
    stream->raw_length = stream->raw_position = 0;
    return 1;
}

/* `count` decoded bytes into `out`; 0 if the stream ends or breaks first. */
static int StreamRead(Lz4Stream *stream, char *out, long count)
{
    while (count > 0) {
        long take;
        if (stream->raw_position == stream->raw_length) {
            unsigned char sizes[8];
            long raw, packed;
            if (stream->left <= 0 || !stream->read(stream->context, (char *)sizes, 8))
                return 0;
            raw = Big32(sizes);
            packed = Big32(sizes + 4);
            if (raw <= 0 || raw > kChunk || raw > stream->left)
                return 0;
            if (packed < 0) { /* stored */
                if ((packed & 0x7FFFFFFF) != raw || !stream->read(stream->context, (char *)stream->raw, raw))
                    return 0;
            } else if (packed > kPackedChunk || !stream->read(stream->context, (char *)stream->packed, packed) ||
                       Lz4Decode(stream->packed, packed, stream->raw, raw) != raw) {
                return 0;
            }
            stream->raw_length = raw;
            stream->raw_position = 0;
            stream->left -= raw;
        }
        take = stream->raw_length - stream->raw_position;
        if (take > count)
            take = count;
        memcpy(out, stream->raw + stream->raw_position, take);
        stream->raw_position += take;
        out += take;
        count -= take;
    }
    return 1;
}

static int PartsRead(void *context, char *buffer, long count)
{
    return ReadParts((Parts *)context, buffer, count);
}

/* Room for `size` bytes in the open fork `reference` before it is written: in one piece where the disk has one (a
 * file written 32 KB at a time beside the file it is read from would otherwise be cut into many pieces, and the game
 * reads its graphics packs at random); without one, the writes allocate as they go. */
static void Reserve(short reference, long size)
{
    ParamBlockRec pb;
    if (size <= 0)
        return;
    memset(&pb, 0, sizeof pb);
    pb.ioParam.ioRefNum = reference;
    pb.ioParam.ioReqCount = size;
    {
        /* _AllocContig (0xA210, the parameter block in A0), synchronous; Retro68's interfaces declare
         * PBAllocContig without its trap. No piece that large: the writes allocate as they go. */
        register ParamBlockRec *block __asm__("a0") = &pb;
        __asm__ volatile(".short 0xA210" : "+r"(block) : : "d0", "d1", "d2", "a1", "memory", "cc");
    }
}

/* One fork: `length` bytes from the stream into the open fork `reference`, then the MacBinary padding skipped. */
static int CopyFork(Lz4Stream *stream, short reference, long length, char *buffer)
{
    long left = length;
    Reserve(reference, length);
    while (left > 0) {
        long chunk = left > kBufferSize ? kBufferSize : left;
        long written = chunk;
        if (!StreamRead(stream, buffer, chunk) || FSWrite(reference, &written, buffer) != noErr || written != chunk)
            return 0;
        left -= chunk;
    }
    if (length % kMacBinaryHeader)
        return StreamRead(stream, buffer, kMacBinaryHeader - length % kMacBinaryHeader);
    return 1;
}

static int JoinApp(char *buffer, Lz4Stream *stream)
{
    unsigned char header[kMacBinaryHeader];
    Parts parts = {0, 0};
    Str255 name;
    long data_length, resource_length;
    short data = 0, resource = 0;
    int ok;
    stream->read = PartsRead;
    stream->context = &parts;
    if (!StreamOpen(stream) || !StreamRead(stream, (char *)header, sizeof header) ||
        header[0] != 0 || header[1] != sizeof "VerityClassic" - 1 || header[74] != 0 ||
        memcmp(header + 2, "VerityClassic", sizeof "VerityClassic" - 1) || memcmp(header + 65, "APPLEOVC", 8)) {
        if (parts.reference)
            FSClose(parts.reference);
        ShowStatus("VerityClassic.part1 is not the start of the app.");
        return 0;
    }
    memcpy(name, header + 1, header[1] + 1);
    data_length = Big32(header + 83);
    resource_length = Big32(header + 87);
    ShowStatus("Assembling VerityClassic...");
    if (data_length < 0 || resource_length <= 0 ||
        HCreate(g_volume, g_folder, name, (OSType)Big32(header + 69), (OSType)Big32(header + 65)) != noErr) {
        if (parts.reference)
            FSClose(parts.reference);
        ShowStatus("The app could not be created. Check hard-drive space and permissions.");
        return 0;
    }
    /* PBHOpenDF is System 7's; System 6 has HOpen alone. */
    ok = (g_system7 && HOpenDF(g_volume, g_folder, name, fsWrPerm, &data) == noErr) ||
         HOpen(g_volume, g_folder, name, fsWrPerm, &data) == noErr;
    ok = ok && HOpenRF(g_volume, g_folder, name, fsWrPerm, &resource) == noErr;
    ok = ok && CopyFork(stream, data, data_length, buffer);
    ok = ok && CopyFork(stream, resource, resource_length, buffer) &&
         stream->left == 0 && stream->raw_position == stream->raw_length;
    if (data && FSClose(data) != noErr)
        ok = 0;
    if (resource && FSClose(resource) != noErr)
        ok = 0;
    if (parts.reference)
        FSClose(parts.reference);
    if (!ok) {
        HDelete(g_volume, g_folder, name);
        ShowStatus("Could not assemble the app at part %d. Check the disks and free space on the hard drive.",
                   parts.part);
        return 0;
    }
    {
        HParamBlockRec flags;
        memset(&flags, 0, sizeof flags);
        flags.fileParam.ioNamePtr = name;
        flags.fileParam.ioVRefNum = g_volume;
        flags.fileParam.ioDirID = g_folder;
        if (PBHGetFInfoSync(&flags) == noErr) {
            /* The app's Finder flags, but not inited and not on the desk: the Finder places it anew. */
            flags.fileParam.ioFlFndrInfo.fdFlags = (unsigned short)((header[73] << 8) | header[101]) & ~0x0101;
            flags.fileParam.ioDirID = g_folder;
            PBHSetFInfoSync(&flags);
        }
    }
    {
        int part;
        for (part = 1; part <= parts.part; ++part) {
            char part_name[64];
            Str255 pascal_name;
            sprintf(part_name, "VerityClassic.part%d", part);
            ToPascal(part_name, pascal_name);
            if (HDelete(g_volume, g_folder, pascal_name) != noErr) {
                ShowStatus("Could not remove the assembled app's part %d.", part);
                return 0;
            }
        }
    }
    return 1;
}

/* ---- copying each read-only source disk ---- */

static int CopyBytes(short in, short out, char *buffer)
{
    for (;;) {
        long count = kBufferSize, written;
        OSErr error;
        RefreshCopyProgress();
        error = FSRead(in, &count, buffer);
        if (error != noErr && error != eofErr)
            return 0;
        written = count;
        if (count > 0 && (FSWrite(out, &written, buffer) != noErr || written != count))
            return 0;
        if (!count || error == eofErr)
            return 1;
    }
}

static int CopyEntry(short source, long from, long to, Str255 name, const HFileInfo *file, char *buffer)
{
    short in = 0, out = 0;
    int made = 0, ok = 0;
    if (HOpen(source, from, name, fsRdPerm, &in) == noErr) {
        made = HCreate(g_volume, to, name, file->ioFlFndrInfo.fdCreator, file->ioFlFndrInfo.fdType) == noErr;
        if (made && HOpen(g_volume, to, name, fsWrPerm, &out) == noErr) {
            Reserve(out, file->ioFlLgLen);
            ok = CopyBytes(in, out, buffer);
            if (FSClose(out) != noErr)
                ok = 0;
        }
        FSClose(in);
    }
    if (!ok) {
        if (made)
            HDelete(g_volume, to, name);
        ShowStatus("Could not copy %.*s. Check the source disk and hard-drive space.",
                   (int)name[0], (const char *)name + 1);
    }
    return ok;
}

static int FileRead(void *context, char *buffer, long count)
{
    long got = count;
    RefreshCopyProgress();
    return FSRead(*(short *)context, &got, buffer) == noErr && got == count;
}

enum { kAssetHeader = 16, kCompressed = 1, kMorePieces = 2 };

typedef struct {
    long length;
    unsigned long crc;
    unsigned flags;
    unsigned piece;
} Asset;

typedef struct {
    long folder;
    Str255 name, staged;
    Asset asset;
    int exists, skip;
} SplitAsset;

static unsigned long UpdateCRC(unsigned long crc, const char *buffer, long count)
{
    static const unsigned long table[] = {
        0x00000000UL, 0x1db71064UL, 0x3b6e20c8UL, 0x26d930acUL,
        0x76dc4190UL, 0x6b6b51f4UL, 0x4db26158UL, 0x5005713cUL,
        0xedb88320UL, 0xf00f9344UL, 0xd6d6a3e8UL, 0xcb61b38cUL,
        0x9b64c2b0UL, 0x86d3d2d4UL, 0xa00ae278UL, 0xbdbdf21cUL
    };
    while (count-- > 0) {
        crc ^= (unsigned char)*buffer++;
        crc = (crc >> 4) ^ table[crc & 15];
        crc = (crc >> 4) ^ table[crc & 15];
    }
    return crc;
}

static int FindTemporary(long folder, Str255 name)
{
    unsigned n;
    for (n = 1; n <= 999; ++n) {
        char label[32];
        CInfoPBRec info;
        OSErr error;
        sprintf(label, "Verity temporary %u", n);
        ToPascal(label, name);
        error = Catalog(g_volume, folder, 0, name, &info);
        if (error != noErr)
            return error == fnfErr;
    }
    return 0;
}

static int ExistingAsset(long folder, Str255 name, const Asset *asset, int preserve, char *buffer, int *exists,
                         int *skip)
{
    CInfoPBRec info;
    short ref;
    unsigned long crc = 0xffffffffUL;
    long left = asset->length;
    OSErr error = Catalog(g_volume, folder, 0, name, &info);
    *exists = *skip = 0;
    if (error == fnfErr)
        return 1;
    if (error != noErr || info.hFileInfo.ioFlAttrib & ioDirMask)
        return 0;
    *exists = 1;
    if (preserve) {
        *skip = 1;
        return 1;
    }
    if (info.hFileInfo.ioFlLgLen != left)
        return 1;
    if (HOpen(g_volume, folder, name, fsRdPerm, &ref) != noErr)
        return 0;
    while (left > 0) {
        const long count = left > kBufferSize ? kBufferSize : left;
        if (!FileRead(&ref, buffer, count)) {
            FSClose(ref);
            return 0;
        }
        crc = UpdateCRC(crc, buffer, count);
        left -= count;
    }
    if (FSClose(ref) != noErr)
        return 0;
    *skip = (crc ^ 0xffffffffUL) == asset->crc;
    return 1;
}

static int ReplaceAsset(long folder, Str255 name, Str255 staged, int exists)
{
    Str255 backup;
    if (exists && (!FindTemporary(folder, backup) || HRename(g_volume, folder, name, backup) != noErr))
        return 0;
    if (HRename(g_volume, folder, staged, name) != noErr) {
        if (exists && HRename(g_volume, folder, backup, name) != noErr)
            ShowStatus("Could not restore %.*s; the old file is named %.*s.",
                       (int)name[0], (const char *)name + 1, (int)backup[0], (const char *)backup + 1);
        return 0;
    }
    return !exists || HDelete(g_volume, folder, backup) == noErr;
}

static int WriteAsset(short in, long input_end, long folder, Str255 name, const Asset *asset, OSType creator,
                      OSType type, int exists, Lz4Stream *stream, char *buffer)
{
    Str255 staged;
    short out = 0;
    int ok;
    long left = asset->length, position;
    unsigned long crc = 0xffffffffUL;
    const int compressed = (asset->flags & kCompressed) != 0;
    if (compressed) {
        stream->read = FileRead;
        stream->context = &in;
        if (!StreamOpen(stream) || stream->left != left)
            return 0;
    }
    if (!FindTemporary(folder, staged) || HCreate(g_volume, folder, staged, creator, type) != noErr)
        return 0;
    ok = HOpen(g_volume, folder, staged, fsWrPerm, &out) == noErr;
    if (ok)
        Reserve(out, left);
    while (ok && left > 0) {
        const long count = left > kBufferSize ? kBufferSize : left;
        long written = count;
        ok = compressed ? StreamRead(stream, buffer, count) : FileRead(&in, buffer, count);
        if (ok) {
            crc = UpdateCRC(crc, buffer, count);
            ok = FSWrite(out, &written, buffer) == noErr && written == count;
            left -= count;
        }
    }
    if (out && FSClose(out) != noErr)
        ok = 0;
    ok = ok && (crc ^ 0xffffffffUL) == asset->crc && GetFPos(in, &position) == noErr && position == input_end;
    if (ok)
        ok = ReplaceAsset(folder, name, staged, exists);
    if (!ok)
        HDelete(g_volume, folder, staged);
    return ok;
}

static int ReadAsset(short ref, Str255 name, Asset *asset)
{
    unsigned char header[kAssetHeader];
    if (!FileRead(&ref, (char *)header, sizeof header) || memcmp(header, "VDF1", 4) != 0)
        return 0;
    asset->length = Big32(header + 4);
    asset->crc = (unsigned long)Big32(header + 8);
    asset->flags = header[12];
    asset->piece = header[13];
    if (asset->length < 0 || asset->flags & ~(kCompressed | kMorePieces) || asset->piece > 99 ||
        (!asset->piece && (asset->flags & kMorePieces)) || (asset->piece == 1 && !(asset->flags & kMorePieces)))
        return 0;
    if (asset->piece) {
        char suffix[16];
        const unsigned length = sprintf(suffix, ".vpart%u", asset->piece);
        if (name[0] <= length || memcmp(name + name[0] + 1 - length, suffix, length))
            return 0;
        name[0] -= length;
    }
    return 1;
}

static int CopyAsset(short source, long from, long folder, Str255 name, const HFileInfo *file, int preserve,
                     SplitAsset *split, Lz4Stream *stream, char *buffer)
{
    Asset asset;
    short in = 0;
    int ok = 0, exists, skip;
    const OSType creator = file->ioFlFndrInfo.fdCreator, type = file->ioFlFndrInfo.fdType;
    if (HOpen(source, from, name, fsRdPerm, &in) != noErr)
        return 0;
    if (!ReadAsset(in, name, &asset))
        goto done;
    if (!asset.piece) {
        ok = ExistingAsset(folder, name, &asset, preserve, buffer, &exists, &skip) &&
             (skip || WriteAsset(in, file->ioFlLgLen, folder, name, &asset, creator, type, exists, stream, buffer));
        goto done;
    }
    if (asset.piece == 1) {
        if (split->asset.piece || !ExistingAsset(folder, name, &asset, preserve, buffer, &split->exists, &split->skip))
            goto done;
        split->folder = folder;
        memcpy(split->name, name, name[0] + 1);
        if (!split->skip) {
            Str255 staged;
            if (!FindTemporary(g_folder, staged) || HCreate(g_volume, g_folder, staged, 'EOVI', 'Vtmp') != noErr)
                goto done;
            memcpy(split->staged, staged, staged[0] + 1);
        }
    } else if (asset.piece != split->asset.piece + 1 || folder != split->folder ||
               memcmp(split->name, name, name[0] + 1) || asset.length != split->asset.length ||
               asset.crc != split->asset.crc || ((asset.flags ^ split->asset.flags) & kCompressed)) {
        goto done;
    }
    split->asset = asset;
    if (!split->skip) {
        short out;
        if (HOpen(g_volume, g_folder, split->staged, fsWrPerm, &out) != noErr)
            goto done;
        ok = SetFPos(out, fsFromLEOF, 0) == noErr && CopyBytes(in, out, buffer);
        if (FSClose(out) != noErr)
            ok = 0;
        if (!ok)
            goto done;
    }
    ok = 1;
    if (!(asset.flags & kMorePieces)) {
        if (!split->skip) {
            short packed;
            long length;
            ok = HOpen(g_volume, g_folder, split->staged, fsRdPerm, &packed) == noErr;
            if (ok) {
                ok = GetEOF(packed, &length) == noErr &&
                     WriteAsset(packed, length, folder, name, &asset, creator, type, split->exists, stream, buffer);
                if (FSClose(packed) != noErr)
                    ok = 0;
            }
            if (ok && HDelete(g_volume, g_folder, split->staged) == noErr)
                split->staged[0] = 0;
            else
                ok = 0;
        }
        split->asset.piece = 0;
    }
done:
    if (FSClose(in) != noErr)
        ok = 0;
    return ok;
}

static int IsName(Str255 name, const char *text)
{
    Str255 expected;
    ToPascal(text, expected);
    return EqualString(name, expected, false, true);
}

/* With no destination, count the same source entries that the copy pass will visit. */
static int VisitTree(short source, long from, long to, int root, int preserve, SplitAsset *split,
                     Lz4Stream *stream, char *buffer)
{
    short index;
    for (index = 1;; ++index) {
        Str255 name;
        CInfoPBRec info;
        const OSErr error = Catalog(source, from, index, name, &info);
        if (error != noErr)
            return error == fnfErr;
        if (info.hFileInfo.ioFlAttrib & ioDirMask) {
            const long target = to ? Folder(to, name) : 0;
            const int seed = root && (IsName(name, "config") || IsName(name, "maps") || IsName(name, "pub"));
            if ((to && !target) ||
                !VisitTree(source, info.dirInfo.ioDrDirID, target, 0, preserve || seed, split, stream, buffer))
                return 0;
        } else {
            VisitDiskFile(name, !to);
            if (to && !CopyAsset(source, from, to, name, &info.hFileInfo, preserve, split, stream, buffer)) {
                ShowStatus("Could not verify or install %.*s. Check the disk and target drive.",
                           (int)name[0], (const char *)name + 1);
                return 0;
            }
        }
    }
}

static int DiskFormat(short volume)
{
    Str255 name;
    CInfoPBRec info;
    ToPascal(g_app_only ? "Verity Update v3" : "Verity Install v3", name);
    return Catalog(volume, kVolumeRoot, 0, name, &info) == noErr && !(info.hFileInfo.ioFlAttrib & ioDirMask);
}

static int VisitSettings(short source, int counting, char *buffer)
{
    Str255 name;
    CInfoPBRec file, target;
    OSErr error;
    ToPascal("Verity Settings", name);
    error = Catalog(source, kVolumeRoot, 0, name, &file);
    if (error == fnfErr)
        return 1;
    if (error != noErr || file.hFileInfo.ioFlAttrib & ioDirMask)
        return 0;
    VisitDiskFile(name, counting);
    if (counting)
        return 1;
    error = Catalog(g_volume, g_folder, 0, name, &target);
    if (error == noErr)
        return !(target.hFileInfo.ioFlAttrib & ioDirMask);
    return error == fnfErr && CopyEntry(source, kVolumeRoot, g_folder, name, &file.hFileInfo, buffer);
}

static int VisitDisk(short source, short number, long data, SplitAsset *split, Lz4Stream *stream, char *buffer)
{
    Str255 name;
    CInfoPBRec info;
    char text[32];
    OSErr error;
    int has_app_part = 0;
    sprintf(text, "VerityClassic.part%d", number);
    ToPascal(text, name);
    error = Catalog(source, kVolumeRoot, 0, name, &info);
    if (error == noErr) {
        if (info.hFileInfo.ioFlAttrib & ioDirMask)
            return 0;
        VisitDiskFile(name, !data);
        if (data && !CopyEntry(source, kVolumeRoot, g_folder, name, &info.hFileInfo, buffer))
            return 0;
        has_app_part = 1;
    } else if (number == 1 || error != fnfErr) {
        return 0;
    }
    if (g_app_only)
        return has_app_part;
    if (number == 1 && !VisitSettings(source, !data, buffer))
        return 0;
    sprintf(text, "Verity Data %d", number);
    ToPascal(text, name);
    error = Catalog(source, kVolumeRoot, 0, name, &info);
    if (error == noErr)
        return (info.hFileInfo.ioFlAttrib & ioDirMask) &&
               VisitTree(source, info.dirInfo.ioDrDirID, data, 1, 0, split, stream, buffer);
    return error == fnfErr && has_app_part;
}

static int RemoveOldApp(void)
{
    int part;
    Str255 name;
    CInfoPBRec info;
    OSErr error;
    ToPascal("VerityClassic", name);
    error = Catalog(g_volume, g_folder, 0, name, &info);
    if (error != fnfErr && (error != noErr || info.hFileInfo.ioFlAttrib & ioDirMask ||
                           info.hFileInfo.ioFlFndrInfo.fdType != 'APPL' || info.hFileInfo.ioFlFndrInfo.fdCreator != 'EOVC'))
        return 0;
    for (part = 1; part <= 99; ++part) {
        Str255 part_name;
        char text[32];
        CInfoPBRec entry;
        OSErr found;
        sprintf(text, "VerityClassic.part%d", part);
        ToPascal(text, part_name);
        found = Catalog(g_volume, g_folder, 0, part_name, &entry);
        if (found != fnfErr && (found != noErr || entry.hFileInfo.ioFlAttrib & ioDirMask ||
                                HDelete(g_volume, g_folder, part_name) != noErr))
            return 0;
    }
    return error == fnfErr || HDelete(g_volume, g_folder, name) == noErr;
}

static int RemoveOldInstaller(void)
{
    Str255 name;
    CInfoPBRec info;
    OSErr error;
    ToPascal("Verity Installer", name);
    error = Catalog(g_volume, g_folder, 0, name, &info);
    if (error == fnfErr)
        return 1;
    if (error != noErr)
        return 0;
    if (info.hFileInfo.ioFlAttrib & ioDirMask || info.hFileInfo.ioFlFndrInfo.fdType != 'APPL' ||
        info.hFileInfo.ioFlFndrInfo.fdCreator != 'EOVI')
        return 1;
    return HDelete(g_volume, g_folder, name) == noErr;
}

static int InstalledFile(const char *path)
{
    Str255 name;
    CInfoPBRec info;
    ToPascal(path, name);
    return Catalog(g_volume, g_folder, 0, name, &info) == noErr &&
           !(info.hFileInfo.ioFlAttrib & ioDirMask) && info.hFileInfo.ioFlLgLen > 0;
}

static int Install(short volume, short count, char *buffer, Lz4Stream *stream, OSErr *last_disk_error)
{
    short number;
    long data;
    SplitAsset split = {0};
    int ok = 0;
    g_app_only = !DiskFormat(volume);
    if (g_app_only) {
        if (!DiskFormat(volume)) {
            ShowStatus("Use disk 1 from the current Verity set.");
            return 0;
        }
        if (!InstalledFile(":data:gfx:gfx001.e1p") || !InstalledFile(":data:data:dat001.edf")) {
            ShowStatus("Select an existing Verity folder for this update, or use the full install disks.");
            return 0;
        }
    }
    data = g_app_only ? g_folder : NamedFolder(g_folder, "data");
    if (!data) {
        ShowStatus("Could not create the data folder.");
        return 0;
    }
    if (!RemoveOldApp()) {
        ShowStatus("Could not remove the previous VerityClassic app or its parts. Check locks and permissions.");
        return 0;
    }
    for (number = 1; number <= count; ++number) {
        OSErr error;
        ShowStatus("Copying disk %d of %d...", number, count);
        if (!VisitDisk(volume, number, 0, &split, stream, buffer) ||
            !VisitDisk(volume, number, data, &split, stream, buffer)) {
            if (!strncmp(g_message, "Copying disk", sizeof "Copying disk" - 1))
                ShowStatus("Could not copy disk %d. Check its contents and the target drive.", number);
            goto done;
        }
        if (FlushVol(NULL, g_volume) != noErr) {
            ShowStatus("Could not flush the target drive.");
            goto done;
        }
        error = Eject(NULL, volume);
        if (error == noErr && number > 1) {
            /* Disk 1 still has the installer's open resource fork. */
            error = UnmountVol(NULL, volume);
            if (error == nsvErr)
                error = noErr;
            if (error != noErr && number < count) {
                ShowStatus("Could not clear the previous disk from the volume list (error %d).", error);
                goto done;
            }
        }
        if (number == count)
            *last_disk_error = error;
        else {
            volume = NextDisk(error, number + 1, count);
            if (!volume)
                goto done;
        }
    }
    if (split.asset.piece) {
        ShowStatus("A data file is missing its last disk part.");
        goto done;
    }
    if (!g_app_only && (!NamedFolder(data, "maps") || !NamedFolder(data, "pub"))) {
        ShowStatus("Could not create the map and PUB download folders.");
        goto done;
    }
    ok = JoinApp(buffer, stream);
    if (ok && !RemoveOldInstaller()) {
        ShowStatus("VerityClassic is installed, but the old Verity Installer could not be removed.\r"
                   "Delete the old installer from the hard drive in Finder.");
        ok = 0;
    }
done:
    if (split.staged[0] && HDelete(g_volume, g_folder, split.staged) != noErr)
        ShowStatus("Could not remove a temporary data file: %.*s.",
                   (int)split.staged[0], (const char *)split.staged + 1);
    return ok;
}

int main(void)
{
    WDPBRec here;
    HParamBlockRec source;
    Str255 name;
    Rect bounds = {50, 40, 188, 472};
    Lz4Stream stream;
    char *buffer;
    short count, volume;
    OSErr last_disk_error = noErr;
    int ok;
    InitGraf(&qd.thePort);
    InitFonts();
    InitWindows();
    InitMenus();
    TEInit();
    InitDialogs(NULL);
    InitCursor();
    ToPascal("Verity Installer", name);
    g_window = NewWindow(NULL, &bounds, name, true, documentProc, (WindowPtr)-1, false, 0);
    if (!g_window) {
        SysBeep(1);
        return 1;
    }
    memset(&here, 0, sizeof here);
    if (PBHGetVolSync(&here) != noErr || Volume(0, here.ioWDVRefNum, name, &source) != noErr ||
        !(count = DiskCount(name))) {
        ShowStatus("Open Verity Installer from disk 1 of the set.");
        WaitToQuit();
        return 1;
    }
    {
        SysEnvRec environment;
        memset(&environment, 0, sizeof environment);
        SysEnvirons(curSysEnvVers, &environment);
        g_system7 = environment.systemVersion >= 0x0700;
    }
    volume = source.volumeParam.ioVRefNum;
    if (!SelectTarget())
        return 0;
    buffer = NewPtr(kBufferSize);
    stream.raw = (unsigned char *)NewPtr(kChunk);
    stream.packed = (unsigned char *)NewPtr(kPackedChunk);
    ok = buffer && stream.raw && stream.packed;
    if (ok)
        ok = Install(volume, count, buffer, &stream, &last_disk_error);
    else
        ShowStatus("Not enough memory.");
    if (stream.packed)
        DisposePtr((Ptr)stream.packed);
    if (stream.raw)
        DisposePtr((Ptr)stream.raw);
    if (buffer)
        DisposePtr(buffer);
    if (FlushVol(NULL, g_volume) != noErr) {
        if (ok)
            ShowStatus("Could not flush the target drive.");
        ok = 0;
    }
    if (ok && last_disk_error != noErr)
        ShowStatus("Done. Could not release the last disk (error %d).\rEject it in Finder if still mounted.",
                   last_disk_error);
    else if (ok)
        ShowStatus("Done. Open VerityClassic on the hard drive to play.");
    WaitToQuit();
    return ok ? 0 : 1;
}
