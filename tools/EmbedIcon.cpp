//Makes the icon of an application out of one image (svg, png, jpg, bmp, ...):
//  <name>.ico  for the resources of the exe: desktop, Explorer, taskbar and title bar
//  <name>.h    the same icon as PNG files in arrays, to use it in the code (CashInit(), textures, ...)
//
//  EmbedIcon <image> <output folder> <name>
//
//It is a build step, see premake5.lua. It is only for Windows because it uses the image and SVG support
//of Windows (10 or newer). Commit the files it makes, then the other systems do not need it.
//It has its own main() and does not use the rest of CashUtil, so that it builds in a second and before everything else.

#define NOMINMAX
#include <windows.h>
#include <d2d1_3.h>
#include <d2d1svg.h>
#include <shlwapi.h>
#include <wincodec.h>
#include <wrl/client.h>

#include <locale.h>
#include <math.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <string>
#include <vector>

using Microsoft::WRL::ComPtr;
typedef std::vector<uint8_t> Bytes;

//Increase it when the files have to be made again although the image is the same
static const uint32_t s_version = 1;

struct IconSize {
    uint32_t pixels;
    bool ico;       //what Windows asks for at 100% to 400% scaling. It does not support more than 256.
    bool header;
};
static const IconSize s_sizes[] = {
    {  16, true,  true  },
    {  20, true,  false },
    {  24, true,  false },
    {  32, true,  true  },
    {  40, true,  false },
    {  48, true,  false },
    {  64, true,  true  },
    {  96, true,  false },
    { 128, true,  true  },
    { 256, true,  true  },
    { 512, false, true  },
};
static const uint32_t s_largest = 512;
//An SVG is drawn once in this size, then it is scaled down like any other image
static const uint32_t s_svg_pixels = s_largest * 4;

//The format makes Visual Studio show it in the error list
static bool Error(const char* format, ...)
{
    va_list args;
    va_start(args, format);
    printf("EmbedIcon : error EI0001: ");
    vprintf(format, args);
    printf("\n");
    va_end(args);
    return false;
}

static void Warning(const char* format, ...)
{
    va_list args;
    va_start(args, format);
    printf("EmbedIcon : warning EI0002: ");
    vprintf(format, args);
    printf("\n");
    va_end(args);
}

//======================
//        Files
//======================
static bool ReadWholeFile(const std::wstring& path, Bytes* out)
{
    FILE* file = _wfopen(path.c_str(), L"rb");
    if (!file)
        return false;
    out->clear();
    uint8_t buffer[16 * 1024];
    size_t read;
    while ((read = fread(buffer, 1, sizeof(buffer), file)) > 0)
        out->insert(out->end(), buffer, buffer + read);
    const bool ok = !ferror(file);
    fclose(file);
    return ok;
}

//The file is replaced in one go: a build that is stopped does not leave half a file
static bool WriteWholeFile(const std::wstring& path, const void* data, size_t size)
{
    const std::wstring temp = path + L"." + std::to_wstring(GetCurrentProcessId()) + L".tmp";
    FILE* file = _wfopen(temp.c_str(), L"wb");
    if (!file)
        return Error("Could not write %ls", temp.c_str());
    bool ok = fwrite(data, 1, size, file) == size;
    ok = fclose(file) == 0 && ok;
    //something else may be reading the old file (compiler, virus scanner)
    for (int i = 0; ok && !MoveFileExW(temp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING); i++)
    {
        ok = i < 40;
        Sleep(50);
    }
    if (ok)
        return true;
    DeleteFileW(temp.c_str());
    return Error("Could not write %ls", path.c_str());
}

//The build compares the times of the files to find out if it has to run this again
static bool SetTimeToNow(const std::wstring& path)
{
    HANDLE file = CreateFileW(path.c_str(), FILE_WRITE_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0, nullptr);
    if (file == INVALID_HANDLE_VALUE)
        return false;
    FILETIME now;
    GetSystemTimeAsFileTime(&now);
    const bool ok = SetFileTime(file, nullptr, nullptr, &now);
    CloseHandle(file);
    return ok;
}

static uint64_t HashByte(uint64_t hash, uint8_t byte)
{
    return (hash ^ byte) * 0x100000001B3ULL; //FNV-1a
}

//Changes when the image or the sizes change. Carriage returns do not count, git may add them to an SVG.
static uint64_t HashInput(const Bytes& image)
{
    uint64_t hash = 0xCBF29CE484222325ULL;
    hash = HashByte(hash, (uint8_t)s_version);
    for (const IconSize& s : s_sizes)
    {
        hash = HashByte(hash, (uint8_t)(s.pixels / 4));
        hash = HashByte(hash, (uint8_t)(s.ico * 2 + s.header));
    }
    for (uint8_t byte : image)
    {
        if (byte != '\r')
            hash = HashByte(hash, byte);
    }
    return hash;
}

//======================
//        Image
//======================
//Windows leaves these out without an error, then the icon would be wrong and nobody knows why
static void CheckSvg(const Bytes& file)
{
    const std::string text((const char*)file.data(), file.size());
    std::string found;
    for (const char* name : { "text", "style", "filter", "mask", "pattern", "marker", "symbol", "switch", "a", "foreignObject" })
    {
        const std::string tag = std::string("<") + name;
        for (size_t i = text.find(tag); i != std::string::npos; i = text.find(tag, i + 1))
        {
            const char next = i + tag.size() < text.size() ? text[i + tag.size()] : 0;
            if (next && strchr(" \t\r\n/>", next))
            {
                found += (found.empty() ? "" : ", ") + tag + ">";
                break;
            }
        }
    }
    if (!found.empty())
        Warning("Windows does not draw %s in an SVG. Check the icon. If it is wrong save the SVG with plain paths and colors, or use a PNG.", found.c_str());
}

static bool LoadSvg(IWICImagingFactory* wic, const Bytes& file, ComPtr<IWICBitmapSource>* out)
{
    ComPtr<IWICBitmap> bitmap;
    ComPtr<ID2D1Factory> factory;
    ComPtr<ID2D1RenderTarget> target;
    ComPtr<ID2D1DeviceContext5> context;
    const D2D1_RENDER_TARGET_PROPERTIES properties = D2D1::RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_SOFTWARE,
        D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED), 96.0f, 96.0f);
    if (FAILED(wic->CreateBitmap(s_svg_pixels, s_svg_pixels, GUID_WICPixelFormat32bppPBGRA, WICBitmapCacheOnLoad, &bitmap)) ||
        FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, IID_PPV_ARGS(&factory))) ||
        FAILED(factory->CreateWicBitmapRenderTarget(bitmap.Get(), properties, &target)) ||
        FAILED(target.As(&context)))
    {
        return Error("Drawing an SVG needs Windows 10 version 1703 or newer");
    }

    ComPtr<IStream> stream;
    stream.Attach(SHCreateMemStream(file.data(), (UINT)file.size()));
    ComPtr<ID2D1SvgDocument> document;
    const D2D1_SIZE_F viewport = { (float)s_svg_pixels, (float)s_svg_pixels };
    HRESULT hr = stream ? context->CreateSvgDocument(stream.Get(), viewport, &document) : E_OUTOFMEMORY;
    if (FAILED(hr))
        return Error("This is not a valid SVG (0x%08X)", (unsigned)hr);

    //The drawing has to fill the viewport: without a width and height it is scaled from the view box
    ComPtr<ID2D1SvgElement> root;
    document->GetRoot(&root);
    if (!root)
        return Error("The SVG is empty");
    if (!root->IsAttributeSpecified(L"viewBox"))
    {
        D2D1_SVG_LENGTH width = {}, height = {};
        if (FAILED(root->GetAttributeValue(L"width", &width)) || FAILED(root->GetAttributeValue(L"height", &height)) ||
            width.units != D2D1_SVG_LENGTH_UNITS_NUMBER || height.units != D2D1_SVG_LENGTH_UNITS_NUMBER || !(width.value > 0) || !(height.value > 0))
        {
            return Error("The SVG needs a viewBox, or a width and height");
        }
        const D2D1_SVG_VIEWBOX box = { 0, 0, width.value, height.value };
        if (FAILED(root->SetAttributeValue(L"viewBox", D2D1_SVG_ATTRIBUTE_POD_TYPE_VIEWBOX, &box, sizeof(box))))
            return Error("Could not set the view box of the SVG");
    }
    for (const wchar_t* name : { L"width", L"height" })
    {
        if (root->IsAttributeSpecified(name))
            root->RemoveAttribute(name);
    }

    context->BeginDraw();
    context->Clear(D2D1::ColorF(0, 0, 0, 0));
    context->DrawSvgDocument(document.Get());
    hr = context->EndDraw();
    if (FAILED(hr))
        return Error("Could not draw the SVG (0x%08X)", (unsigned)hr);
    CheckSvg(file);
    *out = bitmap;
    return true;
}

static bool LoadImageFile(IWICImagingFactory* wic, const Bytes& file, ComPtr<IWICBitmapSource>* out)
{
    ComPtr<IStream> stream;
    stream.Attach(SHCreateMemStream(file.data(), (UINT)file.size()));
    ComPtr<IWICBitmapDecoder> decoder;
    UINT frames = 0;
    if (!stream || FAILED(wic->CreateDecoderFromStream(stream.Get(), nullptr, WICDecodeMetadataCacheOnLoad, &decoder)) || FAILED(decoder->GetFrameCount(&frames)))
        return Error("Windows can't read this kind of image");
    //an .ico has several sizes
    ComPtr<IWICBitmapFrameDecode> best;
    UINT best_size = 0;
    for (UINT i = 0; i < frames; i++)
    {
        ComPtr<IWICBitmapFrameDecode> frame;
        UINT w = 0, h = 0;
        if (SUCCEEDED(decoder->GetFrame(i, &frame)) && SUCCEEDED(frame->GetSize(&w, &h)) && w && h && (w > h ? w : h) > best_size)
        {
            best = frame;
            best_size = w > h ? w : h;
        }
    }
    //scaling needs premultiplied alpha, else the color of transparent pixels shows at the edges
    ComPtr<IWICBitmapSource> converted;
    ComPtr<IWICBitmap> bitmap;
    if (!best || FAILED(WICConvertBitmapSource(GUID_WICPixelFormat32bppPBGRA, best.Get(), &converted)) ||
        FAILED(wic->CreateBitmapFromSource(converted.Get(), WICBitmapCacheOnLoad, &bitmap)))
    {
        return Error("The image is damaged");
    }
    if (best_size < s_largest)
        Warning("The image has only %u pixels, the icon will be blurry in larger sizes. Use an SVG or at least %u pixels.", best_size, s_largest);
    *out = bitmap;
    return true;
}

static bool IsEmpty(IWICBitmapSource* image)
{
    UINT w = 0, h = 0;
    image->GetSize(&w, &h);
    Bytes pixels((size_t)w * h * 4);
    if (FAILED(image->CopyPixels(nullptr, w * 4, (UINT)pixels.size(), pixels.data())))
        return true;
    for (size_t i = 3; i < pixels.size(); i += 4)
    {
        if (pixels[i])
            return false;
    }
    return true;
}

static bool EncodePng(IWICImagingFactory* wic, IWICBitmapSource* image, WICPngFilterOption filter, Bytes* out)
{
    ComPtr<IStream> stream;
    stream.Attach(SHCreateMemStream(nullptr, 0));
    ComPtr<IWICBitmapEncoder> encoder;
    ComPtr<IWICBitmapFrameEncode> frame;
    ComPtr<IPropertyBag2> options;
    if (!stream || FAILED(wic->CreateEncoder(GUID_ContainerFormatPng, nullptr, &encoder)) ||
        FAILED(encoder->Initialize(stream.Get(), WICBitmapEncoderNoCache)) || FAILED(encoder->CreateNewFrame(&frame, &options)))
    {
        return false;
    }
    wchar_t option_name[] = L"FilterOption";
    PROPBAG2 option = {};
    option.pstrName = option_name;
    VARIANT value = {};
    value.vt = VT_UI1;
    value.bVal = (BYTE)filter;
    WICPixelFormatGUID format = GUID_WICPixelFormat32bppBGRA;
    if (FAILED(options->Write(1, &option, &value)) || FAILED(frame->Initialize(options.Get())) ||
        FAILED(frame->SetPixelFormat(&format)) || format != GUID_WICPixelFormat32bppBGRA ||
        FAILED(frame->WriteSource(image, nullptr)) || FAILED(frame->Commit()) || FAILED(encoder->Commit()))
    {
        return false;
    }
    STATSTG stat = {};
    ULONG read = 0;
    if (FAILED(stream->Stat(&stat, STATFLAG_NONAME)) || FAILED(stream->Seek({}, STREAM_SEEK_SET, nullptr)))
        return false;
    out->resize((size_t)stat.cbSize.QuadPart);
    return SUCCEEDED(stream->Read(out->data(), (ULONG)out->size(), &read)) && read == out->size() && read;
}

//The image as a square PNG file, an image that is not square is centered
static bool MakePng(IWICImagingFactory* wic, IWICBitmapSource* image, uint32_t size, Bytes* out)
{
    UINT w = 0, h = 0;
    image->GetSize(&w, &h);
    const uint32_t largest = w > h ? w : h;
    uint32_t to_w = (uint32_t)lround((double)w * size / largest);
    uint32_t to_h = (uint32_t)lround((double)h * size / largest);
    to_w = to_w ? to_w : 1;
    to_h = to_h ? to_h : 1;

    //Fant is the average of all pixels, that is the sharpest without artifacts when it gets smaller
    ComPtr<IWICBitmapScaler> scaler;
    if (FAILED(wic->CreateBitmapScaler(&scaler)) ||
        FAILED(scaler->Initialize(image, to_w, to_h, size <= largest ? WICBitmapInterpolationModeFant : WICBitmapInterpolationModeLinear)))
    {
        return false;
    }
    const uint32_t stride = size * 4;
    Bytes pixels((size_t)stride * size);
    const size_t start = (size_t)((size - to_h) / 2) * stride + (size_t)((size - to_w) / 2) * 4;
    if (FAILED(scaler->CopyPixels(nullptr, stride, (UINT)(pixels.size() - start), pixels.data() + start)))
        return false;

    ComPtr<IWICBitmap> square;
    ComPtr<IWICBitmapSource> straight; //PNG does not have premultiplied alpha
    if (FAILED(wic->CreateBitmapFromMemory(size, size, GUID_WICPixelFormat32bppPBGRA, stride, (UINT)pixels.size(), pixels.data(), &square)) ||
        FAILED(WICConvertBitmapSource(GUID_WICPixelFormat32bppBGRA, square.Get(), &straight)))
    {
        return false;
    }
    //which filter gives the smallest file depends on the image
    out->clear();
    for (WICPngFilterOption filter : { WICPngFilterNone, WICPngFilterSub, WICPngFilterUp, WICPngFilterAverage, WICPngFilterPaeth, WICPngFilterAdaptive })
    {
        Bytes png;
        if (!EncodePng(wic, straight.Get(), filter, &png))
            return false;
        if (out->empty() || png.size() < out->size())
            out->swap(png);
    }
    return true;
}

//======================
//        Output
//======================
static void Add16(Bytes* out, uint32_t value)
{
    out->push_back((uint8_t)value);
    out->push_back((uint8_t)(value >> 8));
}

static void Add32(Bytes* out, uint32_t value)
{
    Add16(out, value & 0xFFFF);
    Add16(out, value >> 16);
}

static Bytes MakeIco(const std::vector<Bytes>& pngs)
{
    uint32_t count = 0;
    for (const IconSize& s : s_sizes)
        count += s.ico;
    Bytes ico;
    Add16(&ico, 0);
    Add16(&ico, 1); //icon
    Add16(&ico, count);
    uint32_t offset = 6 + count * 16;
    for (size_t i = 0; i < pngs.size(); i++)
    {
        if (!s_sizes[i].ico)
            continue;
        ico.push_back((uint8_t)s_sizes[i].pixels); //0 is 256
        ico.push_back((uint8_t)s_sizes[i].pixels);
        Add16(&ico, 0);
        Add16(&ico, 1);  //planes
        Add16(&ico, 32); //bits per pixel
        Add32(&ico, (uint32_t)pngs[i].size());
        Add32(&ico, offset);
        offset += (uint32_t)pngs[i].size();
    }
    for (size_t i = 0; i < pngs.size(); i++)
    {
        if (s_sizes[i].ico)
            ico.insert(ico.end(), pngs[i].begin(), pngs[i].end());
    }
    return ico;
}

static std::string SourceLine(uint64_t hash)
{
    char text[64];
    snprintf(text, sizeof(text), "//Source: %016llX", (unsigned long long)hash);
    return text;
}

static std::string MakeHeader(const std::vector<Bytes>& pngs, const std::string& name, uint64_t hash)
{
    std::string h = "//Made by EmbedIcon (CashUtil/tools), do not edit: it is made again when the image changes\r\n";
    h += SourceLine(hash) + "\r\n#pragma once\r\n#include \"CashUtil/CashUtil.h\"\r\n";
    std::string images;
    for (size_t i = 0; i < pngs.size(); i++)
    {
        if (!s_sizes[i].header)
            continue;
        const std::string array = name + "_" + std::to_string(s_sizes[i].pixels);
        h += "\r\ninline constexpr u8 " + array + "[" + std::to_string(pngs[i].size()) + "] = {";
        for (size_t k = 0; k < pngs[i].size(); k++)
        {
            if (k % 32 == 0)
                h += "\r\n    ";
            h += std::to_string(pngs[i][k]) + ",";
        }
        h += "\r\n};\r\n";
        images += "    { sizeof(" + array + "), " + array + " },\r\n";
    }
    h += "\r\n//All sizes, as PNG files\r\ninline constexpr ArrayView<const u8> " + name + "_Images[] = {\r\n" + images + "};\r\n";
    return h;
}

static bool Run(const std::wstring& image_path, const std::wstring& folder, const std::wstring& name)
{
    std::string name8;
    for (wchar_t c : name)
    {
        if (!(c == '_' || (c >= '0' && c <= '9' && !name8.empty()) || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z')))
            return Error("The name has to be a C++ name: %ls", name.c_str());
        name8 += (char)c;
    }
    Bytes file;
    if (!ReadWholeFile(image_path, &file) || file.empty())
        return Error("Could not read the image %ls", image_path.c_str());

    const std::wstring ico_path = folder + L"/" + name + L".ico";
    const std::wstring header_path = folder + L"/" + name + L".h";
    const uint64_t hash = HashInput(file);

    //After getting the project from git all files are new. Then they do not have to be made again, another
    //version of Windows could make slightly different ones.
    Bytes old_header, old_ico;
    if (ReadWholeFile(header_path, &old_header) && ReadWholeFile(ico_path, &old_ico) && !old_ico.empty())
    {
        const std::string text((const char*)old_header.data(), old_header.size());
        if (text.find(SourceLine(hash)) != std::string::npos && text.find(name8 + "_Images[]") != std::string::npos)
        {
            if (SetTimeToNow(ico_path) && SetTimeToNow(header_path))
            {
                printf("The icon is up to date\n");
                return true;
            }
        }
    }

    ComPtr<IWICImagingFactory> wic;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&wic))))
        return Error("Could not start the Windows Imaging Component");
    const wchar_t* extension = PathFindExtensionW(image_path.c_str());
    ComPtr<IWICBitmapSource> image;
    if (!(_wcsicmp(extension, L".svg") == 0 ? LoadSvg(wic.Get(), file, &image) : LoadImageFile(wic.Get(), file, &image)))
        return false;
    if (IsEmpty(image.Get()))
        return Error("There is nothing to see in the image, it is completely transparent");

    std::vector<Bytes> pngs(sizeof(s_sizes) / sizeof(s_sizes[0]));
    for (size_t i = 0; i < pngs.size(); i++)
    {
        if (!MakePng(wic.Get(), image.Get(), s_sizes[i].pixels, &pngs[i]))
            return Error("Could not make the icon with %u pixels", s_sizes[i].pixels);
    }
    CreateDirectoryW(folder.c_str(), nullptr);
    //the header is last: it says that everything is there
    const Bytes ico = MakeIco(pngs);
    const std::string header = MakeHeader(pngs, name8, hash);
    if (!WriteWholeFile(ico_path, ico.data(), ico.size()) || !WriteWholeFile(header_path, header.data(), header.size()))
        return false;
    printf("Made %ls.ico (%zu bytes) and %ls.h\n", name.c_str(), ico.size(), name.c_str());
    return true;
}

int wmain(int argc, wchar_t** argv)
{
    setlocale(LC_CTYPE, ""); //for paths with special characters in the messages
    if (argc != 4)
    {
        Error("Usage: EmbedIcon <image> <output folder> <name>");
        return 1;
    }
    if (FAILED(CoInitializeEx(nullptr, COINIT_MULTITHREADED)))
    {
        Error("Could not start COM");
        return 1;
    }
    const bool ok = Run(argv[1], argv[2], argv[3]);
    CoUninitialize();
    return ok ? 0 : 1;
}
