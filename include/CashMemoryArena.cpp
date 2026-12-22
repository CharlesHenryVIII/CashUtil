#include "CashMemoryArena.h"
#include "CashSystem.h"
#include "CashLog.h"




//Commits more memory to fit "bytes" into the arena
static bool ArenaCommit(Arena* arena, const u64 bytes)
{
    VALIDATE_V(bytes, true);//NOTE(CSH): not an actual issue but weird
    VALIDATE_V(arena->used <= arena->committed, false);
    const u64 reserved_avail = arena->reserved - arena->used;
    const u64 committed_unused = arena->committed - arena->used;
    const u64 committed_avail = arena->reserved - arena->committed;
    VALIDATE_V(bytes <= reserved_avail, false);

    const u64 page_size = SysGetOsPageSize();

    const u64 bytes_needed = bytes - committed_unused;
    const u64 pages_to_commit = bytes_needed / page_size + 1;
    const u64 pages_in_bytes = pages_to_commit * page_size;
    SysCommitMemory(arena->data, arena->committed + pages_in_bytes);
    arena->committed += pages_in_bytes;
    ASSERT(arena->committed % page_size == 0);
    return true;
}

Arena ArenaAlloc(const u64 reserve_size, const u64 commit_size)
{
    Arena arena = {};
    arena.data = SysReserveMemory(reserve_size);
    VALIDATE_VM(arena.data, arena, LogLevel_Error, "Failed to reserve %llu bytes for arena", (unsigned long long)reserve_size);
    arena.reserved = reserve_size;
    if (commit_size)
        ArenaCommit(&arena, commit_size);
    return arena;
}

void ArenaFree(Arena* arena)
{
    if (arena->data)
        SysFreeMemory(arena->data, arena->reserved);
    *arena = {};
}

void ArenaClear(Arena* arena)
{
    if (arena->data && arena->used)
        memset(arena->data, 0, arena->used);
    arena->used = 0;
}

u64 ArenaPos(const Arena* arena)
{
    return arena->used;
}

void ArenaPopTo(Arena* arena, u64 pos)
{
    VALIDATE_M(pos <= arena->used, LogLevel_Error, "Trying to pop arena beyond bounds.  Used: %llu, pos: %llu", arena->used, pos);
    memset((u8*)arena->data + pos, 0, arena->used - pos);
    arena->used = pos;
}

//Memory past 'used' is always zero
void* ArenaPush(Arena* arena, u64 size, u64 alignment)//, bool zero)
{
    VALIDATE_V(arena->data, nullptr);
    VALIDATE_V(arena->reserved, nullptr);
    if (alignment == 0)
        alignment = 1;
    VALIDATE_V((alignment & (alignment - 1)) == 0, nullptr);

    const u64 base = (u64)arena->data;
    const u64 aligned = (base + arena->used + (alignment - 1)) & ~(alignment - 1);
    const u64 start = aligned - base;
    const u64 new_used = start + size;
    VALIDATE_VM(new_used <= arena->reserved, nullptr, LogLevel_Error, "Arena out of reserved memory. Needed: %llu Reserved: %llu",
        (unsigned long long)new_used, (unsigned long long)arena->reserved);

    if (new_used > arena->committed)
    {
        VALIDATE_VM(ArenaCommit(arena, new_used), nullptr, LogLevel_Error, "%s: needed: %llu", "Failed to commit memory for Arena", (unsigned long long)size);
    }
    arena->used = new_used;
    return (void*)aligned;
}

[[nodiscard]] char* ArenaPushArgs(Arena* arena, const char* fmt, va_list args)
{
    va_list args_copy;
    va_copy(args_copy, args);
    const i32 len = SprintfArgs(nullptr, 0, fmt, args_copy);
    va_end(args_copy);
    if (len < 0)
        return nullptr;

    char* r = (char*)ArenaPush(arena, (u64)len + 1, 1);
    VALIDATE_VM(r, nullptr, LogLevel_Error, "nullptr return from _ArenaPush()!");
    SprintfArgs(r, len + 1, fmt, args);
    return r;
}

[[nodiscard]] char* ArenaPush(Arena* arena, const char* fmt, ...)
{
    va_list args;
    va_start(args, fmt);
    char* r = ArenaPushArgs(arena, fmt, args);
    va_end(args);
    return r;
}

[[nodiscard]] char* ArenaPushString(Arena* arena, const char* string, u64 length)
{
    char* r = (char*)ArenaPush(arena, length + 1, 1);
    VALIDATE_V(r, nullptr);
    if (length)
        memcpy(r, string, length);
    r[length] = 0;
    return r;
}

[[nodiscard]] char* ArenaPush(Arena* arena, const char* string)
{
    return ArenaPushString(arena, string, string ? strlen(string) : 0);
}

bool MemoryIsZero(const void* data, u64 size)
{
    const u8* p = (const u8*)data;
    for (u64 i = 0; i < size; i++)
    {
        if (p[i])
            return false;
    }
    return true;
}
