#if !defined(HARI_COMMON_H)
#define HARI_COMMON_H
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define DBG_MAX_FORMATTED_STRING_SIZE 8096
static char dbg_formatted_string[DBG_MAX_FORMATTED_STRING_SIZE];
static char dbg_todo_string[DBG_MAX_FORMATTED_STRING_SIZE];

#if !defined(HARI_PLATFORM_WIN32)
#if defined(_WIN32)
#define HARI_PLATFORM_WIN32
#endif
#endif

#if defined(HARI_PLATFORM_WIN32)
#include "windows.h"
#endif

#define HARI_STRICT_ALIGNMENT sizeof(void *)

#if !defined(HARI_MAX)
#define HARI_MAX(a, b) (((a) > (b)) ? (a) : (b))
#endif

#if !defined(HARI_MIN)
#define HARI_MIN(a, b) (((a) < (b)) ? (a) : (b))
#endif

#define __hari_fmt(...)                                                                                                \
    do {                                                                                                               \
        snprintf(dbg_formatted_string, DBG_MAX_FORMATTED_STRING_SIZE, __VA_ARGS__);                                    \
    } while (0)

#define __hari_nop(...)                                                                                                \
    do {                                                                                                               \
    } while (0)

// @Interface(yousef): this could very easily cause a name collision.
// A flag to enable short names would be good.
#define panic(...)                                                                                                     \
    do {                                                                                                               \
        snprintf(dbg_formatted_string, DBG_MAX_FORMATTED_STRING_SIZE, __VA_ARGS__);                                    \
        printf("[PANIC] %s (File=%s, Line=%d).\n", dbg_formatted_string, __FILE__, __LINE__);                          \
        exit(1);                                                                                                       \
    } while (0)

#define todo(...)                                                                                                      \
    do {                                                                                                               \
        char const preamble[17] = "[UNIMPLEMENTED] ";                                                                  \
        snprintf(dbg_todo_string, DBG_MAX_FORMATTED_STRING_SIZE, "%s", preamble);                                      \
        snprintf(dbg_todo_string + 16, DBG_MAX_FORMATTED_STRING_SIZE - 16, __VA_ARGS__);                               \
        panic("%s", dbg_todo_string);                                                                                  \
    } while (0)

#define __dbg_at_line(...)                                                                                             \
    do {                                                                                                               \
        snprintf(dbg_formatted_string, DBG_MAX_FORMATTED_STRING_SIZE, __VA_ARGS__);                                    \
        printf("[DEBUG] %s (File=%s, Line=%d).\n", dbg_formatted_string, __FILE__, __LINE__);                          \
    } while (0)

#if DEBUG_LOG
#define dbg(...) __dbg_at_line(__VA_ARGS__)
#else
#define dbg(...) __hari_nop(__VA_ARGS__)
#endif

#if DEBUG_LOG

#define hari_unreachable()                                                                                             \
    do {                                                                                                               \
        panic("unreachable codepath");                                                                                 \
    } while (0)

#else

#if defined(_MSC_VER)
#define hari_unreachable() __assume(0)
#elif defined(__clang__) || defined(__GNUC__)
#define hari_unreachable() __builtin_unreachable()
#else
#error "Unknown toolchain. Replace this line with the correct unreachable intrinsic (e.g. MSVC __assume(0))."
#endif

#endif

#define KiB(n) ((size_t)(n) * 1024)
#define MiB(n) (KiB(n) * 1024)
#define GiB(n) (MiB(n) * 1024)

typedef uint8_t  u8;
typedef uint16_t u16;
typedef uint32_t u32;
typedef uint64_t u64;

typedef int8_t  i8;
typedef int16_t i16;
typedef int32_t i32;
typedef int64_t i64;

typedef float  f32;
typedef double f64;

typedef struct byte_slice {
    u8    *at;
    size_t len;
} byte_slice;

typedef struct context {
    bool (*alloc)(struct context *self, size_t size_in_bytes, void **out);
    void (*free)(struct context *self, void *segment);
    void (*unwind)(struct context *self);
    void (*free_all)(struct context *self);

    void *(*base_address)(struct context *self);
    void *(*one_past_last)(struct context *self);

    size_t requested_capacity;

    u8    *arena;
    size_t arena_capacity;
    size_t arena_occupied;

    u8                  *stack;
    size_t               stack_capacity;
    struct stack_header *stack_top;
} ctx_t;

struct stack_header {
    bool                 valid;
    size_t               block_size;
    struct stack_header *prev_header;
};

typedef struct string_set_entry {
    size_t     hash;
    byte_slice rawptr;
} set_entry_t;

typedef enum ctrl_byte {
    kEmpty   = 0x80,
    kDeleted = 0xFEu,

    // kUsed = 0x0xxx_xxxx
} ctrl_byte_t;

typedef struct string_interner {
    struct {
        set_entry_t *hashset;
        u8          *ctrl_bytes;

        size_t hashset_cap;
        size_t hashset_occ;
    };

    u8    *current_pool;
    size_t next_string;
    size_t current_pool_size;

    u8    **pools;
    size_t *pool_sizes;
    size_t  pool_at;
    size_t  max_pools;

    ctx_t *scratch_allocator;
    ctx_t *string_allocator;
    ctx_t *table_allocator;

    size_t seed;
} interner_t;

#ifdef __cplusplus
extern "C" {
#endif
void hari_zero_memory(void *base_address, size_t size);
void hari_copy_memory(void *dest, void *src, size_t size);
int  hari_compare_memory(const void *lhs, const void *rhs, size_t size);

void *hari_reserve_pages(size_t size_in_bytes);
void  hari_release_pages(void *base_address);

bool read_file_full(ctx_t *allocator, char const *path, byte_slice *file_data);

bool hari_file_size(char const *path, size_t *file_size);
bool hari_file_size_handle(FILE *handle, size_t *file_size);

void *arena_base_address(ctx_t *allocator);
void *arena_one_past_last(ctx_t *allocator);
void  arena_unwind(ctx_t *allocator);
void  arena_free(ctx_t *allocator, void *usr_ptr);
void  arena_free_all(ctx_t *allocator);
bool  arena_init(ctx_t *allocator);
bool  arena_alloc(ctx_t *allocator, size_t n_bytes, void **mem);

void *stack_base_address(ctx_t *allocator);
void *stack_one_past_last(ctx_t *allocator);
void  stack_unwind(ctx_t *allocator);
void  stack_free(ctx_t *allocator, void *usr_ptr);
void  stack_free_all(ctx_t *allocator);
bool  stack_init(ctx_t *allocator);
bool  stack_alloc(ctx_t *allocator, size_t n_bytes, void **mem);

bool init_interner(interner_t *interner, ctx_t *scratch_allocator, ctx_t *string_allocator, ctx_t *table_allocator,
                   size_t init_string_pool_size);
void interner_free_and_invalidate(interner_t *interner);
byte_slice intern_string(interner_t *interner, byte_slice source);
byte_slice intern_cstring(interner_t *interner, char const *string);
bool       bytes_strict_eq(byte_slice left, byte_slice right);
bool       str_eq(byte_slice left, byte_slice right);

#ifdef __cplusplus
}
#endif
#endif // HARI_COMMON_H
