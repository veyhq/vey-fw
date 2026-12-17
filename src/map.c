#include "vey_fw.h"
#include <stdlib.h>
#include <string.h>

enum {
    SLOT_EMPTY = 0,
    SLOT_FULL  = 1,
    SLOT_TOMB  = 2
};

struct fw_map_slot {
    uint64_t hash;
    char    *key;
    size_t   key_len;
    void    *val;
    uint8_t  state;
};

void fw_map_init(fw_map *m) {
    if (!m) return;
    m->slots = NULL;
    m->cap = 0;
    m->count = 0;
    m->tombstones = 0;
}

void fw_map_free(fw_map *m) {
    if (!m) return;
    for (size_t i = 0; i < m->cap; i++) {
        if (m->slots[i].state == SLOT_FULL) {
            free(m->slots[i].key);
        }
    }
    free(m->slots);
    m->slots = NULL;
    m->cap = 0;
    m->count = 0;
    m->tombstones = 0;
}

void fw_map_clear(fw_map *m) {
    if (!m) return;
    for (size_t i = 0; i < m->cap; i++) {
        if (m->slots[i].state == SLOT_FULL) {
            free(m->slots[i].key);
        }
        m->slots[i].state = SLOT_EMPTY;
        m->slots[i].key = NULL;
        m->slots[i].val = NULL;
    }
    m->count = 0;
    m->tombstones = 0;
}

static bool map_rehash(fw_map *m, size_t new_cap) {
    fw_map_slot *ns = (fw_map_slot *)calloc(new_cap, sizeof(fw_map_slot));
    if (!ns) return false;
    size_t mask = new_cap - 1;
    for (size_t i = 0; i < m->cap; i++) {
        if (m->slots[i].state == SLOT_FULL) {
            size_t idx = (size_t)m->slots[i].hash & mask;
            while (ns[idx].state == SLOT_FULL) idx = (idx + 1) & mask;
            ns[idx] = m->slots[i];
        }
    }
    free(m->slots);
    m->slots = ns;
    m->cap = new_cap;
    m->tombstones = 0;
    return true;
}

static fw_map_slot *map_find_slot(const fw_map *m, const char *key, size_t key_len, uint64_t hash, fw_map_slot **first_tomb) {
    if (m->cap == 0) return NULL;
    size_t mask = m->cap - 1;
    size_t idx = (size_t)hash & mask;
    fw_map_slot *tomb = NULL;
    for (;;) {
        fw_map_slot *s = &m->slots[idx];
        if (s->state == SLOT_EMPTY) {
            if (first_tomb) *first_tomb = tomb ? tomb : s;
            return NULL;
        }
        if (s->state == SLOT_TOMB) {
            if (!tomb) tomb = s;
        } else if (s->hash == hash && s->key_len == key_len &&
                   (key_len == 0 || memcmp(s->key, key, key_len) == 0)) {
            return s;
        }
        idx = (idx + 1) & mask;
    }
}

bool fw_map_set(fw_map *m, const char *key, size_t key_len, void *val) {
    if (!m || (!key && key_len > 0)) return false;
    if ((m->count + m->tombstones + 1) * 10 >= m->cap * 7) {
        size_t nc = m->cap ? m->cap * 2 : 16;
        if (m->count * 2 < m->cap && m->cap > 16) nc = m->cap; /* reclaim tombstones */
        if (!map_rehash(m, nc)) return false;
    }
    uint64_t h = fw_fnv1a64(key ? key : "", key_len);
    fw_map_slot *dst = NULL;
    fw_map_slot *found = map_find_slot(m, key ? key : "", key_len, h, &dst);
    if (found) {
        found->val = val;
        return true;
    }
    if (!dst) return false;
    char *kcopy = fw_strndup(key ? key : "", key_len);
    if (!kcopy) return false;
    if (dst->state == SLOT_TOMB) m->tombstones--;
    dst->hash = h;
    dst->key = kcopy;
    dst->key_len = key_len;
    dst->val = val;
    dst->state = SLOT_FULL;
    m->count++;
    return true;
}

void *fw_map_get(const fw_map *m, const char *key, size_t key_len) {
    if (!m || m->count == 0 || (!key && key_len > 0)) return NULL;
    uint64_t h = fw_fnv1a64(key ? key : "", key_len);
    fw_map_slot *found = map_find_slot(m, key ? key : "", key_len, h, NULL);
    return found ? found->val : NULL;
}

bool fw_map_del(fw_map *m, const char *key, size_t key_len) {
    if (!m || m->count == 0 || (!key && key_len > 0)) return false;
    uint64_t h = fw_fnv1a64(key ? key : "", key_len);
    fw_map_slot *found = map_find_slot(m, key ? key : "", key_len, h, NULL);
    if (!found) return false;
    free(found->key);
    found->key = NULL;
    found->val = NULL;
    found->state = SLOT_TOMB;
    m->count--;
    m->tombstones++;
    return true;
}

void fw_map_iter(const fw_map *m, void (*cb)(const char *key, size_t key_len, void *val, void *user), void *user) {
    if (!m || !cb) return;
    for (size_t i = 0; i < m->cap; i++) {
        if (m->slots[i].state == SLOT_FULL) {
            cb(m->slots[i].key, m->slots[i].key_len, m->slots[i].val, user);
        }
    }
}
