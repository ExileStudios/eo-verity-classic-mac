/*
 * Installer.c - "Verity Installer": puts EO Verity Classic Mac together on a small Mac's hard disk from the 800K disk
 * set (classic/tools/se_diskset.py). The app is 2.4 MB, more than a disk holds, so the set carries it as numbered
 * parts; the data comes in folders named "Verity Data 1", "Verity Data 2", ... that each hold part of the data
 * folder's tree.
 *
 * The player copies everything on every disk into one folder on the hard disk (no two disks share a name, so the
 * Finder never has to merge anything) and opens this program there. It
 *   1. joins "VerityClassic.part1", ".part2", ... (one LZ4C stream of one MacBinary file, cut in pieces) into the
 *      app, with its resource fork, type and creator, and checks its length against the MacBinary header;
 *   2. moves every file in every "Verity Data N" folder into the matching place in "data" (a move within the disk:
 *      nothing is copied twice), then removes the emptied folders and the parts;
 *   3. joins the files that came as "name.vpart1", ".vpart2", ..., and expands the LZ4C-compressed ones in place,
 *      each written into room reserved in one piece where the disk has it.
 * Plain C with the Toolbox's File Manager and Retro68's console window; System 6 and later.
 */
#include <Files.h>
#include <Memory.h>
#include <OSUtils.h>

#include <stdio.h>
#include <string.h>

enum { kBufferSize = 16 * 1024, kMacBinaryHeader = 128 };

static short g_volume;
static long g_folder; /* the folder this program was opened in */
static int g_system7; /* System 7 or later: PBHOpenDF is there */

static void ToPascal(const char *text, Str255 out)
{
    size_t length = strlen(text);
    if (length > 255)
        length = 255;
    out[0] = (unsigned char)length;
    memcpy(out + 1, text, length);
}

/* The entry `name` in folder `directory`: 1 a folder (its ID in *id), 2 a file, 0 none. */
static int Lookup(long directory, ConstStr255Param name, long *id)
{
    CInfoPBRec info;
    Str255 copy;
    memcpy(copy, name, name[0] + 1);
    memset(&info, 0, sizeof info);
    info.hFileInfo.ioNamePtr = copy;
    info.hFileInfo.ioVRefNum = g_volume;
    info.hFileInfo.ioDirID = directory;
    if (PBGetCatInfoSync(&info) != noErr)
        return 0;
    if (info.hFileInfo.ioFlAttrib & ioDirMask) {
        *id = info.dirInfo.ioDrDirID;
        return 1;
    }
    return 2;
}

/* The folder `name` in `directory`, made if it is not there. 0 when it cannot be had. */
static long Folder(long directory, ConstStr255Param name)
{
    long id = 0;
    Str255 copy;
    switch (Lookup(directory, name, &id)) {
    case 1:
        return id;
    case 2:
        return 0;
    default:
        break;
    }
    memcpy(copy, name, name[0] + 1);
    {
        HParamBlockRec create;
        memset(&create, 0, sizeof create);
        create.fileParam.ioNamePtr = copy;
        create.fileParam.ioVRefNum = g_volume;
        create.fileParam.ioDirID = directory;
        if (PBDirCreateSync(&create) != noErr)
            return 0;
        return create.fileParam.ioDirID;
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
    return ((long)bytes[0] << 24) | ((long)bytes[1] << 16) | ((long)bytes[2] << 8) | (long)bytes[3];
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
            if (raw <= 0 || raw > kChunk)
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
    if (!StreamOpen(stream) || !StreamRead(stream, (char *)header, sizeof header)) {
        if (parts.reference)
            FSClose(parts.reference);
        printf("No VerityClassic.part1 here: the app is put together already, or the disks' files are missing.\n");
        return parts.part > 1 ? 0 : -1;
    }
    if (header[0] != 0 || header[1] == 0 || header[1] > 63 || header[74] != 0) {
        printf("VerityClassic.part1 is not the start of the app.\n");
        return 0;
    }
    memcpy(name, header + 1, header[1] + 1);
    data_length = Big32(header + 83);
    resource_length = Big32(header + 87);
    printf("Putting the app together: %ld + %ld bytes ", data_length, resource_length);
    HDelete(g_volume, g_folder, name);
    if (HCreate(g_volume, g_folder, name, (OSType)Big32(header + 69), (OSType)Big32(header + 65)) != noErr) {
        printf("\nThe app could not be made (is the disk full or locked?).\n");
        return 0;
    }
    /* PBHOpenDF is System 7's; System 6 has HOpen alone. */
    ok = (g_system7 && HOpenDF(g_volume, g_folder, name, fsWrPerm, &data) == noErr) ||
         HOpen(g_volume, g_folder, name, fsWrPerm, &data) == noErr;
    ok = ok && HOpenRF(g_volume, g_folder, name, fsWrPerm, &resource) == noErr;
    ok = ok && CopyFork(stream, data, data_length, buffer);
    printf(".");
    ok = ok && CopyFork(stream, resource, resource_length, buffer);
    printf(".\n");
    if (data)
        FSClose(data);
    if (resource)
        FSClose(resource);
    if (parts.reference)
        FSClose(parts.reference);
    if (!ok) {
        HDelete(g_volume, g_folder, name);
        printf("A part is missing or cut short (part %d). Copy every disk again, then open this again.\n",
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
            HDelete(g_volume, g_folder, pascal_name);
        }
    }
    printf("The app is ready: %.*s\n", (int)name[0], (const char *)name + 1);
    return 1;
}

/* ---- 2. the data folders ---- */

static long g_moved;

/* Every entry of folder `from` moved into folder `to`, folders merged; `from` is left empty. */
static int MoveTree(long from, long to)
{
    for (;;) {
        CInfoPBRec info;
        Str255 name;
        CMovePBRec move;
        long existing;
        memset(&info, 0, sizeof info);
        name[0] = 0;
        info.hFileInfo.ioNamePtr = name;
        info.hFileInfo.ioVRefNum = g_volume;
        info.hFileInfo.ioDirID = from;
        info.hFileInfo.ioFDirIndex = 1; /* always the first: what is moved out leaves the list */
        if (PBGetCatInfoSync(&info) != noErr)
            return 1;
        if (info.hFileInfo.ioFlAttrib & ioDirMask) {
            const long source = info.dirInfo.ioDrDirID;
            const long target = Folder(to, name);
            if (!target || !MoveTree(source, target))
                return 0;
            if (HDelete(g_volume, from, name) != noErr)
                return 0;
            continue;
        }
        if (Lookup(to, name, &existing) == 2)
            HDelete(g_volume, to, name); /* a later disk's file replaces an earlier one's */
        memset(&move, 0, sizeof move);
        move.ioNamePtr = name;
        move.ioVRefNum = g_volume;
        move.ioDirID = from;
        move.ioNewName = NULL;
        move.ioNewDirID = to;
        if (PBCatMoveSync(&move) != noErr)
            return 0;
        if (++g_moved % 50 == 0)
            printf(".");
    }
}

/* A data file larger than a disk travels as "name.vpart1", "name.vpart2", ... (in the same place of the tree, on
 * different disks): once every part is in its folder, they are joined into "name" (data forks only). */
static int JoinSplitFiles(long folder, char *buffer)
{
    short index = 1;
    for (;;) {
        CInfoPBRec info;
        Str255 name;
        size_t length;
        memset(&info, 0, sizeof info);
        name[0] = 0;
        info.hFileInfo.ioNamePtr = name;
        info.hFileInfo.ioVRefNum = g_volume;
        info.hFileInfo.ioDirID = folder;
        info.hFileInfo.ioFDirIndex = index;
        if (PBGetCatInfoSync(&info) != noErr)
            return 1;
        if (info.hFileInfo.ioFlAttrib & ioDirMask) {
            if (!JoinSplitFiles(info.dirInfo.ioDrDirID, buffer))
                return 0;
            ++index;
            continue;
        }
        length = name[0];
        if (length > 7 && memcmp(name + 1 + length - 7, ".vpart1", 7) == 0) {
            char base[64], part_name[80];
            Str255 pascal_base, pascal_part;
            short out = 0;
            int part;
            memcpy(base, name + 1, length - 7);
            base[length - 7] = 0;
            ToPascal(base, pascal_base);
            HDelete(g_volume, folder, pascal_base);
            if (HCreate(g_volume, folder, pascal_base, '????', '????') != noErr ||
                HOpen(g_volume, folder, pascal_base, fsWrPerm, &out) != noErr)
                return 0;
            for (part = 1;; ++part) {
                short in = 0;
                long chunk;
                OSErr error;
                sprintf(part_name, "%s.vpart%d", base, part);
                ToPascal(part_name, pascal_part);
                if (HOpen(g_volume, folder, pascal_part, fsRdPerm, &in) != noErr)
                    break;
                do {
                    long written;
                    chunk = kBufferSize;
                    error = FSRead(in, &chunk, buffer);
                    written = chunk;
                    if (chunk > 0 && (FSWrite(out, &written, buffer) != noErr || written != chunk)) {
                        FSClose(in);
                        FSClose(out);
                        return 0;
                    }
                } while (error == noErr && chunk > 0);
                FSClose(in);
                HDelete(g_volume, folder, pascal_part);
            }
            FSClose(out);
            printf("Joined %s from %d parts\n", base, part - 1);
            index = 1; /* the folder's list changed: start it again */
            continue;
        }
        ++index;
    }
}

static int FileRead(void *context, char *buffer, long count)
{
    long got = count;
    return FSRead(*(short *)context, &got, buffer) == noErr && got == count;
}

/* Every 'LZ4C' file under `folder` written out as what it holds (data forks), in its place. */
static int ExpandFiles(long folder, Lz4Stream *stream, char *buffer)
{
    short index;
    for (index = 1;; ++index) {
        CInfoPBRec info;
        Str255 name, temporary;
        char magic[4];
        short in = 0, out = 0;
        long got = 4;
        int ok;
        memset(&info, 0, sizeof info);
        name[0] = 0;
        info.hFileInfo.ioNamePtr = name;
        info.hFileInfo.ioVRefNum = g_volume;
        info.hFileInfo.ioDirID = folder;
        info.hFileInfo.ioFDirIndex = index;
        if (PBGetCatInfoSync(&info) != noErr)
            return 1;
        if (info.hFileInfo.ioFlAttrib & ioDirMask) {
            if (!ExpandFiles(info.dirInfo.ioDrDirID, stream, buffer))
                return 0;
            continue;
        }
        if (info.hFileInfo.ioFlLgLen < 8 || HOpen(g_volume, folder, name, fsRdPerm, &in) != noErr)
            continue;
        if (FSRead(in, &got, magic) != noErr || got != 4 || memcmp(magic, "LZ4C", 4) != 0) {
            FSClose(in);
            continue;
        }
        SetFPos(in, fsFromStart, 0);
        memcpy(temporary, name, name[0] + 1);
        if (temporary[0] > 30)
            temporary[0] = 30;
        temporary[++temporary[0]] = '~';
        HDelete(g_volume, folder, temporary);
        stream->read = FileRead;
        stream->context = &in;
        ok = HCreate(g_volume, folder, temporary, info.hFileInfo.ioFlFndrInfo.fdCreator,
                     info.hFileInfo.ioFlFndrInfo.fdType) == noErr &&
             HOpen(g_volume, folder, temporary, fsWrPerm, &out) == noErr && StreamOpen(stream);
        if (ok)
            Reserve(out, stream->raw_length);
        while (ok && stream->left + (stream->raw_length - stream->raw_position) > 0) {
            long chunk = stream->left + (stream->raw_length - stream->raw_position);
            long written;
            if (chunk > kBufferSize)
                chunk = kBufferSize;
            written = chunk;
            ok = StreamRead(stream, buffer, chunk) && FSWrite(out, &written, buffer) == noErr && written == chunk;
        }
        FSClose(in);
        if (out)
            FSClose(out);
        if (!ok) {
            HDelete(g_volume, folder, temporary);
            printf("\nCould not expand %.*s.\n", (int)name[0], (const char *)name + 1);
            return 0;
        }
        HDelete(g_volume, folder, name);
        HRename(g_volume, folder, temporary, name);
        if (++g_moved % 50 == 0)
            printf("+");
    }
}

static int MergeData(char *buffer, Lz4Stream *stream)
{
    Str255 data_name;
    long data;
    int set, found = 0;
    ToPascal("data", data_name);
    data = Folder(g_folder, data_name);
    if (!data) {
        printf("No room for the data folder.\n");
        return 0;
    }
    for (set = 1; set <= 99; ++set) {
        char name[32];
        Str255 pascal_name;
        long source;
        sprintf(name, "Verity Data %d", set);
        ToPascal(name, pascal_name);
        if (Lookup(g_folder, pascal_name, &source) != 1)
            continue;
        found++;
        printf("Moving %s into data ", name);
        if (!MoveTree(source, data)) {
            printf("\nCould not move everything from %s.\n", name);
            return 0;
        }
        HDelete(g_volume, g_folder, pascal_name);
        printf("\n");
    }
    if (!found)
        printf("No Verity Data folders here: the data is in place already.\n");
    else
        printf("%ld data files in place.\n", g_moved);
    if (!JoinSplitFiles(data, buffer)) {
        printf("A large data file could not be joined (a part is missing?).\n");
        return 0;
    }
    printf("Expanding the compressed data files ");
    if (!ExpandFiles(data, stream, buffer))
        return 0;
    printf("\n");
    return 1;
}

int main(void)
{
    WDPBRec here;
    Lz4Stream stream;
    char *buffer;
    int app, data;
    printf("Verity Installer\n\n");
    /* The default directory the Finder opened this program in: its volume and folder ID. */
    memset(&here, 0, sizeof here);
    if (PBHGetVolSync(&here) != noErr) {
        printf("Cannot tell which folder this is in.\n");
        return 1;
    }
    g_volume = here.ioWDVRefNum;
    g_folder = here.ioWDDirID;
    {
        SysEnvRec environment;
        memset(&environment, 0, sizeof environment);
        SysEnvirons(curSysEnvVers, &environment);
        g_system7 = environment.systemVersion >= 0x0700;
    }
    buffer = NewPtr(kBufferSize);
    stream.raw = (unsigned char *)NewPtr(kChunk);
    stream.packed = (unsigned char *)NewPtr(kPackedChunk);
    if (!buffer || !stream.raw || !stream.packed) {
        printf("Not enough memory.\n");
        return 1;
    }
    app = JoinApp(buffer, &stream);
    data = MergeData(buffer, &stream);
    DisposePtr((Ptr)stream.packed);
    DisposePtr((Ptr)stream.raw);
    DisposePtr(buffer);
    FlushVol(NULL, g_volume);
    printf("\n%s\n", app != 0 && data ? "Done. Open VerityClassic to play." : "Not finished: see above.");
    printf("(Press Return to quit.)\n");
    getchar();
    return app != 0 && data ? 0 : 1;
}
