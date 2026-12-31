#pragma once
#include "CashMath.h"
#include "CashMemoryArena.h"
#include "CashArrayView.h"

#include <new>
#include <string.h>
#include <type_traits>
#if defined(_MSC_VER) && !defined(__clang__)
#include <intrin.h>
#endif

//========================
//        IdArray
//========================
//All elements are in one flat array, and an ID is an index into it plus a generation.
//An ID stops working once its element is erased. Elements don't have to store their own ID.
//
//  IdArray<Enemy>            enemies;          //room for 65536, commits memory as it grows
//  IdArray<Enemy>            enemies(1000000); //same with room for 1M
//  StaticIdArray<Enemy, 256> enemies;          //all memory is inside the struct
//
//  Enemy* e = enemies.New(x, y);           //constructs Enemy(x, y), nullptr if out of room
//  DataID<Enemy> id = enemies.IDOf(e);     //store this if you need to keep a reference
//  Enemy* same = enemies.Get(id);          //nullptr once that enemy has been erased
//
//  for (Enemy* e : enemies)
//  {
//      if (e->hp <= 0)
//          enemies.Erase(e);               //takes a pointer or an ID, runs the destructor
//  }
//
//  void UpdateEnemies(IdArrayBase<Enemy>* enemies);    //accepts both
//
//How it works:
//  slots: [ id | item ][ id | item ][ id | item ]...     Get() is slots[id.index] and one compare
//  live:  1 bit per slot                                 only loops read it, to skip the holes
//
//Rules:
//  - Elements never move. A pointer is good until that element is erased.
//  - New() and Erase() on anything are safe inside the loop. Erased elements are never visited.
//    Elements created during the loop may or may not be visited, and the loop always ends.
//  - Constructors and destructors can use the array they are in. An element can't be erased before its
//    constructor is done: Erase() returns false.
//  - Clear() and the array's destructor destruct every element. New() returns nullptr while that happens.
//    Destroying an array of structs without a destructor only releases the memory, whatever the count.
//  - Once the last element is erased, the array fills up from the first slot again.
//  - A global IdArray is a compile-time constant, ready before any code runs. Globals are destructed
//    after main() returns, in no defined order between .cpp files. If your elements' destructors use other
//    globals, Clear() before main() returns.
//  - The constructor has to run, so don't malloc or memset a struct that contains one. Zeroed memory
//    acts as an array with no room: New() returns nullptr.
//  - Running out of memory is logged and asserts inside Arena, then New() returns nullptr.
//    A full array only returns nullptr.
//  - A slot's generation wraps after 2^31 uses. An ID kept that long can match a new element.
//  - Not thread safe. If a constructor throws, its slot is never used again.

#define foreach(it__, idarray__) for (auto* it__ : (idarray__))

//The loop and Erase() are only fast when these are inlined, and MSVC doesn't do that on its own
#if defined(_MSC_VER)
#define _IDARRAY_INLINE __forceinline
#else
#define _IDARRAY_INLINE inline __attribute__((always_inline))
#endif

constexpr u32 _idarray_default_count = 65536;
constexpr u32 _idarray_max_count     = 0xFFFFFFC0;    //largest multiple of 64 that fits an index
constexpr u32 _idarray_no_slot       = 0xFFFFFFFF;    //end of the free list, never a real index

//Index of the lowest set bit, `bits` can't be 0. CashUtil has no function for this, and nothing inlines
//std::countr_zero in debug builds
[[nodiscard]] inline u32 _IdArrayFirstBit(u64 bits)
{
#if defined(_MSC_VER) && !defined(__clang__) && defined(_M_X64)
    return (u32)_tzcnt_u64(bits); //CPUs without it run it as bsf, which is the same for anything but 0
#elif defined(_MSC_VER) && !defined(__clang__)
    unsigned long index;
    if (_BitScanForward(&index, (unsigned long)bits))
        return (u32)index;
    _BitScanForward(&index, (unsigned long)(bits >> 32));
    return (u32)index + 32;
#else
    return (u32)__builtin_ctzll(bits);
#endif
}

//Same layout idea as DATAID_TYPE, but twice as big, and typed so a DataID<Bullet> can't be passed to an
//IdArray<Enemy>. Zeroed is the null ID
template <typename T>
union DataID
{
    u64 e; //written as a whole: reading an ID right after writing its halves stalls the CPU
    struct {
        u32 index;
        u32 generation; //odd for every real ID, 0 for the null ID
    };
    DataID() = default;
    constexpr DataID(u32 _index, u32 _generation) : e((u64)_generation << 32 | _index) {}

    [[nodiscard]] constexpr bool IsValid() const { return e != 0; }
    [[nodiscard]] friend constexpr bool operator==(DataID a, DataID b) { return a.e == b.e; }
};

//Everything both types share. Use it for parameters: it can't be created on its own
template <typename T>
struct IdArrayBase
{
    //Never constructed as a whole, only `item` is. The ID comes first so that it's in the same cache line
    //as the start of the item
    struct Slot {
        DataID<T> id;   //in use: its own ID. free: index of the next free slot and an even generation
        T         item;
    };
    static constexpr u64 item_offset = Max(sizeof(DataID<T>), alignof(T));

    //Read these freely, but don't write to them
    Slot* slots       = nullptr;
    u32   slot_count  = 0;  //slots handed out so far (high water mark)
    u32   count       = 0;  //live elements
    u64*  live        = nullptr; //bit i is set when slots[i] holds a constructed element
    u32   first_free  = _idarray_no_slot;
    u32   free_count  = 0;  //erased slots waiting for reuse
    u32   ready_count = 0;  //slots that have memory and an ID
    u32   capacity;         //most elements this array can ever hold
    Arena arena       = {}; //IdArray: owns the memory. StaticIdArray: unused

    //Copying would give two owners of the same memory
    IdArrayBase(const IdArrayBase&) = delete;
    IdArrayBase& operator=(const IdArrayBase&) = delete;

    //Destructs every element but keeps the memory. All existing IDs go dead
    void Clear()
    {
        //Without any room New() returns nullptr, so a destructor can't leave a new element behind
        const u32 room = capacity;
        capacity = 0;
        for (u32 word = 0; word * 64 < slot_count; word++)
        {
            //A destructor can erase others. EraseSlot() does nothing for those
            for (u64 bits = live[word]; bits; bits &= bits - 1)
                EraseSlot(word * 64 + _IdArrayFirstBit(bits));
        }
        capacity = room;
    }

    //Constructs a new element with T(args...). Plain structs come back zeroed from New().
    //Returns nullptr when the array is full or memory runs out
    template <typename... Args>
    T* New(Args&&... args)
    {
        if (count >= capacity)
            return nullptr;

        u32 index = first_free;
        if (index != _idarray_no_slot)
        {
            first_free = slots[index].id.index;
            free_count--;
        }
        else
        {
            if (slot_count == ready_count && !AddSlots())
                return nullptr;
            index = slot_count++;
        }

        Slot* slot = &slots[index];
        slot->id = DataID<T>(index, slot->id.generation + 1); //even -> odd

        //Goes live after the constructor, so a constructor can use IDOf(this) or call New()
        //on this same array and a loop never sees a half-built element
        T* item = ::new ((void*)&slot->item) T((Args&&)args...);
        FlagSet(live[index / 64], 1ull << (index % 64));
        count++;
        return item;
    }

    //Destructs the element. Returns false if it was already gone
    bool Erase(DataID<T> id)
    {
        return Get(id) && EraseSlot(id.index);
    }

    bool Erase(T* item) { return Erase(IdOf(item)); }

    //Returns nullptr if the element was erased or the ID is null.
    //One compare is enough: a free slot never holds its own index, so no ID can match it
    [[nodiscard]] T* Get(DataID<T> id) const
    {
        if (id.index < slot_count && slots[id.index].id == id)
            return &slots[id.index].item;
        return nullptr;
    }

    //`item` must be a pointer that came from this array. Returns the null ID if it was erased
    [[nodiscard]] DataID<T> IdOf(const T* item) const
    {
        if (!item)
            return DataID<T>(0, 0);
        const Slot* slot = (const Slot*)((const u8*)item - item_offset);
        const DataID<T> id = slot->id;
        if (id.generation % 2 == 0)
            return DataID<T>(0, 0);
        ASSERT(id.index < slot_count && &slots[id.index] == slot); //not from this array
        return id;
    }

    //for (T* item : array). Looks at 64 slots at a time. Without holes it steps from slot to slot, otherwise
    //it jumps from bit to bit. The ID says if a slot was erased since its bits were read
    struct End {};
    struct Iterator {
        const IdArrayBase* array;
        u32              word;          //next one to read
        u32              word_count;    //fixed at the start, so that a loop that creates elements ends
        u64              bits;          //left to visit in this word
        Slot*            first;         //slot of this word's lowest bit
        Slot*            slot;          //nullptr at the end
        Slot*            run_end;       //end of the slots without holes, nullptr when jumping

        T*   operator*() const { return &slot->item; }
        bool operator!=(End) const { return slot != nullptr; }
        _IDARRAY_INLINE void operator++()
        {
            do
            {
                if (slot + 1 < run_end)
                    slot++;
                else if (bits)
                    JumpToNextBit();
                else if (!ReadNextWord())
                    return;
            } while (slot->id.generation % 2 == 0);
        }
        _IDARRAY_INLINE void JumpToNextBit()
        {
            slot = &first[_IdArrayFirstBit(bits)];
            bits &= bits - 1; //clears that bit
        }
        _IDARRAY_INLINE bool ReadNextWord()
        {
            run_end = nullptr;
            while (word < word_count)
            {
                bits = array->live[word];
                first = &array->slots[word * 64];
                word++;
                if (!bits)
                    continue;
                if ((bits & (bits + 1)) != 0)
                {
                    JumpToNextBit();
                    return true;
                }
                //Only ones from bit 0 up: no holes
                slot = first;
                run_end = first + (bits == ~0ull ? 64 : _IdArrayFirstBit(~bits));
                bits = 0;
                return true;
            }
            slot = nullptr;
            return false;
        }
    };
    _IDARRAY_INLINE Iterator begin() const
    {
        Iterator it = { this, 0, (u32)(((u64)slot_count + 63) / 64), 0, nullptr, nullptr, nullptr };
        it.ReadNextWord();
        return it;
    }
    End end() const { return {}; }

    //Internal

    //The slot has to be in use. Returns false if its constructor is still running
    _IDARRAY_INLINE bool EraseSlot(u32 index)
    {
        Slot* slot = &slots[index];
        const u64 bit = 1ull << (index % 64);
        const u64 bits = live[index / 64];
        if (!FlagExists(bits, bit))
            return false;
        live[index / 64] = bits & ~bit;
        count--;

        const u32 generation = slot->id.generation + 1; //odd -> even
        if constexpr (!std::is_trivially_destructible_v<T>)
        {
            //Dead before the destructor and reusable only after it, so a destructor can call
            //New() or Erase() on this same array
            slot->id = DataID<T>(_idarray_no_slot, generation);
            slot->item.~T();
        }
#ifdef _DEBUG
        memset((void*)&slot->item, 0xFF, sizeof(T)); //makes use of a stale pointer obvious
#endif
        if (free_count + 1 == slot_count)
        {
            //Every other slot is free too. Starting over keeps the elements in order and close together
            slot->id = DataID<T>(_idarray_no_slot, generation);
            first_free = _idarray_no_slot;
            free_count = 0;
            slot_count = 0;
            return true;
        }
        slot->id = DataID<T>(first_free, generation);
        first_free = index;
        free_count++;
        return true;
    }

    //Makes more slots usable. A new slot has the null ID
    bool AddSlots()
    {
        //In a struct every new slot gets written here, so a small array shouldn't pay for slots it never uses
        const u32 step = in_struct ? 4 : (u32)Clamp<u64>(Kibibytes(64) / sizeof(Slot), 1, 64);
        const u32 more = Min(capacity - ready_count, step);
        if (!more)
            return false;
        if (in_struct)
        {
            for (u32 i = 0; i < more; i++)
                slots[ready_count + i].id = DataID<T>(0, 0);
        }
        else
        {
            if (!live && !ReserveAll())
                return false;
            Slot* added = ArenaPushArray(&arena, more, Slot); //always zeroed
            if (!added)
                return false;
            if (!slots)
                slots = added;
            ASSERT(added == slots + ready_count);
        }
        ready_count += more;
        return true;
    }

    //Happens on the first New(), so that the constructor can be a constant.
    //[ live | slots ]  `live` is only 1 bit per element, so it's pushed whole
    bool ReserveAll()
    {
        const u64 words = ((u64)capacity + 63) / 64;
        const u64 bytes = words * sizeof(u64) + alignof(Slot) + (u64)capacity * sizeof(Slot);
        if ((size_t)bytes != bytes)
            return false; //too big for a 32-bit build
        arena = ArenaAlloc(bytes);
        if (!arena.IsValid())
            return false;
        live = ArenaPushArray(&arena, words, u64);
        if (!live)
            ArenaFree(&arena);
        return live != nullptr;
    }

    const bool in_struct;

protected:
    constexpr IdArrayBase(u32 max_count, bool _in_struct) : capacity(max_count), in_struct(_in_struct) {}
    ~IdArrayBase() = default; //each type below cleans up after itself

    void DestructAll()
    {
        if constexpr (!std::is_trivially_destructible_v<T>)
            Clear();
        capacity = 0;
    }
};

//Reserves address space for max_count elements on the first New(), then commits as it grows.
//Reserving is close to free, so go big if the default is too small
template <typename T>
struct IdArray : IdArrayBase<T>
{
    constexpr IdArray() : IdArray(_idarray_default_count) {}
    constexpr explicit IdArray(u32 max_count) : IdArrayBase<T>(Min(max_count, _idarray_max_count), false) {}

    ~IdArray()
    {
        this->DestructAll();
        ArenaFree(&this->arena);
    }
};

//Holds exactly N elements inside the struct itself, so it lives wherever you declare it
template <typename T, u32 N>
struct StaticIdArray : IdArrayBase<T>
{
    static_assert(N > 0 && N <= _idarray_max_count, "bad element count");
    typedef typename IdArrayBase<T>::Slot Slot;

    u64 live_storage[(N - 1) / 64 + 1] = {};
    alignas(Slot) u8 slot_storage[(u64)N * sizeof(Slot)];

    StaticIdArray() : IdArrayBase<T>(N, true) //the slots are left uninitialized on purpose, see AddSlots()
    {
        this->live = live_storage;
        this->slots = (Slot*)slot_storage;
    }

    ~StaticIdArray() { this->DestructAll(); }
};

#undef _IDARRAY_INLINE

























//========================
//      StaticArray
//========================


template <typename T, u64 count>
struct StaticArray
{
    u64 used = 0;
    T data[count];
    static constexpr u64 invalid_index = (u64)(-1);

    StaticArray() = default;
    ~StaticArray() = default;

    // ===========================
    //          ACCESSORS
    // ===========================
    [[nodiscard]] inline T* begin()             { return data; }
    [[nodiscard]] inline T* end()               { return data + used; }
    [[nodiscard]] inline T& First()             { ASSERT(count && used); return data[0]; }
    [[nodiscard]] inline T& Last()              { ASSERT(count && used); return data[used - 1]; }
    [[nodiscard]] inline T& operator[](u64 i)   { ASSERT(i < count && i < used); return data[i]; }

    // ===========================
    //      CONST ACCESSORS
    // ===========================
    [[nodiscard]] inline const T* begin()   const   { return data; }
    [[nodiscard]] inline const T* end()     const   { return data + used; }
    [[nodiscard]] inline const T& First()   const   { ASSERT(count && used); return data[0]; }
    [[nodiscard]] inline const T& Last()    const   { ASSERT(count && used); return data[used - 1]; }
    [[nodiscard]] inline const T& operator[](u64 i) const { ASSERT(i < count && i < used); return data[i]; }
    [[nodiscard]] inline u64 GetIndexOf(const T& a) const
    {
        for (u64 i = 0; i < used; i++)
        {
            if (data[i] == a)
                return i;
        }
        return invalid_index;
    }


    // ===========================
    //          GENERAL
    // ===========================

    //Bytes of currently used array
    [[nodiscard]] inline u64 Bytes() const { return sizeof(T) * used; }
    [[nodiscard]] inline u64 GetCount() const { return count; }
    [[nodiscard]] inline bool IsFull() const { return GetCount() == used; }

    inline T* Add(const T& item)
    {
        VALIDATE_VM(used < count, nullptr, LogLevel_Warning, "Trying to insert past size of static array: %i elements", count);
        data[used] = item;
        T* element = &(data[used]);
        used++;
        return element;
    }
    inline T* Add(const ArrayView<T>& items)
    {
        ASSERT(used < count);
        ASSERT(used + items.count < count);
        const u64 start_count = used;
        for (u64 i = 0; i < items.count && i + start_count < count; i++)
        {
            data[used] = items[i];
            used++;
        }
        return &data[start_count + 1];
    }
    //returns true if it already existed
    inline bool AddUnique(const T& item)
    {
        ASSERT(used < count);
        const u64 i = GetIndexOf(item);
        if (i != invalid_index)
            return &data[i];
        return Add(item);
    }
    inline u8* AddRaw(const u8* in_data, const u64 size)
    {
        VALIDATE_V(size + used <= count, nullptr);
        memmove((void*)(data + used), in_data, size);
        u8* element = (u8*)(data + used);
        used = used + size;
        return element;
    }

    inline void Erase(u64 index)
    {
        VALIDATE(index < used && index != invalid_index);
        for (u64 i = index; i < used; i++)
        {
            data[i] = data[i + 1];
        }
        used--;
    }
    inline void Erase(const T& item)
    {
        const u64 index = GetIndexOf(item);
        if (index == invalid_index)
            return;
        Erase(index);
    }

    inline void Insert(const T& item, u64 index)
    {
        VALIDATE(index < used); //Log("StaticArray", LogLevel_Error, "Tried to Insert() beyond used space: %i of %i", index, used);
        VALIDATE_M(used < count, LogLevel_Warning, "Trying to insert past size of static array: %i elements", count);
        for (u64 i = used; i > index; i--)
        {
            data[i] = data[i - 1];
        }
        data[index] = item;
        used++;
    }

    inline void Clear()
    {
        for (u64 i = 0; i < used; i++)
        {
            T* element = &data[i];
            element->~T();
        }
        used = 0;
    }

    [[nodiscard]] inline operator ArrayView<T>()
    {
        return { .count = count , .data = data };
    }
    [[nodiscard]] inline operator ArrayView<const T>() const
    {
        return { .count = count , .data = data };
    }
};

template <typename T, u64 count>
[[nodiscard]] constexpr inline ArrayView<T> CreateArrayView(StaticArray<T, count>& source)
{
    ArrayView<T> view = {
        .count = source.used,
        .data = source.data,
    };
    return view;
}
template <typename T, u64 count>
[[nodiscard]] constexpr inline ArrayView<const T> CreateArrayView(const StaticArray<T, count>& source)
{
    ArrayView<const T> view = {
        .count = source.used,
        .data = source.data,
    };
    return view;
}

template <u64 _count>
struct InlineString : StaticArray<char, _count>
{
    InlineString() = default;
    InlineString(const char* str)
    {
        if (str)
            CopyReplaceFrom(str);
    }

    u8* CopyAddFrom(const char* s, u64 len)
    {
        if (!len)
            return (u8*)this->data;
        u8* c = nullptr;
        if (len <= _count)
            c = this->AddRaw((u8*)s, len);
        else
        {
            FAIL;
            len = _count - 1;
            c = this->AddRaw((u8*)s, len);
        }
        if (this->Last() != 0)
        {
            if (this->IsFull())
                this->Last() = 0;
            else
                this->Add(0);
        }

        return c;
    }

    u8* CopyAddFrom(const char* str)            { return CopyAddFrom(str,      strlen(str) + 1); };
    u8* CopyAddFrom(const std::string& str)     { return CopyAddFrom(str.c_str(), str.size() + 1); };
    u8* CopyAddFrom(const InlineString& str)    { return CopyAddFrom(str.data, str.used); };
    u8* CopyAddFrom(StringView str)            { return CopyAddFrom(str.data, str.size() + 1); };
    u8* CopyAddFrom(ConstStringView str)       { return CopyAddFrom(str.data, str.count); };

    u8* CopyReplaceFrom(const char* str)        { this->used = 0; return CopyAddFrom(str); };
    u8* CopyReplaceFrom(const std::string& str) { this->used = 0; return CopyAddFrom(str); };
    u8* CopyReplaceFrom(const InlineString& str){ this->used = 0; return CopyAddFrom(str); };
    u8* CopyReplaceFrom(StringView str)        { this->used = 0; return CopyAddFrom(str); };
    u8* CopyReplaceFrom(ConstStringView str)   { this->used = 0; return CopyAddFrom(str); };

    //TODO(CSH): Fix this so that it will not recursivly compile
    //void Sprintf()
    //{
    //    SprintfArgs(data, arrsize(buf), fmt, args);
    //}

    std::string ToString()
    {
        std::string r(this->data, this->used);
        return r;
    }
    InlineString& operator=(const char* str)
    {
        if (str)
            CopyReplaceFrom(str);
        return *this;
    }
    InlineString& operator=(const InlineString& str)
    {
        CopyReplaceFrom(str);
        return *this;
    }
};


template <typename T>
struct DynamicArray
{
    u64 used = 0;
    u64 cap = 0; //default = 16
    T* data = nullptr;
    Arena* arena = nullptr;
    //static constexpr u64 invalid_index = (u64)(-1);
    DynamicArray(Arena* _arena) : arena(_arena) { Realloc(16); };
    ~DynamicArray() { ArenaFree(arena); };

    T* Push(T& a)
    {
        const u64 _count = 1;
        Add(_count);
        data[used - _count] = a;
        return &(data[used - _count]);
    }

    void Add(u64 _count)
    {
        if (_count + used > cap)
            Realloc(_count + used);
        used += _count;
    }

    T* Insert(T& a, u64 pos, u64 _count = 1)
    {
        Add(_count);
        memmove(&(data[pos + _count]), &(data[pos]), sizeof(T) * (used - pos - _count));
        return &(data[pos]);
    }

    //TODO(CSH): Replace with ArrayView<T>
    void Append(T* a, u64 _count)
    {
        if (_count + used > cap)
        {
            Realloc(_count);
        }
        memmove(&(data[used]), a, _count * sizeof(T));
        used += _count;
    }

    void Reserve(u64 total_count)
    {
        if (total_count > cap)
            Realloc(total_count - cap);
    }

    T* First() { return used ?  data       : nullptr; };
    T* Last () { return used ? &data[used] : nullptr; };

    u64 GetBytesUsed() { return used * sizeof(T); };
    u64 GetBytesCapacity() { return cap * sizeof(T); };

private:
    void Realloc(u64 needed)
    {
        VALIDATE(arena && arena->IsValid());//, LogLevel_Error, "Invalid arena when trying to realloc dynamic array");

        u64 new_cap = (u64)Ceiling(1.25f * cap);
        if (needed + cap > new_cap)
            new_cap = (u64)Ceiling(1.25f * (needed + cap));
        const u64 new_bytes = new_cap * sizeof(T);

        T* new_data = (T*)ArenaPush(arena, new_bytes);
        memmove((void*)new_data, (void*)data, GetBytesUsed());
        memset(new_data + GetBytesUsed(), 0, new_bytes - GetBytesUsed());
        data = new_data;
        cap = new_cap;
    }
};

template <typename T>
[[nodiscard]] constexpr inline ArrayView<T> CreateArrayView(DynamicArray<T>& source)
{
    ArrayView<T> view = {
        .count = source.used,
        .data = source.data,
    };
    return view;
}
template <typename T>
[[nodiscard]] constexpr inline ArrayView<const T> CreateArrayView(const DynamicArray<T>& source)
{
    ArrayView<const T> view = {
        .count = source.used,
        .data = source.data,
    };
    return view;
}
















//========================
//       Arena List
//========================
//Growable list that does not own its memory: the arena is passed in when adding, so many lists can share one arena
//and a zeroed struct is a valid empty list. Growing doubles the capacity and abandons the old block inside the arena,
//which wastes at most the size of the final list. Freed together with the arena.
template <typename T>
struct ArenaList {
    T*  items = nullptr;
    i32 count = 0;
    i32 cap   = 0;

    T&       operator[](i32 i)       { return items[i]; }
    const T& operator[](i32 i) const { return items[i]; }
};

//Adds a value initialized element. Returns nullptr when the arena is full
template <typename T>
T* ArenaListPush(Arena* arena, ArenaList<T>* list)
{
    if (list->count >= list->cap)
    {
        const i32 new_cap = list->cap ? list->cap * 2 : 8;
        T* new_items = ArenaPushArray(arena, new_cap, T);
        if (!new_items)
            return nullptr;
        if (list->count)
            memcpy((void*)new_items, (const void*)list->items, sizeof(T) * (size_t)list->count);
        list->items = new_items;
        list->cap = new_cap;
    }
    T* r = &list->items[list->count++];
    *r = T{};
    return r;
}

template <typename T>
void ArenaListAdd(Arena* arena, ArenaList<T>* list, const T& value)
{
    T* r = ArenaListPush(arena, list);
    if (r)
        *r = value;
}

template <typename T>
[[nodiscard]] constexpr inline ArrayView<T> CreateArrayView(ArenaList<T>& source)
{
    return { .count = (u64)source.count, .data = source.items };
}
template <typename T>
[[nodiscard]] constexpr inline ArrayView<const T> CreateArrayView(const ArenaList<T>& source)
{
    return { .count = (u64)source.count, .data = source.items };
}



//========================
//      Arena U32 Map
//========================
//Fixed capacity u32 -> index map (open addressing). Values have to be >= 0, -1 marks an empty slot
struct ArenaMap {
    u32* keys;
    i32* values;
    u32 cap;    //power of 2
};

//max_count: the most keys that will ever be added
              void ArenaMapInit(Arena* arena, ArenaMap* map, u32 max_count);
              void ArenaMapAdd(ArenaMap* map, u32 key, i32 value);          //keeps the existing value if the key is already there
              void ArenaMapSet(ArenaMap* map, u32 key, i32 value);          //adds or overwrites
[[nodiscard]] i32  ArenaMapGet(const ArenaMap* map, u32 key);               //-1 if not found