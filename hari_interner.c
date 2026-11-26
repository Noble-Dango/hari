#include "hari.h"
#include "stb_ds.h"

#define POOL_ARRAY_SIZE 10u

#define HASH_SET_ENTRIES 8192

size_t      H1(size_t hash) { return hash >> 7; }
ctrl_byte_t H2(size_t hash) { return hash & 0x7F; }

/* uses hashing routines from stb_ds.h */
static void rebuild_table(interner_t *interner) {
    ctx_t *scratch_allocator           = interner->scratch_allocator;
    ctx_t *table_allocator             = interner->table_allocator;

    size_t       old_cap               = interner->hashset_cap;
    set_entry_t *old_hashset           = interner->hashset;
    u8          *old_ctrl_bytes        = interner->ctrl_bytes;

    size_t needed_for_set_copy         = sizeof(set_entry_t) * old_cap;
    size_t needed_for_ctrly_bytes_copy = sizeof(u8) * old_cap;

    void *temp_old_set;
    void *temp_old_ctrl_bytes;

    if (!scratch_allocator->alloc(scratch_allocator, needed_for_set_copy, &temp_old_set)) {
        panic("ran out of space while rebuilding string hashset");
    }
    if (!scratch_allocator->alloc(scratch_allocator, needed_for_ctrly_bytes_copy, &temp_old_ctrl_bytes)) {
        panic("ran out of space while rebuilding string hashset");
    }

    hari_copy_memory(temp_old_set, old_hashset, needed_for_set_copy);
    hari_copy_memory(temp_old_ctrl_bytes, old_ctrl_bytes, needed_for_ctrly_bytes_copy);

    table_allocator->free(table_allocator, old_hashset);
    table_allocator->free(table_allocator, old_ctrl_bytes);

    old_hashset          = temp_old_set;
    old_ctrl_bytes       = temp_old_ctrl_bytes;

    size_t       new_cap = interner->hashset_cap = interner->hashset_cap * 4;
    u8          *new_ctrl_bytes;
    set_entry_t *new_hashset;

    if (!table_allocator->alloc(table_allocator, interner->hashset_cap * sizeof(set_entry_t), (void **)&new_hashset)) {
        panic("ran out of space while allocating string hashset");
    }

    if (!table_allocator->alloc(table_allocator, interner->hashset_cap * sizeof(u8), (void **)&new_ctrl_bytes)) {
        panic("ran out of space while allocating string hashset");
    }

    memset(new_ctrl_bytes, kEmpty, new_cap * sizeof(u8));

    for (size_t old_pos = 0; old_pos < old_cap; ++old_pos) {
        if (old_ctrl_bytes[old_pos] != kEmpty) {
            size_t hash    = old_hashset[old_pos].hash;
            size_t new_pos = H1(hash) % new_cap;
            size_t new_lim = new_pos == 0 ? (interner->hashset_cap - 1) : (new_pos - 1);

            do {
                if (new_ctrl_bytes[new_pos] == kEmpty) {
                    new_ctrl_bytes[new_pos] = old_ctrl_bytes[old_pos];
                    new_hashset[new_pos]    = old_hashset[old_pos];
                    break;
                }

                new_pos = (new_pos + 1) % new_cap;
            } while (new_pos != new_lim);
        }
    }

    interner->ctrl_bytes  = new_ctrl_bytes;
    interner->hashset     = new_hashset;
    interner->hashset_occ = interner->hashset_occ;

    // frees old_hashset and old_ctrl_bytes
    scratch_allocator->unwind(scratch_allocator);
}

byte_slice find_or_insert(interner_t *interner, byte_slice allocated, size_t revert) {

    size_t hash  = stbds_hash_string((char *)allocated.at, interner->seed);
    size_t pos   = H1(hash) % interner->hashset_cap;
    size_t start = pos;

    do {
        byte_slice candidate = interner->hashset[pos].rawptr;

        bool cmp_res;

        if (H2(hash) == interner->ctrl_bytes[pos] && hash == interner->hashset[pos].hash &&
            (cmp_res = bytes_strict_eq(candidate, allocated))) {
            // case 1, found:
            interner->next_string = revert; // string already stored:
                                            // discard temp allocation
            return candidate;
        }

        if (interner->ctrl_bytes[pos] == kEmpty) {
            interner->ctrl_bytes[pos] = H2(hash);
            interner->hashset[pos]    = (set_entry_t){.hash = hash, .rawptr = allocated};
            interner->hashset_occ += 1;

            return allocated;
        };

        pos = (pos + 1) % interner->hashset_cap;
        if (pos == start) {
            break;
        }
    } while (true);

    panic("unreachable codepath");
}

byte_slice intern_string(interner_t *interner, byte_slice source) {
    ctx_t *string_allocator = interner->string_allocator;

    if (interner->next_string == UINT64_MAX) {
        panic("string interner uninitialised");
    }
    u8    *pool;
    size_t pool_size;

    for (int i = 0; i <= interner->pool_at; ++i) {
        pool      = interner->pools[i];
        pool_size = interner->pool_sizes[i];

        if (source.at >= pool && source.at < pool + pool_size) {
            return source;
        }
    }

    u8    *base             = interner->current_pool + interner->next_string;
    size_t temp_next_string = interner->next_string;

    size_t real_length      = source.len + 1;
    if (interner->next_string + real_length > interner->current_pool_size) {
        // make new pool
        size_t min  = real_length;
        size_t hint = interner->current_pool_size * 2;

        u8    *new_buf;
        size_t buf_size;

        for (size_t k = hint;; k = k / 2) {

            if (k < min) {
                panic("ran out of space while allocating string pool");
            }

            if (string_allocator->alloc(string_allocator, k, (void **)&new_buf)) {
                buf_size = k;
                break;
            }
        }

        assert(new_buf != NULL);

        if (interner->pool_at + 1 >= interner->max_pools) {
            u8    **new_pools;
            size_t *new_pool_sizes;

            if (!string_allocator->alloc(string_allocator, interner->max_pools * 2 * sizeof(u8 *),
                                         (void **)&new_pools)) {
                panic("out of space while allocating array for pool lookup");
            }

            if (!string_allocator->alloc(string_allocator, interner->max_pools * 2 * sizeof(size_t),
                                         (void **)&new_pool_sizes)) {
                panic("out of space while allocating array for pool lookup");
            }

            memcpy(new_pools, interner->pools, interner->max_pools * sizeof(u8 *));

            memcpy(new_pool_sizes, interner->pool_sizes, interner->max_pools * sizeof(size_t));

            string_allocator->free(string_allocator, interner->pools);
            string_allocator->free(string_allocator, interner->pool_sizes);

            interner->pools      = new_pools;
            interner->pool_sizes = new_pool_sizes;
            interner->max_pools  = 2 * interner->max_pools;
        }

        interner->pool_at += 1;
        interner->pools[interner->pool_at]      = new_buf;
        interner->pool_sizes[interner->pool_at] = buf_size;

        interner->current_pool                  = new_buf;
        interner->current_pool_size             = buf_size;
        interner->next_string                   = 0;

        base                                    = new_buf + 0;
    }

    memcpy(base, source.at, source.len);
    base[real_length - 1] = '\0';
    interner->next_string += real_length;

    byte_slice allocated = {base, real_length};

    double upper_bound   = ((double)interner->hashset_cap) * 0.75;
    if ((double)(interner->hashset_occ + 1) > upper_bound) {
        rebuild_table(interner);
    }

    return find_or_insert(interner, allocated, temp_next_string);
}

bool init_interner(interner_t *interner, ctx_t *scratch_allocator, ctx_t *string_allocator, ctx_t *table_allocator,
                   size_t init_string_pool_size) {
    interner->string_allocator  = string_allocator;
    interner->table_allocator   = table_allocator;
    interner->scratch_allocator = scratch_allocator;

    interner->next_string       = UINT64_MAX;

    u8 *buffer;
    if (string_allocator->alloc == NULL ||
        !string_allocator->alloc(string_allocator, init_string_pool_size, (void **)&buffer)) {
        return false;
    }

    u8 **pools;
    if (!string_allocator->alloc(string_allocator, POOL_ARRAY_SIZE * sizeof(u8 *), (void **)&pools)) {
        return false;
    }

    size_t *pool_sizes;
    if (!string_allocator->alloc(string_allocator, POOL_ARRAY_SIZE * sizeof(size_t), (void **)&pool_sizes)) {
        return false;
    }

    interner->max_pools                     = POOL_ARRAY_SIZE;

    interner->current_pool                  = buffer;
    interner->current_pool_size             = init_string_pool_size;

    interner->pools                         = pools;

    interner->pool_sizes                    = pool_sizes;

    interner->pool_at                       = 0;
    interner->pools[interner->pool_at]      = interner->current_pool;
    interner->pool_sizes[interner->pool_at] = interner->current_pool_size;

    time_t temp_time;
    time(&temp_time);
    interner->seed = (size_t)temp_time;

    set_entry_t *string_set;
    u8          *ctrl_bytes;

    interner->hashset_cap = HASH_SET_ENTRIES;

    if (!table_allocator->alloc(table_allocator, HASH_SET_ENTRIES * sizeof(set_entry_t), (void **)&string_set)) {
        return false;
    }

    if (!table_allocator->alloc(table_allocator, HASH_SET_ENTRIES * sizeof(u8), (void **)&ctrl_bytes)) {
        return false;
    }

    memset(ctrl_bytes, kEmpty, interner->hashset_cap * sizeof(u8));

    interner->hashset    = string_set;
    interner->ctrl_bytes = ctrl_bytes;

    // success
    interner->next_string = 0;
    return true;
}

void interner_free_and_invalidate(interner_t *interner) {
    if (interner->next_string == UINT64_MAX) {
        panic("interner uninitialised");
    }

    interner->string_allocator->free_all(interner->string_allocator);
    interner->table_allocator->free_all(interner->table_allocator);
}

byte_slice intern_cstring(interner_t *interner, char const *string) {
    byte_slice slice = (byte_slice){(u8 *)string, strlen(string)};
    return intern_string(interner, slice);
}

bool bytes_strict_eq(byte_slice left, byte_slice right) {
    if (left.len != right.len) {
        return false;
    }

    // legal access always (since I append null-terminator to all strings)
    if (left.at[0] != right.at[0]) {
        return false;
    }
    return memcmp(left.at, right.at, left.len - 1) == 0;
}

bool str_eq(byte_slice left, byte_slice right) { return left.at == right.at; }