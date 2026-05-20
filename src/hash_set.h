#ifndef HASH_SET_H
#define HASH_SET_H

#include <stdbool.h>
#include <stddef.h>
#include <stdlib.h>

typedef struct Hash_Set {
    unsigned long long *items;
    size_t capacity;
    size_t count;
} Hash_Set;

static bool hash_set_reserve(Hash_Set *set, size_t min_capacity)
{
    unsigned long long *old_items;
    unsigned long long *new_items;
    size_t old_capacity;
    size_t new_capacity;
    size_t i;

    if (set->capacity >= min_capacity) {
        return true;
    }

    new_capacity = set->capacity == 0 ? 128 : set->capacity;
    while (new_capacity < min_capacity) {
        new_capacity *= 2;
    }

    old_items = set->items;
    old_capacity = set->capacity;
    new_items = (unsigned long long *)calloc(new_capacity, sizeof(*new_items));
    if (new_items == NULL) {
        return false;
    }

    set->items = new_items;
    set->capacity = new_capacity;
    set->count = 0;

    for (i = 0; i < old_capacity; ++i) {
        unsigned long long value;
        size_t slot;

        value = old_items[i];
        if (value == 0) {
            continue;
        }

        slot = (size_t)(value & (unsigned long long)(set->capacity - 1));
        while (set->items[slot] != 0) {
            slot = (slot + 1) & (set->capacity - 1);
        }
        set->items[slot] = value;
        set->count += 1;
    }

    free(old_items);
    return true;
}

static bool hash_set_insert(Hash_Set *set, unsigned long long value, bool *inserted)
{
    size_t slot;

    if (value == 0) {
        value = 1;
    }

    if ((set->count + 1) * 10 >= set->capacity * 7) {
        size_t next_capacity;

        next_capacity = set->capacity == 0 ? 128 : set->capacity * 2;
        if (!hash_set_reserve(set, next_capacity)) {
            return false;
        }
    }

    slot = (size_t)(value & (unsigned long long)(set->capacity - 1));
    while (set->items[slot] != 0 && set->items[slot] != value) {
        slot = (slot + 1) & (set->capacity - 1);
    }

    if (set->items[slot] == value) {
        *inserted = false;
        return true;
    }

    set->items[slot] = value;
    set->count += 1;
    *inserted = true;
    return true;
}

static void hash_set_free(Hash_Set *set)
{
    free(set->items);
    set->items = NULL;
    set->capacity = 0;
    set->count = 0;
}

#endif
