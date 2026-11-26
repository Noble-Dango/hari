#include "hari.h"
#define ARENA_DEFAULT_CAPACITY                    MiB(1)
#define STACK_DEFAULT_CAPACITY                    MiB(1)
#define WORKINGSET_CHILD_ALLOCATOR_START_CAPACITY MiB(1)
#define WORKINGSET_DEFAULT_SETLEN                 (KiB(4) / sizeof(ctx_t))

#define ALIGN_STRICT(n) ((n % HARI_STRICT_ALIGNMENT) ? (n + ((HARI_STRICT_ALIGNMENT - n) % HARI_STRICT_ALIGNMENT)) : n)

void *arena_base_address(ctx_t *allocator) { return allocator->arena; };

void *arena_one_past_last(ctx_t *allocator) { return allocator->arena + allocator->arena_occupied; }

void arena_unwind(ctx_t *allocator) {
    if (allocator->arena) {
        allocator->arena_occupied = 0;
    }
}

void arena_free(ctx_t *allocator, void *usr_ptr) {
    // NOP
}

void arena_free_all(ctx_t *allocator) {
    hari_release_pages(allocator->arena);
    allocator->arena          = NULL;
    allocator->arena_occupied = 0;
    allocator->arena_capacity = 0;
};

bool arena_init(ctx_t *allocator) {
    allocator->alloc         = &arena_alloc;
    allocator->base_address  = &arena_base_address;
    allocator->one_past_last = &arena_one_past_last;
    allocator->unwind        = &arena_unwind;
    allocator->free          = &arena_free;
    allocator->free_all      = &arena_free_all;

    if (!allocator->arena_capacity) {
        allocator->arena_capacity = allocator->requested_capacity;

        if (!allocator->arena_capacity) {
            allocator->arena_capacity = ARENA_DEFAULT_CAPACITY;
        }
    }

    allocator->arena_occupied = 0u;

    if (!allocator->arena) {
        void *mem_region = hari_reserve_pages(allocator->arena_capacity);

        if (!mem_region) {
            return false;
        } else {
            allocator->arena = mem_region;
        }
    }

    return true;
}

bool arena_alloc(ctx_t *allocator, size_t n_bytes, void **mem) {
    if (!allocator->arena) {
        if (!arena_init(allocator)) {
            return false;
        }
    }

    allocator->arena_occupied = ALIGN_STRICT(allocator->arena_occupied);

    if (n_bytes + allocator->arena_occupied > allocator->arena_capacity) {
        return false;
    }

    *mem = allocator->arena + allocator->arena_occupied;

    hari_zero_memory(*mem, n_bytes);

    allocator->arena_occupied += n_bytes;

    return true;
}

void *stack_base_address(ctx_t *allocator) { return allocator->stack; };

void *stack_one_past_last(ctx_t *allocator) {
    if (allocator->stack_top) {
        uintptr_t opl =
            (uintptr_t)allocator->stack_top + sizeof(struct stack_header) + allocator->stack_top->block_size;

        return (void *)opl;
    } else {
        return allocator->stack;
    }
}

void stack_unwind(ctx_t *allocator) { allocator->stack_top = NULL; }
void stack_free(ctx_t *allocator, void *usr_ptr) {
    struct stack_header *proper_header = allocator->stack_top;

    while (proper_header != NULL) {
        if ((u8 *)proper_header + sizeof(struct stack_header) == usr_ptr) {
            proper_header->valid = false;

            while (NULL != allocator->stack_top && !allocator->stack_top->valid) {
                allocator->stack_top = allocator->stack_top->prev_header;
            }

            return;
        }
        proper_header = proper_header->prev_header;
    }
}

void stack_free_all(ctx_t *allocator) {
    hari_release_pages(allocator->stack);
    allocator->stack          = NULL;
    allocator->stack_top      = NULL;
    allocator->stack_capacity = 0;
}

bool stack_init(ctx_t *allocator) {
    allocator->alloc         = &stack_alloc;
    allocator->base_address  = &stack_base_address;
    allocator->one_past_last = &stack_one_past_last;
    allocator->unwind        = &stack_unwind;
    allocator->free          = &stack_free;
    allocator->free_all      = &stack_free_all;

    if (!allocator->stack_capacity) {
        allocator->stack_capacity = allocator->requested_capacity;

        if (!allocator->stack_capacity) {
            allocator->stack_capacity = STACK_DEFAULT_CAPACITY;
        }
    }

    if (!allocator->stack) {
        void *mem_region = hari_reserve_pages(allocator->stack_capacity);

        if (!mem_region) {
            return false;
        } else {
            allocator->stack = mem_region;
        }
    }

    allocator->stack_top = NULL;

    return true;
};

bool stack_alloc(ctx_t *allocator, size_t n_bytes, void **mem) {
    if (!allocator->stack) {
        if (!stack_init(allocator)) {
            return false;
        }
        allocator->stack_top = NULL;
    }
    struct stack_header new_header = {.valid = true, .block_size = n_bytes, .prev_header = allocator->stack_top};

    struct stack_header *stack_top;

    if (allocator->stack_top) {
        uintptr_t past_last_allocation =
            (uintptr_t)allocator->stack_top + sizeof(struct stack_header) + allocator->stack_top->block_size;

        stack_top = (void *)past_last_allocation;
    } else {
        stack_top = (void *)allocator->stack;
    }

    size_t occupied = (uintptr_t)stack_top - (uintptr_t)allocator->stack;

    size_t needed   = sizeof(struct stack_header) + n_bytes;

    if (needed > allocator->stack_capacity - occupied) {
        return false;
    }

    *stack_top = new_header;

    *mem       = (u8 *)stack_top + sizeof(struct stack_header);

    hari_zero_memory(*mem, n_bytes);

    allocator->stack_top = stack_top;

    return true;
}