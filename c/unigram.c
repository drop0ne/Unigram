#include "unigram.h"
#include <stdlib.h>
#include <string.h>

_Static_assert(SIZE_MAX >= UINT32_MAX, "Unigram requires at least 32-bit size_t");
enum { BASE = 256, WIDTH = 32, MAX_FILE = 1048576, MAX_INPUT = 262144 };

typedef struct {
    uint32_t cost;
    uint16_t id;
    uint8_t len, bytes[WIDTH];
} piece;

struct ug_model {
    uint32_t fallback;
    size_t count;
    uint8_t longest[BASE];
    piece *pieces;
    const piece **index;
};

void ug_free(ug_model *m)
{
    if (m) {
        free(m->index);
        free(m->pieces);
        free(m);
    }
}

size_t ug_size(const ug_model *m) { return m ? BASE + m->count : 0; }

static int number(const uint8_t *s, size_t n, uint32_t *out)
{
    if (!n || n > 10 || (n > 1 && s[0] == '0')) return 0;
    uint64_t x = 0;
    for (size_t i = 0; i < n; ++i) {
        if (s[i] < '0' || s[i] > '9') return 0;
        x = 10 * x + (unsigned)(s[i] - '0');
    }
    if (x > 1000000000) return 0;
    *out = (uint32_t)x;
    return 1;
}

static int hex(uint8_t c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    return -1;
}

static int compare(const void *a, const void *b)
{
    const piece *x = *(const piece *const *)a, *y = *(const piece *const *)b;
    if (x->len != y->len) return (int)x->len - (int)y->len;
    return memcmp(x->bytes, y->bytes, x->len);
}

ug_status ug_load(const uint8_t *wire, size_t n, ug_model **out)
{
    if (!out) return UG_INVALID;
    *out = NULL;
    if (n > MAX_FILE) return UG_LIMIT;
    if (!wire || n < 6 || wire[n - 1] != '\n' || memcmp(wire, "UG1\t", 4))
        return UG_INVALID;
    const uint8_t *end = wire + n;
    const uint8_t *line = memchr(wire, '\n', n);
    uint32_t fallback;
    if (!number(wire + 4, (size_t)(line - (wire + 4)), &fallback)) return UG_INVALID;
    const uint8_t *p = line + 1;
    size_t count = 0;
    for (const uint8_t *q = p; q < end; ++q)
        if (*q == '\n') ++count;
    if (count > 65536 - BASE) return UG_LIMIT;
    ug_model *m = malloc(sizeof *m);
    if (!m) return UG_NOMEM;
    *m = (ug_model){.fallback = fallback, .count = count};
    if (count) {
        m->pieces = malloc(count * sizeof *m->pieces);
        m->index = malloc(count * sizeof *m->index);
        if (!m->pieces || !m->index) {
            ug_free(m);
            return UG_NOMEM;
        }
    }
    for (size_t i = 0; i < count; ++i) {
        line = memchr(p, '\n', (size_t)(end - p));
        const uint8_t *tab = memchr(p, '\t', (size_t)(line - p));
        piece *x = &m->pieces[i];
        if (!tab || !number(p, (size_t)(tab - p), &x->cost)) goto bad;
        size_t digits = (size_t)(line - tab - 1);
        if (!digits || digits % 2 || digits > 2 * WIDTH) goto bad;
        x->len = (uint8_t)(digits / 2);
        x->id = (uint16_t)(BASE + i);
        for (size_t j = 0; j < x->len; ++j) {
            int hi = hex(tab[1 + 2 * j]), lo = hex(tab[2 + 2 * j]);
            if (hi < 0 || lo < 0) goto bad;
            x->bytes[j] = (uint8_t)(hi * 16 + lo);
        }
        uint8_t *longest = &m->longest[x->bytes[0]];
        if (*longest < x->len) *longest = x->len;
        m->index[i] = x;
        p = line + 1;
    }
    if (count > 1) qsort(m->index, count, sizeof *m->index, compare);
    for (size_t i = 1; i < count; ++i)
        if (!compare(&m->index[i-1], &m->index[i])) goto bad;
    *out = m;
    return UG_OK;
bad:
    ug_free(m);
    return UG_INVALID;
}

static size_t length(const ug_model *m, uint16_t id)
{
    return id < BASE ? 1 : m->pieces[id - BASE].len;
}

ug_status ug_encode(const ug_model *m, const uint8_t *data, size_t n,
                    uint16_t **ids, size_t *count, uint64_t *score)
{
    if (ids) *ids = NULL;
    if (count) *count = 0;
    if (score) *score = 0;
    if (!m || (!data && n) || !ids || !count || !score) return UG_INVALID;
    if (n > MAX_INPUT) return UG_LIMIT;
    if (!n) return UG_OK;
    uint64_t *cost = malloc((n + 1) * sizeof *cost);
    uint16_t *choice = malloc(n * sizeof *choice);
    if (!cost || !choice) {
        free(cost);
        free(choice);
        return UG_NOMEM;
    }
    cost[n] = 0;
    for (size_t pos = n; pos-- > 0;) {
        uint8_t byte = data[pos];
        choice[pos] = byte;
        cost[pos] = m->fallback + cost[pos + 1];
        piece key;
        const piece *needle = &key;
        for (size_t len = 1; len <= m->longest[byte] && len <= n - pos; ++len) {
            key.bytes[len-1] = data[pos + len - 1];
            key.len = (uint8_t)len;
            const piece *const *found = bsearch(&needle, m->index, m->count,
                                                sizeof *m->index, compare);
            if (!found) continue;
            const piece *x = *found;
            uint64_t candidate = x->cost + cost[pos + len];
            if (candidate < cost[pos] || (candidate == cost[pos] && x->id < choice[pos])) {
                choice[pos] = x->id;
                cost[pos] = candidate;
            }
        }
    }
    *score = cost[0];
    free(cost);
    /* Every piece consumes at least one byte. Reuse the choice buffer. */
    for (size_t pos = 0; pos < n;) {
        uint16_t id = choice[pos];
        choice[(*count)++] = id;
        pos += length(m, id);
    }
    *ids = choice;
    return UG_OK;
}

ug_status ug_decode(const ug_model *m, const uint16_t *ids, size_t count,
                    uint8_t **data, size_t *n)
{
    if (data) *data = NULL;
    if (n) *n = 0;
    if (!m || (!ids && count) || !data || !n) return UG_INVALID;
    if (count > MAX_INPUT) return UG_LIMIT;
    if (!count) return UG_OK;
    size_t bytes = 0;
    for (size_t i = 0; i < count; ++i) {
        if (ids[i] >= ug_size(m)) return UG_INVALID;
        bytes += length(m, ids[i]);
    }
    uint8_t *p = malloc(bytes);
    if (!p) return UG_NOMEM;
    for (size_t i = 0; i < count; ++i) {
        if (ids[i] < BASE) p[(*n)++] = (uint8_t)ids[i];
        else {
            const piece *x = &m->pieces[ids[i] - BASE];
            memcpy(p + *n, x->bytes, x->len);
            *n += x->len;
        }
    }
    *data = p;
    return UG_OK;
}
