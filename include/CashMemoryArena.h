#pragma once
#include "CashMath.h"

#define CASH_DEFAULT_ALIGNMENT 16
//#define ARENA_PREFIX [[nodiscard]] inline

struct Arena {
    u64 reserved;
    u64 committed;
    u64 used;
    void* data;

    bool IsValid() { return data && reserved; };
};

struct ArenaParams {
    u64 reserve_size = Mebibytes(64);
    u64 commit_size = 0;
};


[[nodiscard]]   Arena   ArenaAlloc(const u64 reserve_size = Mebibytes(64), const u64 commit_size = 0);
                void    ArenaFree(Arena* arena);
                void    ArenaClear(Arena* arena);
[[nodiscard]]   void*   ArenaPush(Arena* arena, u64 size, u64 alignment = CASH_DEFAULT_ALIGNMENT);

//Position based scratch usage:
//  const u64 pos = ArenaPos(arena); ...temporary pushes... ArenaPopTo(arena, pos);
[[nodiscard]]   u64     ArenaPos(const Arena* arena);
                void    ArenaPopTo(Arena* arena, u64 pos);

#define ArenaPushStruct(arena, type)        ((type*)ArenaPush((arena), sizeof(type), alignof(type)))
#define ArenaPushArray(arena, count, type)  ((type*)ArenaPush((arena), (u64)(count) * sizeof(type), alignof(type)))



[[nodiscard]] char* ArenaPush(Arena* arena, const char* fmt, ...);
[[nodiscard]] char* ArenaPushArgs(Arena* arena, const char* fmt, va_list args);
//Plain copy. Overload resolution picks this over the printf style version when no format arguments are passed.
//[[nodiscard]] char* ArenaPush(Arena* arena, const char* string);
//Copies the string (not treated as a format string), always null terminated
[[nodiscard]] char* ArenaPushString(Arena* arena, const char* string, u64 length);

[[nodiscard]] bool MemoryIsZero(const void* data, u64 size);
