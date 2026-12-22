#include "CashArray.h"
#include "CashSystem.h"

void* _IdArrayReserve(u64 bytes)
{
    return SysReserveMemory(bytes);
}
void _IdArrayCommit(void* p, u64 bytes)
{
    SysCommitMemory(p, bytes);
}
bool _IdArrayFree(void* p, u64 bytes)
{
    return SysFreeMemory(p, bytes);
}

void ArenaMapInit(Arena* arena, ArenaMap* map, u32 max_count)
{
    u32 cap = 64;
    while (cap < max_count * 2 + 16)
        cap *= 2;
    map->cap = cap;
    map->keys = ArenaPushArray(arena, cap, u32);
    map->values = ArenaPushArray(arena, cap, i32);
    if (map->values)
    {
        for (u32 i = 0; i < cap; i++)
            map->values[i] = -1;
    }
}

//Slot holding the key, or the empty slot where it belongs
static u32 ArenaMapFindSlot(const ArenaMap* map, u32 key)
{
    u32 i = HashU32(key) & (map->cap - 1);
    while (map->values[i] >= 0 && map->keys[i] != key)
        i = (i + 1) & (map->cap - 1);
    return i;
}

void ArenaMapAdd(ArenaMap* map, u32 key, i32 value)
{
    if (!map->keys || !map->values)
        return;
    const u32 i = ArenaMapFindSlot(map, key);
    if (map->values[i] >= 0)
        return;
    map->keys[i] = key;
    map->values[i] = value;
}

void ArenaMapSet(ArenaMap* map, u32 key, i32 value)
{
    if (!map->keys || !map->values)
        return;
    const u32 i = ArenaMapFindSlot(map, key);
    map->keys[i] = key;
    map->values[i] = value;
}

i32 ArenaMapGet(const ArenaMap* map, u32 key)
{
    if (!map->keys || !map->values)
        return -1;
    return map->values[ArenaMapFindSlot(map, key)];
}
