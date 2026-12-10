/* Reads one file out of an AppImage's squashfs (version 4, zstd), as squashfs-tools writes it.
 * Layout (all numbers little-endian, positions from the start of the squashfs):
 *   superblock (96 bytes); metadata blocks of at most 8 KiB, each after a 2-byte header (size, bit 15: stored);
 *   an inode reference is (block position in the inode table << 16) | offset in the block;
 *   directories list entries in runs that share one inode block; a file's data blocks follow one another from its
 *   start, each entry of its block list a size (bit 24: stored, 0: a block of zeros); its tail may be in a fragment.
 * Copyright (C) 2026 Bosman Editor authors. GPL v3 or later (LICENSE). */
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L /* fseeko, ftello */
#endif
#define _FILE_OFFSET_BITS 64
#include "squash.h"

#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "files.h"
#include "zstd.h"

#define META_MAX 8192
#define MAX_FILE_SIZE (64u * 1024u * 1024u) /* a schema file is about 60 KB */
#define MAX_BLOCK (1u << 20)
#define NO_FRAGMENT 0xffffffffu

typedef struct {
    FILE *f;
    uint64_t base;  /* the squashfs part's place in the AppImage */
    uint64_t total; /* the AppImage's size */
    uint32_t block_size, frag_count;
    uint64_t root, inode_table, dir_table, frag_table, bytes_used;
    /* the metadata block read last */
    uint64_t meta_at, meta_next;
    unsigned char meta[META_MAX];
    size_t meta_len;
    int meta_ok;
    char *why;
    size_t why_size;
} squash;

static int fail(squash *q, const char *s) {
    snprintf(q->why, q->why_size, "%s", s);
    return 1;
}

static uint16_t le16(const unsigned char *p) { return (uint16_t)(p[0] | (p[1] << 8)); }
static uint32_t le32(const unsigned char *p) { return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24); }
static uint64_t le64(const unsigned char *p) { return (uint64_t)le32(p) | ((uint64_t)le32(p + 4) << 32); }

static int seek_to(FILE *f, uint64_t at) {
#ifdef _WIN32
    return _fseeki64(f, (long long)at, SEEK_SET);
#else
    return fseeko(f, (off_t)at, SEEK_SET);
#endif
}

/* Reads n bytes at a position of the squashfs. */
static int raw(squash *q, uint64_t at, void *out, size_t n) {
    if (at > q->bytes_used || n > q->bytes_used - at || q->base + at + n > q->total)
        return fail(q, "the file system in the AppImage is cut short");
    if (seek_to(q->f, q->base + at) || fread(out, 1, n, q->f) != n)
        return fail(q, "the AppImage cannot be read");
    return 0;
}

/* Unpacks one block of n bytes to at most cap bytes; stored blocks are copied. Returns the size, or -1. */
static long unpack(squash *q, const unsigned char *src, size_t n, int stored, unsigned char *dst, size_t cap) {
    if (stored) {
        if (n > cap) {
            fail(q, "a block of the file system in the AppImage is too big");
            return -1;
        }
        memcpy(dst, src, n);
        return (long)n;
    }
    size_t r = ZSTD_decompress(dst, cap, src, n);
    if (ZSTD_isError(r)) {
        fail(q, "a block of the file system in the AppImage cannot be unpacked");
        return -1;
    }
    return (long)r;
}

/* Loads the metadata block at a position of the squashfs. */
static int meta_load(squash *q, uint64_t at) {
    if (q->meta_ok && q->meta_at == at)
        return 0;
    unsigned char h[2], src[META_MAX];
    if (raw(q, at, h, 2))
        return 1;
    size_t n = le16(h) & 0x7fff;
    int stored = (le16(h) & 0x8000) != 0;
    if (n == 0 || n > META_MAX)
        return fail(q, "the file system in the AppImage has a bad metadata block");
    if (raw(q, at + 2, src, n))
        return 1;
    long len = unpack(q, src, n, stored, q->meta, META_MAX);
    if (len < 0)
        return 1;
    q->meta_at = at;
    q->meta_next = at + 2 + n;
    q->meta_len = (size_t)len;
    q->meta_ok = 1;
    return 0;
}

/* Reads n bytes of metadata from offset off of the block at a position; they may go on into the next blocks.
 * Leaves *at and *off after them. */
static int meta_read(squash *q, uint64_t *at, size_t *off, void *out, size_t n) {
    unsigned char *o = (unsigned char *)out;
    while (n > 0) {
        if (meta_load(q, *at))
            return 1;
        if (*off > q->meta_len)
            return fail(q, "the file system in the AppImage has a bad reference");
        if (*off == q->meta_len) {
            *at = q->meta_next;
            *off = 0;
            continue;
        }
        size_t take = q->meta_len - *off < n ? q->meta_len - *off : n;
        memcpy(o, q->meta + *off, take);
        o += take;
        n -= take;
        *off += take;
    }
    return 0;
}

typedef struct {
    int type; /* 1 and 8: a folder; 2 and 9: a file */
    /* folder */
    uint64_t dir_block;
    size_t dir_off;
    uint32_t dir_size;
    /* file */
    uint64_t start, size;
    uint32_t fragment, frag_off;
    uint64_t list_at; /* where its block sizes start */
    size_t list_off;
} inode;

static int inode_read(squash *q, uint64_t ref, inode *n) {
    memset(n, 0, sizeof *n);
    uint64_t at = q->inode_table + (ref >> 16);
    size_t off = (size_t)(ref & 0xffff);
    unsigned char h[16], b[40];
    if (meta_read(q, &at, &off, h, 16))
        return 1;
    n->type = le16(h);
    switch (n->type) {
    case 1: /* folder */
        if (meta_read(q, &at, &off, b, 16))
            return 1;
        n->dir_block = le32(b);
        n->dir_size = le16(b + 8);
        n->dir_off = le16(b + 10);
        return 0;
    case 8: /* folder, extended */
        if (meta_read(q, &at, &off, b, 24))
            return 1;
        n->dir_size = le32(b + 4);
        n->dir_block = le32(b + 8);
        n->dir_off = le16(b + 18);
        return 0;
    case 2: /* file */
        if (meta_read(q, &at, &off, b, 16))
            return 1;
        n->start = le32(b);
        n->fragment = le32(b + 4);
        n->frag_off = le32(b + 8);
        n->size = le32(b + 12);
        break;
    case 9: /* file, extended */
        if (meta_read(q, &at, &off, b, 40))
            return 1;
        n->start = le64(b);
        n->size = le64(b + 8);
        n->fragment = le32(b + 28);
        n->frag_off = le32(b + 32);
        break;
    default:
        return 0; /* a link, a device or another kind: the caller refuses it */
    }
    n->list_at = at;
    n->list_off = off;
    return 0;
}

/* Finds name in a folder. Returns 0 with the entry's inode reference, 1 on an error, 2 when it is not there. */
static int dir_find(squash *q, const inode *d, const char *name, size_t name_len, uint64_t *ref) {
    if (d->dir_size < 3)
        return 2; /* an empty folder */
    uint64_t at = q->dir_table + d->dir_block;
    size_t off = d->dir_off, left = d->dir_size - 3;
    while (left >= 12) {
        unsigned char h[12];
        if (meta_read(q, &at, &off, h, 12))
            return 1;
        left -= 12;
        uint32_t count = le32(h) + 1, start = le32(h + 4);
        if (count > 256)
            return fail(q, "the file system in the AppImage has a bad folder");
        for (uint32_t i = 0; i < count; i++) {
            unsigned char e[8];
            char entry[257];
            if (left < 8 || meta_read(q, &at, &off, e, 8))
                return left < 8 ? fail(q, "the file system in the AppImage has a bad folder") : 1;
            left -= 8;
            size_t len = (size_t)le16(e + 6) + 1;
            if (len > 256 || left < len)
                return fail(q, "the file system in the AppImage has a bad folder");
            if (meta_read(q, &at, &off, entry, len))
                return 1;
            left -= len;
            if (len == name_len && memcmp(entry, name, len) == 0) {
                *ref = ((uint64_t)start << 16) | le16(e);
                return 0;
            }
        }
    }
    return 2;
}

static unsigned char *file_read(squash *q, const inode *n, size_t *size_out) {
    if (n->size > MAX_FILE_SIZE) {
        fail(q, "the file in the AppImage is too big to be a schema file");
        return NULL;
    }
    size_t size = (size_t)n->size, bs = q->block_size;
    size_t blocks = n->fragment == NO_FRAGMENT ? (size + bs - 1) / bs : size / bs;
    unsigned char *out = (unsigned char *)malloc(size ? size : 1), *src = (unsigned char *)malloc(bs),
                  *tmp = (unsigned char *)malloc(bs);
    if (!out || !src || !tmp) {
        free(out), free(src), free(tmp);
        fail(q, "out of memory");
        return NULL;
    }
    uint64_t at = n->list_at, data = n->start;
    size_t off = n->list_off, done = 0;
    for (size_t i = 0; i < blocks; i++) {
        unsigned char e[4];
        if (meta_read(q, &at, &off, e, 4))
            goto bad;
        uint32_t len = le32(e) & 0xffffff;
        int stored = (le32(e) & 0x1000000) != 0;
        size_t want = size - done < bs ? size - done : bs;
        if (len == 0) { /* a block of zeros */
            memset(out + done, 0, want);
        } else {
            if (len > bs || raw(q, data, src, len))
                goto bad_block;
            long got = unpack(q, src, len, stored, tmp, bs);
            if (got < 0 || (size_t)got < want)
                goto bad_block;
            memcpy(out + done, tmp, want);
            data += len;
        }
        done += want;
    }
    if (done < size) { /* the tail is in a fragment */
        if (n->fragment >= q->frag_count)
            goto bad_block;
        unsigned char p[8], fe[16];
        if (raw(q, q->frag_table + 8ull * (n->fragment / 512), p, 8))
            goto bad;
        uint64_t fat = le64(p);
        size_t foff = (n->fragment % 512) * 16;
        if (meta_read(q, &fat, &foff, fe, 16))
            goto bad;
        uint64_t fstart = le64(fe);
        uint32_t flen = le32(fe + 8) & 0xffffff;
        int stored = (le32(fe + 8) & 0x1000000) != 0;
        if (flen == 0 || flen > bs || raw(q, fstart, src, flen))
            goto bad_block;
        long got = unpack(q, src, flen, stored, tmp, bs);
        if (got < 0 || (size_t)n->frag_off + (size - done) > (size_t)got)
            goto bad_block;
        memcpy(out + done, tmp + n->frag_off, size - done);
    }
    free(src), free(tmp);
    *size_out = size;
    return out;
bad_block:
    if (!q->why[0])
        fail(q, "the file in the AppImage has a bad block");
bad:
    free(out), free(src), free(tmp);
    return NULL;
}

static int elf_end(FILE *f, uint64_t *end) {
    unsigned char h[64];
    if (seek_to(f, 0) || fread(h, 1, 64, f) != 64)
        return 1;
    if (memcmp(h, "\x7f" "ELF", 4) != 0 || h[4] != 2 || h[5] != 1) /* 64-bit, little-endian */
        return 1;
    /* As the AppImage runtime does: the end of the section header table, or the end of the last section when that is
     * later. */
    uint64_t shoff = le64(h + 0x28);
    unsigned entsize = le16(h + 0x3a), count = le16(h + 0x3c);
    if (shoff > ((uint64_t)1 << 40))
        return 1;
    *end = shoff + (uint64_t)entsize * count;
    if (count > 0 && entsize >= 0x28) {
        unsigned char sh[16];
        if (seek_to(f, shoff + (uint64_t)entsize * (count - 1) + 0x18) || fread(sh, 1, 16, f) != 16)
            return 1;
        uint64_t off = le64(sh), size = le64(sh + 8);
        if (off <= ((uint64_t)1 << 40) && size <= ((uint64_t)1 << 40) && off + size > *end)
            *end = off + size;
    }
    return 0;
}

int is_appimage(const char *path) {
    if (path_kind(path) != PATH_FILE)
        return 0;
    FILE *f = open_read(path);
    if (!f)
        return 0;
    unsigned char h[11];
    int yes = fread(h, 1, 11, f) == 11 && memcmp(h, "\x7f" "ELF", 4) == 0 && h[8] == 'A' && h[9] == 'I' &&
              h[10] == 2;
    fclose(f);
    return yes;
}

unsigned char *appimage_read(const char *path, const char *inner, size_t *size, char *why, size_t why_size) {
    squash q;
    memset(&q, 0, sizeof q);
    q.why = why;
    q.why_size = why_size;
    why[0] = 0;
    q.f = open_read(path);
    if (!q.f) {
        snprintf(why, why_size, "%s", strerror(errno));
        return NULL;
    }
    unsigned char *result = NULL;
    unsigned char sb[96];
    if (seek_to(q.f, 0) || fseek(q.f, 0, SEEK_END) != 0) {
        fail(&q, "the AppImage cannot be read");
        goto done;
    }
#ifdef _WIN32
    q.total = (uint64_t)_ftelli64(q.f);
#else
    q.total = (uint64_t)ftello(q.f);
#endif
    if (elf_end(q.f, &q.base) || q.base + 96 > q.total) {
        fail(&q, "it is not an AppImage of the game");
        goto done;
    }
    q.bytes_used = 96;
    if (raw(&q, 0, sb, 96))
        goto done;
    if (le32(sb) != 0x73717368 || le16(sb + 28) != 4) {
        fail(&q, "it holds no squashfs file system of version 4, so it is not an AppImage of the game");
        goto done;
    }
    if (le16(sb + 20) != 6) {
        fail(&q, "its file system is packed with a method other than zstd, which the game's AppImage uses");
        goto done;
    }
    q.block_size = le32(sb + 12);
    q.frag_count = le32(sb + 16);
    q.root = le64(sb + 32);
    q.bytes_used = le64(sb + 40);
    q.inode_table = le64(sb + 64);
    q.dir_table = le64(sb + 72);
    q.frag_table = le64(sb + 80);
    if (q.block_size < 4096 || q.block_size > MAX_BLOCK || q.bytes_used > q.total - q.base) {
        fail(&q, "the file system in the AppImage is cut short or damaged");
        goto done;
    }
    inode n;
    if (inode_read(&q, q.root, &n))
        goto done;
    for (const char *p = inner; *p;) {
        const char *slash = strchr(p, '/');
        size_t len = slash ? (size_t)(slash - p) : strlen(p);
        if (n.type != 1 && n.type != 8) {
            snprintf(why, why_size, "%.*s in the AppImage is not a folder", (int)(p - inner), inner);
            goto done;
        }
        uint64_t ref = 0;
        int r = dir_find(&q, &n, p, len, &ref);
        if (r == 2) {
            snprintf(why, why_size, "the AppImage holds no %s", inner);
            goto done;
        }
        if (r || inode_read(&q, ref, &n))
            goto done;
        p = slash ? slash + 1 : p + len;
    }
    if (n.type != 2 && n.type != 9) {
        snprintf(why, why_size, "%s in the AppImage is not a plain file", inner);
        goto done;
    }
    result = file_read(&q, &n, size);
done:
    fclose(q.f);
    return result;
}
