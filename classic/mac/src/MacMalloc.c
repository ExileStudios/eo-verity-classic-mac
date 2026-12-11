/* The small-memory build's malloc, in place of Retro68's (libretrocrt's malloc.c, a NewPtr for every block).
 *
 * The game makes and frees thousands of small blocks (strings, tree nodes, sprites' records). As one nonrelocatable
 * Memory Manager block each, they are scattered through the heap and split the room the large ones need: on the SE
 * a map change then found 81 KB free in no piece larger than 12 KB. Here a block of up to kSmallLimit bytes comes
 * from 8 KB pools taken from the Memory Manager, a freed one goes on a list for its size class and is reused for the
 * next block of that class, and only larger blocks are Memory Manager blocks of their own. Every block has a
 * 4-byte header before it: its size class, or kLarge.
 *
 * And a reserve (VerityReserveRelease): a block taken at start-up, low in the heap, and given back just before the
 * game's own graphics are made, so that they find one room of that size.
 * classic/docs/DEVIATIONS.md, "Memory". */
#include <Memory.h>

#include <stddef.h>
#include <string.h>

enum { kSmallLimit = 256, kPoolBytes = 8 * 1024, kClasses = 12, kLarge = 0xFFFF, kHeader = 4 };

/* Block sizes (the header included) of each class, rising; a request takes the first that holds it. */
static const unsigned short kClassBytes[kClasses] = {12, 16, 24, 32, 48, 64, 96, 128, 160, 192, 224, 260};

static void *free_lists[kClasses];
static char *pool_next;
static char *pool_end;
static Ptr reserve;

static int ClassFor(size_t bytes)
{
    for (int i = 0; i < kClasses; ++i)
        if (bytes + kHeader <= kClassBytes[i])
            return i;
    return -1;
}

static void *Header(void *block, unsigned short tag)
{
    *(unsigned short *)block = tag;
    return (char *)block + kHeader;
}

void *malloc(size_t bytes)
{
    const int size_class = ClassFor(bytes);
    if (size_class < 0) {
        Ptr block = NewPtr((Size)(bytes + kHeader));
        return block ? Header(block, kLarge) : NULL;
    }
    void *block = free_lists[size_class];
    if (block) {
        free_lists[size_class] = *(void **)block;
        return Header(block, (unsigned short)size_class);
    }
    const unsigned need = kClassBytes[size_class];
    if (pool_next == NULL || (size_t)(pool_end - pool_next) < need) {
        /* The rest of the old pool goes to the lists of the classes it holds, largest first. */
        for (int i = kClasses - 1; i >= 0 && pool_next; --i)
            while ((size_t)(pool_end - pool_next) >= kClassBytes[i]) {
                *(void **)pool_next = free_lists[i];
                free_lists[i] = pool_next;
                pool_next += kClassBytes[i];
            }
        Ptr pool = NewPtr(kPoolBytes);
        if (pool == NULL)
            return NULL;
        pool_next = pool;
        pool_end = pool + kPoolBytes;
    }
    block = pool_next;
    pool_next += need;
    return Header(block, (unsigned short)size_class);
}

void free(void *pointer)
{
    if (pointer == NULL)
        return;
    char *block = (char *)pointer - kHeader;
    const unsigned short tag = *(unsigned short *)block;
    if (tag == kLarge) {
        DisposePtr(block);
        return;
    }
    *(void **)block = free_lists[tag];
    free_lists[tag] = block;
}

static size_t Capacity(void *pointer)
{
    char *block = (char *)pointer - kHeader;
    const unsigned short tag = *(unsigned short *)block;
    if (tag == kLarge)
        return (size_t)GetPtrSize(block) - kHeader;
    return (size_t)kClassBytes[tag] - kHeader;
}

void *realloc(void *pointer, size_t bytes)
{
    if (pointer == NULL)
        return malloc(bytes);
    if (bytes == 0) {
        free(pointer);
        return NULL;
    }
    const size_t capacity = Capacity(pointer);
    if (bytes <= capacity && (ClassFor(bytes) < 0) == (ClassFor(capacity) < 0))
        return pointer;
    void *moved = malloc(bytes);
    if (moved == NULL)
        return NULL;
    memcpy(moved, pointer, capacity < bytes ? capacity : bytes);
    free(pointer);
    return moved;
}

void *calloc(size_t count, size_t size)
{
    const size_t bytes = count * size;
    if (size != 0 && bytes / size != count)
        return NULL;
    void *block = malloc(bytes);
    if (block)
        memset(block, 0, bytes);
    return block;
}

struct _reent;
void *_malloc_r(struct _reent *reent, size_t bytes) { (void)reent; return malloc(bytes); }
void _free_r(struct _reent *reent, void *pointer) { (void)reent; free(pointer); }
void *_realloc_r(struct _reent *reent, void *pointer, size_t bytes) { (void)reent; return realloc(pointer, bytes); }
void *_calloc_r(struct _reent *reent, size_t count, size_t size) { (void)reent; return calloc(count, size); }

/* Retro68's start-up refers to this so that its malloc.c is linked; this file stands in for it. */
void referenceMyMalloc(void) {}

void VerityReserveTake(long bytes)
{
    if (reserve == NULL)
        reserve = NewPtr(bytes);
}

void VerityReserveRelease(void)
{
    if (reserve) {
        DisposePtr(reserve);
        reserve = NULL;
    }
}
