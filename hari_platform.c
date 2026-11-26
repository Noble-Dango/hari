#include "hari.h"

#if defined(HARI_PLATFORM_POSIX)
#include <sys/mman.h>
#endif

void hari_zero_memory(void *base_address, size_t size) { memset(base_address, '\0', size); }

void hari_copy_memory(void *dest, void *src, size_t size) { memcpy(dest, src, size); }

/*
 * Negative value if lhs appears before rhs in lexicographical order.
 * Zero if lhs and rhs compare equal, or if count is zero.
 * Positive value if lhs appears after rhs in lexicographical order.
 */
int hari_compare_memory(const void *lhs, const void *rhs, size_t size) { return memcmp(lhs, rhs, size); };

// this commits the pages and zeroes them.
void *hari_reserve_pages(size_t size_in_bytes) {
#if defined(HARI_PLATFORM_WIN32)
    PVOID region = VirtualAlloc(NULL, size_in_bytes, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);

    // windows zeroes the memory already
    return region;
#elif defined(HARI_PLATFORM_POSIX)
    void *region = mmap(NULL, size_in_bytes, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);

    if (region == MAP_FAILED) {
        return NULL;
    }

    return region;
#else
    panic("Unsupported platform "
          "or platform-specific macros not defined.\n"
          "Add -D HARI_PLATFORM_{WIN32 or POSIX} to your build command.");
#endif
}

void hari_release_pages(void *base_address) {
#if defined(HARI_PLATFORM_WIN32)
    VirtualFree(base_address, 0, MEM_RELEASE);
#elif defined(HARI_PLATFORM_POSIX)
    todo("mmap here");
#else
    panic("Unsupported platform "
          "or platform-specific macros not defined.\n"
          "Add -D HARI_PLATFORM_{WIN32 or POSIX} to your build command.");
#endif
}

ctx_t page_allocator = {0};

ctx_t *hari_get_page_allocator() { return &page_allocator; }

bool page_alloc(struct allocator *self, size_t size_in_bytes, void **out) { todo(""); }
void page_free(struct allocator *self, void *usr_ptr) {}

void page_unwind(struct allocator *self) { hari_unreachable(); }
void page_free_all(struct allocator *self) { hari_unreachable(); }

void *page_opl() { todo("page allocator opl"); };
void *page_base_address() { todo("page allocator base address"); };

bool hari_file_size_handle(FILE *handle, size_t *file_size) {
    if (!handle) {
        return false;
    }

#if defined(HARI_PLATFORM_WIN32)
    _fseeki64(handle, 0, SEEK_END);
    __int64 size = _ftelli64(handle);
#elif defined(HARI_PLATFORM_POSIX)
    fseeko(handle, 0, SEEK_END);
    off_t size = ftello(handle);
#else
    panic("Unsupported platform "
          "or platform-specific macros not defined.\n"
          "Add -D HARI_PLATFORM_{WIN32 or POSIX} to your build command.");
#endif
    rewind(handle);

    if (size < 0) {
        return false;
    }

    *file_size = (size_t)size;
    return true;
}

bool hari_file_size(char const *path, size_t *file_size) {
    FILE *handle = fopen(path, "rb");

    if (!handle) {
        return false;
    }

    bool res = hari_file_size_handle(handle, file_size);
    fclose(handle);

    return res;
}

bool read_file_full(ctx_t *allocator, char const *path, byte_slice *file_data) {
    FILE *handle = fopen(path, "rb");

    if (!handle) {
        return false;
    }

    size_t file_size;
    if (!hari_file_size_handle(handle, &file_size)) {
        fclose(handle);
        return false;
    }

    void *file_buffer;
    bool  is_valid = allocator->alloc(allocator, file_size, &file_buffer);

    if (!is_valid) {
        return false;
    }

    size_t bytes_read = fread(file_buffer, sizeof(u8), file_size, handle);
    fclose(handle);

    if (bytes_read != file_size) {
        return false;
    }

    *file_data = (byte_slice){.at = file_buffer, .len = file_size};
    return true;
}
