#include "CashMemoryArena.h"
#include "CashSystem.h"
#include "CashLog.h"
#include "Tracy.hpp"




//Memory pool in Tracy: one allocation per arena with the size that is committed (the reserved size is only address space)
[[maybe_unused]] static const char* const s_tracy_pool = "Arenas (committed)";

//Makes sure at least the first "total_bytes" of the arena are committed, counted from the start of the arena.
//Does nothing if they already are.
static bool ArenaCommitTotal(Arena* arena, const u64 total_bytes)
{
    if (total_bytes <= arena->committed)
        return true;
    VALIDATE_V(total_bytes <= arena->reserved, false);

    //Commit ahead so that many small pushes only need a few OS calls:
    //doubles while the arena is small, then grows in steps of max_step
    constexpr u64 min_step = Kibibytes(64);
    constexpr u64 max_step = Mebibytes(4);
    const u64 step = Clamp(arena->committed, min_step, max_step);

    //The OS rounds the reservation up to whole pages, so the last page can always be used
    const u64 page_mask = SysGetOsPageSize() - 1;
    const u64 limit  = (arena->reserved + page_mask) & ~page_mask;
    const u64 wanted = (Max(total_bytes, arena->committed + step) + page_mask) & ~page_mask;
    const u64 new_committed = Min(wanted, limit);

    ZoneScopedN("Arena Commit");
    ZoneValue(new_committed - arena->committed);
    if (!SysCommitMemory((u8*)arena->data + arena->committed, new_committed - arena->committed))
        return false;
    if (arena->committed)
    {
        TracyFreeN(arena->data, s_tracy_pool);
    }
    arena->committed = new_committed;
    TracyAllocN(arena->data, arena->committed, s_tracy_pool);
    return true;
}

//Makes sure at least "more_bytes" can be used after what is already used
static bool ArenaCommitMore(Arena* arena, const u64 more_bytes)
{
    VALIDATE_V(more_bytes <= arena->reserved - arena->used, false);
    return ArenaCommitTotal(arena, arena->used + more_bytes);
}

Arena ArenaAlloc(const u64 reserve_size, const u64 commit_size)
{
    Arena arena = {};
    arena.data = SysReserveMemory(reserve_size);
    VALIDATE_VM(arena.data, arena, LogLevel_Error, "Failed to reserve %llu bytes for arena", (unsigned long long)reserve_size);
    arena.reserved = reserve_size;
    if (commit_size)
    {
        VALIDATE_VM(ArenaCommitTotal(&arena, commit_size), arena, LogLevel_Error, "Failed to commit %llu bytes for arena", (unsigned long long)commit_size);
    }
    return arena;
}

void ArenaFree(Arena* arena)
{
    if (arena->data)
    {
        ZoneScoped;
        ZoneValue(arena->committed);
        if (arena->committed)
        {
            TracyFreeN(arena->data, s_tracy_pool);
        }
        SysFreeMemory(arena->data, arena->reserved);
    }
    *arena = {};
}

void ArenaClear(Arena* arena)
{
    //Small ones are cleared all the time and take no time
    ZoneNamedN(zone, "Arena Clear (big)", arena->used >= Mebibytes(1));
    ZoneValueV(zone, arena->used);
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
        //new_used - used instead of size: includes the alignment padding
        VALIDATE_VM(ArenaCommitMore(arena, new_used - arena->used), nullptr, LogLevel_Error, "Failed to commit memory for arena. Needed: %llu", (unsigned long long)size);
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
