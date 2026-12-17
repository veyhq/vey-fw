#include "vey_fw.h"
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <ctype.h>

const char *fw_status_str(fw_status st) {
    switch (st) {
        case FW_OK:              return "ok";
        case FW_ERR_INVALID:     return "invalid argument";
        case FW_ERR_OOM:         return "out of memory";
        case FW_ERR_IO:          return "io error";
        case FW_ERR_NET:         return "network error";
        case FW_ERR_HTTP:        return "http error";
        case FW_ERR_TIMEOUT:     return "timeout";
        case FW_ERR_CANCELLED:   return "cancelled";
        case FW_ERR_PARSE:       return "parse error";
        case FW_ERR_TOO_LARGE:   return "payload too large";
        case FW_ERR_NOT_FOUND:   return "not found";
        case FW_ERR_UNSUPPORTED: return "unsupported";
        default:                 return "unknown error";
    }
}

/* --------------------------------------------------------------- arena */
typedef struct fw_arena_block {
    struct fw_arena_block *next;
    size_t cap;
    size_t used;
    uint64_t _align_pad;
} fw_arena_block;

static uint8_t *block_data(fw_arena_block *b) {
    return (uint8_t *)(b + 1);
}

struct fw_arena {
    fw_arena_block *head;
    size_t default_cap;
};

static fw_arena_block *arena_new_block(size_t cap) {
    fw_arena_block *b = (fw_arena_block *)malloc(sizeof(fw_arena_block) + cap);
    if (!b) return NULL;
    b->next = NULL;
    b->cap = cap;
    b->used = 0;
    return b;
}

fw_arena *fw_arena_create(size_t initial_block_bytes) {
    if (initial_block_bytes < 1024) initial_block_bytes = 16384;
    fw_arena *a = (fw_arena *)malloc(sizeof(*a));
    if (!a) return NULL;
    a->default_cap = initial_block_bytes;
    a->head = arena_new_block(initial_block_bytes);
    if (!a->head) {
        free(a);
        return NULL;
    }
    return a;
}

void fw_arena_destroy(fw_arena *a) {
    if (!a) return;
    fw_arena_block *b = a->head;
    while (b) {
        fw_arena_block *nx = b->next;
        free(b);
        b = nx;
    }
    free(a);
}

void fw_arena_reset(fw_arena *a) {
    if (!a || !a->head) return;
    /* Keep the largest/first block, free extras */
    fw_arena_block *b = a->head->next;
    while (b) {
        fw_arena_block *nx = b->next;
        free(b);
        b = nx;
    }
    a->head->next = NULL;
    a->head->used = 0;
}

void *fw_arena_alloc(fw_arena *a, size_t size, size_t align) {
    if (!a) return NULL;
    if (align == 0) align = sizeof(void *);
    if ((align & (align - 1)) != 0) align = 16;
    if (size == 0) size = 1;

    fw_arena_block *b = a->head;
    size_t mask = align - 1;
    size_t off = (b->used + mask) & ~mask;
    if (off <= b->cap && size <= b->cap - off) {
        void *p = block_data(b) + off;
        b->used = off + size;
        return p;
    }

    size_t need = size + align;
    size_t next_cap = a->default_cap;
    if (need > next_cap) next_cap = need;
    fw_arena_block *nb = arena_new_block(next_cap);
    if (!nb) return NULL;
    nb->next = a->head;
    a->head = nb;
    nb->used = size;
    return block_data(nb);
}

char *fw_arena_strndup(fw_arena *a, const char *s, size_t n) {
    if (!a || !s) return NULL;
    char *p = (char *)fw_arena_alloc(a, n + 1, 1);
    if (!p) return NULL;
    if (n > 0) memcpy(p, s, n);
    p[n] = '\0';
    return p;
}

char *fw_arena_strdup(fw_arena *a, const char *s) {
    if (!s) return NULL;
    return fw_arena_strndup(a, s, strlen(s));
}

/* --------------------------------------------------------------- fw_buf */
void fw_buf_init(fw_buf *b) {
    if (!b) return;
    b->data = NULL;
    b->len = 0;
    b->cap = 0;
}

void fw_buf_free(fw_buf *b) {
    if (!b) return;
    free(b->data);
    b->data = NULL;
    b->len = 0;
    b->cap = 0;
}

void fw_buf_clear(fw_buf *b) {
    if (!b) return;
    b->len = 0;
    if (b->data && b->cap > 0) b->data[0] = '\0';
}

bool fw_buf_reserve(fw_buf *b, size_t additional) {
    if (!b) return false;
    if (additional > SIZE_MAX - b->len - 1) return false;
    size_t need = b->len + additional + 1;
    if (need <= b->cap) return true;
    size_t nc = b->cap ? b->cap : 128;
    while (nc < need) {
        if (nc > SIZE_MAX / 2) { nc = need; break; }
        nc *= 2;
    }
    char *nd = (char *)realloc(b->data, nc);
    if (!nd) return false;
    b->data = nd;
    b->cap = nc;
    return true;
}

bool fw_buf_append(fw_buf *b, const void *ptr, size_t len) {
    if (!b) return false;
    if (!fw_buf_reserve(b, len)) return false;
    if (len > 0 && ptr) memcpy(b->data + b->len, ptr, len);
    b->len += len;
    b->data[b->len] = '\0';
    return true;
}

bool fw_buf_puts(fw_buf *b, const char *s) {
    if (!s) return true;
    return fw_buf_append(b, s, strlen(s));
}

bool fw_buf_putc(fw_buf *b, char c) {
    if (!b || !fw_buf_reserve(b, 1)) return false;
    b->data[b->len++] = c;
    b->data[b->len] = '\0';
    return true;
}

bool fw_buf_printf(fw_buf *b, const char *fmt, ...) {
    if (!b || !fmt) return false;
    va_list ap, ap2;
    va_start(ap, fmt);
    va_copy(ap2, ap);
    int n = vsnprintf(NULL, 0, fmt, ap);
    va_end(ap);
    if (n < 0) {
        va_end(ap2);
        return false;
    }
    if (!fw_buf_reserve(b, (size_t)n)) {
        va_end(ap2);
        return false;
    }
    vsnprintf(b->data + b->len, (size_t)n + 1, fmt, ap2);
    va_end(ap2);
    b->len += (size_t)n;
    return true;
}

char *fw_buf_take(fw_buf *b, size_t *out_len) {
    if (!b) return NULL;
    if (!b->data) {
        char *empty = (char *)malloc(1);
        if (empty) empty[0] = '\0';
        if (out_len) *out_len = 0;
        return empty;
    }
    char *p = b->data;
    if (out_len) *out_len = b->len;
    b->data = NULL;
    b->len = 0;
    b->cap = 0;
    return p;
}

/* --------------------------------------------------------------- string utils */
char *fw_strndup(const char *s, size_t n) {
    if (!s) return NULL;
    char *p = (char *)malloc(n + 1);
    if (!p) return NULL;
    if (n > 0) memcpy(p, s, n);
    p[n] = '\0';
    return p;
}

char *fw_strdup(const char *s) {
    if (!s) return NULL;
    return fw_strndup(s, strlen(s));
}

int fw_strcasecmp(const char *a, const char *b) {
    if (a == b) return 0;
    if (!a) return -1;
    if (!b) return 1;
    while (*a && *b) {
        int ca = tolower((unsigned char)*a);
        int cb = tolower((unsigned char)*b);
        if (ca != cb) return ca - cb;
        a++; b++;
    }
    return tolower((unsigned char)*a) - tolower((unsigned char)*b);
}

int fw_strncasecmp(const char *a, const char *b, size_t n) {
    if (a == b || n == 0) return 0;
    if (!a) return -1;
    if (!b) return 1;
    while (n-- && *a && *b) {
        int ca = tolower((unsigned char)*a);
        int cb = tolower((unsigned char)*b);
        if (ca != cb) return ca - cb;
        if (n == 0) return 0;
        a++; b++;
    }
    return tolower((unsigned char)*a) - tolower((unsigned char)*b);
}

const char *fw_strcasestr(const char *haystack, const char *needle) {
    if (!haystack || !needle) return NULL;
    size_t nl = strlen(needle);
    if (nl == 0) return haystack;
    for (const char *p = haystack; *p; p++) {
        if (tolower((unsigned char)*p) == tolower((unsigned char)*needle)) {
            if (fw_strncasecmp(p, needle, nl) == 0) return p;
        }
    }
    return NULL;
}

char *fw_trim_inplace(char *s) {
    if (!s) return NULL;
    while (*s && isspace((unsigned char)*s)) s++;
    size_t len = strlen(s);
    while (len > 0 && isspace((unsigned char)s[len - 1])) s[--len] = '\0';
    return s;
}

static int is_unreserved_url_byte(unsigned char c) {
    return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
           (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.' || c == '~';
}

bool fw_url_encode(fw_buf *out, const char *s, size_t len) {
    static const char hex[] = "0123456789ABCDEF";
    if (!out || !s) return false;
    for (size_t i = 0; i < len; i++) {
        unsigned char c = (unsigned char)s[i];
        if (is_unreserved_url_byte(c)) {
            if (!fw_buf_putc(out, (char)c)) return false;
        } else {
            char enc[3] = { '%', hex[c >> 4], hex[c & 15] };
            if (!fw_buf_append(out, enc, 3)) return false;
        }
    }
    return true;
}

static int hex_val(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    return -1;
}

bool fw_url_decode(fw_buf *out, const char *s, size_t len) {
    if (!out || !s) return false;
    for (size_t i = 0; i < len; i++) {
        if (s[i] == '%' && i + 2 < len) {
            int hi = hex_val(s[i + 1]);
            int lo = hex_val(s[i + 2]);
            if (hi >= 0 && lo >= 0) {
                if (!fw_buf_putc(out, (char)((hi << 4) | lo))) return false;
                i += 2;
                continue;
            }
        } else if (s[i] == '+') {
            if (!fw_buf_putc(out, ' ')) return false;
            continue;
        }
        if (!fw_buf_putc(out, s[i])) return false;
    }
    return true;
}

void fw_xml_escape(fw_buf *out, const char *s, size_t len) {
    if (!out || !s) return;
    for (size_t i = 0; i < len; i++) {
        char c = s[i];
        switch (c) {
            case '&':  fw_buf_puts(out, "&amp;"); break;
            case '<':  fw_buf_puts(out, "&lt;"); break;
            case '>':  fw_buf_puts(out, "&gt;"); break;
            case '"':  fw_buf_puts(out, "&quot;"); break;
            case '\'': fw_buf_puts(out, "&apos;"); break;
            default:   fw_buf_putc(out, c); break;
        }
    }
}

void fw_html_decode(fw_buf *out, const char *s, size_t len) {
    if (!out || !s) return;
    for (size_t i = 0; i < len; i++) {
        if (s[i] != '&') {
            fw_buf_putc(out, s[i]);
            continue;
        }
        const char *rem = s + i;
        size_t rlen = len - i;
        if (rlen >= 5 && memcmp(rem, "&amp;", 5) == 0)       { fw_buf_putc(out, '&'); i += 4; }
        else if (rlen >= 4 && memcmp(rem, "&lt;", 4) == 0)  { fw_buf_putc(out, '<'); i += 3; }
        else if (rlen >= 4 && memcmp(rem, "&gt;", 4) == 0)  { fw_buf_putc(out, '>'); i += 3; }
        else if (rlen >= 6 && memcmp(rem, "&quot;", 6) == 0){ fw_buf_putc(out, '"'); i += 5; }
        else if (rlen >= 6 && memcmp(rem, "&apos;", 6) == 0){ fw_buf_putc(out, '\''); i += 5; }
        else if (rlen >= 5 && memcmp(rem, "&#39;", 5) == 0) { fw_buf_putc(out, '\''); i += 4; }
        else if (rlen >= 6 && memcmp(rem, "&nbsp;", 6) == 0){ fw_buf_putc(out, ' '); i += 5; }
        else if (rlen >= 4 && rem[1] == '#') {
            size_t j = 2;
            uint32_t cp = 0;
            bool hex = false;
            if (j < rlen && (rem[j] == 'x' || rem[j] == 'X')) { hex = true; j++; }
            size_t start_digits = j;
            while (j < rlen && rem[j] != ';' && j < 12) {
                if (hex) {
                    int v = hex_val(rem[j]);
                    if (v < 0) { j = start_digits; break; }
                    cp = cp * 16 + (uint32_t)v;
                } else {
                    if (rem[j] < '0' || rem[j] > '9') { j = start_digits; break; }
                    cp = cp * 10 + (uint32_t)(rem[j] - '0');
                }
                j++;
            }
            if (j > start_digits && j < rlen && rem[j] == ';' && cp > 0 && cp <= 0x10FFFF) {
                char u[4];
                size_t ul = fw_utf8_encode(cp, u);
                fw_buf_append(out, u, ul);
                i += j;
            } else {
                fw_buf_putc(out, '&');
            }
        } else {
            fw_buf_putc(out, '&');
        }
    }
}

/* --------------------------------------------------------------- UTF-8 */
size_t fw_utf8_decode(const char *s, size_t len, uint32_t *out_cp) {
    if (!s || len == 0) {
        if (out_cp) *out_cp = 0;
        return 0;
    }
    unsigned char b0 = (unsigned char)s[0];
    if (b0 < 0x80) {
        if (out_cp) *out_cp = b0;
        return 1;
    }
    if ((b0 & 0xE0) == 0xC0 && len >= 2) {
        unsigned char b1 = (unsigned char)s[1];
        if ((b1 & 0xC0) == 0x80) {
            uint32_t cp = ((uint32_t)(b0 & 0x1F) << 6) | (uint32_t)(b1 & 0x3F);
            if (cp >= 0x80) {
                if (out_cp) *out_cp = cp;
                return 2;
            }
        }
    } else if ((b0 & 0xF0) == 0xE0 && len >= 3) {
        unsigned char b1 = (unsigned char)s[1], b2 = (unsigned char)s[2];
        if ((b1 & 0xC0) == 0x80 && (b2 & 0xC0) == 0x80) {
            uint32_t cp = ((uint32_t)(b0 & 0x0F) << 12) | ((uint32_t)(b1 & 0x3F) << 6) | (uint32_t)(b2 & 0x3F);
            if (cp >= 0x800 && !(cp >= 0xD800 && cp <= 0xDFFF)) {
                if (out_cp) *out_cp = cp;
                return 3;
            }
        }
    } else if ((b0 & 0xF8) == 0xF0 && len >= 4) {
        unsigned char b1 = (unsigned char)s[1], b2 = (unsigned char)s[2], b3 = (unsigned char)s[3];
        if ((b1 & 0xC0) == 0x80 && (b2 & 0xC0) == 0x80 && (b3 & 0xC0) == 0x80) {
            uint32_t cp = ((uint32_t)(b0 & 0x07) << 18) | ((uint32_t)(b1 & 0x3F) << 12) |
                          ((uint32_t)(b2 & 0x3F) << 6) | (uint32_t)(b3 & 0x3F);
            if (cp >= 0x10000 && cp <= 0x10FFFF) {
                if (out_cp) *out_cp = cp;
                return 4;
            }
        }
    }
    if (out_cp) *out_cp = 0xFFFD;
    return 1;
}

size_t fw_utf8_encode(uint32_t cp, char out[4]) {
    if (cp < 0x80) {
        out[0] = (char)cp;
        return 1;
    } else if (cp < 0x800) {
        out[0] = (char)(0xC0 | (cp >> 6));
        out[1] = (char)(0x80 | (cp & 0x3F));
        return 2;
    } else if (cp < 0x10000) {
        out[0] = (char)(0xE0 | (cp >> 12));
        out[1] = (char)(0x80 | ((cp >> 6) & 0x3F));
        out[2] = (char)(0x80 | (cp & 0x3F));
        return 3;
    } else {
        out[0] = (char)(0xF0 | (cp >> 18));
        out[1] = (char)(0x80 | ((cp >> 12) & 0x3F));
        out[2] = (char)(0x80 | ((cp >> 6) & 0x3F));
        out[3] = (char)(0x80 | (cp & 0x3F));
        return 4;
    }
}
