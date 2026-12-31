#include "../CashOS.h"
#include "../CashDebug.h"
#include "../CashLog.h"
#include "../CashMath.h"
#include "../CashRendering.h"
#include "../CashString.h"
#include "../CashSystem.h"
#include "Tracy.hpp"

#define SOKOL_IMPL
#define SOKOL_VULKAN
#ifdef TRACY_ENABLE
#define SOKOL_TRACE_HOOKS   //CashRendering.cpp shows the calls in Tracy
#endif
#include <vulkan/vulkan.h>
//sokol crashes when these fail. With a lost GPU it only has to finish the frame, then AcquireImage() or OSRenderPresent() end the program.
static VkResult IgnoreLostGpu(const VkResult result) { return result == VK_ERROR_DEVICE_LOST ? VK_SUCCESS : result; }
#define vkWaitForFences(...)    IgnoreLostGpu(vkWaitForFences(__VA_ARGS__))
#define vkQueueSubmit(...)      IgnoreLostGpu(vkQueueSubmit(__VA_ARGS__))
#define vkQueueWaitIdle(...)    IgnoreLostGpu(vkQueueWaitIdle(__VA_ARGS__))
#include "sokol/sokol_gfx.h"
#undef vkWaitForFences
#undef vkQueueSubmit
#undef vkQueueWaitIdle
#ifdef TRACY_ENABLE
#include "TracyVulkan.hpp"
#include <optional>
#endif

#include "SDL3/SDL.h"
#include "SDL3/SDL_vulkan.h"

#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/if.h>
#include <linux/rtnetlink.h>
#include <mutex>
#include <sched.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string>
#include <sys/mman.h>
#include <sys/random.h>
#include <sys/socket.h>
#include <unistd.h>
#include <vector>

//========================
//        CONSOLE
//========================

//The terminal belongs to another program, so it can't be hidden or shown from here

static void WriteToStream(FILE* stream, const char* s, const bool add_new_line)
{
    if (!s)
        return;
    fprintf(stream, "%s%s", s, add_new_line ? "\n" : "");
    fflush(stream);
}

void OSWriteToAttachedConsole(const char* buffer, bool add_new_line)
{
    WriteToStream(stdout, buffer, add_new_line);
}

void OSWriteToAttachedConsole(const wchar_t* buffer, bool add_new_line)
{
    VALIDATE(buffer);
    std::string s;
    OSConvertWideCharToMultiByte(s, buffer);
    WriteToStream(stdout, s.c_str(), add_new_line);
}

//Windows shows this in the debugger, here it goes to stderr
void OSDebugOutput(const char* s)
{
    WriteToStream(stderr, s, false);
}

void OSDebugOutput(const wchar_t* s)
{
    VALIDATE(s);
    std::string utf8;
    OSConvertWideCharToMultiByte(utf8, s);
    WriteToStream(stderr, utf8.c_str(), false);
}

bool OSIsConsoleAttached()
{
    return isatty(STDOUT_FILENO) != 0;
}

void OSHideConsole() {}
void OSShowConsole() {}

bool OSIsConsoleVisible()
{
    return OSIsConsoleAttached();
}

//========================
//         SYSTEM
//========================

//For the small files in /proc and /sys, they have no size. Empty when the file doesn't exist.
static std::string ReadSystemFile(const char* path)
{
    std::string r;
    const int fd = open(path, O_RDONLY | O_CLOEXEC);
    if (fd < 0)
        return r;
    char buffer[4096];
    ssize_t count;
    while ((count = read(fd, buffer, sizeof(buffer))) > 0 || (count < 0 && errno == EINTR))
    {
        if (count > 0)
            r.append(buffer, (size_t)count);
    }
    close(fd);
    return r;
}

bool OSIsDebuggerAttached()
{
    //The process id of the debugger, 0 without one
    const std::string status = ReadSystemFile("/proc/self/status");
    const char* name = "TracerPid:";
    const size_t p = status.find(name);
    return p != std::string::npos && atoi(status.c_str() + p + strlen(name)) != 0;
}

bool OSHasAdminPrivledge()
{
    return geteuid() == 0;
}

//Only counts the ones that this process may use, containers and taskset can limit them
static void CountCpus(i32* out_cores, i32* out_threads)
{
    cpu_set_t threads;
    if (sched_getaffinity(0, sizeof(threads), &threads) != 0)
    {
        *out_threads = Max((i32)sysconf(_SC_NPROCESSORS_ONLN), 1);
        *out_cores = *out_threads;
        return;
    }
    //The threads of one core share a list like "0,12" or "0-1", its first number stands for the core
    cpu_set_t cores;
    CPU_ZERO(&cores);
    for (i32 i = 0; i < CPU_SETSIZE; i++)
    {
        if (!CPU_ISSET(i, &threads))
            continue;
        char path[128];
        Sprintf(path, sizeof(path), "/sys/devices/system/cpu/cpu%i/topology/thread_siblings_list", i);
        const std::string siblings = ReadSystemFile(path);
        CPU_SET(siblings.size() ? atoi(siblings.c_str()) : i, &cores);
    }
    *out_threads = CPU_COUNT(&threads);
    *out_cores = CPU_COUNT(&cores);
}

bool OSInit()
{
    ZoneScoped;
    VALIDATE_VM(gfx.window, false, LogLevel_Error, "The window has to be created before OSInit()");

    char name[256] = {};
    if (gethostname(name, sizeof(name) - 1) != 0)
        LOG(LogLevel_Warning, "Failed to get the computer name: %s", strerror(errno));
    OSConvertMultibyteToWideChar(g_sysinfo.name, name);

    CountCpus(&g_sysinfo.cores, &g_sysinfo.threads);
    return true;
}

void OSDestroy()
{
    SDL_DestroyWindow(gfx.window);
    gfx.window = nullptr;
}

int main(int argc, char** argv)
{
    //Without this the program ends when it writes to a pipe or socket that the other side has closed
    signal(SIGPIPE, SIG_IGN);
    return SysMain(argc, argv);
}

//========================
//         WINDOW
//========================

//Wayland: wl_surface*, X11: the Window, which is a number
void* OSGetWindowHandle(SDL_Window* window)
{
    const SDL_PropertiesID props = SDL_GetWindowProperties(window);
    void* surface = SDL_GetPointerProperty(props, SDL_PROP_WINDOW_WAYLAND_SURFACE_POINTER, nullptr);
    if (surface)
        return surface;
    return (void*)(uintptr_t)SDL_GetNumberProperty(props, SDL_PROP_WINDOW_X11_WINDOW_NUMBER, 0);
}

struct ErrorWindow {
    std::string title;
    std::string text;
};

static void SDLCALL ShowErrorWindow(void* data)
{
    ErrorWindow* error = (ErrorWindow*)data;
    Defer { delete error; };

    enum { Button_Continue, Button_Quit };
    const SDL_MessageBoxButtonData buttons[] = {
        { SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT | SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT, Button_Continue, "Continue" },
        { 0, Button_Quit, "Quit" },
    };
    SDL_MessageBoxData box = {};
    box.flags = SDL_MESSAGEBOX_ERROR | SDL_MESSAGEBOX_BUTTONS_LEFT_TO_RIGHT;
    box.title = error->title.c_str();
    box.message = error->text.c_str();
    box.numbuttons = arrsize(buttons);
    box.buttons = buttons;

    int button = Button_Continue;   //doesn't change when the window is closed
    if (!SDL_ShowMessageBox(&box, &button))
        DebugPrint("Can't show the error window: %s", SDL_GetError());
    else if (button == Button_Quit)
        g_running = false;
}

//SDL only allows this on the main thread. Other threads don't wait for the answer, the main thread could be waiting for them.
void OSShowErrorWindow(const std::string& title, const std::string& text)
{
    DebugPrint("%s: %s", title.c_str(), text.c_str());
    ErrorWindow* error = new ErrorWindow{ title, text };
    if (!SDL_RunOnMainThread(ShowErrorWindow, error, false))
        delete error;
}

void OSFlashWindow(SDL_Window* window)
{
    SDL_FlashWindow(window, SDL_FLASH_UNTIL_FOCUSED);
}

//========================
//        STRINGS
//========================

#define INVALID_CODEPOINT 0xFFFD

//Reads one character and moves i to the next one. File names can have bytes that are no UTF-8, they become INVALID_CODEPOINT.
static u32 Utf8Decode(const std::string& s, size_t& i)
{
    const u8 first = (u8)s[i++];
    if (first < 0x80)
        return first;
    //Smaller characters have to use fewer bytes
    i32 count;
    u32 c, smallest;
    if      ((first & 0xE0) == 0xC0)    { count = 1; c = first & 0x1F; smallest = 0x80; }
    else if ((first & 0xF0) == 0xE0)    { count = 2; c = first & 0x0F; smallest = 0x800; }
    else if ((first & 0xF8) == 0xF0)    { count = 3; c = first & 0x07; smallest = 0x10000; }
    else
        return INVALID_CODEPOINT;

    size_t next = i;
    for (; count; count--, next++)
    {
        if (next >= s.size() || !Utf8IsContinuation(s[next]))
            return INVALID_CODEPOINT;
        c = (c << 6) | ((u8)s[next] & 0x3F);
    }
    if (c < smallest || c > 0x10FFFF || (c >= 0xD800 && c <= 0xDFFF))
        return INVALID_CODEPOINT;
    i = next;
    return c;
}

//All text on Linux is UTF-8, the other code pages only exist on Windows. A wchar_t is a whole character (UTF-32).
void OSConvertMultibyteToWideChar(std::wstring& out, const std::string& in, StringEncoding encoding)
{
    UNUSED(encoding);
    static_assert(sizeof(wchar_t) == sizeof(u32));
    out.clear();
    out.reserve(in.size());
    for (size_t i = 0; i < in.size();)
        out.push_back((wchar_t)Utf8Decode(in, i));
}

void OSConvertWideCharToMultiByte(std::string& out, const std::wstring& in, StringEncoding encoding)
{
    UNUSED(encoding);
    out.clear();
    out.reserve(in.size());
    for (const wchar_t w : in)
    {
        const u32 c = (u32)w;
        const bool valid = c <= 0x10FFFF && (c < 0xD800 || c > 0xDFFF);
        char utf8[4];
        const i32 count = Utf8Encode(utf8, valid ? c : INVALID_CODEPOINT);
        out.append(utf8, (size_t)count);
    }
}

//Replaces $NAME and ${NAME}. Unknown names stay in the text, like on Windows.
void OSExpandEnvironemntVariable(std::string& out, const std::string& in)
{
    std::string r;
    for (size_t i = 0; i < in.size();)
    {
        size_t end = i + 1;
        if (in[i] == '$')
        {
            const bool braces = end < in.size() && in[end] == '{';
            const size_t begin = end + braces;
            end = begin;
            while (end < in.size() && (isalnum((u8)in[end]) || in[end] == '_'))
                end++;
            const std::string name = in.substr(begin, end - begin);
            const bool closed = !braces || (end < in.size() && in[end] == '}');
            end += braces && closed;

            const char* value = name.size() && closed ? getenv(name.c_str()) : nullptr;
            if (value)
            {
                r += value;
                i = end;
                continue;
            }
        }
        r.append(in, i, end - i);
        i = end;
    }
    out = r;    //at the end, in and out can be the same string
}

//========================
//       RENDERING
//========================

//How a frame uses this:
//  OSRenderUpdate()        makes a new swapchain when the window size changed
//  OSGetRenderSwapchain()  gets the next image of the swapchain
//  sg_commit()             waits for "image_acquired", draws, signals "render_finished"
//  OSRenderPresent()       waits for "render_finished" and shows the image

#define VK_REQUIRED_VERSION         VK_API_VERSION_1_3
#define MAX_SWAPCHAIN_IMAGES        16
#define DEPTH_FORMAT                VK_FORMAT_D32_SFLOAT_S8_UINT    //SG_PIXELFORMAT_DEPTH_STENCIL
//sokol waits for the GPU after the image was acquired. At that point the frames in flight can still use their semaphores
#define ACQUIRE_SEMAPHORES          (SG_NUM_INFLIGHT_FRAMES + 1)
//Limits how long the program can hang when the compositor doesn't show new images
#define SWAPCHAIN_TIMEOUT_NS        (100ull * 1000 * 1000)
#define HIDDEN_FRAME_MS             16

struct VulkanImage {
    VkImage image;
    VkDeviceMemory memory;
    VkImageView view;
};

static struct RenderState {
    VkInstance instance;
    VkDebugUtilsMessengerEXT messenger;
    VkSurfaceKHR surface;
    VkPhysicalDevice physical_device;
    VkDevice device;
    VkQueue queue;
    u32 queue_family;
    PFN_vkWaitForPresentKHR WaitForPresent;     //null when the driver doesn't have it

    VkSurfaceFormatKHR surface_format;
    i32 sample_count;
    bool no_depth_buffer;
    Vec2I window_size;

    VkSwapchainKHR swapchain;                   //null when there is nothing to draw to
    bool swapchain_outdated;
    Vec2I size;                                 //of the images
    u32 image_count;
    VkImage images[MAX_SWAPCHAIN_IMAGES];
    VkImageView views[MAX_SWAPCHAIN_IMAGES];
    VkSemaphore render_finished[MAX_SWAPCHAIN_IMAGES];  //one per image, they are free again when the image is
    VulkanImage msaa;
    VulkanImage depth;
    u64 present_id;                             //of the last image that was shown, starts at 1 for every swapchain

    VkSemaphore image_acquired[ACQUIRE_SEMAPHORES];
    u32 acquire_index;
    u32 image_index;
    bool has_image;
    bool acquire_tried;                         //only one try per frame to get an image
} s_rs;

static const char* VkResultString(const VkResult result)
{
    #define VK_RESULT_CASE(r) case r: return #r
    switch (result)
    {
    VK_RESULT_CASE(VK_SUCCESS);
    VK_RESULT_CASE(VK_NOT_READY);
    VK_RESULT_CASE(VK_TIMEOUT);
    VK_RESULT_CASE(VK_INCOMPLETE);
    VK_RESULT_CASE(VK_SUBOPTIMAL_KHR);
    VK_RESULT_CASE(VK_ERROR_OUT_OF_HOST_MEMORY);
    VK_RESULT_CASE(VK_ERROR_OUT_OF_DEVICE_MEMORY);
    VK_RESULT_CASE(VK_ERROR_INITIALIZATION_FAILED);
    VK_RESULT_CASE(VK_ERROR_DEVICE_LOST);
    VK_RESULT_CASE(VK_ERROR_LAYER_NOT_PRESENT);
    VK_RESULT_CASE(VK_ERROR_EXTENSION_NOT_PRESENT);
    VK_RESULT_CASE(VK_ERROR_FEATURE_NOT_PRESENT);
    VK_RESULT_CASE(VK_ERROR_INCOMPATIBLE_DRIVER);
    VK_RESULT_CASE(VK_ERROR_FORMAT_NOT_SUPPORTED);
    VK_RESULT_CASE(VK_ERROR_SURFACE_LOST_KHR);
    VK_RESULT_CASE(VK_ERROR_NATIVE_WINDOW_IN_USE_KHR);
    VK_RESULT_CASE(VK_ERROR_OUT_OF_DATE_KHR);
    default: return "unknown VkResult";
    }
    #undef VK_RESULT_CASE
}

//Errors are negative, the positive ones are only information
static bool VkCheck(const VkResult result, const char* what)
{
    if (result >= 0)
        return true;
    LOG(LogLevel_Error, "%s failed: %s (%i)", what, VkResultString(result), (i32)result);
    return false;
}

static VKAPI_ATTR VkBool32 VKAPI_CALL VkDebugMessage(VkDebugUtilsMessageSeverityFlagBitsEXT severity, VkDebugUtilsMessageTypeFlagsEXT,
    const VkDebugUtilsMessengerCallbackDataEXT* data, void*)
{
    LOG(severity >= VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT ? LogLevel_Error : LogLevel_Warning, "Vulkan: %s", data->pMessage);
    return VK_FALSE;
}

static bool HasExtension(const std::vector<VkExtensionProperties>& extensions, const char* name)
{
    for (const VkExtensionProperties& e : extensions)
    {
        if (strcmp(e.extensionName, name) == 0)
            return true;
    }
    return false;
}

static bool HasInstanceExtension(const char* name)
{
    u32 count = 0;
    vkEnumerateInstanceExtensionProperties(nullptr, &count, nullptr);
    std::vector<VkExtensionProperties> extensions(count);
    vkEnumerateInstanceExtensionProperties(nullptr, &count, extensions.data());
    return HasExtension(extensions, name);
}

static bool HasDeviceExtension(const VkPhysicalDevice device, const char* name)
{
    u32 count = 0;
    vkEnumerateDeviceExtensionProperties(device, nullptr, &count, nullptr);
    std::vector<VkExtensionProperties> extensions(count);
    vkEnumerateDeviceExtensionProperties(device, nullptr, &count, extensions.data());
    return HasExtension(extensions, name);
}

#ifdef _DEBUG
static bool HasInstanceLayer(const char* name)
{
    u32 count = 0;
    vkEnumerateInstanceLayerProperties(&count, nullptr);
    std::vector<VkLayerProperties> layers(count);
    vkEnumerateInstanceLayerProperties(&count, layers.data());
    for (const VkLayerProperties& layer : layers)
    {
        if (strcmp(layer.layerName, name) == 0)
            return true;
    }
    return false;
}
#endif

static bool CreateInstance()
{
    u32 sdl_count = 0;
    const char* const* sdl_extensions = SDL_Vulkan_GetInstanceExtensions(&sdl_count);
    if (!sdl_extensions)
    {
        LOG(LogLevel_Error, "SDL can't use Vulkan: %s", SDL_GetError());
        return false;
    }

    std::vector<const char*> extensions(sdl_extensions, sdl_extensions + sdl_count);
    std::vector<const char*> layers;
    const bool has_debug_utils = HasInstanceExtension(VK_EXT_DEBUG_UTILS_EXTENSION_NAME);
#ifdef SOKOL_DEBUG
    //sokol names its objects in debug builds and stops the program when it can't
    if (!has_debug_utils)
    {
        LOG(LogLevel_Error, "The Vulkan loader has no %s", VK_EXT_DEBUG_UTILS_EXTENSION_NAME);
        return false;
    }
#endif
    if (has_debug_utils)
        extensions.push_back(VK_EXT_DEBUG_UTILS_EXTENSION_NAME);
#ifdef _DEBUG
    const char* validation = "VK_LAYER_KHRONOS_validation";
    if (HasInstanceLayer(validation))
        layers.push_back(validation);
    else
        LOG(LogLevel_Warning, "Vulkan validation is off, the package vulkan-validation-layers is not installed");
#endif

    VkApplicationInfo app = { VK_STRUCTURE_TYPE_APPLICATION_INFO };
    app.pApplicationName = SDL_GetWindowTitle(gfx.window);
    app.pEngineName = "CashUtil";
    app.apiVersion = VK_REQUIRED_VERSION;

    VkInstanceCreateInfo info = { VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO };
    info.pApplicationInfo = &app;
    info.enabledExtensionCount = (u32)extensions.size();
    info.ppEnabledExtensionNames = extensions.data();
    info.enabledLayerCount = (u32)layers.size();
    info.ppEnabledLayerNames = layers.data();
    if (!VkCheck(vkCreateInstance(&info, nullptr, &s_rs.instance), "vkCreateInstance"))
        return false;

    PFN_vkCreateDebugUtilsMessengerEXT create_messenger = (PFN_vkCreateDebugUtilsMessengerEXT)vkGetInstanceProcAddr(s_rs.instance, "vkCreateDebugUtilsMessengerEXT");
    if (layers.size() && create_messenger)
    {
        VkDebugUtilsMessengerCreateInfoEXT messenger = { VK_STRUCTURE_TYPE_DEBUG_UTILS_MESSENGER_CREATE_INFO_EXT };
        messenger.messageSeverity = VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT | VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT;
        messenger.messageType = VK_DEBUG_UTILS_MESSAGE_TYPE_VALIDATION_BIT_EXT | VK_DEBUG_UTILS_MESSAGE_TYPE_PERFORMANCE_BIT_EXT;
        messenger.pfnUserCallback = VkDebugMessage;
        VkCheck(create_messenger(s_rs.instance, &messenger, nullptr, &s_rs.messenger), "vkCreateDebugUtilsMessengerEXT");
    }
    return true;
}

//Everything sokol_gfx needs. The same chain is used to ask what a device can do and to turn it on.
struct DeviceFeatures {
    VkPhysicalDeviceFeatures2 base;
    VkPhysicalDeviceVulkan12Features vk12;
    VkPhysicalDeviceVulkan13Features vk13;
    VkPhysicalDeviceDescriptorBufferFeaturesEXT descriptor_buffer;
    VkPhysicalDevicePresentIdFeaturesKHR present_id;        //optional
    VkPhysicalDevicePresentWaitFeaturesKHR present_wait;    //optional
};

static void DeviceFeaturesInit(DeviceFeatures* f, const bool with_present_wait)
{
    *f = {};
    f->base.sType               = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2;
    f->vk12.sType               = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES;
    f->vk13.sType               = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES;
    f->descriptor_buffer.sType  = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DESCRIPTOR_BUFFER_FEATURES_EXT;
    f->present_id.sType         = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PRESENT_ID_FEATURES_KHR;
    f->present_wait.sType       = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PRESENT_WAIT_FEATURES_KHR;
    f->base.pNext = &f->vk12;
    f->vk12.pNext = &f->vk13;
    f->vk13.pNext = &f->descriptor_buffer;
    if (with_present_wait)
    {
        f->descriptor_buffer.pNext = &f->present_id;
        f->present_id.pNext = &f->present_wait;
    }
}

static bool HasPresentWait(const VkPhysicalDevice device)
{
    return HasDeviceExtension(device, VK_KHR_PRESENT_ID_EXTENSION_NAME) && HasDeviceExtension(device, VK_KHR_PRESENT_WAIT_EXTENSION_NAME);
}

//The final pipeline is made for one format, so a new swapchain keeps it
static bool FindSurfaceFormat(const VkPhysicalDevice device, VkSurfaceFormatKHR* out)
{
    u32 count = 0;
    vkGetPhysicalDeviceSurfaceFormatsKHR(device, s_rs.surface, &count, nullptr);
    std::vector<VkSurfaceFormatKHR> formats(count);
    vkGetPhysicalDeviceSurfaceFormatsKHR(device, s_rs.surface, &count, formats.data());
    for (const VkFormat wanted : { VK_FORMAT_B8G8R8A8_UNORM, VK_FORMAT_R8G8B8A8_UNORM })
    {
        for (const VkSurfaceFormatKHR& f : formats)
        {
            if (f.format == wanted && f.colorSpace == VK_COLOR_SPACE_SRGB_NONLINEAR_KHR)
            {
                *out = f;
                return true;
            }
        }
    }
    return false;
}

//One queue that can draw, compute and show the result
static bool FindQueueFamily(const VkPhysicalDevice device, u32* out)
{
    u32 count = 0;
    vkGetPhysicalDeviceQueueFamilyProperties(device, &count, nullptr);
    std::vector<VkQueueFamilyProperties> families(count);
    vkGetPhysicalDeviceQueueFamilyProperties(device, &count, families.data());
    const VkQueueFlags needed = VK_QUEUE_GRAPHICS_BIT | VK_QUEUE_COMPUTE_BIT;
    for (u32 i = 0; i < count; i++)
    {
        VkBool32 can_present = VK_FALSE;
        if ((families[i].queueFlags & needed) == needed &&
            vkGetPhysicalDeviceSurfaceSupportKHR(device, i, s_rs.surface, &can_present) == VK_SUCCESS && can_present)
        {
            *out = i;
            return true;
        }
    }
    return false;
}

//Returns what is missing, null when the device can be used
static const char* DeviceProblem(const VkPhysicalDevice device, const VkPhysicalDeviceProperties& properties)
{
    if (properties.apiVersion < VK_REQUIRED_VERSION)
        return "Vulkan 1.3";
    if (!HasDeviceExtension(device, VK_KHR_SWAPCHAIN_EXTENSION_NAME))
        return VK_KHR_SWAPCHAIN_EXTENSION_NAME;
    if (!HasDeviceExtension(device, VK_EXT_DESCRIPTOR_BUFFER_EXTENSION_NAME))
        return VK_EXT_DESCRIPTOR_BUFFER_EXTENSION_NAME;

    DeviceFeatures has;
    DeviceFeaturesInit(&has, false);
    vkGetPhysicalDeviceFeatures2(device, &has.base);
    if (!has.descriptor_buffer.descriptorBuffer)    return "descriptorBuffer";
    if (!has.vk12.bufferDeviceAddress)              return "bufferDeviceAddress";
    if (!has.vk13.dynamicRendering)                 return "dynamicRendering";
    if (!has.vk13.synchronization2)                 return "synchronization2";
    if (!has.base.features.samplerAnisotropy)       return "samplerAnisotropy";
    if (!has.base.features.dualSrcBlend)            return "dualSrcBlend";
    return nullptr;
}

static bool CreateDevice()
{
    std::vector<const char*> extensions = {
        VK_KHR_SWAPCHAIN_EXTENSION_NAME,
        VK_EXT_DESCRIPTOR_BUFFER_EXTENSION_NAME,
    };

    bool present_wait = HasPresentWait(s_rs.physical_device);
    DeviceFeatures has;
    DeviceFeaturesInit(&has, present_wait);
    vkGetPhysicalDeviceFeatures2(s_rs.physical_device, &has.base);
    present_wait = present_wait && has.present_id.presentId && has.present_wait.presentWait;

    DeviceFeatures use;
    DeviceFeaturesInit(&use, present_wait);
    use.descriptor_buffer.descriptorBuffer  = VK_TRUE;
    use.vk12.bufferDeviceAddress            = VK_TRUE;
    use.vk13.dynamicRendering               = VK_TRUE;
    use.vk13.synchronization2               = VK_TRUE;
    use.base.features.samplerAnisotropy     = VK_TRUE;
    use.base.features.dualSrcBlend          = VK_TRUE;
    use.base.features.independentBlend              = has.base.features.independentBlend;
    use.base.features.textureCompressionBC          = has.base.features.textureCompressionBC;
    use.base.features.textureCompressionETC2        = has.base.features.textureCompressionETC2;
    use.base.features.textureCompressionASTC_LDR    = has.base.features.textureCompressionASTC_LDR;
    use.base.features.fragmentStoresAndAtomics      = has.base.features.fragmentStoresAndAtomics;
    use.base.features.drawIndirectFirstInstance     = has.base.features.drawIndirectFirstInstance;
    if (present_wait)
    {
        use.present_id.presentId = VK_TRUE;
        use.present_wait.presentWait = VK_TRUE;
        extensions.push_back(VK_KHR_PRESENT_ID_EXTENSION_NAME);
        extensions.push_back(VK_KHR_PRESENT_WAIT_EXTENSION_NAME);
    }
#ifdef TRACY_ENABLE
    if (HasDeviceExtension(s_rs.physical_device, VK_EXT_CALIBRATED_TIMESTAMPS_EXTENSION_NAME))
    {
        extensions.push_back(VK_EXT_CALIBRATED_TIMESTAMPS_EXTENSION_NAME);
        use.vk12.hostQueryReset = has.vk12.hostQueryReset;
    }
#endif

    const float priority = 1.0f;
    VkDeviceQueueCreateInfo queue = { VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO };
    queue.queueFamilyIndex = s_rs.queue_family;
    queue.queueCount = 1;
    queue.pQueuePriorities = &priority;

    VkDeviceCreateInfo info = { VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO };
    info.pNext = &use.base;
    info.queueCreateInfoCount = 1;
    info.pQueueCreateInfos = &queue;
    info.enabledExtensionCount = (u32)extensions.size();
    info.ppEnabledExtensionNames = extensions.data();
    if (!VkCheck(vkCreateDevice(s_rs.physical_device, &info, nullptr, &s_rs.device), "vkCreateDevice"))
        return false;
    vkGetDeviceQueue(s_rs.device, s_rs.queue_family, 0, &s_rs.queue);
    if (present_wait)
        s_rs.WaitForPresent = (PFN_vkWaitForPresentKHR)vkGetDeviceProcAddr(s_rs.device, "vkWaitForPresentKHR");
    return true;
}

static bool CreateImageView(const VkImage image, const VkFormat format, const VkImageAspectFlags aspect, VkImageView* out)
{
    VkImageViewCreateInfo info = { VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO };
    info.image = image;
    info.viewType = VK_IMAGE_VIEW_TYPE_2D;
    info.format = format;
    info.subresourceRange = { aspect, 0, 1, 0, 1 };
    return VkCheck(vkCreateImageView(s_rs.device, &info, nullptr, out), "vkCreateImageView");
}

static bool CreateVulkanImage(VulkanImage* target, const VkFormat format, const VkImageUsageFlags usage, const VkImageAspectFlags aspect)
{
    VkImageCreateInfo info = { VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO };
    info.imageType = VK_IMAGE_TYPE_2D;
    info.format = format;
    info.extent = { (u32)s_rs.size.x, (u32)s_rs.size.y, 1 };
    info.mipLevels = 1;
    info.arrayLayers = 1;
    info.samples = (VkSampleCountFlagBits)s_rs.sample_count;
    info.tiling = VK_IMAGE_TILING_OPTIMAL;
    info.usage = usage;
    if (!VkCheck(vkCreateImage(s_rs.device, &info, nullptr, &target->image), "vkCreateImage"))
        return false;

    VkMemoryRequirements needs;
    vkGetImageMemoryRequirements(s_rs.device, target->image, &needs);
    VkPhysicalDeviceMemoryProperties memory;
    vkGetPhysicalDeviceMemoryProperties(s_rs.physical_device, &memory);
    u32 type = 0;
    while (type < memory.memoryTypeCount && !((needs.memoryTypeBits & (1u << type)) && (memory.memoryTypes[type].propertyFlags & VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT)))
        type++;
    if (type == memory.memoryTypeCount)
    {
        LOG(LogLevel_Error, "The GPU has no memory for a render target");
        return false;
    }

    VkMemoryAllocateInfo alloc = { VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO };
    alloc.allocationSize = needs.size;
    alloc.memoryTypeIndex = type;
    return VkCheck(vkAllocateMemory(s_rs.device, &alloc, nullptr, &target->memory), "vkAllocateMemory")
        && VkCheck(vkBindImageMemory(s_rs.device, target->image, target->memory, 0), "vkBindImageMemory")
        && CreateImageView(target->image, format, aspect, &target->view);
}

static void DestroyVulkanImage(VulkanImage* target)
{
    vkDestroyImageView(s_rs.device, target->view, nullptr);
    vkDestroyImage(s_rs.device, target->image, nullptr);
    vkFreeMemory(s_rs.device, target->memory, nullptr);
    *target = {};
}

static bool CreateSemaphores(VkSemaphore* semaphores, const u32 count)
{
    const VkSemaphoreCreateInfo info = { VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO };
    for (u32 i = 0; i < count; i++)
    {
        if (!VkCheck(vkCreateSemaphore(s_rs.device, &info, nullptr, &semaphores[i]), "vkCreateSemaphore"))
            return false;
    }
    return true;
}

static void DestroySemaphores(VkSemaphore* semaphores, const u32 count)
{
    for (u32 i = 0; i < count; i++)
    {
        vkDestroySemaphore(s_rs.device, semaphores[i], nullptr);
        semaphores[i] = VK_NULL_HANDLE;
    }
}

//Everything that belongs to the images. The GPU has to be done with them
static void DestroySwapchainImages()
{
    for (u32 i = 0; i < s_rs.image_count; i++)
    {
        vkDestroyImageView(s_rs.device, s_rs.views[i], nullptr);
        s_rs.views[i] = VK_NULL_HANDLE;
        s_rs.images[i] = VK_NULL_HANDLE;    //owned by the swapchain
    }
    DestroySemaphores(s_rs.render_finished, s_rs.image_count);
    //An image that was acquired but never drawn to leaves its semaphore signaled, so these are new too
    DestroySemaphores(s_rs.image_acquired, ACQUIRE_SEMAPHORES);
    DestroyVulkanImage(&s_rs.msaa);
    DestroyVulkanImage(&s_rs.depth);
    s_rs.image_count = 0;
    s_rs.acquire_index = 0;
    s_rs.has_image = false;
    s_rs.present_id = 0;
}

static void DestroySwapchain()
{
    DestroySwapchainImages();
    vkDestroySwapchainKHR(s_rs.device, s_rs.swapchain, nullptr);
    s_rs.swapchain = VK_NULL_HANDLE;
}

static void DestroyDevice()
{
    if (!s_rs.device)
        return;
    vkDeviceWaitIdle(s_rs.device);
    DestroySwapchain();
    vkDestroyDevice(s_rs.device, nullptr);
    s_rs.device = VK_NULL_HANDLE;
    s_rs.WaitForPresent = nullptr;
}

static bool CreateSwapchainImages()
{
    u32 count = 0;
    if (!VkCheck(vkGetSwapchainImagesKHR(s_rs.device, s_rs.swapchain, &count, nullptr), "vkGetSwapchainImagesKHR"))
        return false;
    if (count > MAX_SWAPCHAIN_IMAGES)
    {
        LOG(LogLevel_Error, "The swapchain has %u images, MAX_SWAPCHAIN_IMAGES is too small", count);
        return false;
    }
    if (!VkCheck(vkGetSwapchainImagesKHR(s_rs.device, s_rs.swapchain, &count, s_rs.images), "vkGetSwapchainImagesKHR"))
        return false;

    s_rs.image_count = count;
    for (u32 i = 0; i < count; i++)
    {
        if (!CreateImageView(s_rs.images[i], s_rs.surface_format.format, VK_IMAGE_ASPECT_COLOR_BIT, &s_rs.views[i]))
            return false;
    }
    if (!CreateSemaphores(s_rs.render_finished, count) || !CreateSemaphores(s_rs.image_acquired, ACQUIRE_SEMAPHORES))
        return false;
    if (s_rs.sample_count > 1 && !CreateVulkanImage(&s_rs.msaa, s_rs.surface_format.format,
        VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSIENT_ATTACHMENT_BIT, VK_IMAGE_ASPECT_COLOR_BIT))
        return false;
    if (!s_rs.no_depth_buffer && !CreateVulkanImage(&s_rs.depth, DEPTH_FORMAT,
        VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT, VK_IMAGE_ASPECT_DEPTH_BIT | VK_IMAGE_ASPECT_STENCIL_BIT))
        return false;
    return true;
}

//Replaces the old swapchain. Also succeeds without one when the window has no area, the next frame tries again.
static bool CreateSwapchain()
{
    ZoneScoped;
    vkDeviceWaitIdle(s_rs.device);

    VkSurfaceCapabilitiesKHR caps;
    if (!VkCheck(vkGetPhysicalDeviceSurfaceCapabilitiesKHR(s_rs.physical_device, s_rs.surface, &caps), "vkGetPhysicalDeviceSurfaceCapabilitiesKHR"))
        return false;

    //X11 says how large the images have to be. With Wayland the images decide how large the window is.
    VkExtent2D extent = caps.currentExtent;
    if (extent.width == UINT32_MAX)
    {
        extent.width  = Clamp((u32)Max(s_rs.window_size.x, 0), caps.minImageExtent.width,  caps.maxImageExtent.width);
        extent.height = Clamp((u32)Max(s_rs.window_size.y, 0), caps.minImageExtent.height, caps.maxImageExtent.height);
    }
    if (extent.width == 0 || extent.height == 0)
    {
        DestroySwapchain();
        return true;
    }

    //One is on the screen, one waits for the next vsync and one is drawn. OSRenderPresent() limits the input lag, not this.
    u32 image_count = Max(caps.minImageCount, 3u);
    if (caps.maxImageCount)
        image_count = Min(image_count, caps.maxImageCount);

    VkSwapchainCreateInfoKHR info = { VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR };
    info.surface = s_rs.surface;
    info.minImageCount = image_count;
    info.imageFormat = s_rs.surface_format.format;
    info.imageColorSpace = s_rs.surface_format.colorSpace;
    info.imageExtent = extent;
    info.imageArrayLayers = 1;
    info.imageUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
    info.preTransform = caps.currentTransform;
    info.compositeAlpha = (caps.supportedCompositeAlpha & VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR) ? VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR : VK_COMPOSITE_ALPHA_INHERIT_BIT_KHR;
    info.presentMode = VK_PRESENT_MODE_FIFO_KHR;    //vsync, the only one that always exists
    info.clipped = VK_TRUE;
    info.oldSwapchain = s_rs.swapchain;
    VkSwapchainKHR swapchain = VK_NULL_HANDLE;
    const bool created = VkCheck(vkCreateSwapchainKHR(s_rs.device, &info, nullptr, &swapchain), "vkCreateSwapchainKHR");
    DestroySwapchain();     //also after a failure: the old one can't be used anymore
    if (!created)
        return false;

    s_rs.swapchain = swapchain;
    s_rs.swapchain_outdated = false;
    s_rs.size = { (i32)extent.width, (i32)extent.height };
    if (!CreateSwapchainImages())
    {
        DestroySwapchain();
        return false;
    }
    return true;
}

//Everything that depends on the GPU. Also makes the swapchain: only that shows if the GPU can really draw to this window,
//with two GPUs in one computer some drivers can't.
static bool UseDevice(const VkPhysicalDevice device, const VkPhysicalDeviceProperties& properties, const i32 sample_count)
{
    s_rs.physical_device = device;

    //The largest sample count that the GPU supports, but not more than wanted
    VkSampleCountFlags samples = properties.limits.framebufferColorSampleCounts;
    if (!s_rs.no_depth_buffer)
        samples &= properties.limits.framebufferDepthSampleCounts & properties.limits.framebufferStencilSampleCounts;
    s_rs.sample_count = 1;
    for (i32 count = 2; count <= Min(sample_count, 64); count *= 2)
    {
        if (samples & (u32)count)
            s_rs.sample_count = count;
    }

    if (FindQueueFamily(device, &s_rs.queue_family) && FindSurfaceFormat(device, &s_rs.surface_format) && CreateDevice() && CreateSwapchain())
        return true;
    DestroyDevice();
    return false;
}

static bool FindDevice(const i32 sample_count)
{
    u32 count = 0;
    if (!VkCheck(vkEnumeratePhysicalDevices(s_rs.instance, &count, nullptr), "vkEnumeratePhysicalDevices"))
        return false;
    std::vector<VkPhysicalDevice> devices(count);
    if (!VkCheck(vkEnumeratePhysicalDevices(s_rs.instance, &count, devices.data()), "vkEnumeratePhysicalDevices"))
        return false;

    //The driver sorts them, the first one is what the user or the desktop prefers.
    //A CPU that pretends to be a GPU is only for computers that have nothing else.
    for (const bool use_cpu : { false, true })
    {
        for (const VkPhysicalDevice device : devices)
        {
            VkPhysicalDeviceProperties properties;
            vkGetPhysicalDeviceProperties(device, &properties);
            if ((properties.deviceType == VK_PHYSICAL_DEVICE_TYPE_CPU) != use_cpu)
                continue;
            const char* problem = DeviceProblem(device, properties);
            if (problem)
                LOG(LogLevel_Warning, "Can't use %s, it doesn't have: %s", properties.deviceName, problem);
            else if (UseDevice(device, properties, sample_count))
            {
                LOG(LogLevel_Info, "Vulkan device: %s", properties.deviceName);
                return true;
            }
            else
                LOG(LogLevel_Warning, "Can't use %s, it can't draw to this window", properties.deviceName);
        }
    }
    LOG(LogLevel_Error, "None of the %u Vulkan devices can be used", (u32)devices.size());
    return false;
}

//Waiting for an image of a window that isn't on the screen can take forever.
//SDL_WINDOW_MINIMIZED is not checked: every minimized window is also OCCLUDED, and Wayland doesn't tell when it is no longer minimized.
static bool IsWindowVisible()
{
    return (SDL_GetWindowFlags(gfx.window) & (SDL_WINDOW_HIDDEN | SDL_WINDOW_OCCLUDED)) == 0;
}

//Returns false when this frame can't be shown. That is normal while the window is hidden or changes its size.
static bool AcquireImage()
{
    if (s_rs.has_image || s_rs.acquire_tried)
        return s_rs.has_image;
    s_rs.acquire_tried = true;
    if (!IsWindowVisible())
        return false;

    ZoneScoped;
    for (i32 attempt = 0; attempt < 2; attempt++)
    {
        if ((!s_rs.swapchain || s_rs.swapchain_outdated) && !CreateSwapchain())
        {
            g_running = false;  //nothing left to draw to
            return false;
        }
        if (!s_rs.swapchain)
            return false;

        const VkResult result = vkAcquireNextImageKHR(s_rs.device, s_rs.swapchain, SWAPCHAIN_TIMEOUT_NS,
            s_rs.image_acquired[s_rs.acquire_index], VK_NULL_HANDLE, &s_rs.image_index);
        switch (result)
        {
        case VK_SUBOPTIMAL_KHR:         //can still be shown, the next frame gets a new swapchain
            s_rs.swapchain_outdated = true;
            [[fallthrough]];
        case VK_SUCCESS:
            s_rs.has_image = true;
            return true;
        case VK_TIMEOUT:
        case VK_NOT_READY:
            return false;
        case VK_ERROR_OUT_OF_DATE_KHR:  //the window has another size already
            s_rs.swapchain_outdated = true;
            break;
        default:
            //Driver update, GPU crash or GPU unplugged: every Vulkan object is dead
            VkCheck(result, "vkAcquireNextImageKHR");
            g_running = false;
            return false;
        }
    }
    return false;
}

//======================
//     GPU profiling
//======================
#ifdef TRACY_ENABLE

#define MAX_GPU_ZONES 8
static TracyVkCtx s_gpu_ctx;
static std::optional<tracy::VkCtxScope> s_gpu_zones[MAX_GPU_ZONES];
static i32 s_gpu_zone_count;

static void GpuProfilerInit()
{
    ZoneScoped;
    PFN_vkGetPhysicalDeviceCalibrateableTimeDomainsEXT get_domains = (PFN_vkGetPhysicalDeviceCalibrateableTimeDomainsEXT)vkGetInstanceProcAddr(s_rs.instance, "vkGetPhysicalDeviceCalibrateableTimeDomainsEXT");
    PFN_vkGetCalibratedTimestampsEXT get_timestamps = (PFN_vkGetCalibratedTimestampsEXT)vkGetDeviceProcAddr(s_rs.device, "vkGetCalibratedTimestampsEXT");

    //Tracy needs the time of the GPU on the clock that it also uses for the CPU
    bool has_clock = false;
    if (get_domains && get_timestamps)
    {
        u32 count = 0;
        get_domains(s_rs.physical_device, &count, nullptr);
        std::vector<VkTimeDomainEXT> domains(count);
        get_domains(s_rs.physical_device, &count, domains.data());
        for (const VkTimeDomainEXT domain : domains)
            has_clock |= domain == VK_TIME_DOMAIN_CLOCK_MONOTONIC_RAW_EXT;
    }
    if (!has_clock)
    {
        LOG(LogLevel_Info, "The Vulkan driver has no calibrated timestamps, Tracy won't show GPU zones");
        return;
    }
    s_gpu_ctx = TracyVkContextHostCalibrated(s_rs.physical_device, s_rs.device, vkResetQueryPool, get_domains, get_timestamps);
    TracyVkContextName(s_gpu_ctx, "Vulkan", 6);
}

static void GpuProfilerDestroy()
{
    if (!s_gpu_ctx)
        return;
    vkDeviceWaitIdle(s_rs.device);
    TracyVkDestroy(s_gpu_ctx);
    s_gpu_ctx = nullptr;
}

//The commands go into the command buffer of sokol. It only has one while a frame is drawn, this starts it early.
static VkCommandBuffer GetFrameCommands()
{
    if (!sg_isvalid())
        return VK_NULL_HANDLE;
    _sg_vk_acquire_frame_command_buffers();
    return _sg.vk.frame.cmd_buf;
}

//Not inside of a render pass
static void GpuProfilerCollect()
{
    const VkCommandBuffer commands = s_gpu_ctx ? GetFrameCommands() : VK_NULL_HANDLE;
    if (commands)
        TracyVkCollect(s_gpu_ctx, commands);
}

//Zones have to end before sg_commit()
void OSGpuZoneBegin(const char* name)
{
    const VkCommandBuffer commands = s_gpu_ctx ? GetFrameCommands() : VK_NULL_HANDLE;
    if (commands && s_gpu_zone_count < MAX_GPU_ZONES)
        s_gpu_zones[s_gpu_zone_count].emplace(s_gpu_ctx, (u32)__LINE__, __FILE__, strlen(__FILE__), __FUNCTION__, strlen(__FUNCTION__), name, strlen(name), commands, true);
    s_gpu_zone_count++;
}

void OSGpuZoneEnd()
{
    s_gpu_zone_count--;
    if (s_gpu_zone_count < MAX_GPU_ZONES)
        s_gpu_zones[s_gpu_zone_count].reset();
}

#else

static void GpuProfilerInit()               {}
static void GpuProfilerDestroy()            {}
static void GpuProfilerCollect()            {}
void OSGpuZoneBegin(const char* name)       { UNUSED(name); }
void OSGpuZoneEnd()                         {}

#endif

bool OSRenderInit(const SysRenderInitDesc* desc)
{
    ZoneScoped;
    VALIDATE_V(desc, false);
    VALIDATE_V(desc->size.x > 0 && desc->size.y > 0, false);
    VALIDATE_V(desc->backend == CashRenderBackend_Vulkan, false);

    s_rs = {};
    s_rs.window_size = desc->size;
    s_rs.no_depth_buffer = desc->no_depth_buffer;

    bool ok = CreateInstance();
    if (ok && !SDL_Vulkan_CreateSurface(gfx.window, s_rs.instance, nullptr, &s_rs.surface))
    {
        LOG(LogLevel_Error, "SDL_Vulkan_CreateSurface failed: %s", SDL_GetError());
        ok = false;
    }
    if (!ok || !FindDevice(Max(desc->sample_count, 1)))
    {
        OSRenderDestroy();
        return false;
    }
    GpuProfilerInit();
    return true;
}

void OSRenderDestroy()
{
    GpuProfilerDestroy();
    DestroyDevice();
    if (s_rs.instance)
    {
        if (s_rs.surface)
            SDL_Vulkan_DestroySurface(s_rs.instance, s_rs.surface, nullptr);
        if (s_rs.messenger)
        {
            PFN_vkDestroyDebugUtilsMessengerEXT destroy_messenger = (PFN_vkDestroyDebugUtilsMessengerEXT)vkGetInstanceProcAddr(s_rs.instance, "vkDestroyDebugUtilsMessengerEXT");
            destroy_messenger(s_rs.instance, s_rs.messenger, nullptr);
        }
        vkDestroyInstance(s_rs.instance, nullptr);
    }
    s_rs = {};
}

void OSRenderUpdate(const Vec2I size)
{
    if (!s_rs.device)
        return;
    s_rs.acquire_tried = false;
    if (size != s_rs.window_size && size.x > 0 && size.y > 0)
    {
        s_rs.window_size = size;
        s_rs.swapchain_outdated = true;
    }
    GpuProfilerCollect();
}

void OSRenderPresent()
{
    if (!s_rs.has_image)
    {
        SDL_Delay(HIDDEN_FRAME_MS);     //no vsync to limit the main loop
        return;
    }
    s_rs.has_image = false;
    s_rs.acquire_index = (s_rs.acquire_index + 1) % ACQUIRE_SEMAPHORES;

    const u64 id = ++s_rs.present_id;
    VkPresentIdKHR present_id = { VK_STRUCTURE_TYPE_PRESENT_ID_KHR };
    present_id.swapchainCount = 1;
    present_id.pPresentIds = &id;

    VkPresentInfoKHR info = { VK_STRUCTURE_TYPE_PRESENT_INFO_KHR };
    info.pNext = s_rs.WaitForPresent ? &present_id : nullptr;
    info.waitSemaphoreCount = 1;
    info.pWaitSemaphores = &s_rs.render_finished[s_rs.image_index];
    info.swapchainCount = 1;
    info.pSwapchains = &s_rs.swapchain;
    info.pImageIndices = &s_rs.image_index;
    const VkResult result = vkQueuePresentKHR(s_rs.queue, &info);
    if (result == VK_SUBOPTIMAL_KHR || result == VK_ERROR_OUT_OF_DATE_KHR)
    {
        s_rs.swapchain_outdated = true;
        return;
    }
    if (!VkCheck(result, "vkQueuePresentKHR"))
    {
        g_running = false;
        return;
    }

    //The CPU can be one frame ahead of the screen, more would only be input lag
    if (s_rs.WaitForPresent && id > 1)
    {
        ZoneScopedN("Wait for the last frame to be shown");
        s_rs.WaitForPresent(s_rs.device, s_rs.swapchain, id - 1, SWAPCHAIN_TIMEOUT_NS);
    }
}

static sg_pixel_format GetColorFormat()
{
    return s_rs.surface_format.format == VK_FORMAT_B8G8R8A8_UNORM ? SG_PIXELFORMAT_BGRA8 : SG_PIXELFORMAT_RGBA8;
}

static sg_pixel_format GetDepthFormat()
{
    return s_rs.no_depth_buffer ? SG_PIXELFORMAT_NONE : SG_PIXELFORMAT_DEPTH_STENCIL;
}

void OSGetRenderEnvironment(sg_environment* env)
{
    VALIDATE(env);
    env->defaults.color_format = GetColorFormat();
    env->defaults.depth_format = GetDepthFormat();
    env->defaults.sample_count = s_rs.sample_count;
    env->vulkan.instance = s_rs.instance;
    env->vulkan.physical_device = s_rs.physical_device;
    env->vulkan.device = s_rs.device;
    env->vulkan.queue = s_rs.queue;
    env->vulkan.queue_family_index = s_rs.queue_family;
}

//The first call of a frame gets the image, the others return the same one.
//Without an image it is an invalid swapchain, sokol skips the passes that draw to it. All other members have to be 0 then.
void OSGetRenderSwapchain(sg_swapchain* sc)
{
    VALIDATE(sc);
    *sc = {};
    sc->invalid = !AcquireImage();
    if (sc->invalid)
        return;

    const bool msaa = s_rs.sample_count > 1;
    const VkImage image = s_rs.images[s_rs.image_index];
    const VkImageView view = s_rs.views[s_rs.image_index];
    sc->width = s_rs.size.x;
    sc->height = s_rs.size.y;
    sc->sample_count = s_rs.sample_count;
    sc->color_format = GetColorFormat();
    sc->depth_format = GetDepthFormat();
    sc->vulkan.render_image     = msaa ? s_rs.msaa.image : image;
    sc->vulkan.render_view      = msaa ? s_rs.msaa.view : view;
    sc->vulkan.resolve_image    = msaa ? image : VK_NULL_HANDLE;
    sc->vulkan.resolve_view     = msaa ? view : VK_NULL_HANDLE;
    sc->vulkan.depth_stencil_image  = s_rs.depth.image;
    sc->vulkan.depth_stencil_view   = s_rs.depth.view;
    sc->vulkan.present_complete_semaphore   = s_rs.image_acquired[s_rs.acquire_index];
    sc->vulkan.render_finished_semaphore    = s_rs.render_finished[s_rs.image_index];
}

//========================
//        NETWORK
//========================

//The kernel knows the adapters, addresses and routes (netlink). NetworkManager knows where they come from and can change
//them (nmcli). Without it the DNS servers come from resolv.conf, and OSSetNetAdapterIP() and OSSetNetAdapterDNS() fail.
//This can take long, so it can run on another thread. That's why it uses DebugPrint(), LOG() is only for the main thread.

//An IP is in network byte order, the mask of a subnet is a number
std::string SysIP4::ToString() const
{
    char s[INET_ADDRSTRLEN] = {};
    if (IsValid())
        inet_ntop(AF_INET, &addr, s, sizeof(s));
    return s;
}

std::wstring SysIP4::ToWString() const
{
    std::wstring r;
    OSConvertMultibyteToWideChar(r, ToString());
    return r;
}

void SysIP4::FromString(const std::string& in)
{
    addr = 0;
    if (in.size() && inet_pton(AF_INET, in.c_str(), &addr) != 1)
        DebugPrint("Not an IPv4 address: \"%s\"", in.c_str());
}

std::string SysIP6::ToString() const
{
    char s[INET6_ADDRSTRLEN] = {};
    if (IsValid())
        inet_ntop(AF_INET6, byte, s, sizeof(s));
    return s;
}

SysIP4 SysIP4Subnet::ToIP4() const
{
    SysIP4 r;
    r.addr = htonl(mask);
    return r;
}

void SysIP4Subnet::FromIP(const SysIP4 ip)
{
    mask = ntohl(ip.addr);
}

SysIP6 SysIP6Subnet::ToIP6() const
{
    SysIP6 r;
    r.addr[0] = htobe64(mask[0]);
    r.addr[1] = htobe64(mask[1]);
    return r;
}

enum NetlinkResult {
    NetlinkResult_Ok,
    NetlinkResult_Changed,  //something changed while the kernel made the list, entries can be missing
    NetlinkResult_Error,
};
typedef std::vector<SysNetworkAdapterInfo> NetAdapters;
typedef void NetlinkFunc(const nlmsghdr* msg, NetAdapters& adapters);

//Asks the kernel for a list: RTM_GETLINK, RTM_GETADDR or RTM_GETROUTE. Calls func for every entry.
static NetlinkResult NetlinkGetList(const u16 type, NetlinkFunc* func, NetAdapters& adapters)
{
    const int fd = socket(AF_NETLINK, SOCK_RAW | SOCK_CLOEXEC, NETLINK_ROUTE);
    if (fd < 0)
    {
        DebugPrint("Failed to open a netlink socket: %s", strerror(errno));
        return NetlinkResult_Error;
    }
    Defer { close(fd); };
    const timeval timeout = { 5, 0 };
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout));

    struct {
        nlmsghdr header;
        rtgenmsg message;
    } request = {};
    request.header.nlmsg_len = NLMSG_LENGTH(sizeof(request.message));
    request.header.nlmsg_type = type;
    request.header.nlmsg_flags = NLM_F_REQUEST | NLM_F_DUMP;
    request.message.rtgen_family = AF_UNSPEC;
    if (send(fd, &request, request.header.nlmsg_len, 0) < 0)
    {
        DebugPrint("Failed to send a netlink request: %s", strerror(errno));
        return NetlinkResult_Error;
    }

    NetlinkResult result = NetlinkResult_Ok;
    std::vector<u32> buffer;    //u32: the messages are aligned to 4 bytes
    while (true)
    {
        sockaddr_nl sender = {};
        socklen_t sender_size = sizeof(sender);
        ssize_t size = recv(fd, nullptr, 0, MSG_PEEK | MSG_TRUNC);  //only returns the size
        if (size > 0)
        {
            buffer.resize(((size_t)size + 3) / 4);
            size = recvfrom(fd, buffer.data(), buffer.size() * 4, 0, (sockaddr*)&sender, &sender_size);
        }
        if (size < 0 && errno == EINTR)
            continue;
        if (size <= 0)
        {
            DebugPrint("Failed to read a netlink answer: %s", strerror(errno));
            return NetlinkResult_Error;
        }
        if (sender.nl_pid != 0) //not from the kernel
            continue;

        int left = (int)size;
        for (const nlmsghdr* msg = (const nlmsghdr*)buffer.data(); NLMSG_OK(msg, left); msg = NLMSG_NEXT(msg, left))
        {
            if (msg->nlmsg_flags & NLM_F_DUMP_INTR)
                result = NetlinkResult_Changed;
            if (msg->nlmsg_type == NLMSG_DONE || msg->nlmsg_type == NLMSG_ERROR)
            {
                int error = 0;  //both start with it, it is negative
                if (msg->nlmsg_len >= NLMSG_LENGTH(sizeof(error)))
                    memcpy(&error, NLMSG_DATA(msg), sizeof(error));
                if (!error && msg->nlmsg_type == NLMSG_DONE)
                    return result;
                DebugPrint("Netlink request %i failed: %s", type, strerror(-error));
                return NetlinkResult_Error;
            }
            func(msg, adapters);
        }
    }
}

static const rtattr* FindAttribute(const rtattr* attribute, int size, const i32 type)
{
    for (; RTA_OK(attribute, size); attribute = RTA_NEXT(attribute, size))
    {
        if ((attribute->rta_type & NLA_TYPE_MASK) == type)
            return attribute;
    }
    return nullptr;
}

template <typename T>
static bool ReadAttribute(T* out, const rtattr* attribute)
{
    if (!attribute || RTA_PAYLOAD(attribute) != sizeof(T))
        return false;
    memcpy(out, RTA_DATA(attribute), sizeof(T));
    return true;
}

static std::string ReadStringAttribute(const rtattr* attribute)
{
    if (!attribute)
        return {};
    const char* s = (const char*)RTA_DATA(attribute);
    return std::string(s, strnlen(s, RTA_PAYLOAD(attribute)));
}

static SysNetworkAdapterInfo* FindAdapter(NetAdapters& adapters, const i32 index)
{
    for (SysNetworkAdapterInfo& ad : adapters)
    {
        if (ad.index == index)
            return &ad;
    }
    return nullptr;
}

static void AddAdapter(const nlmsghdr* msg, NetAdapters& adapters)
{
    if (msg->nlmsg_type != RTM_NEWLINK || msg->nlmsg_len < NLMSG_LENGTH(sizeof(ifinfomsg)))
        return;
    const ifinfomsg* link = (const ifinfomsg*)NLMSG_DATA(msg);
    const rtattr* attributes = IFLA_RTA(link);
    const int size = (int)IFLA_PAYLOAD(msg);

    SysNetworkAdapterInfo ad = {};
    ad.index = link->ifi_index;
    ad.name = ReadStringAttribute(FindAttribute(attributes, size, IFLA_IFNAME));
    OSConvertMultibyteToWideChar(ad.friendly_name, ad.name);
    //UP is only the setting, RUNNING means that there is a connection
    ad.status = (link->ifi_flags & IFF_UP) && (link->ifi_flags & IFF_RUNNING) ? "Up" : "Down";
    ad.multicast_enabled = (link->ifi_flags & IFF_MULTICAST) != 0;
    ad.ipv4_metric = UINT32_MAX;    //no route yet, OSGetNetworkAdapters() changes it to 0 at the end
    ad.ipv6_metric = UINT32_MAX;

    //Tunnels have an IP address here, loopback has only zeros
    const rtattr* mac = FindAttribute(attributes, size, IFLA_ADDRESS);
    const u8 zeros[8] = {};
    if (mac && (RTA_PAYLOAD(mac) == 6 || RTA_PAYLOAD(mac) == 8) && memcmp(RTA_DATA(mac), zeros, RTA_PAYLOAD(mac)) != 0)
        ad.mac_address.SetBytes((const u8*)RTA_DATA(mac), (i32)RTA_PAYLOAD(mac));

    //"bridge", "veth", ... NetworkManager knows a better one for real devices
    const rtattr* info = FindAttribute(attributes, size, IFLA_LINKINFO);
    if (info)
        OSConvertMultibyteToWideChar(ad.description, ReadStringAttribute(FindAttribute((const rtattr*)RTA_DATA(info), (int)RTA_PAYLOAD(info), IFLA_INFO_KIND)));

    ad.ipv4_enabled = access(("/proc/sys/net/ipv4/conf/" + ad.name).c_str(), F_OK) == 0;
    ad.ipv6_enabled = ReadSystemFile(("/proc/sys/net/ipv6/conf/" + ad.name + "/disable_ipv6").c_str()) == "0\n";
    adapters.push_back(ad);
}

static void AddAddress(const nlmsghdr* msg, NetAdapters& adapters)
{
    if (msg->nlmsg_type != RTM_NEWADDR || msg->nlmsg_len < NLMSG_LENGTH(sizeof(ifaddrmsg)))
        return;
    const ifaddrmsg* address = (const ifaddrmsg*)NLMSG_DATA(msg);
    const rtattr* attributes = IFA_RTA(address);
    const int size = (int)IFA_PAYLOAD(msg);
    SysNetworkAdapterInfo* ad = FindAdapter(adapters, (i32)address->ifa_index);
    if (!ad)
        return;

    //With a LOCAL one the other is the computer at the other end of the connection
    const rtattr* ip = FindAttribute(attributes, size, IFA_LOCAL);
    if (!ip)
        ip = FindAttribute(attributes, size, IFA_ADDRESS);

    SysIP4AndSubnet ip4 = {};
    SysIP6AndSubnet ip6 = {};
    if (address->ifa_family == AF_INET && address->ifa_prefixlen <= 32 && ReadAttribute(&ip4.ip, ip))
    {
        ip4.subnet.FromLength(address->ifa_prefixlen);
        ad->ipv4_ips.push_back(ip4);
        //Only DHCP gives an address that expires. NetworkManager knows it better
        u32 flags = address->ifa_flags;
        ReadAttribute(&flags, FindAttribute(attributes, size, IFA_FLAGS));
        if (!(flags & IFA_F_PERMANENT))
            ad->dhcpv4_enabled = true;
    }
    else if (address->ifa_family == AF_INET6 && address->ifa_prefixlen <= 128 && ReadAttribute(&ip6.ip, ip))
    {
        ip6.subnet.FromLength(address->ifa_prefixlen);
        ad->ipv6_ips.push_back(ip6);
    }
}

template <typename T>
static void AddGateway(std::vector<T>& gateways, u32& lowest_metric, const u32 metric, const rtattr* attribute)
{
    lowest_metric = Min(lowest_metric, metric);
    T ip;
    if (!ReadAttribute(&ip, attribute) || !ip.IsValid())
        return;
    for (const T& it : gateways)
    {
        if (memcmp(&it, &ip, sizeof(T)) == 0)
            return;
    }
    gateways.push_back(ip);
}

static void AddRoute(const nlmsghdr* msg, NetAdapters& adapters)
{
    if (msg->nlmsg_type != RTM_NEWROUTE || msg->nlmsg_len < NLMSG_LENGTH(sizeof(rtmsg)))
        return;
    const rtmsg* route = (const rtmsg*)NLMSG_DATA(msg);
    const rtattr* attributes = RTM_RTA(route);
    const int size = (int)RTM_PAYLOAD(msg);

    //Only the default routes, their destination has no bits. The metric of an adapter is the one of its best default route.
    u32 table = route->rtm_table;
    ReadAttribute(&table, FindAttribute(attributes, size, RTA_TABLE));
    if (route->rtm_dst_len != 0 || route->rtm_type != RTN_UNICAST || (route->rtm_flags & RTM_F_CLONED) || table != RT_TABLE_MAIN)
        return;
    u32 metric = 0;
    ReadAttribute(&metric, FindAttribute(attributes, size, RTA_PRIORITY));

    auto add = [&](const i32 index, const rtattr* gateway)
    {
        SysNetworkAdapterInfo* ad = FindAdapter(adapters, index);
        if (ad && route->rtm_family == AF_INET)
            AddGateway(ad->ipv4_gateways, ad->ipv4_metric, metric, gateway);
        else if (ad && route->rtm_family == AF_INET6)
            AddGateway(ad->ipv6_gateways, ad->ipv6_metric, metric, gateway);
    };

    i32 index = 0;
    if (ReadAttribute(&index, FindAttribute(attributes, size, RTA_OIF)))
        add(index, FindAttribute(attributes, size, RTA_GATEWAY));

    //One route over several adapters
    const rtattr* multipath = FindAttribute(attributes, size, RTA_MULTIPATH);
    if (!multipath)
        return;
    int left = (int)RTA_PAYLOAD(multipath);
    for (const rtnexthop* hop = (const rtnexthop*)RTA_DATA(multipath); left >= (int)sizeof(*hop) && RTNH_OK(hop, left); hop = RTNH_NEXT(hop))
    {
        add(hop->rtnh_ifindex, FindAttribute(RTNH_DATA(hop), (int)hop->rtnh_len - (int)RTNH_LENGTH(0), RTA_GATEWAY));
        left -= (int)RTNH_ALIGN(hop->rtnh_len);
    }
}

static bool GetAdaptersFromKernel(NetAdapters& adapters)
{
    NetlinkResult result = NetlinkResult_Changed;
    for (i32 attempt = 0; attempt < 5 && result == NetlinkResult_Changed; attempt++)
    {
        adapters.clear();
        result = NetlinkGetList(RTM_GETLINK, AddAdapter, adapters);
        if (result != NetlinkResult_Error)
            result = Max(result, NetlinkGetList(RTM_GETADDR, AddAddress, adapters));
        if (result != NetlinkResult_Error)
            result = Max(result, NetlinkGetList(RTM_GETROUTE, AddRoute, adapters));
    }
    return result != NetlinkResult_Error;   //a list that changes all the time is still useful
}

#define NMCLI_READ_TIMEOUT_MS   (5 * 1000)
#define NMCLI_CHANGE_TIMEOUT_MS (120 * 1000)    //the desktop can ask for a password

//Runs nmcli without a shell, so nothing in args can be a command. Returns its exit code: 0 is success, negative means that
//nmcli is not installed or didn't answer.
static i32 RunNmcli(std::string& out, const std::vector<std::string>& args, const u64 timeout_ms)
{
    ZoneScoped;
    out.clear();
    std::vector<const char*> argv = { "nmcli" };
    for (const std::string& arg : args)
        argv.push_back(arg.c_str());
    argv.push_back(nullptr);

    SDL_Environment* environment = SDL_CreateEnvironment(true);
    SDL_SetEnvironmentVariable(environment, "LC_ALL", "C", true);   //don't translate the output
    SDL_UnsetEnvironmentVariable(environment, "LANGUAGE");
    const SDL_PropertiesID props = SDL_CreateProperties();
    SDL_SetPointerProperty(props, SDL_PROP_PROCESS_CREATE_ARGS_POINTER, argv.data());
    SDL_SetPointerProperty(props, SDL_PROP_PROCESS_CREATE_ENVIRONMENT_POINTER, environment);
    SDL_SetNumberProperty(props, SDL_PROP_PROCESS_CREATE_STDOUT_NUMBER, SDL_PROCESS_STDIO_APP);
    SDL_Process* process = SDL_CreateProcessWithProperties(props);  //its errors go to our stderr
    SDL_DestroyProperties(props);
    SDL_DestroyEnvironment(environment);
    if (!process)
        return -1;  //not installed

    SDL_IOStream* stream = SDL_GetProcessOutput(process);
    const u64 start = SDL_GetTicks();
    while (true)
    {
        char buffer[4096];
        const size_t bytes = SDL_ReadIO(stream, buffer, sizeof(buffer));
        out.append(buffer, bytes);
        if (bytes)
            continue;
        if (SDL_GetIOStatus(stream) != SDL_IO_STATUS_NOT_READY)
            break;
        if (SDL_GetTicks() - start > timeout_ms)
        {
            DebugPrint("nmcli doesn't answer");
            SDL_KillProcess(process, true);
            break;
        }
        SDL_Delay(1);
    }
    int exit_code = -1;
    SDL_WaitProcess(process, true, &exit_code);
    SDL_DestroyProcess(process);
    return exit_code;
}

static std::vector<std::string> SplitLines(const std::string& text)
{
    std::vector<std::string> r;
    for (size_t start = 0; start < text.size();)
    {
        const size_t end = Min(text.find('\n', start), text.size());
        r.push_back(text.substr(start, end - start));
        start = end + 1;
    }
    return r;
}

static void AddDns(SysNetworkAdapterInfo* ad, const char* text)
{
    SysIP4 ip4;
    SysIP6 ip6;
    if (inet_pton(AF_INET, text, &ip4) == 1)
        ad->ipv4_dns.push_back(ip4);
    else if (inet_pton(AF_INET6, text, &ip6) == 1)
        ad->ipv6_dns.push_back(ip6);
}

//"IP4.DNS[1]:192.168.0.1" to "IP4.DNS" and "192.168.0.1"
static void SplitNmcliLine(std::string& key, std::string& value, const std::string& line)
{
    const size_t colon = Min(line.find(':'), line.size());
    key = line.substr(0, Min(colon, line.find('[')));
    value = line.substr(Min(colon + 1, line.size()));
}

//DNS, DHCP and the names of the devices
static void AddNetworkManagerInfo(NetAdapters& adapters)
{
    std::string out;
    if (RunNmcli(out, { "-t", "-m", "multiline", "-f", "GENERAL,IP4,DHCP4,IP6", "device", "show" }, NMCLI_READ_TIMEOUT_MS) != 0)
        return;

    //A list of "key:value" for every device, starts with its name
    std::vector<std::string> uuids(adapters.size());    //of the connection that is active on the adapter
    SysNetworkAdapterInfo* ad = nullptr;
    std::string key, value, vendor;
    for (const std::string& line : SplitLines(out))
    {
        SplitNmcliLine(key, value, line);
        if (key == "GENERAL.DEVICE" || (key == "GENERAL.IP-IFACE" && value.size())) //modems only have the right name in the second one
        {
            ad = nullptr;
            for (SysNetworkAdapterInfo& it : adapters)
            {
                if (it.name == value)
                    ad = &it;
            }
        }
        else if (key == "GENERAL.VENDOR")
            vendor = value;
        else if (!ad || value.empty())
            continue;
        else if (key == "GENERAL.PRODUCT")
            OSConvertMultibyteToWideChar(ad->description, vendor.empty() ? value : vendor + " " + value);
        else if (key == "GENERAL.CON-UUID")
            uuids[ad - adapters.data()] = value;
        else if (key == "IP4.DNS" || key == "IP6.DNS")
            AddDns(ad, value.c_str());
        else if ((key == "IP4.DOMAIN" || key == "IP4.SEARCHES") && ad->dns_domain.empty())
            OSConvertMultibyteToWideChar(ad->dns_domain, value);
        else if (key == "DHCP4.OPTION" && value.starts_with("dhcp_server_identifier = "))
            inet_pton(AF_INET, value.c_str() + strlen("dhcp_server_identifier = "), &ad->ipv4_dhcp);
    }

    //The settings of the connections
    for (size_t i = 0; i < adapters.size(); i++)
    {
        if (uuids[i].empty())
            continue;
        if (RunNmcli(out, { "-t", "-m", "multiline", "-f", "ipv4.method,ipv4.ignore-auto-dns", "connection", "show", "uuid", uuids[i] }, NMCLI_READ_TIMEOUT_MS) < 0)
            return;
        for (const std::string& line : SplitLines(out))
        {
            SplitNmcliLine(key, value, line);
            if (key == "ipv4.method")
            {
                adapters[i].dhcpv4_enabled = value == "auto";
                adapters[i].ddns_enabled = value == "auto";
                adapters[i].ipv4_enabled = value != "disabled";
            }
            else if (key == "ipv4.ignore-auto-dns" && value == "yes")
                adapters[i].ddns_enabled = false;
        }
    }
}

//These servers are for the whole computer. They go to the adapter with the best default route.
static void AddResolvConfInfo(NetAdapters& adapters)
{
    SysNetworkAdapterInfo* best = nullptr;
    u32 best_metric = UINT32_MAX;
    for (SysNetworkAdapterInfo& ad : adapters)
    {
        if (ad.ipv4_dns.size() || ad.ipv6_dns.size())
            return;     //NetworkManager already knew them
        const u32 metric = Min(ad.ipv4_metric, ad.ipv6_metric);
        if (metric < best_metric)
        {
            best = &ad;
            best_metric = metric;
        }
    }
    if (!best)
        return;
    //systemd-resolved only writes itself (127.0.0.53) into the first file, the second one has the real servers
    for (const char* path : { "/etc/resolv.conf", "/run/systemd/resolve/resolv.conf" })
    {
        for (const std::string& line : SplitLines(ReadSystemFile(path)))
        {
            char name[256];
            if (sscanf(line.c_str(), " nameserver %255[^% \t\r]", name) == 1 && strncmp(name, "127.", 4) != 0 && strcmp(name, "::1") != 0)
                AddDns(best, name);
            else if (best->dns_domain.empty() && (sscanf(line.c_str(), " search %255s", name) == 1 || sscanf(line.c_str(), " domain %255s", name) == 1) && strcmp(name, ".") != 0)
                OSConvertMultibyteToWideChar(best->dns_domain, name);
        }
        if (best->ipv4_dns.size() || best->ipv6_dns.size())
            return;
    }
}

//Takes about 10 ms for all adapters and 10 ms for every connection of NetworkManager
bool OSGetNetworkAdapters(std::vector<SysNetworkAdapterInfo>& adapters)
{
    ZoneScoped;
    NetAdapters found;
    if (!GetAdaptersFromKernel(found))
        return false;
    for (SysNetworkAdapterInfo& ad : found)
        ad.ddns_enabled = ad.dhcpv4_enabled;
    AddNetworkManagerInfo(found);
    AddResolvConfInfo(found);
    for (SysNetworkAdapterInfo& ad : found)
    {
        if (ad.ipv4_metric == UINT32_MAX)
            ad.ipv4_metric = 0;
        if (ad.ipv6_metric == UINT32_MAX)
            ad.ipv6_metric = 0;
    }
    adapters.insert(adapters.end(), found.begin(), found.end());
    return true;
}

//Changes the connection that is active on the adapter. When NetworkManager can't use the new settings, the old ones come back.
//Can take some seconds, or longer when the desktop asks for a password.
static bool ChangeConnection(const std::string& adapter, const std::vector<std::string>& settings)
{
    ZoneScoped;
    std::string out;
    i32 result = RunNmcli(out, { "-e", "no", "-g", "GENERAL.CON-UUID", "device", "show", adapter }, NMCLI_READ_TIMEOUT_MS);
    const std::string uuid = out.substr(0, out.find('\n'));
    if (result != 0 || uuid.empty())
    {
        DebugPrint("Can't find the active connection of %s, this needs NetworkManager and nmcli", adapter.c_str());
        return false;
    }

    //never-default is the last one, because nmcli turns it off when it sets a gateway
    result = RunNmcli(out, { "-t", "-m", "multiline", "-f", "ipv4.method,ipv4.addresses,ipv4.gateway,ipv4.dns,ipv4.ignore-auto-dns,ipv4.never-default",
        "connection", "show", "uuid", uuid }, NMCLI_READ_TIMEOUT_MS);
    if (result != 0 || out.empty())
    {
        DebugPrint("Failed to read the settings of %s", adapter.c_str());
        return false;
    }
    std::vector<std::string> old_settings;
    for (const std::string& line : SplitLines(out))
    {
        std::string key, value;
        SplitNmcliLine(key, value, line);
        old_settings.insert(old_settings.end(), { key, value });
    }

    //All settings in one call: nmcli checks them together and changes nothing if one is wrong
    auto modify = [&](const std::vector<std::string>& new_settings)
    {
        std::vector<std::string> args = { "connection", "modify", "uuid", uuid };
        args.insert(args.end(), new_settings.begin(), new_settings.end());
        return RunNmcli(out, args, NMCLI_CHANGE_TIMEOUT_MS) == 0;
    };
    if (!modify(settings))
    {
        DebugPrint("NetworkManager didn't accept the new settings for %s", adapter.c_str());
        return false;
    }

    //reapply keeps the connection, but it can't do every change
    const std::vector<std::string> activate = { "-w", "60", "connection", "up", "uuid", uuid, "ifname", adapter };
    if (RunNmcli(out, { "-w", "30", "device", "reapply", adapter }, NMCLI_CHANGE_TIMEOUT_MS) == 0 || RunNmcli(out, activate, NMCLI_CHANGE_TIMEOUT_MS) == 0)
        return true;

    DebugPrint("The new settings for %s don't work, going back to the old ones", adapter.c_str());
    if (!modify(old_settings) || RunNmcli(out, activate, NMCLI_CHANGE_TIMEOUT_MS) != 0)
        DebugPrint("Failed to restore the settings of %s", adapter.c_str());
    return false;
}

//adapter_guid is SysNetworkAdapterInfo::name, like "eth0"
bool OSSetNetAdapterIP(const std::string& adapter_guid, const SysNetAdapterConfig& adapter, const SysNetAdapterConfig& src_adapter)
{
    UNUSED(src_adapter);
    VALIDATE_V(adapter_guid.size(), false);
    if (adapter.dhcp_enabled)
        return ChangeConnection(adapter_guid, { "ipv4.method", "auto", "ipv4.addresses", "", "ipv4.gateway", "" });

    VALIDATE_V(adapter.ip.ip.IsValid() && adapter.ip.subnet.IsValid(), false);
    //A mask like 255.225.255.0 has holes, it would become another subnet
    if (adapter.ip.subnet.GetLength() + std::countr_zero(adapter.ip.subnet.mask) != 32)
    {
        DebugPrint("%s is not a subnet mask", adapter.ip.subnet.ToIP4().ToString().c_str());
        return false;
    }
    const std::string address = ::ToString("%s/%i", adapter.ip.ip.ToString().c_str(), adapter.ip.subnet.GetLength());
    return ChangeConnection(adapter_guid, { "ipv4.method", "manual", "ipv4.addresses", address, "ipv4.gateway", adapter.gateway.ToString() });
}

bool OSSetNetAdapterDNS(const std::string& adapter_guid, const SysNetAdapterConfig& adapter, const SysNetAdapterConfig& src_adapter)
{
    UNUSED(src_adapter);
    VALIDATE_V(adapter_guid.size(), false);
    if (adapter.ddns_enabled)
    {
        if (!adapter.dhcp_enabled)
        {
            DebugPrint("The DNS servers of %s can only be automatic with DHCP", adapter_guid.c_str());
            return false;
        }
        return ChangeConnection(adapter_guid, { "ipv4.dns", "", "ipv4.ignore-auto-dns", "no" });
    }

    std::string servers;
    for (const SysIP4& dns : adapter.dns)
    {
        if (dns.IsValid())
            servers += (servers.size() ? "," : "") + dns.ToString();
    }
    VALIDATE_V(servers.size(), false);
    return ChangeConnection(adapter_guid, { "ipv4.dns", servers, "ipv4.ignore-auto-dns", "yes" });
}

//========================
//         ASSERT
//========================

#if defined(FEATURE_CUSTOM_ASSERT) && !defined(NDEBUG)

struct AssertRecord {
    const char* file;   //from __FILE__, the pointer is always the same
    int line;
    int hit_counter;
    bool ignored;
};

static std::mutex s_assert_mutex;
static std::vector<AssertRecord> s_assert_records;

void OsAssert(bool expr, const char* message, const char* file, int line)
{
    if (expr)
        return;
    fprintf(stderr, "Assertion failed: %s, %s(%i)\n", message, file, line);

    //One window at a time. An assert that fails inside of the window is only printed.
    static thread_local bool s_showing_window = false;
    if (s_showing_window)
        return;
    std::lock_guard<std::mutex> lock(s_assert_mutex);
    s_showing_window = true;
    Defer { s_showing_window = false; };

    AssertRecord* record = nullptr;
    for (AssertRecord& it : s_assert_records)
    {
        if (it.file == file && it.line == line)
            record = &it;
    }
    if (!record)
    {
        s_assert_records.push_back({ file, line, 0, false });
        record = &s_assert_records.back();
    }
    record->hit_counter++;
    if (record->ignored)
        return;

    char text[2048];
    Sprintf(text, sizeof(text), "%s\n\n%s(%i)\nThis has been hit %i time%s.", message, file, line, record->hit_counter, record->hit_counter == 1 ? "" : "s");

    enum { Button_Abort, Button_Break, Button_Continue, Button_Ignore };
    const SDL_MessageBoxButtonData buttons[] = {
        { SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT,  Button_Break,       "Break into debugger" },
        { SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT,  Button_Continue,    "Continue" },
        { 0,                                        Button_Ignore,      "Always ignore" },
        { 0,                                        Button_Abort,       "Abort" },
    };
    SDL_MessageBoxData box = {};
    box.flags = SDL_MESSAGEBOX_WARNING | SDL_MESSAGEBOX_BUTTONS_LEFT_TO_RIGHT;
    box.title = "Assertion Failed";
    box.message = text;
    box.numbuttons = arrsize(buttons);
    box.buttons = buttons;

    int button = Button_Continue;   //doesn't change when the window is closed
    if (!SDL_ShowMessageBox(&box, &button))
        button = Button_Abort;      //nobody can answer
    switch (button)
    {
    case Button_Break:      raise(SIGTRAP);             break;
    case Button_Ignore:     record->ignored = true;     break;
    case Button_Abort:      abort();
    default:                break;
    }
}

#else

void OsAssert(bool expr, const char* message, const char* file, int line)
{
    UNUSED(message);
    UNUSED(file);
    UNUSED(line);
    ASSERT(expr);
}

#endif

//========================
//       RESOURCES
//========================

//Linux programs have no resources like an .exe has. The app has a list of files instead: resources/ResourceLinux.cpp
void* OSGetDataFromResource(i32* out_size, const i32 resource_id)
{
    const ArrayView<const u8> data = LinuxGetResource(resource_id);
    if (out_size)
        *out_size = (i32)data.count;
    VALIDATE_VM(data.data, nullptr, LogLevel_Error, "There is no resource %i in ResourceLinux.cpp", resource_id);
    return (void*)data.data;
}

//The desktop takes the icon from a .desktop file, the program can't have one inside. The window gets its icon from SDL.
bool OSHasExeIcon()
{
    return false;
}

//========================
//         MEMORY
//========================

u64 OSGetPageSize()
{
    static const u64 size = (u64)sysconf(_SC_PAGESIZE);
    return size;
}

//No LOG() here: it needs memory itself

//Only takes addresses, reading or writing crashes until OSCommitMemory()
void* OSReserveMemory(u64 bytes)
{
    void* data = mmap(nullptr, bytes, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (data == MAP_FAILED)
    {
        DebugPrint("mmap of %llu bytes failed: %s", (unsigned long long)bytes, strerror(errno));
        FAIL;
        return nullptr;
    }
    return data;
}

//Whole pages, like VirtualAlloc: every page that has one of the bytes. New pages are zero, pages that were committed before keep their data.
bool OSCommitMemory(void* p, u64 bytes)
{
    const u64 mask = OSGetPageSize() - 1;
    const u64 begin = (u64)p & ~mask;
    const u64 end = ((u64)p + bytes + mask) & ~mask;
    if (mprotect((void*)begin, end - begin, PROT_READ | PROT_WRITE) != 0)
    {
        DebugPrint("mprotect of %llu bytes failed: %s", (unsigned long long)bytes, strerror(errno));
        FAIL;
        return false;
    }
    return true;
}

//Unlike VirtualFree this needs the size of the reservation
bool OSFreeMemory(void* p, u64 bytes)
{
    if (munmap(p, bytes) != 0)
    {
        DebugPrint("munmap of %llu bytes failed: %s", (unsigned long long)bytes, strerror(errno));
        FAIL;
        return false;
    }
    return true;
}

//========================
//          GUID
//========================

//Random UUID (version 4). The bits are where Guid::ToString() prints them, that is not the memory layout of a Windows GUID.
Guid OSNewGuid()
{
    Guid id = {};
    if (getentropy(&id, sizeof(id)) != 0)
    {
        LOG(LogLevel_Error, "getentropy failed: %s", strerror(errno));
        FAIL;
        return {};
    }
    id.b = (id.b & 0xFFFF0FFF) | 0x00004000;    //version 4
    id.c = (id.c & 0x3FFFFFFF) | 0x80000000;    //variant 1
    return id;
}
