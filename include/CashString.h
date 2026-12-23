#pragma once

#include "CashMath.h"
#include "CashDebug.h"
#include "CashArrayView.h"
#include "CashMemoryArena.h"
#include "CashArray.h"

//#include <string>
#include <charconv>
#include <filesystem>
#include <cwctype>

namespace fs = std::filesystem;
using Path = fs::path;

enum StringCase {
    StringCase_Sensitive,
    StringCase_Insensitive,
    StringCase_Count,
};
ENUMOPS(StringCase);

//Length based string that does not own its memory (usually an arena or a string literal).
//Views into another string are NOT null terminated. Everything that takes an Arena returns a null terminated copy.
struct String {
    u64 len = 0;
    const char* s = nullptr;
};

[[nodiscard]] std::vector<i32> TextToIntArray(const char* text, const char lineEnd);
[[nodiscard]] std::vector<i32> TextToIntArray(const char* text);
[[nodiscard]] std::vector<i32> FileToIntArray(const char* fileName, const char lineEnd);
[[nodiscard]] std::vector<i32> FileToIntArray(const char* fileName);
void TextRemoval(std::string& string, const std::string& removalRef);
void TextRemoveAfter(std::string& string, const std::string& removalRef);
void TextAddition(std::string& string, const std::string& additionalText, const std::string& after);
[[nodiscard]] std::vector<std::string> TextToStringArray(const char* text);
[[nodiscard]] std::vector<std::string> TextToStringArray(const char* text, const char* lineEnd);
[[nodiscard]] std::vector<std::string> TextCsvToStringArray(const char* text);
[[nodiscard]] std::vector<std::string> FileToStringArray(const char* fileName);
[[nodiscard]] std::vector<std::string> FileToStringArray(const char* fileName, const char* lineEnd);
[[nodiscard]] const char* StringGetNextLine(const char* text, u64* out_line_length = nullptr);
[[nodiscard]] i32 NumberLengthInString(const char* string);

[[nodiscard]] std::string ToString(const char* fmt, ...);
[[nodiscard]] std::wstring ToString(const wchar_t* fmt, ...);
[[nodiscard]] std::string ToString(const Path& path);
void ToLower(std::string& s);
void ToLower(std::wstring& s);
[[nodiscard]] constexpr char GetLower(const char c) { return (c >= 'A' && c <= 'Z') ? (char)(c - 'A' + 'a') : c; }
[[nodiscard]] std::string GetLower(const std::string& s);
[[nodiscard]] std::wstring GetLower(const std::wstring& s);
[[nodiscard]] i32 StringToInt(const char* string, i32 length);
[[nodiscard]] i32 StringToInt(const char* string);
void StringGetReadableByteSize(std::string& out, const u64 v);
[[nodiscard]] const char* StringGetReadableByteSize(Arena* arena, const u64 v);

bool StringRemoveLeading (std::string& string, const char remove);
bool StringRemoveTrailing(std::string& string, const char remove);
[[nodiscard]] const char* StringRemoveLeading (Arena* arena, const char* s, const char remove);
[[nodiscard]] const char* StringRemoveTrailing(Arena* arena, const char* s, const char remove);
[[nodiscard]] std::string StringGetTrimmedSubstring(const std::string& s, const char* bounds);

[[nodiscard]] const char* StringEatWhitespace(const char* input);
[[nodiscard]] const char* StringEatWord(const char* word);
[[nodiscard]] const char* StringEatWordAndWhitespace(const char* input);
[[nodiscard]] bool StringGetToken(char* buf, size_t size, const char** input);
template <size_t size>
[[nodiscard]] bool StringGetToken(char(&buf)[size], const char** input) { return StringGetToken(buf, size, input); }
[[nodiscard]] constexpr bool StringIsWhitespace(char c) { return c == ' '; }

[[nodiscard]] bool StringFindFirst(const std::string& source,  const std::string& find,    StringCase case_insensitive);
[[nodiscard]] bool StringFindFirst(const std::wstring& source, const std::wstring& find,   StringCase case_insensitive);

[[nodiscard]] const char* StringFindFirst(const char* source, const char  find);
[[nodiscard]] const char* StringFindFirst(const char* source, const char* find);
[[nodiscard]]       char* StringFindFirst(char* source, const char find);
[[nodiscard]]       char* StringFindFirst(char* source, const char* find);

[[nodiscard]] const char* StringFindLast(const char* source, const char  find);
[[nodiscard]] const char* StringFindLast(const char* source, const char* find);
[[nodiscard]]       char* StringFindLast(char* source, const char find);
[[nodiscard]]       char* StringFindLast(char* source, const char* find);


[[nodiscard]] bool StringCompare(StringCase case_sensitivity, const char* a,          const char* b,          const i32 num_chars );
[[nodiscard]] bool StringCompare(StringCase case_sensitivity, const std::string& a,   const std::string& b,   const i32 num_chars );
[[nodiscard]] bool StringCompare(StringCase case_sensitivity, const char* a,          const char* b                               );
[[nodiscard]] bool StringCompare(StringCase case_sensitivity, const std::string& a,   const std::string& b                        );

[[nodiscard]] i32 StringNaturalCompare(const char* a, const char* b);

//ASCII only, independent of the locale
[[nodiscard]] constexpr bool CharIsDigit(char c)        { return c >= '0' && c <= '9'; }
[[nodiscard]] constexpr bool CharIsHexDigit(char c)     { return CharIsDigit(c) || (c >= 'A' && c <= 'F') || (c >= 'a' && c <= 'f'); }
[[nodiscard]] constexpr bool CharIsIdentStart(char c)   { return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || c == '_'; }
[[nodiscard]] constexpr bool CharIsIdent(char c)        { return CharIsIdentStart(c) || CharIsDigit(c); }
[[nodiscard]] constexpr bool CharIsSpace(char c)        { return c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == '\f' || c == '\v'; }
[[nodiscard]] constexpr bool CharIsPrintable(u32 c)     { return c >= 0x20 && c < 0x7F; }
//Value of a hex digit, -1 if it isn't one
[[nodiscard]] i32 CharGetHexValue(char c);





//========================
//         String
//========================
[[nodiscard]] inline String CreateString(const char* s, u64 len)    { return { .len = len, .s = s }; }
//nullptr becomes an empty string
[[nodiscard]] inline String CreateString(const char* s)             { return { .len = s ? strlen(s) : 0, .s = s ? s : "" }; }
//View of a part of s, clamped to its bounds
[[nodiscard]] String CreateSubString(String s, u64 start, u64 len = (u64)-1);
[[nodiscard]] inline ConstStringView CreateArrayView(String s)      { return { .count = s.len, .data = s.s }; }

[[nodiscard]] bool StringCompare    (StringCase case_sensitivity, String a, String b);
[[nodiscard]] bool StringCompare    (StringCase case_sensitivity, String a, const char* b);
[[nodiscard]] bool StringCompareAny (StringCase case_sensitivity, String s, ArrayView<const char* const> options);
[[nodiscard]] bool StringStartsWith (StringCase case_sensitivity, String s, const char* prefix);
[[nodiscard]] bool StringEndsWith   (StringCase case_sensitivity, String s, const char* suffix);
[[nodiscard]] bool StringContains   (StringCase case_sensitivity, String s, String find);
[[nodiscard]] u32  StringHash       (StringCase case_sensitivity, String s);    //FNV-1a

//Views into s
[[nodiscard]] String StringTrim(String s);
[[nodiscard]] String StringGetFirstLine(String s);
[[nodiscard]] String PathGetFilenameWithExtension(String s);

//Arena copies
[[nodiscard]] String StringCopy         (Arena* arena, const char* s, u64 len);
[[nodiscard]] String StringCopy         (Arena* arena, const char* s);
[[nodiscard]] String StringCopy         (Arena* arena, String s);
[[nodiscard]] String StringTrimCopy     (Arena* arena, String s);
[[nodiscard]] String StringFormat       (Arena* arena, const char* fmt, ...);
[[nodiscard]] String StringFromUtf16    (Arena* arena, const u8* utf16le, u64 max_bytes);   //stops at a null character or max_bytes
//Line breaks and tabs become spaces, longer strings are cut at max_chars and end with "..."
[[nodiscard]] String StringToSingleLine (Arena* arena, String s, u64 max_chars);
//Adds a copy of every line (without line ending) to out, tabs are expanded to tab_size spaces.
//trim_trailing removes trailing blank lines from out.
void StringSplitLines(Arena* arena, ArenaList<String>* out, String text, u32 tab_size, bool trim_trailing);
//Word wrap: adds views into line with at most max_chars characters each to out (a space at the end may be one more).
//Breaks after a space when possible, else inside the word.
void StringWrapLine(Arena* arena, ArenaList<String>* out, String line, u64 max_chars);

//Numbers
[[nodiscard]] u64 NumberLengthInString(String s);
//Unsigned number at the start / end of s, -1 if there is none ("12ab" -> 12, "DI_05" -> 5)
[[nodiscard]] i32 StringGetLeadingNumber(String s, u64 max_digits = 9);
[[nodiscard]] i32 StringGetTrailingNumber(String s);
//Every unsigned number in s ("%IW0.7.2" -> 0 7 2). Returns how many were written to out
[[nodiscard]] i32 StringGetNumbers(String s, ArrayView<i32> out);
//Exactly 8 hex digits at the start of s
[[nodiscard]] bool StringGetHexU32(String s, u32* out);
//Four dot separated groups of 1-3 digits (the value of a group is not checked)
[[nodiscard]] bool StringLooksLikeIP4(const char* s);

//Growable null terminated text in an arena
struct StringBuilder {
    Arena* arena;
    char* data;
    u64 len;
    u64 cap;
};
[[nodiscard]] StringBuilder StringBuilderCreate(Arena* arena);
void StringBuilderAdd           (StringBuilder* b, String s);
void StringBuilderAddChar       (StringBuilder* b, char c);
void StringBuilderAddCodepoint  (StringBuilder* b, u32 codepoint);
void StringBuilderAddUtf16      (StringBuilder* b, const u8* utf16le, u64 max_bytes);
//View of the text, valid until something else is added
[[nodiscard]] String StringBuilderGet(const StringBuilder* b);





//========================
//          UTF-8
//========================
[[nodiscard]] constexpr bool Utf8IsContinuation(char c) { return ((u8)c & 0xC0) == 0x80; }
//Moves index back to the first byte of the character it is in
[[nodiscard]] u64 Utf8GetCharStart(const char* s, u64 index);
//Number of characters (code points)
[[nodiscard]] u64 Utf8GetLength(String s);
//Byte offset of a character, s.len if there are fewer characters
[[nodiscard]] u64 Utf8GetOffset(String s, u64 char_index);
//ZoneText() for a String. Limited because Tracy does not accept texts of 64 KB and more (names in damaged files)
#define ZoneString(string) ZoneText((string).s, (size_t)Min<u64>((string).len, 4096))

//False if s has bytes that are not UTF-8 (text in an 8 bit code page for example)
[[nodiscard]] bool Utf8IsValid(String s);
//Returns the amount of bytes written to out
[[nodiscard]] i32 Utf8Encode(char(&out)[4], u32 codepoint);
//Bytes to skip at the start of a text file (0 or 3)
[[nodiscard]] u64 Utf8GetBomLength(const u8* data, u64 size);

u64 StringCopy(char* dest, const char* source, const u64 buffer_length);
template <size_t buf_size>
size_t StringCopy(char(&dest)[buf_size], const char* source) { return StringCopy(dest, source, buf_size); }

template<u64 SizeDest, u64 SizeSource>
void StringCopy(InlineString<SizeDest>& dest, const InlineString<SizeSource>& source)
{
    memmove(dest.s, source.s, Min<size_t>(dest.max_len, source.max_len));
}
template<u64 SizeDest>
void StringCopy(InlineString<SizeDest>& dest, const std::string& source)
{
    memmove(dest.s, source.c_str(), Min<size_t>(dest.max_len, source.size()));
}
inline void StringCopy(StringView& dest, const StringView& source)
{
    CopyArrayView(source, dest);
}

//File path helpers
bool CopyFile(const Path& source, const Path& dest);
bool CopyFileRelative(const Path& source, const Path& dest, const Path& relative);
bool CopyFolderRelative(const Path& source, const Path& dest, const Path& relative);





//========================
//    Path std::string
//========================

[[nodiscard]] std::string PathGetFilename               (const std::string& s);
[[nodiscard]] std::string PathGetFilenameWithExtension  (const std::string& s);
[[nodiscard]] std::string PathGetExtension              (const std::string& s);
[[nodiscard]] std::string PathCleanSlashs               (const std::string& s);
[[nodiscard]] std::string PathRemoveExtension           (const std::string& s);
[[nodiscard]] std::string PathAddEndSlash               (const std::string& s);
[[nodiscard]] std::string PathConcat                    (const std::string& s1, const std::string& s2);





//========================
//   Path Arena + char*
//========================

[[nodiscard]] const char* PathGetFilename               (Arena* arena, const char* s);
[[nodiscard]] const char* PathGetFilenameWithExtension  (Arena* arena, const char* s);
[[nodiscard]] const char* PathGetExtension              (Arena* arena, const char* s);
[[nodiscard]] const char* PathCleanSlashes              (Arena* arena, const char* s);
[[nodiscard]] const char* PathRemoveExtension           (Arena* arena, const char* s);
[[nodiscard]] const char* PathAddEndSlash               (Arena* arena, const char* s);
[[nodiscard]] const char* PathConcat                    (Arena* arena, const char* a, const char* b);
[[nodiscard]]       bool  PathHasEndSlash               (const char* s);
[[nodiscard]]       bool  PathIsSlash                   (const char c);

void CreateParentDirectories(const Path& path);

void TuiProgressBar(u64 count, u64 max);

i32 Sprintf(char* buffer, i32 count, char const* fmt, ...);
i32 Sprintf(ArrayView<char> buffer, char const* fmt, ...);

template<u64 count, typename... Args>
i32 Sprintf(InlineString<count>& s, char const* fmt, Args... args)
{
    const i32 r = Sprintf(s.data, count, fmt, args...);
    s.used = Clamp(r, 0, (i32)count);
    return r;
}

i32 SprintfArgs(char* buffer, i32 count, char const* fmt, va_list args);
i32 SprintfArgs(ArrayView<char> buffer, char const* fmt, va_list args);

//
// Case Insensitive String Compare
//
#if defined(_WIN32) || defined(_MSC_VER)
    #define SYS_STRNLEN strnlen_s
#else
    #include <strings.h>
    #define SYS_STRNLEN strnlen
#endif
