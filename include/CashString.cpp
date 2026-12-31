#include "CashString.h"
#include "CashSystem.h"
//#include "CashStaticArray.h"
#include "CashLog.h"
#include "CashMath.h"

#define STB_SPRINTF_IMPLEMENTATION
#include "stb/stb_sprintf.h"

#include <algorithm>



const char* ReadEntireFileAsString(const char* fileName)
{
    FILE* file;
    if ((file = fopen(fileName, "rb")))
    {
        fseek(file, 0, SEEK_END);
        const long fileLength = ftell(file);
        fseek(file, 0, SEEK_SET);
        char* buffer = new char[fileLength + 1];
        fread(buffer, 1, fileLength, file);
        fclose(file);
        buffer[fileLength] = 0;
        return buffer;
    }
    return nullptr;
}

std::vector<i32> TextToIntArray(const char* text, const char lineEnd)
{
    std::vector<i32> workingNums;
    std::vector<i32> nums;
    workingNums.reserve(10);
    nums.reserve(16);

    for (i32 i = 0; text[i] != 0; i++)
    {

        //ASSERT((data.text[i] - '0' >= 0  && data.text[i] - '0' <= '9') || data.text[i] == lineEnd);
        if (text[i] - '0' >= 0  && text[i] - '0' <= '9')
        {
            i32 value = text[i] - '0';
            workingNums.push_back(value);
        }
        else if (text[i] == lineEnd)
        {
            i32 value = 0;
            for (size_t j = 0; j < workingNums.size(); j++)
            {
                value += (workingNums[j] * (int)pow(10, workingNums.size() - 1 - j));
            }
            ASSERT(value); //should not occurr
            if (value)
            {
                nums.push_back(value);
                workingNums.clear();
            }
        }
    }
    delete text;
    return nums;
}

std::vector<i32> TextToIntArray(const char* text)
{
    std::vector<int> nums;
    //std::string workingText = text;
    std::string_view test = text;
    i32 index = 0;

    for (i32 i = 0; i == 0 || text[i - 1] != 0; i++)
    {
        if (text[i] >= '0' && text[i] <= '9')
            index++;
        else if (index)
        {
            //nums.push_back(atoi(workingText.substr(i - index, index).c_str()));
            nums.push_back(StringToInt(test.substr(i - index, index).data()));
            index = 0;
        }
    }
    return nums;
}

void TextRemoval(std::string& string, const std::string& removalRef)
{
    std::string_view sv = string;
    auto begin = string.begin();
    auto end = string.begin();
    i32 i = 0;
    while (end != string.end())
    {
        if (sv.substr(i, removalRef.size()) == removalRef)
        {
            begin = end;
            for (size_t j = 0; j < removalRef.size(); j++)
                end++;
            string.erase(begin, end);
            end = string.begin();
            i = 0;
            //return;

        }
        else
        {
            end++;
            i++;
        }
    }
}

void TextRemoveAfter(std::string& string, const std::string& removalRef)
{
    std::string_view sv = string;
    auto begin = string.begin();
    auto end = string.begin();
    i32 i = 0;
    while (end != string.end())
    {
        if (sv.substr(i, removalRef.size()) == removalRef)
        {
            begin = end;
            string.erase(begin, string.end());
            return;
        }
        else
        {
            end++;
            i++;
        }
    }
}

void TextAddition(std::string& string, const std::string& additionalText, const std::string& after)
{
    std::string_view sv = string;
    for (size_t i = 0; i < string.size() - after.size(); i++)
    {
        if (sv.substr(i, (after.size())) == after && !(sv.substr((size_t)i, (after.size() + additionalText.size())) == (after + additionalText)))
        {
            string.insert(i + after.size(), additionalText);
        }
    }
}

std::vector<std::string> TextToStringArray(const char* text)
{
    std::string_view sv = text;
    std::vector<std::string> result;

    i32 tokenLength = 0;
    for (i32 i = 0; text[i - 1] != 0; i++)
    {
        if (text[i] >= ' ' && text[i] <= '~')
        {
            tokenLength++;
        }
        else
        {
            if (tokenLength)
            {

                std::string token;
                token = sv.substr(i - tokenLength, tokenLength);
                result.push_back(token);
                tokenLength = 0;
            }
        }
    }
    ASSERT(tokenLength == 0);
    return result;
}

std::vector<std::string> TextToStringArray(const char* text, const char* lineEnd)
{
    ASSERT(lineEnd);
    ASSERT(text);

    std::string_view sv = text;
    std::vector<std::string> result;

    i32 tokenLength = 0;
    i32 i = 0;
    for (; text[i] != 0; i++)
    {
        bool isLineEnd = false;
        if (text[i] == lineEnd[0] || text[i + 1] == 0)
        {
            i32 incrimenter = 0;
            while (text[i + incrimenter] == lineEnd[incrimenter])
            {

                if (lineEnd[incrimenter + 1] == 0)
                {
                    isLineEnd = true;
                    break;
                }
                incrimenter++;
            }
            bool next_is_end = text[i + 1] == 0;
            if (tokenLength && (isLineEnd || next_is_end))
            {

                std::string token;
                token = sv.substr(i - tokenLength, tokenLength + (i32)next_is_end);
                result.push_back(token);
                tokenLength = 0;
                i += incrimenter;
                isLineEnd = true;
            }
        }
        if (!isLineEnd && *text != *lineEnd)
            tokenLength++;

    }
    if (tokenLength)
    {
        std::string token(sv.substr(sv.size() - tokenLength, tokenLength));
        result.push_back(token);
    }
    return result;
}

std::vector<std::string> TextCsvToStringArray(const char* text)
{
    VALIDATE_V(text, {});

    std::string_view sv = text;
    std::vector<std::string> result;

    i32 prev = 0;
    bool in_quote = false;
    for (i32 i = 0; text[i] != 0; i++)
    {
        if (text[i] == '\"')
        {
            if (in_quote)
            {
                if (text[i + 1] == ',' ||
                    text[i + 1] == '\r' ||
                    text[i + 1] == '\n')
                {
                    result.push_back(std::string(sv.substr(prev, i - prev)));
                    prev = i;
                    in_quote = false;
                    continue;
                }
            }
            else
            {
                prev = i + 1;
                in_quote = true;
            }
        }
    }
    return result;
}

std::vector<std::string> FileToStringArray(const char* fileName)
{
    const char* str = ReadEntireFileAsString(fileName);
    if (str == nullptr)
        return {};
    else
        return TextToStringArray(str);
}

std::vector<std::string> FileToStringArray(const char* fileName, const char* lineEnd)
{
    const char* str = ReadEntireFileAsString(fileName);
    if (str == nullptr)
        return {};
    else
        return TextToStringArray(str, lineEnd);
}

std::vector<i32> FileToIntArray(const char* fileName, const char lineEnd)
{
    const char* str = ReadEntireFileAsString(fileName);
    if (str == nullptr)
        return {};
    else
        return TextToIntArray(str, lineEnd);
}

std::vector<i32> FileToIntArray(const char* fileName)
{
    const char* str = ReadEntireFileAsString(fileName);
    if (str == nullptr)
        return {};
    else
        return TextToIntArray(str);
}

// Next line from *pos (without the line ending); advances *pos. Returns false at the end.
const char* StringGetNextLine(const char* text, u64* out_line_length)
{
    if (!text)
    {
        if (out_line_length)
            *out_line_length = 0;
        return nullptr;
    }

    const char* eol = StringFindFirst(text, '\n');

    if (out_line_length)
    {
        u64 len = eol ? (u64)(eol - text) : strlen(text);
        if (len && text[len - 1] == '\r')
            len--;
        *out_line_length = len;
    }

    if (!eol)
        return nullptr;

    return eol + 1;
}

i32 NumberLengthInString(const char* string)
{

    i32 j = 0;
    while (string[j] >= '0' && string[j] <= '9')
        j++;
    return j;
}

std::string ToString(const char* fmt, ...)
{
    va_list args;
    va_start(args, fmt);
    char buffer[4096];
    const i32 char_written = SprintfArgs(buffer, arrsize(buffer), fmt, args);
    ASSERT(char_written < sizeof(buffer));
    va_end(args);
    return buffer;
}

std::wstring ToString(const wchar_t* fmt, ...)
{
    va_list args;
    va_start(args, fmt);
    wchar_t buffer[4096];
    const i32 char_written = vswprintf(buffer, arrsize(buffer), fmt, args);
    ASSERT(char_written < sizeof(buffer));
    va_end(args);
    return buffer;
}
std::string ToString(const Path& path)
{
    std::string r;
    SysConvertWideCharToMultiByte(r, path.wstring());
    return r;
}

void ToLower(std::wstring& s)
{
    std::transform(s.begin(), s.end(), s.begin(),
        [](std::wint_t c) { return std::towlower(c); }
    );
    FAIL; //untested
}

void ToLower(std::string& s)
{
#if 0
    for (char& c : s)
        c = (char)tolower((unsigned char)c);
#else
    std::transform(s.begin(), s.end(), s.begin(),
        [](unsigned char c) { return std::tolower(c); }
    );
#endif
}
std::string GetLower(const std::string& s)
{
    std::string r = s;
    ToLower(r);
    return r;
}
std::wstring GetLower(const std::wstring& s)
{
    std::wstring r = s;
    ToLower(r);
    return r;
}



i32 StringToInt(const char* string, i32 length)
{
    i32 r = 0;
    const auto [ptr, ec] = std::from_chars(string, string + length, r);
    FAIL; //untested
    return (ec == std::errc()) ? r : 0;
}

i32 StringToInt(const char* string)
{
    return atoi(string);
}

static void FormatReadableByteSize(char* buffer, i32 count, const u64 v)
{
    if (v > Terabytes(1LLU))
        Sprintf(buffer, count, "%.1fTB", ToTerabytesFloat(v));
    else if (v > Gigabytes(1))
        Sprintf(buffer, count, "%.1fGB", ToGigabytesFloat(v));
    else if (v > Megabytes(1))
        Sprintf(buffer, count, "%.1fMB", ToMegabytesFloat(v));
    else if (v > Kilobytes(1))
        Sprintf(buffer, count, "%.1fKB", ToKilobytesFloat(v));
    else
        Sprintf(buffer, count, "%lluB", v);
}

void StringGetReadableByteSize(std::string& out, const u64 v)
{
    char buffer[64];
    FormatReadableByteSize(buffer, arrsize(buffer), v);
    out = buffer;
}

const char* StringGetReadableByteSize(Arena* arena, const u64 v)
{
    char buffer[64];
    FormatReadableByteSize(buffer, arrsize(buffer), v);
    return ArenaPushString(arena, buffer, strlen(buffer));
}


bool StringRemoveLeading(std::string& s, const char r)
{
    i32 i = 0;
    for (; i < s.size() - 1; ++i)
    {
        if (s[i] != r)
            break;
    }
    if (i != 0)
    {
        s = s.substr(i, s.size() - 1);
        return true;
    }
    return false;
}

bool StringRemoveTrailing(std::string& s, const char r)
{
    i32 i = (i32)(s.size() - 1);
    for (; i >= 0; --i)
    {
        if (s[i] != r)
            break;
    }
    i++;
    if (i != s.size())
    {
        s = s.substr(0, i);
        return true;
    }
    return false;
}

const char* StringRemoveLeading(Arena* arena, const char* s, const char r)
{
    size_t i = 0;
    const size_t len = strlen(s);
    for (; i < len - 1; ++i)
    {
        if (s[i] != r)
            break;
    }
    FAIL; //untested
    if (i != 0)
    {
        return (const char*)ArenaPush(arena, s + i);
    }
    return (const char*)ArenaPush(arena, s);
}

const char* StringRemoveTrailing(Arena* arena, const char* s, const char r)
{
    const size_t len = strlen(s);
    size_t i = len - 1;
    for (; i >= 0; --i)
    {
        if (s[i] != r)
            break;
    }
    i++;
    FAIL; //untested
    if (i != len)
    {
        return (const char*)ArenaPush(arena, i);
    }
    return (const char*)ArenaPush(arena, s);
}

std::string StringGetTrimmedSubstring(const std::string& s, const char* bounds)
{
    const u64 b = s.find_first_not_of(bounds);
    if (b == std::string::npos)
        return std::string();
    const u64 e = s.find_last_not_of(bounds);
    return s.substr(b, e - b + 1);
}

const char* StringEatWhitespace(const char* input)
{
    while (*input && StringIsWhitespace(*input))
        input++;
    return input;
}
const char* StringEatWord(const char* word)
{
    while (*word && !StringIsWhitespace(*word))
        word++;
    return word;
}
const char* StringEatWordAndWhitespace(const char* input)
{
    const char* word_end = StringEatWord(input);
    const char* whitespace_end = StringEatWhitespace(word_end);
    return whitespace_end;
}

bool StringGetToken(char* buf, size_t size, const char** input)
{
    if (size == 0)
        return 0;
    else if (!input)
    {
        buf[0] = 0;
        return 0;
    }

    *input = StringEatWhitespace(*input);
    const char* word_end = StringEatWord(*input);
    size_t len = size_t(word_end - *input);
    len = Min(size - 1, len);
    memmove(buf, *input, len);
    buf[len] = 0;
    *input = word_end;
    return int(len) > 0;
}

#if defined(_WIN32) || defined(_MSC_VER)
    #define SYS_STRICMP _stricmp
    #define SYS_STRNICMP _strnicmp
#else
    #include <strings.h>
    #define SYS_STRICMP strcasecmp
    #define SYS_STRNICMP strncasecmp
#endif

bool StringCompare(StringCase case_sensitivity, const std::string& a, const std::string& b, const i32 num_chars)
{
    if (a.empty() || a.empty())
        return false;
    return StringCompare(case_sensitivity, a.c_str(), b.c_str(), num_chars);
}
bool StringCompare(StringCase case_sensitivity, const char* a, const char* b, const i32 num_chars)
{
    switch (case_sensitivity)
    {
    case StringCase_Sensitive:      return strncmp      (a, b, num_chars) == 0;
    case StringCase_Insensitive:    return SYS_STRNICMP (a, b, num_chars) == 0;
    case StringCase_Count: [[fallthrough]];
    default: FAIL; break;
    }
    return false;
}

bool StringCompare(StringCase case_sensitivity, const std::string& a, const std::string& b)
{
    if (a.size() != b.size())
        return false;
    return StringCompare(case_sensitivity, a.c_str(), b.c_str());
}
bool StringCompare(StringCase case_sensitivity, const char* a, const char* b)
{
    switch (case_sensitivity)
    {
    case StringCase_Sensitive:      return strcmp       (a, b) == 0;
    case StringCase_Insensitive:    return SYS_STRICMP  (a, b) == 0;
    case StringCase_Count: [[fallthrough]];
    default: FAIL; break;
    }
    return false;
}

[[nodiscard]] i32 StringNaturalCompare(const char* a, const char* b)
{
    const char* a_start = a;
    const char* b_start = b;

    while (*a && *b)
    {
        if (isdigit((u8)*a) && isdigit((u8)*b))
        {
            // Skip leading zeros, then compare the numeric runs
            const char* a_num = a;
            const char* b_num = b;
            while (*a_num == '0') a_num++;
            while (*b_num == '0') b_num++;

            const char* a_end = a_num;
            const char* b_end = b_num;
            while (isdigit((u8)*a_end)) a_end++;
            while (isdigit((u8)*b_end)) b_end++;

            // More digits means a bigger number (no overflow, any length works)
            const i64 a_len = a_end - a_num;
            const i64 b_len = b_end - b_num;
            if (a_len != b_len)
                return a_len < b_len ? -1 : 1;

            const i32 c = strncmp(a_num, b_num, (size_t)a_len);
            if (c != 0)
                return c < 0 ? -1 : 1;

            a = a_end;
            b = b_end;
            continue;
        }

        // Case-insensitive compare for everything else
        const i32 ca = tolower((u8)*a);
        const i32 cb = tolower((u8)*b);
        if (ca != cb)
            return ca < cb ? -1 : 1;

        a++;
        b++;
    }

    if (*a) return  1;   // b is a prefix of a
    if (*b) return -1;   // a is a prefix of b

    // Equal under natural/case-insensitive rules ("a01" vs "a1", "Tag" vs "tag").
    // Fall back to strcmp so the ordering is deterministic.
    return strcmp(a_start, b_start);
}


bool StringFindFirst(const std::string& source, const std::string& find, StringCase case_insensitive)
{
    std::string s = source;
    std::string f = find;
    if (case_insensitive == StringCase_Insensitive)
    {
        ToLower(s);
        ToLower(f);
    }
    if (s.find(f.c_str()))
        return true;
    return false;
}

bool StringFindFirst(const std::wstring& source, const std::wstring& find, StringCase case_insensitive)
{
    std::string s;
    SysConvertWideCharToMultiByte(s, source);
    std::string f;
    SysConvertWideCharToMultiByte(f, find);
    return StringFindFirst(s, f, case_insensitive);
}

const char* StringFindFirst(const char* source, const char find)
{
    return strchr(source, find);
}
const char* StringFindFirst(const char* source, const char* find)
{
    return strstr(source, find);
}
char* StringFindFirst(char* source, const char find)
{
    return strchr(source, find);
}
char* StringFindFirst(char* source, const char* find)
{
    return strstr(source, find);
}

const char* StringFindLast(const char* source, const char find)
{
    return strrchr(source, find);
}
const char* StringFindLast(const char* source, const char* find)
{
    if (!source || !find)
        return nullptr;
    const size_t slen = strlen(source);
    const size_t flen = strlen(find);
    if (flen == 0 || slen == 0)
        return nullptr;
    if (flen > slen)
        return nullptr;

    for (const char* p = source + (slen - flen); ; --p)
    {
        if (memcmp(p, find, flen) == 0)
            return p;
        if (p == source)
            break;
    }
    return nullptr;
}

char* StringFindLast(char* source, const char find)
{
    return strrchr(source, find);
}
char* StringFindLast(char* source, const char* find)
{
    if (!source || !find)
        return nullptr;
    const size_t slen = strlen(source);
    const size_t flen = strlen(find);
    if (flen == 0 || slen == 0)
        return nullptr;
    if (flen > slen)
        return nullptr;

    for (char* p = source + (slen - flen); ; --p)
    {
        if (memcmp(p, find, flen) == 0)
            return p;
        if (p == source)
            break;
    }
    return nullptr;
}

bool CopyFile(const Path& source, const Path& dest)
{
    if (source.empty() || dest.empty())
    {
        DebugPrint("Failed to copy file EMPTY: src: \"%s\" dest: \"%s\"", ToString(source).c_str(), ToString(dest).c_str());
        FAIL;
        return false;
    }
    std::error_code ec;
    fs::create_directories(dest.parent_path(), ec);
    if (ec)
    {
        DebugPrint("Failed to create directories for dest: \"%s\"", ToString(dest).c_str());
        DebugPrint("create_directories Failure: \"%d\", \"%s\"", ec.value(), ec.message().c_str());
        FAIL;
        return false;
    }

    bool result = std::filesystem::copy_file(source, dest, std::filesystem::copy_options::overwrite_existing, ec);
    if (ec)
    {
        DebugPrint("Failed to copy file src: \"%s\" dest: \"%s\"", ToString(source).c_str(), ToString(dest).c_str());
        DebugPrint("copy_file Failure: \"%d\", \"%s\"", ec.value(), ec.message().c_str());
        FAIL;
        return false;
    }
    return result;
}

bool CopyFileRelative(const Path& source, const Path& dest, const Path& relative)
{
    if (source.empty() || dest.empty() || relative.empty())
    {
        DebugPrint("Failed to copy file EMPTY: src: \"%s\" dest: \"%s\" relative: \"%s\"", ToString(source).c_str(), ToString(dest).c_str(), ToString(relative).c_str());
        FAIL;
        return false;
    }
    Path full_source = source / relative;
    Path full_dest = dest / relative;

    std::error_code ec;
    fs::create_directories(full_dest.parent_path(), ec);
    if (ec)
    {
        DebugPrint("Failed to create directories for dest: \"%s\"", ToString(full_dest).c_str());
        DebugPrint("create_directories Failure: \"%d\", \"%s\"", ec.value(), ec.message().c_str());
        FAIL;
        return false;
    }

    bool result = fs::copy_file(full_source, full_dest, fs::copy_options::overwrite_existing, ec);
    if (ec)
    {
        DebugPrint("Failed to copy file src: \"%s\" dest: \"%s\"", ToString(full_source).c_str(), ToString(full_dest).c_str());
        DebugPrint("copy_file Failure: \"%d\", \"%s\"", ec.value(), ec.message().c_str());
        FAIL;
        return false;
    }
    return result;
}

bool CopyFolderRelative(const Path& source, const Path& dest, const Path& relative)
{
    if (source.empty() || dest.empty() || relative.empty())
    {
        DebugPrint("Failed to copy folder EMPTY: src: \"%s\" dest: \"%s\" relative: \"%s\"", ToString(source).c_str(), ToString(dest).c_str(), ToString(relative).c_str());
        FAIL;
        return false;
    }
    Path full_source = source / relative;
    Path full_dest = dest / relative;

    std::error_code ec;
    fs::create_directories(full_dest.parent_path(), ec);
    if (ec)
    {
        DebugPrint("Failed to create directories for dest: \"%s\"", ToString(full_dest.parent_path()).c_str());
        DebugPrint("create_directories Failure: \"%d\", \"%s\"", ec.value(), ec.message().c_str());
        FAIL;
        return false;
    }

    fs::copy(full_source, full_dest, fs::copy_options::recursive | fs::copy_options::overwrite_existing, ec);
    if (ec)
    {
        DebugPrint("Failed to copy folder src: \"%s\" dest: \"%s\" ", ToString(full_source).c_str(), ToString(full_dest).c_str());
        DebugPrint("copy_file Failure: \"%d\", \"%s\"", ec.value(), ec.message().c_str());
        FAIL;
        return false;
    }
    return true;
}

u64 StringCopy(char* dest, const char* source, const u64 buffer_length)
{
#if 0
    VALIDATE_V(dest && source && buffer_length, 0);
#else
    ASSERT(dest && buffer_length);
    if (!source || !source[0])
    {
        dest[0] = 0;
        return 0;
    }
#endif
    const size_t d_len = SYS_STRNLEN(dest,   buffer_length);
    const size_t s_len = SYS_STRNLEN(source, buffer_length);
    const size_t min_len = Min(s_len, d_len);
    size_t len = min_len;
    if (min_len >= buffer_length)
    {
        len = buffer_length - 1;  //NOTE(CSH): This is to preserve null termination
    }
    memmove(dest, source, len);
    dest[len] = 0;
    return len;
}

std::string PathRemoveExtension(const std::string& path)
{
    size_t end = path.find_last_of(".");
    if (end == std::string::npos)
    {
        LOG(LogLevel_Warning, "GetFilename() failed to find \".\" for %s", path.c_str());
        return path;
    }

    std::string r = path;
    r.erase(end, path.size() - end);
    return r;
}

std::string PathGetFilename(const std::string& path)
{
    size_t start = path.find_last_of("\\");
    if (start == std::string::npos)
        start = path.find_last_of("/");
    if (start == std::string::npos)
    {
        DebugPrint("GetFilename() failed to find \"/\" or \"\\\" for %s", path.c_str());
        return path;
    }

    size_t end = path.find_last_of(".");
    if (end == std::string::npos)
    {
        DebugPrint("GetFilename() failed to find \".\" for %s", path.c_str());
        return "";
    }

    if (start++ >= path.size() || start >= end)
    {
        DebugPrint("GetFilename() failed to get valid range for start(%i) and end(%i) for %s", start, end, path.c_str());
        return "";
    }

    std::string_view view = path;
    std::string result;
    result = view.substr(start, end - start);
    return result;
}

std::string PathGetFilenameWithExtension(const std::string& path)
{
    std::string result = "";
    size_t start = path.find_last_of("\\");
    if (start == std::string::npos)
        start = path.find_last_of("/");
    if (start == std::string::npos)
    {
        DebugPrint("Failed to GetFilename() for %s", path.c_str());
        return result;
    }

    if (start++ >= path.size())
    {
        DebugPrint("Failed to GetFilename() for %s", path.c_str());
        return result;
    }

    std::string_view view = path;
    result = view.substr(start);
    return result;
}

std::string PathGetExtension(const std::string& path)
{
    std::string result = "";
    const size_t start = path.find_last_of('.');
    if (start == std::string::npos)
    {
        DebugPrint("Failed to GetFilenameExtension() for %s", path.c_str());
        return result;
    }

    std::string_view view = path;
    result = view.substr(start);
    return result;
}

std::string PathCleanSlashs(const std::string& s)
{
    size_t pos = s.find('\\');
    std::string r = s;
    while (pos != std::string::npos)
    {
        r.replace(pos, 1, "/", 1);
        pos = s.find('\\');
    }
    return r;
}

std::string PathAddEndSlash(const std::string& s)
{
    if (s.back() != '/')
        return s + "/";
    return s;
}

std::string PathConcat(const std::string& a, const std::string& b)
{
    if (a.back() == '/' || a.back() == '\\')
    {
        return a + b;
    }
    return a + "/" + b;
}





//========================
//   Path Arena + char*
//========================

const char* PathGetFilename(Arena* arena, const char* s)
{
    const char* start = StringFindLast(s, '\\');
    if (!start)
        start = StringFindLast(s, '/');
    if (!start)
    {
        LOG(LogLevel_Info, "PathFilename() failed to find \"/\" or \"\\\" for %s", s);
        const char* end = StringFindLast(s, '.');
        if (end)
        {
            LOG(LogLevel_Warning, "PathFilename() failed to find \".\" for %s", s);
            const size_t len = end - s;
            char* r = (char*)ArenaPush(arena, len + 1);
            memmove(r, s, len);
            return r;
        }
        return ArenaPush(arena, s);
    }
    start++;

    const char* end = StringFindLast(s, '.');
    if (!end)
    {
        LOG(LogLevel_Warning, "PathFilename() failed to find \".\" for %s", s);
        return ArenaPush(arena, start);
    }

    const size_t len = end - start;
    if (start + 1 < s || start >= end)
    {
        LOG(LogLevel_Warning, "PathFilename() failed to get valid range for start(\"%s\") and end(\"%s\") for \"%s\"", start, end, s);
        return ArenaPush(arena, start);
    }

    char* r = (char*)ArenaPush(arena, len + 1);
    memmove(r, start, len);
    r[len] = '\0';
    return r;
}

const char* PathGetFilenameWithExtension(Arena* arena, const char* s)
{
    const char* start = StringFindLast(s, '\\');
    if (!start)
        start = StringFindLast(s, '/');
    if (!start)
    {
        LOG(LogLevel_Info, "PathFilename() failed to find \"/\" or \"\\\" for %s", s);
        return ArenaPush(arena, s);
    }
    start++;

    const char* r = (const char*)ArenaPush(arena, start);
    return r;
}

const char* PathGetExtension(Arena* arena, const char* s)
{
    const char* start = StringFindLast(s, '.');
    if (!start)
    {
        LOG(LogLevel_Warning, "PathFilename() failed to find \".\" for %s", s);
        return nullptr;
    }

    const char* r = (const char*)ArenaPush(arena, start);
    return r;
}

const char* PathCleanSlashes(Arena* arena, const char* s)
{
    char* r = (char*)ArenaPush(arena, s);
    while (char* c = StringFindFirst(r, '\\'))
    {
        *c = '/';
    }
    return r;
}

const char* PathRemoveExtension(Arena* arena, const char* s)
{
    const char* d = StringFindFirst(s, '.');
    if (!d)
        return (const char*)ArenaPush(arena, s);

    const size_t len = d - s;
    char* r = (char*)ArenaPush(arena, len + 1);
    memmove(r, s, len);
    r[len] = '\0';
    return r;
}

const char* PathAddEndSlash(Arena* arena, const char* s)
{
    size_t len = strlen(s);
    if (PathHasEndSlash(s))
        len++;

    char* r = (char*)ArenaPush(arena, len + 1);
    memmove(r, s, len);
    r[len - 1] = '/';
    r[len] = '\0';
    return r;
}

bool PathIsSlash(const char c)
{
    return (c == '\\' || c == '/');
}

bool PathHasEndSlash(const char* s)
{
    size_t len = strlen(s);
    const char c = s[len - 1];
    return PathIsSlash(c);
}

const char* PathConcat(Arena* arena, const char* a, const char* b)
{
    size_t alen = strlen(a);
    size_t blen = strlen(b);
    size_t bstart = 0;
    if (PathIsSlash(a[alen - 1]))
        alen--;
    if (PathIsSlash(b[0]))
        bstart++, blen--;
    const size_t len = alen + blen + 1;
    char* r = (char*)ArenaPush(arena, len + 1);
    //
    memmove(r, a, alen);
    r[alen] = '/';
    memmove(r + alen + 1, b + bstart, blen);
    r[len] = '\0';
    //
    return r;
}

void CreateParentDirectories(const Path& path)
{
    if (!path.empty() && path.has_parent_path())
    {
        std::error_code ec;
        fs::create_directories(path.parent_path(), ec);
        if (ec)
        {
            DebugPrint("Failed to create directories for \"%s\"", ToString(path).c_str());
            DebugPrint("create_directories Failure: \"%d\", \"%s\"", ec.value(), ec.message().c_str());
            FAIL;
        }
    }
}

void TuiProgressBar(u64 count, u64 max)
{
    const i32 bar_width = 50;

    float progress = (float)count / max;
    i32 bar_length = i32(progress * (float)bar_width);

    printf("\rProgress: [");
    for (i32 i = 0; i < bar_length; ++i)
    {
        printf("#");
    }
    for (i32 i = bar_length; i < bar_width; ++i)
    {
        printf(" ");
    }
    printf("] %.2f%%", progress * 100);

    fflush(stdout);
}

i32 Sprintf(char* buffer, i32 count, char const* fmt, ...)
{
    va_list args;
    va_start(args, fmt);
    i32 r = stbsp_vsnprintf(buffer, count, fmt, args);
    va_end(args);
    return r;
}
i32 Sprintf(ArrayView<char> buffer, char const* fmt, ...)
{
    va_list args;
    va_start(args, fmt);
    i32 r = stbsp_vsnprintf(buffer.data, (i32)buffer.count, fmt, args);
    va_end(args);
    return r;
}

i32 SprintfArgs(char* buffer, i32 count, char const* fmt, va_list args)
{
    return stbsp_vsnprintf(buffer, count, fmt, args);
}
i32 SprintfArgs(ArrayView<char> buffer, char const* fmt, va_list args)
{
    return stbsp_vsnprintf(buffer.data, (i32)buffer.count, fmt, args);
}





//========================
//         String
//========================

i32 CharGetHexValue(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

String CreateSubString(String s, u64 start, u64 len)
{
    start = Min(start, s.len);
    return CreateString(s.s + start, Min(len, s.len - start));
}

static bool CharsEqual(StringCase case_sensitivity, const char* a, const char* b, u64 len)
{
    if (case_sensitivity == StringCase_Sensitive)
        return len == 0 || memcmp(a, b, len) == 0;
    for (u64 i = 0; i < len; i++)
    {
        if (GetLower(a[i]) != GetLower(b[i]))
            return false;
    }
    return true;
}

bool StringCompare(StringCase case_sensitivity, String a, String b)
{
    return a.len == b.len && CharsEqual(case_sensitivity, a.s, b.s, a.len);
}

bool StringCompare(StringCase case_sensitivity, String a, const char* b)
{
    return StringCompare(case_sensitivity, a, CreateString(b));
}

bool StringCompareAny(StringCase case_sensitivity, String s, ArrayView<const char* const> options)
{
    for (const char* option : options)
    {
        if (StringCompare(case_sensitivity, s, option))
            return true;
    }
    return false;
}

bool StringStartsWith(StringCase case_sensitivity, String s, const char* prefix)
{
    const u64 len = strlen(prefix);
    return s.len >= len && CharsEqual(case_sensitivity, s.s, prefix, len);
}

bool StringEndsWith(StringCase case_sensitivity, String s, const char* suffix)
{
    const u64 len = strlen(suffix);
    return s.len >= len && CharsEqual(case_sensitivity, s.s + s.len - len, suffix, len);
}

bool StringContains(StringCase case_sensitivity, String s, String find)
{
    for (u64 i = 0; i + find.len <= s.len; i++)
    {
        if (CharsEqual(case_sensitivity, s.s + i, find.s, find.len))
            return true;
    }
    return false;
}

u32 StringHash(StringCase case_sensitivity, String s)
{
    u32 h = 2166136261u;
    for (u64 i = 0; i < s.len; i++)
    {
        h ^= (u8)(case_sensitivity == StringCase_Insensitive ? GetLower(s.s[i]) : s.s[i]);
        h *= 16777619u;
    }
    return h;
}

String StringTrim(String s)
{
    u64 b = 0;
    u64 e = s.len;
    while (b < e && CharIsSpace(s.s[b]))
        b++;
    while (e > b && CharIsSpace(s.s[e - 1]))
        e--;
    return CreateString(s.s + b, e - b);
}

String StringGetFirstLine(String s)
{
    u64 len = 0;
    while (len < s.len && s.s[len] != '\n' && s.s[len] != '\r')
        len++;
    return CreateString(s.s, len);
}

String PathGetFilenameWithExtension(String s)
{
    u64 start = s.len;
    while (start > 0 && !PathIsSlash(s.s[start - 1]))
        start--;
    return CreateSubString(s, start);
}

String StringCopy(Arena* arena, const char* s, u64 len)
{
    const char* r = (s && len) ? ArenaPushString(arena, s, len) : nullptr;
    return r ? CreateString(r, len) : CreateString("");
}

String StringCopy(Arena* arena, const char* s)
{
    return StringCopy(arena, CreateString(s));
}

String StringCopy(Arena* arena, String s)
{
    return StringCopy(arena, s.s, s.len);
}

String StringTrimCopy(Arena* arena, String s)
{
    return StringCopy(arena, StringTrim(s));
}

String StringFormat(Arena* arena, const char* fmt, ...)
{
    va_list args;
    va_start(args, fmt);
    const char* r = ArenaPushArgs(arena, fmt, args);
    va_end(args);
    return CreateString(r);
}

String StringFromUtf16(Arena* arena, const u8* utf16le, u64 max_bytes)
{
    StringBuilder b = StringBuilderCreate(arena);
    StringBuilderAddUtf16(&b, utf16le, max_bytes);
    return StringBuilderGet(&b);
}

String StringToSingleLine(Arena* arena, String s, u64 max_chars)
{
    if (!s.s || !s.len)
        return CreateString("");
    const u64 len = Min(s.len, max_chars);
    char* r = (char*)ArenaPush(arena, len + 4, 1);
    if (!r)
        return CreateString("");
    u64 o = 0;
    for (; o < len; o++)
        r[o] = (s.s[o] == '\n' || s.s[o] == '\r' || s.s[o] == '\t') ? ' ' : s.s[o];
    if (s.len > max_chars)
    {
        for (i32 i = 0; i < 3; i++)
            r[o++] = '.';
    }
    r[o] = 0;
    return CreateString(r, o);
}

void StringSplitLines(Arena* arena, ArenaList<String>* out, String text, u32 tab_size, bool trim_trailing)
{
    u64 start = 0;
    for (u64 i = 0; i <= text.len; i++)
    {
        if (i != text.len && text.s[i] != '\n')
            continue;
        u64 end = i;
        if (end > start && text.s[end - 1] == '\r')
            end--;
        u64 tabs = 0;
        for (u64 k = start; k < end; k++)
            tabs += text.s[k] == '\t';

        String line = CreateString("");
        if (!tabs)
        {
            line = StringCopy(arena, text.s + start, end - start);
        }
        else if (char* r = (char*)ArenaPush(arena, (end - start - tabs) + tabs * tab_size + 1, 1))
        {
            u64 o = 0;
            for (u64 k = start; k < end; k++)
            {
                if (text.s[k] == '\t')
                {
                    for (u32 t = 0; t < tab_size; t++)
                        r[o++] = ' ';
                }
                else
                {
                    r[o++] = text.s[k];
                }
            }
            r[o] = 0;
            line = CreateString(r, o);
        }
        ArenaListAdd(arena, out, line);
        start = i + 1;
    }
    while (trim_trailing && out->count > 0 && StringTrim((*out)[out->count - 1]).len == 0)
        out->count--;
}

void StringWrapLine(Arena* arena, ArenaList<String>* out, String line, u64 max_chars)
{
    max_chars = Max<u64>(max_chars, 1);
    for (;;)
    {
        u64 end = Utf8GetOffset(line, max_chars);
        if (end >= line.len)
        {
            ArenaListAdd(arena, out, line);
            return;
        }
        //the character after the end may be a space: the word fits exactly
        u64 space = end;
        while (space > 0 && line.s[space] != ' ')
            space--;
        //indentation is not a place to break
        if (StringTrim(CreateString(line.s, space)).len)
            end = space + 1;
        ArenaListAdd(arena, out, CreateString(line.s, end));
        line = CreateSubString(line, end);
        if (!line.len)
            return;
    }
}

u64 NumberLengthInString(String s)
{
    u64 len = 0;
    while (len < s.len && CharIsDigit(s.s[len]))
        len++;
    return len;
}

i32 StringGetLeadingNumber(String s, u64 max_digits)
{
    const u64 len = Min(NumberLengthInString(s), max_digits);
    i32 v = 0;
    for (u64 i = 0; i < len; i++)
        v = v * 10 + (s.s[i] - '0');
    return len ? v : -1;
}

i32 StringGetTrailingNumber(String s)
{
    u64 start = s.len;
    while (start > 0 && CharIsDigit(s.s[start - 1]))
        start--;
    return StringGetLeadingNumber(CreateSubString(s, start));
}

i32 StringGetNumbers(String s, ArrayView<i32> out)
{
    u64 n = 0;
    for (u64 i = 0; i < s.len && n < out.count;)
    {
        const u64 len = NumberLengthInString(CreateSubString(s, i));
        if (len)
            out[n++] = StringGetLeadingNumber(CreateSubString(s, i, len));
        i += Max<u64>(len, 1);
    }
    return (i32)n;
}

bool StringGetHexU32(String s, u32* out)
{
    if (s.len < 8)
        return false;
    u32 v = 0;
    for (u64 i = 0; i < 8; i++)
    {
        const i32 d = CharGetHexValue(s.s[i]);
        if (d < 0)
            return false;
        v = (v << 4) | (u32)d;
    }
    *out = v;
    return true;
}

bool StringLooksLikeIP4(const char* s)
{
    i32 dots = 0;
    i32 digits = 0;
    for (; *s; s++)
    {
        if (*s == '.')
        {
            if (!digits)
                return false;
            dots++;
            digits = 0;
        }
        else if (!CharIsDigit(*s) || ++digits > 3)
        {
            return false;
        }
    }
    return dots == 3 && digits > 0;
}

StringBuilder StringBuilderCreate(Arena* arena)
{
    StringBuilder b = {};
    b.arena = arena;
    b.cap = 256;
    b.data = (char*)ArenaPush(arena, b.cap, 1);
    return b;
}

void StringBuilderAdd(StringBuilder* b, String s)
{
    if (!b->data || !s.len)
        return;
    if (b->len + s.len + 1 > b->cap)
    {
        u64 cap = b->cap;
        while (b->len + s.len + 1 > cap)
            cap *= 2;
        char* data = (char*)ArenaPush(b->arena, cap, 1);
        if (!data)
            return;
        memcpy(data, b->data, b->len);
        b->data = data;
        b->cap = cap;
    }
    memcpy(b->data + b->len, s.s, s.len);
    b->len += s.len;
    b->data[b->len] = 0;
}

void StringBuilderAddChar(StringBuilder* b, char c)
{
    StringBuilderAdd(b, CreateString(&c, 1));
}

void StringBuilderAddCodepoint(StringBuilder* b, u32 codepoint)
{
    char utf8[4];
    const i32 len = Utf8Encode(utf8, codepoint);
    StringBuilderAdd(b, CreateString(utf8, (u64)len));
}

void StringBuilderAddUtf16(StringBuilder* b, const u8* utf16le, u64 max_bytes)
{
    for (u64 i = 0; i + 1 < max_bytes; i += 2)
    {
        u32 c = ReadU16LE(utf16le + i);
        if (!c)
            break;
        //Surrogate pair
        if (c >= 0xD800 && c < 0xDC00 && i + 3 < max_bytes)
        {
            const u32 low = ReadU16LE(utf16le + i + 2);
            if (low >= 0xDC00 && low < 0xE000)
            {
                c = 0x10000 + ((c - 0xD800) << 10) + (low - 0xDC00);
                i += 2;
            }
        }
        StringBuilderAddCodepoint(b, c);
    }
}

String StringBuilderGet(const StringBuilder* b)
{
    return b->data ? CreateString(b->data, b->len) : CreateString("");
}





//========================
//          UTF-8
//========================

u64 Utf8GetCharStart(const char* s, u64 index)
{
    while (index > 0 && Utf8IsContinuation(s[index]))
        index--;
    return index;
}

u64 Utf8GetLength(String s)
{
    u64 count = 0;
    for (u64 i = 0; i < s.len; i++)
        count += !Utf8IsContinuation(s.s[i]);
    return count;
}

u64 Utf8GetOffset(String s, u64 char_index)
{
    u64 i = 0;
    for (; i < s.len; i++)
    {
        if (Utf8IsContinuation(s.s[i]))
            continue;
        if (!char_index)
            break;
        char_index--;
    }
    return i;
}

bool Utf8IsValid(String s)
{
    for (u64 i = 0; i < s.len;)
    {
        const u8 c = (u8)s.s[i];
        const u64 count = c < 0x80 ? 1 : c >= 0xC2 && c < 0xE0 ? 2 : c >= 0xE0 && c < 0xF0 ? 3 : c >= 0xF0 && c < 0xF5 ? 4 : 0;
        if (!count || count > s.len - i)
            return false;
        for (u64 k = 1; k < count; k++)
        {
            if (!Utf8IsContinuation(s.s[i + k]))
                return false;
        }
        i += count;
    }
    return true;
}

i32 Utf8Encode(char(&out)[4], u32 c)
{
    if (c < 0x80)
    {
        out[0] = (char)c;
        return 1;
    }
    if (c < 0x800)
    {
        out[0] = (char)(0xC0 | (c >> 6));
        out[1] = (char)(0x80 | (c & 0x3F));
        return 2;
    }
    if (c < 0x10000)
    {
        out[0] = (char)(0xE0 | (c >> 12));
        out[1] = (char)(0x80 | ((c >> 6) & 0x3F));
        out[2] = (char)(0x80 | (c & 0x3F));
        return 3;
    }
    out[0] = (char)(0xF0 | (c >> 18));
    out[1] = (char)(0x80 | ((c >> 12) & 0x3F));
    out[2] = (char)(0x80 | ((c >> 6) & 0x3F));
    out[3] = (char)(0x80 | (c & 0x3F));
    return 4;
}

u64 Utf8GetBomLength(const u8* data, u64 size)
{
    return (size >= 3 && data[0] == 0xEF && data[1] == 0xBB && data[2] == 0xBF) ? 3 : 0;
}
