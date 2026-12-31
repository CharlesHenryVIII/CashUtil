#include "CashRendering.h"
#include "CashDebug.h"
#include "CashSystem.h"
#include "CashOS.h"
#include "resource.h"
#include "CashArray.h"
#include "CashLog.h"
#include "CashConsole.h"

#define STB_IMAGE_IMPLEMENTATION
#include "stb/stb_image.h"
#include "ImGui/backends/imgui_impl_sdl3.h"
//#define SOKOL_IMPL //Already defined in CashOsWindows.cpp
#ifdef WIN32
#define SOKOL_D3D11
#elif defined(LINUX)
#define SOKOL_VULKAN
#elif defined(MACOS)
#define SOKOL_METAL
#else
#error Add support for other OS
#endif

#define SOKOL_IMGUI_IMPL
#include "sokol/sokol_gfx.h"
#include "sokol/util/sokol_imgui.h"
#define SOKOL_SHDC_IMPL
#include "CashUtil/include/Shaders/Blit2D.h"

#ifdef TRACY_ENABLE
#include "TracyC.h"
#include <unordered_set>
#endif

Renderer gfx;

struct VertexData {
    sg_vertex_layout_state state = {};
    sg_shader_vertex_attr attr[SG_MAX_VERTEX_ATTRIBUTES] = {};
    VertexParams params[SG_MAX_VERTEX_ATTRIBUTES] = {};
    i32 count = 0;
};


static struct GfxDevice {
    StaticIdArray<VertexData, 256> vertex_layouts;
    sg_pass_action pass_action = {};
    sg_pipeline final_render_pipeline = {};
    sg_sampler final_render_sampler = {};
} s_gfx;

struct GfxTexture;
struct GfxSampler;
struct GfxGpuBuffer;
struct GfxShader;
struct GfxPipeline;
//struct GfxDrawCall;
void RenderDrawCalls();

//========================
//        Utility
//========================

constexpr sg_backend ToSokol(CashRenderBackend d)
{
    switch (d)
    {
    case CashRenderBackend_Glcore:          return SG_BACKEND_GLCORE;
    case CashRenderBackend_Gles3:           return SG_BACKEND_GLES3;
    case CashRenderBackend_D3D11:           return SG_BACKEND_D3D11;
    case CashRenderBackend_Metal_Ios:       return SG_BACKEND_METAL_IOS;
    case CashRenderBackend_Metal_Macos:     return SG_BACKEND_METAL_MACOS;
    case CashRenderBackend_Metal_Simulator: return SG_BACKEND_METAL_SIMULATOR;
    case CashRenderBackend_WGpu:            return SG_BACKEND_WGPU;
    case CashRenderBackend_Vulkan:          return SG_BACKEND_VULKAN;
    case CashRenderBackend_Count:           [[fallthrough]];
    default: FAIL;                          return SG_BACKEND_DUMMY;
    }
}

sg_color ToSokol(Color color)
{
    sg_color r = {
        .r = color.r,
        .g = color.g,
        .b = color.b,
        .a = color.a,
    };
    return r;
}

void SgLogFunc(
        const char* tag,                // always "sg"
        uint32_t log_level,             // 0=panic, 1=error, 2=warning, 3=info
        uint32_t log_item_id,           // SG_LOGITEM_*
        const char* message_or_null,    // a message string, may be nullptr in release mode
        uint32_t line_nr,               // line number in sokol_gfx.h
        const char* filename_or_null,   // source filename, may be nullptr in release mode
        void* user_data
)
{
    ASSERT(user_data == nullptr);
    const char* log_level_s;
    LogLevel log_level_e;
    switch (log_level)
    {
    case 0:
        log_level_s = "PANIC";
        log_level_e = LogLevel_Error;
        break;
    case 1:
        log_level_s = "ERROR";
        log_level_e = LogLevel_Error;
        break;
    case 2:
        log_level_s = "Warning";
        log_level_e = LogLevel_Warning;
        break;
    case 3:
        log_level_s = "Info";
        log_level_e = LogLevel_Info;
        break;
    default:
        log_level_s = "UNKNOWN LOG LEVEL";
        log_level_e = LogLevel_Error;
        break;
    }

    LOG(log_level_e, "%s %s(%u) SG_LOGITEM_%u: %s",
        log_level_s,
        filename_or_null ? filename_or_null : "Unknown File",
        line_nr,
        log_item_id,
        message_or_null ? message_or_null : "(No Message)");
    if (log_level == 0)
    {
        FAIL;
        abort(); //sokol can't continue after a panic
    }
}









//========================
//      Vertex Data
//========================

constexpr sg_vertex_format ToSokol(VertexFormat d)
{
    switch (d)
    {
        case VertexFormat_Float:    return SG_VERTEXFORMAT_FLOAT;
        case VertexFormat_Float2:   return SG_VERTEXFORMAT_FLOAT2;
        case VertexFormat_Float3:   return SG_VERTEXFORMAT_FLOAT3;
        case VertexFormat_Float4:   return SG_VERTEXFORMAT_FLOAT4;
        case VertexFormat_Int:      return SG_VERTEXFORMAT_INT;
        case VertexFormat_Int2:     return SG_VERTEXFORMAT_INT2;
        case VertexFormat_Int3:     return SG_VERTEXFORMAT_INT3;
        case VertexFormat_Int4:     return SG_VERTEXFORMAT_INT4;
        case VertexFormat_UInt:     return SG_VERTEXFORMAT_UINT;
        case VertexFormat_UInt2:    return SG_VERTEXFORMAT_UINT2;
        case VertexFormat_UInt3:    return SG_VERTEXFORMAT_UINT3;
        case VertexFormat_UInt4:    return SG_VERTEXFORMAT_UINT4;
        case VertexFormat_Byte4:    return SG_VERTEXFORMAT_BYTE4;
        case VertexFormat_Byte4N:   return SG_VERTEXFORMAT_BYTE4N;
        case VertexFormat_UByte4:   return SG_VERTEXFORMAT_UBYTE4;
        case VertexFormat_UByte4N:  return SG_VERTEXFORMAT_UBYTE4N;
        case VertexFormat_Short2:   return SG_VERTEXFORMAT_SHORT2;
        case VertexFormat_Short2N:  return SG_VERTEXFORMAT_SHORT2N;
        case VertexFormat_UShort2:  return SG_VERTEXFORMAT_USHORT2;
        case VertexFormat_UShort2N: return SG_VERTEXFORMAT_USHORT2N;
        case VertexFormat_Short4:   return SG_VERTEXFORMAT_SHORT4;
        case VertexFormat_Short4N:  return SG_VERTEXFORMAT_SHORT4N;
        case VertexFormat_UShort4:  return SG_VERTEXFORMAT_USHORT4;
        case VertexFormat_UShort4N: return SG_VERTEXFORMAT_USHORT4N;
        case VertexFormat_Int10_N2: return SG_VERTEXFORMAT_INT10_N2;
        case VertexFormat_UInt10_N2:return SG_VERTEXFORMAT_UINT10_N2;
        case VertexFormat_Half2:    return SG_VERTEXFORMAT_HALF2;
        case VertexFormat_Half4:    return SG_VERTEXFORMAT_HALF4;
        case VertexFormat_Invalid:  [[fallthrough]];
        case VertexFormat_Count:    [[fallthrough]];
        default: FAIL;              return SG_VERTEXFORMAT_INVALID;
    }
}

static const char* s_vertex_semantic_strings[VertexSemantic_Count] = {
    "BINORMAL",
    "BLENDINDICES",
    "BLENDWEIGHT",
    "COLOR",
    "NORMAL",
    "POSITION",
    "POSITIONT",
    "PSIZE",
    "TANGENT",
    "TEXCOORD",
};

sg_vertex_step ToSokol(const VertexStep a)
{
    switch (a)
    {
        case VertexStep_Vertex: return SG_VERTEXSTEP_PER_VERTEX;
        case VertexStep_Instance: return SG_VERTEXSTEP_PER_INSTANCE;
        default: FAIL; return _SG_VERTEXSTEP_DEFAULT;
    }
}

VertexID CreateVertexLayout(ArrayView<VertexParams> vertex_layout)
{
    VALIDATE_V(vertex_layout.count <= SG_MAX_VERTEX_ATTRIBUTES, VertexID());
    VALIDATE_V(vertex_layout.count, VertexID());

    VertexData* _d = s_gfx.vertex_layouts.New();
    VALIDATE_V(_d, VertexID());
    VertexData& d = *_d;

    for (i32 i = 0; i < vertex_layout.count; i++)
    {
        const VertexParams& p = vertex_layout[i];
        sg_vertex_attr_state&           s = d.state.attrs[p.vertex_index];
        sg_vertex_buffer_layout_state&  b = d.state.buffers[p.buffer_index];
        sg_shader_vertex_attr&          a = d.attr[p.vertex_index];

        ++d.count;
        d.params[i] = p;
        s.buffer_index = p.buffer_index;
        s.offset = p.offset;
        s.format = ToSokol(p.format);

        b.stride = 0;
        b.step_func = ToSokol(p.vertex_step);
        b.step_rate = p.vertex_step_rate;

        switch (s.format)
        {
        case SG_VERTEXFORMAT_HALF2:FAIL; [[fallthrough]];//is this correct?
        case SG_VERTEXFORMAT_HALF4:FAIL; a.base_type = SG_SHADERATTRBASETYPE_UNDEFINED; break;//is this correct?

        case SG_VERTEXFORMAT_FLOAT:     [[fallthrough]];
        case SG_VERTEXFORMAT_FLOAT2:    [[fallthrough]];
        case SG_VERTEXFORMAT_FLOAT3:    [[fallthrough]];
        case SG_VERTEXFORMAT_FLOAT4:    a.base_type = SG_SHADERATTRBASETYPE_FLOAT; break;

        case SG_VERTEXFORMAT_INT:       [[fallthrough]];
        case SG_VERTEXFORMAT_INT2:      [[fallthrough]];
        case SG_VERTEXFORMAT_INT3:      [[fallthrough]];
        case SG_VERTEXFORMAT_INT4:      [[fallthrough]];
        case SG_VERTEXFORMAT_BYTE4:     [[fallthrough]];
        case SG_VERTEXFORMAT_BYTE4N:    [[fallthrough]];
        case SG_VERTEXFORMAT_SHORT2:    [[fallthrough]];
        case SG_VERTEXFORMAT_SHORT2N:   [[fallthrough]];
        case SG_VERTEXFORMAT_SHORT4:    [[fallthrough]];
        case SG_VERTEXFORMAT_SHORT4N:   [[fallthrough]];
        case SG_VERTEXFORMAT_INT10_N2:  a.base_type = SG_SHADERATTRBASETYPE_SINT; break;

        case SG_VERTEXFORMAT_UINT:      [[fallthrough]];
        case SG_VERTEXFORMAT_UINT2:     [[fallthrough]];
        case SG_VERTEXFORMAT_UINT3:     [[fallthrough]];
        case SG_VERTEXFORMAT_UINT4:     [[fallthrough]];
        case SG_VERTEXFORMAT_UBYTE4:    [[fallthrough]];
        case SG_VERTEXFORMAT_UBYTE4N:   [[fallthrough]];
        case SG_VERTEXFORMAT_USHORT2:   [[fallthrough]];
        case SG_VERTEXFORMAT_USHORT2N:  [[fallthrough]];
        case SG_VERTEXFORMAT_USHORT4:   [[fallthrough]];
        case SG_VERTEXFORMAT_USHORT4N:  [[fallthrough]];
        case SG_VERTEXFORMAT_UINT10_N2: a.base_type = SG_SHADERATTRBASETYPE_UINT; break;

        default: FAIL;                  a.base_type = SG_SHADERATTRBASETYPE_UNDEFINED; break;
        }

        //d.attr.glsl_name
        a.hlsl_sem_name = s_vertex_semantic_strings[p.semantic];
        a.hlsl_sem_index = p.semantic_index;
    }

    return s_gfx.vertex_layouts.IdOf(&d);
}

bool DeleteVertexLayout(VertexID id)
{
    return s_gfx.vertex_layouts.Erase(id);
}








//========================
//        Texture
//========================

struct GfxTexture {
    sg_image image = {};
    sg_image_desc image_desc = {};
    //SRV (Shader Resource View)
    sg_view read_view = {};
    sg_view_desc read_view_desc = {};
    //RTV (Render Target View)
    sg_view write_view = {};
    sg_view_desc write_view_desc = {};
    TextureParams params;
};
IdArray<GfxTexture> s_textures;
GfxTexture* GetTexture(TextureID id)
{
    if (!id.IsValid())
        return nullptr;
    GfxTexture* a = s_textures.Get(id);
    VALIDATE_VM(a, a, LogLevel_Error, "s_textures.Get() couldn't find id: %i:%i", id.index, id.generation);
    return a;
}

constexpr sg_image_type ToSokol(TextureDimension d)
{
    switch (d)
    {
        case TextureDimension_2D:       return SG_IMAGETYPE_2D;
        case TextureDimension_3D:       return SG_IMAGETYPE_3D;
        case TextureDimension_CUBE:     return SG_IMAGETYPE_CUBE;
        case TextureDimension_ARRAY:    return SG_IMAGETYPE_ARRAY;
        case TextureDimension_Invalid:  [[fallthrough]];
        case TextureDimension_Count:    [[fallthrough]];
        default: FAIL;                  return _SG_IMAGETYPE_DEFAULT;
    }
}

constexpr sg_pixel_format ToSokol(const TextureFormat f)
{
    switch (f)
    {
        case TextureFormat_UNKNOWN:             return SG_PIXELFORMAT_NONE;
        case TextureFormat_RGBA32_FLOAT:        return SG_PIXELFORMAT_RGBA32F;
        case TextureFormat_RGBA32_UINT:         return SG_PIXELFORMAT_RGBA32UI;
        case TextureFormat_RG32_FLOAT:          return SG_PIXELFORMAT_RG32F;
        case TextureFormat_RGBA16_FLOAT:        return SG_PIXELFORMAT_RGBA16F;
        case TextureFormat_RGBA16_UINT:         return SG_PIXELFORMAT_RGBA16UI;
        case TextureFormat_RG11B10_FLOAT:       return SG_PIXELFORMAT_RG11B10F;
        case TextureFormat_R32_FLOAT:           return SG_PIXELFORMAT_R32F;
        case TextureFormat_RGBA8_UNORM:         return SG_PIXELFORMAT_RGBA8;
        case TextureFormat_RGBA8_UNORM_SRGB:    return SG_PIXELFORMAT_SRGB8A8;
        case TextureFormat_RGBA8_UINT:          return SG_PIXELFORMAT_RGBA8UI;
        case TextureFormat_RG8_UINT:            return SG_PIXELFORMAT_RG8UI;
        case TextureFormat_R8_UNORM:            return SG_PIXELFORMAT_R8;
        case TextureFormat_R8_UINT:             return SG_PIXELFORMAT_R8UI;
        case TextureFormat_R8_SNORM:            return SG_PIXELFORMAT_R8SN;
        case TextureFormat_Depth:               return SG_PIXELFORMAT_DEPTH;
        case TextureFormat_DepthStencil:        return SG_PIXELFORMAT_DEPTH_STENCIL;
        case TextureFormat_Count: [[fallthrough]];
        default: FAIL;                  return _SG_PIXELFORMAT_DEFAULT;
    }
}

bool DeleteSokolTexture(GfxTexture* tex)
{
    ZoneScoped;
    VALIDATE_V(tex, false);
    if (tex->image.id != SG_INVALID_ID)
        sg_destroy_image(tex->image);
    if (tex->read_view.id != SG_INVALID_ID)
        sg_destroy_view(tex->read_view);
    if (tex->write_view.id != SG_INVALID_ID)
        sg_destroy_view(tex->write_view);
    tex->image = {};
    tex->read_view = {};
    tex->write_view = {};
    return true;
}

bool UpdateTextureInternal(GfxTexture* tex)
{
    ZoneScoped;
    VALIDATE_VM(tex, false, LogLevel_Error, "Tried to resize invalid texture");

    tex->image = sg_make_image(&tex->image_desc);
    VALIDATE_VM(tex->image.id != SG_INVALID_ID, false, LogLevel_Error, "Failed to create texture: %s", tex->params.name.data);

    const char* read_view_name = ArenaPush(&g_arena, "%s Read View", tex->params.name.data);
    tex->read_view_desc.label = read_view_name;
    const char* write_view_name = ArenaPush(&g_arena, "%s Write View", tex->params.name.data);

    //========
    //  View
    //========

    tex->read_view_desc.texture.image = tex->image;
    tex->read_view = sg_make_view(&tex->read_view_desc);
    VALIDATE_VM(tex->read_view.id != SG_INVALID_ID, false, LogLevel_Error, "Failed to create read view for texture: %s", tex->params.name.data);

    switch (tex->params.type)
    {
    case TextureType_Texture:
    {
        //tex->view_desc.texture.image = tex->image;
        ////do I need these??
        //tex->view_desc.texture.mip_levels = { 0, max_mips }; //Starting mip level are hard coded
        //tex->view_desc.texture.slices = { 0, tex->image_desc.num_slices }; //Starting slice is hard coded
        break;
    }
    case TextureFlag_ColorTarget:
    {
        //color target
        tex->write_view_desc.color_attachment.image = tex->image;
        tex->write_view_desc.label = write_view_name;
        tex->write_view = sg_make_view(&tex->write_view_desc);
        VALIDATE_VM(tex->write_view.id != SG_INVALID_ID, false, LogLevel_Error, "Failed to create write view for color texture: %s", tex->params.name.data);
        break;
    }
    case TextureFlag_DepthStencil:
    {
        //depth target
        tex->write_view_desc.depth_stencil_attachment.image = tex->image;
        tex->write_view_desc.label = write_view_name;
        tex->write_view = sg_make_view(&tex->write_view_desc);
        VALIDATE_VM(tex->write_view.id != SG_INVALID_ID, false, LogLevel_Error, "Failed to create write view for depth texture: %s", tex->params.name.data);
        break;
    }
    //tex->view_desc.storage_buffer; //Unorderd Access View equivilent for Computer Shaders I think
    //tex->view_desc.storage_image;  //Unorderd Access View equivilent for Computer Shaders I think
    //tex->view_desc.resolve_attachment; //For resolving MSAA... Do I even need these??
    case TextureType_Invalid:       [[fallthrough]];
    case TextureType_Count:         [[fallthrough]];
    default: FAIL; break;
    }
    return true;
}

void TextureResize(TextureID id, Vec3I new_size)
{
    ZoneScoped;
    VALIDATE_M(id.IsValid(), LogLevel_Error, "Tried to resize invalid texture");
    GfxTexture* tex = GetTexture(id);
    VALIDATE_M(tex, LogLevel_Error, "Tried to resize invalid texture");

    if (tex->params.dimension == TextureDimension_2D)
        new_size.z = 1;
    VALIDATE_M(new_size.x > 0 && new_size.y > 0 && new_size.z > 0, LogLevel_Error, "Tried to resize texture %s to %ix%ix%i", tex->params.name.data, new_size.x, new_size.y, new_size.z);

    tex->params.size = new_size;
    tex->image_desc.width = new_size.x;
    tex->image_desc.height = new_size.y;
    tex->image_desc.num_slices = new_size.z;
    DeleteSokolTexture(tex);
    UpdateTextureInternal(tex);
}

TextureID CreateTextureAndUpload(const char* name, const TextureParams& tp, ArrayView<u8> data)
{
    ArrayView<u8> arr[CASH_GFX_MAX_MIPS] = {};
    arr[0] = data;
    return CreateTextureAndUpload(name, tp, arr);
}
TextureID CreateTextureAndUpload(const char* name, const TextureParams& tp, ArrayView<u8> data[CASH_GFX_MAX_MIPS])
{
    ZoneScoped;
    VALIDATE_VM(tp.format != TextureFormat_UNKNOWN, {}, LogLevel_Error, "Texture '%s' has no format", name ? name : "");
    const i32 mip_count = Clamp<i32>(tp.mip_count, 1, CASH_GFX_MAX_MIPS);
    const bool has_data = data && data[0].data;
    for (i32 i = 1; has_data && i < mip_count; i++)
        VALIDATE_VM(data[i].data, {}, LogLevel_Error, "Texture '%s' has no pixels for mip %i", name ? name : "", i);
    GfxTexture* tex = s_textures.New();
    VALIDATE_V(tex, {});

    TextureParams& p = tex->params;
    p = tp;
    if (name)
        p.name = name;
    //const bool color_target = FlagIntersects(p.flags, TextureFlag_ColorTarget);
    //const bool depth_stencil = FlagIntersects(p.flags, TextureFlag_DepthStencil);
    //VALIDATE_V(color_target != depth_stencil, false);

    //========
    //  Image
    //========

    tex->image_desc.type = ToSokol(p.dimension);
    switch (p.update)
    {
    case TextureUpdateType_Immutable:                                                       break;
    case TextureUpdateType_Dynamic:     tex->image_desc.usage.copy_dst              = true; break;
    case TextureUpdateType_StreamUpdate:tex->image_desc.usage.write_transient       = true; break;
    case TextureUpdateType_Count:                                               [[fallthrough]];
    default: FAIL;                                                                          break;
    }

    switch (p.type)
    {
    case TextureType_Texture:                                                               break;
    case TextureFlag_ColorTarget:   tex->image_desc.usage.color_attachment          = true; break;
    case TextureFlag_DepthStencil:  tex->image_desc.usage.depth_stencil_attachment  = true; break;
    case TextureType_Invalid:                                                   [[fallthrough]];
    case TextureType_Count:                                                     [[fallthrough]];
    default: FAIL;                                                                          break;
    }
    //unused:
    tex->image_desc.usage.storage_image       = false; //only needed for compute shaders?
    tex->image_desc.usage.resolve_attachment  = false; //enabl if this is the target of a render who will be resolving an MSAA texture/buffer
    tex->image_desc.usage.write_unsealed      = false; //Unused right now

    tex->image_desc.width = p.size.x;
    tex->image_desc.height = p.size.y;
    if (p.dimension == TextureDimension_2D)
    {
        ASSERT(p.size.z == 1 || p.size.z == 0);
        p.size.z = 1;
    }
    tex->image_desc.num_slices = p.size.z;
    tex->image_desc.num_mipmaps = mip_count;
    tex->image_desc.pixel_format = ToSokol(p.format);
    tex->image_desc.sample_count = p.msaa_samples;

    std::vector<u8> all_mips;   //has to live until the image is created
    if (has_data)
    {
        tex->image_desc.data = { data[0].data, data[0].Bytes() };
        if (mip_count > 1)
        {
            //sokol wants all mips in one block, starting with the largest
            for (i32 i = 0; i < mip_count; i++)
                all_mips.insert(all_mips.end(), data[i].begin(), data[i].end());
            tex->image_desc.data = { all_mips.data(), all_mips.size() };
        }
    }

    tex->image_desc.label = tex->params.name.data;

    switch (tex->params.type)
    {
    case TextureType_Texture: break;
    case TextureFlag_ColorTarget:
    {
        //color target
        tex->write_view_desc.color_attachment.image = tex->image;
        tex->write_view_desc.color_attachment.mip_level = 0;
        tex->write_view_desc.color_attachment.slice = 0;
        break;
    }
    case TextureFlag_DepthStencil:
    {
        //depth target
        tex->write_view_desc.depth_stencil_attachment.image = tex->image;
        tex->write_view_desc.depth_stencil_attachment.mip_level = 0;
        tex->write_view_desc.depth_stencil_attachment.slice = 0;
        break;
    }
    //tex->view_desc.storage_buffer; //Unorderd Access View equivilent for Computer Shaders I think
    //tex->view_desc.storage_image;  //Unorderd Access View equivilent for Computer Shaders I think
    //tex->view_desc.resolve_attachment; //For resolving MSAA... Do I even need these??
    case TextureType_Invalid:   [[fallthrough]];
    case TextureType_Count:     [[fallthrough]];
    default: FAIL; break;
    }
    const bool created = UpdateTextureInternal(tex);
    tex->image_desc.data = {};  //the pixels belong to the caller and can be gone when the texture is resized
    if (!created)
    {
        DeleteSokolTexture(tex);
        s_textures.Erase(tex);
        return {};
    }
    return s_textures.IdOf(tex);
}

void DeleteTexture(TextureID& id)
{
    ZoneScoped;
    GfxTexture* tex = GetTexture(id);
    VALIDATE(tex);
    DEBUG_LOG("GPU Texture deleted '%s': %u\n", tex->params.name.data, tex->image.id);
    DeleteSokolTexture(tex);
    s_textures.Erase(id);
    id = {};
}





//========================
//       Sampler
//========================

struct GfxSampler {
    sg_sampler sampler;
    sg_sampler_desc sampler_desc = {};
    SamplerParams params;
};
IdArray<GfxSampler> s_samplers;
GfxSampler* GetSampler(SamplerID id)
{
    if (!id.IsValid())
        return nullptr;
    GfxSampler* a = s_samplers.Get(id);
    VALIDATE_VM(a, a, LogLevel_Error, "s_samplers.Get() couldn't find id: %i:%i", id.index, id.generation);
    return a;
}

constexpr sg_wrap ToSokol(const SamplerWrap a)
{
    switch (a)
    {
        case SamplerWrap_Repeat:            return SG_WRAP_REPEAT;
        case SamplerWrap_ClampToEdge:       return SG_WRAP_CLAMP_TO_EDGE;
        case SamplerWrap_ClampToBorder:     return SG_WRAP_CLAMP_TO_BORDER;
        case SamplerWrap_Mirrored_Repeat:   return SG_WRAP_MIRRORED_REPEAT;
        case SamplerWrap_Count: [[fallthrough]];
        default: FAIL;                      return _SG_WRAP_DEFAULT;
    }
}

constexpr sg_filter ToSokol(const SamplerFilter a)
{
    switch (a)
    {
        case SamplerFilter_Nearest: return SG_FILTER_NEAREST;
        case SamplerFilter_Linear:  return SG_FILTER_LINEAR;
        case SamplerFilter_Count: [[fallthrough]];
        default: FAIL;              return _SG_FILTER_DEFAULT;
    }
}

constexpr sg_border_color ToSokol(const SamplerBorderColor a)
{
    switch (a)
    {
        case SamplerBorderColor_TransparentBlack:   return SG_BORDERCOLOR_TRANSPARENT_BLACK;
        case SamplerBorderColor_OpaqueBlack:        return SG_BORDERCOLOR_OPAQUE_BLACK;
        case SamplerBorderColor_OpaqueWhite:        return SG_BORDERCOLOR_OPAQUE_WHITE;
        case SamplerBorderColor_Count: [[fallthrough]];
        default: FAIL;                              return _SG_BORDERCOLOR_DEFAULT;
    }
}

constexpr sg_compare_func ToSokol(const GpuCompareFunc a)
{
    switch (a)
    {
        case GpuCompareFunc_Never:          return SG_COMPAREFUNC_NEVER;
        case GpuCompareFunc_Less:           return SG_COMPAREFUNC_LESS;
        case GpuCompareFunc_Equal:          return SG_COMPAREFUNC_EQUAL;
        case GpuCompareFunc_Less_equal:     return SG_COMPAREFUNC_LESS_EQUAL;
        case GpuCompareFunc_Greater:        return SG_COMPAREFUNC_GREATER;
        case GpuCompareFunc_Not_equal:      return SG_COMPAREFUNC_NOT_EQUAL;
        case GpuCompareFunc_Greater_equal:  return SG_COMPAREFUNC_GREATER_EQUAL;
        case GpuCompareFunc_Always:         return SG_COMPAREFUNC_ALWAYS;
        case GpuCompareFunc_Count: [[fallthrough]];
        default: FAIL;                          return _SG_COMPAREFUNC_DEFAULT;
    }
}


SamplerID CreateSampler(const SamplerParams& params)
{
    ZoneScoped;
    GfxSampler* sam = s_samplers.New();
    VALIDATE_V(sam, {});

    SamplerParams& p = sam->params;
    p = params;

    sam->sampler_desc.min_filter    = ToSokol(p.min_filter);
    sam->sampler_desc.mag_filter    = ToSokol(p.mag_filter);
    sam->sampler_desc.mipmap_filter = ToSokol(p.mipmap_filter);
    sam->sampler_desc.wrap_u        = ToSokol(p.wrap_u);
    sam->sampler_desc.wrap_v        = ToSokol(p.wrap_v);
    sam->sampler_desc.wrap_w        = ToSokol(p.wrap_w);
    sam->sampler_desc.min_lod       = p.min_lod;
    sam->sampler_desc.max_lod       = p.max_lod;
    sam->sampler_desc.border_color  = ToSokol(p.border_color);
    sam->sampler_desc.compare       = ToSokol(p.compare_func);
    sam->sampler_desc.max_anisotropy = p.max_anisotropy;
    sam->sampler_desc.label = p.name.data;

    sam->sampler = sg_make_sampler(&sam->sampler_desc);
    return s_samplers.IdOf(sam);
}

void DeleteSampler(SamplerID& id)
{
    ZoneScoped;
    GfxSampler* sam = GetSampler(id);
    VALIDATE(sam);
    DEBUG_LOG("GPU Sampler deleted '%s': %u\n", sam->params.name.data, sam->sampler.id);
    sg_destroy_sampler(sam->sampler);
    s_samplers.Erase(id);
    id = {};
}





//========================
//       GpuBuffer
//========================

struct GfxGpuBuffer
{
    sg_buffer buffer;
    GpuBufferParams params;
};
IdArray<GfxGpuBuffer> s_buffers;
GfxGpuBuffer* GetGpuBuffer(GpuBufferID id)
{
    if (!id.IsValid())
        return nullptr;
    GfxGpuBuffer* a = s_buffers.Get(id);
    VALIDATE_VM(a, a, LogLevel_Error, "s_buffers.Get() couldn't find id: %i:%i", id.index, id.generation);
    return a;
}

GpuBufferID CreateGpuBuffer(const GpuBufferParams& params)
{
    ZoneScoped;
    GfxGpuBuffer* buf = s_buffers.New();
    VALIDATE_V(buf, {});

    buf->params = params;
    buf->buffer = sg_alloc_buffer();

    return s_buffers.IdOf(buf);
}

void DeleteGpuBuffer(GpuBufferID& id)
{
    ZoneScoped;
    GfxGpuBuffer* buf = GetGpuBuffer(id);
    VALIDATE(buf);
    DEBUG_LOG("GPU Buffer deleted '%s': %u\n", buf->params.name.data, buf->buffer.id);
    sg_destroy_buffer(buf->buffer);
    s_buffers.Erase(id);
    id = {};
}

void GpuBufferUpload(GpuBufferID id, const void* data, const size_t in_count, const u32 in_element_size)
{
    ZoneScoped;
    if (!data)
        return; //nothing to upload. sokol would assert in debug and read from the nullptr in release
    GfxGpuBuffer* buf = GetGpuBuffer(id);
    VALIDATE(buf && buf->buffer.id);
    VALIDATE(in_count && in_element_size);
    GpuBufferParams& p = buf->params;
    const u64 bytes = in_count * in_element_size;
    const bool immutable = FlagIntersects(p.flags, GpuBufferFlag_Immutable);
    const bool dynamic = FlagIntersects(p.flags, GpuBufferFlag_Dynamic);
    //sokol only checks this in debug builds, in release it writes past the end of the GPU buffer
    VALIDATE_M(immutable || bytes <= p.max_size, LogLevel_Error, "Upload of %llu bytes to '%s' is larger than its max_size of %llu",
        (unsigned long long)bytes, p.name.data, (unsigned long long)p.max_size);
    p.count = in_count;
    p.element_size = in_element_size;

    if (!p.has_uploaded || dynamic)
    {
        //Dynamic makes the buffer again for every upload, the old one stays alive until the GPU is done with it.
        //Always with the full max_size, so that draws from earlier in the frame can't read past its end
        sg_uninit_buffer(buf->buffer);  //does nothing the first time

        sg_buffer_desc desc = {};
        //desc.size = bytes; //Not sure about this
        if (immutable)
        {
            desc.data.ptr = data;
            desc.data.size = bytes;
        }
        else
        {
            ASSERT(p.max_size);
            desc.size = p.max_size;
        }
        desc.usage.vertex_buffer = p.type == GpuBufferType_Vertex;
        desc.usage.index_buffer = p.type == GpuBufferType_Index;
        desc.usage.storage_buffer = p.type == GpuBufferType_Structure;
        desc.usage.write_transient = FlagIntersects(p.flags, GpuBufferFlag_StreamUpdate);
        desc.usage.write_unsealed = dynamic;//|| FlagIntersects(p.flags, GpuBufferFlag_WriteUnsealed);
        desc.label = p.name.data;
        sg_init_buffer(buf->buffer, desc);
        //sg_seal_buffer() would mark a failed buffer as valid in release. The next upload tries it again
        VALIDATE_M(sg_query_buffer_state(buf->buffer) != SG_RESOURCESTATE_FAILED, LogLevel_Error, "Couldn't create the GPU buffer '%s'", p.name.data);
        p.has_uploaded = true;

        if (immutable)
            return;
    }
    else
    {
        VALIDATE(FlagIntersects(p.flags, GpuBufferFlag_StreamUpdate));
    }

    sg_write_buffer_desc write = {};
    write.src.data = { .ptr = data, .size = bytes };
    write.dst.buffer = buf->buffer;
    if (dynamic)
    {
        sg_write_buffer_unsealed(&write);
        sg_seal_buffer(buf->buffer);
    }
    else
    {
        sg_write_buffer_transient(&write);
    }
}





//========================
//        Shader
//========================

struct GfxShader {
    ShaderParams params;
    sg_shader shader;
    sg_shader_desc shader_desc;
};
IdArray<GfxShader> s_shaders;
GfxShader* GetShader(ShaderID id)
{
    if (!id.IsValid())
        return nullptr;
    GfxShader* a = s_shaders.Get(id);
    VALIDATE_VM(a, a, LogLevel_Error, "s_shaders.Get() couldn't find id: %i:%i", id.index, id.generation);
    return a;
}

static_assert(MAX_SHADER_TEXTURES <= SG_MAX_VIEW_BINDSLOTS);
static_assert(MAX_SHADER_TEXTURES <= SG_MAX_SAMPLER_BINDSLOTS);
static_assert(MAX_SHADER_TEXTURES <= SG_MAX_TEXTURE_SAMPLER_PAIRS);

#define D3D11_SHADER_MODEL         _4_0
#define D3D11_SHADER_MODEL_VERTEX  CSH_CONCAT(vs, D3D11_SHADER_MODEL)
#define D3D11_SHADER_MODEL_PIXEL   CSH_CONCAT(ps, D3D11_SHADER_MODEL)
#define D3D11_SHADER_MODEL_COMPUTE CSH_CONCAT(cs, D3D11_SHADER_MODEL)

//struct ShaderMacro {
//    std::string name;
//    std::string value;
//};

//bool CreateShader(Shader** shader,
//    const std::string& vertexFileLocation,
//    const std::string& pixelFileLocation,
//    ArrayView<Shader::InputElementDesc> input_layout,
//    std::vector<ShaderMacro> macros = std::vector<ShaderMacro>())

sg_shader_function ToSokol(const ShaderFile& s, const char* entry, const char* target)
{
    sg_shader_function sf = {
        .source = s.text,
        .entry = entry,
        .d3d11_target = target,
        .d3d11_filepath = ArenaPush(&g_arena, "%s", ToString(s.filepath).c_str()), //has to outlive this function
    };
    return sf;
}

//should we be trying ps_5_0/vs_5_0 instead?
constexpr sg_uniform_type ToSokol(const ShaderConstantType a)
{
    switch (a)
    {
        case ShaderConstant_Float:  return SG_UNIFORMTYPE_FLOAT;
        case ShaderConstant_Float2: return SG_UNIFORMTYPE_FLOAT2;
        case ShaderConstant_Float3: return SG_UNIFORMTYPE_FLOAT3;
        case ShaderConstant_Float4: return SG_UNIFORMTYPE_FLOAT4;
        case ShaderConstant_Int:    return SG_UNIFORMTYPE_INT;
        case ShaderConstant_Int2:   return SG_UNIFORMTYPE_INT2;
        case ShaderConstant_Int3:   return SG_UNIFORMTYPE_INT3;
        case ShaderConstant_Int4:   return SG_UNIFORMTYPE_INT4;
        case ShaderConstant_Mat4:   return SG_UNIFORMTYPE_MAT4;
        case ShaderConstant_Invalid:[[fallthrough]];
        case ShaderConstant_Count:  [[fallthrough]];
        default: FAIL; return SG_UNIFORMTYPE_INVALID;
    }
}

sg_image_sample_type GetSokolSampleType(const TextureFormat f)
{
    switch (f)
    {
        case TextureFormat_RGBA32_FLOAT:        [[fallthrough]];
        case TextureFormat_RG32_FLOAT:          [[fallthrough]];
        case TextureFormat_R32_FLOAT:           return SG_IMAGESAMPLETYPE_UNFILTERABLE_FLOAT;

        case TextureFormat_RGBA32_UINT:         [[fallthrough]];
        case TextureFormat_RGBA16_UINT:         [[fallthrough]];
        case TextureFormat_RGBA8_UINT:          [[fallthrough]];
        case TextureFormat_RG8_UINT:            [[fallthrough]];
        case TextureFormat_R8_UINT:             return SG_IMAGESAMPLETYPE_UINT;

        //UNORM and SNORM are read as floats in the shader
        case TextureFormat_RGBA16_FLOAT:        [[fallthrough]];
        case TextureFormat_RG11B10_FLOAT:       [[fallthrough]];
        case TextureFormat_RGBA8_UNORM:         [[fallthrough]];
        case TextureFormat_RGBA8_UNORM_SRGB:    [[fallthrough]];
        case TextureFormat_R8_UNORM:            [[fallthrough]];
        case TextureFormat_R8_SNORM:            return SG_IMAGESAMPLETYPE_FLOAT;

        case TextureFormat_Depth:               [[fallthrough]];
        case TextureFormat_DepthStencil:        return SG_IMAGESAMPLETYPE_DEPTH;

        //case TextureFormat_RGBA32SINT:        return SG_IMAGESAMPLETYPE_SINT;

        case TextureFormat_UNKNOWN:             [[fallthrough]];
        case TextureFormat_Count:               [[fallthrough]];
        default: FAIL;                  return _SG_IMAGESAMPLETYPE_DEFAULT;
    }
}

sg_sampler_type  GetSokolSamplerType(const sg_image_sample_type a, const bool is_linear_filter, const GpuCompareFunc compare_func)
{
    switch (a)
    {
    case SG_IMAGESAMPLETYPE_FLOAT:
    {
        ASSERT(compare_func == GpuCompareFunc_Never);
        if (is_linear_filter)
            return SG_SAMPLERTYPE_FILTERING;
        else
            return SG_SAMPLERTYPE_NONFILTERING;
    }
    case SG_IMAGESAMPLETYPE_UNFILTERABLE_FLOAT:
    {
        ASSERT(compare_func == GpuCompareFunc_Never);
        ASSERT(!is_linear_filter);
        return SG_SAMPLERTYPE_NONFILTERING;
    }
    case SG_IMAGESAMPLETYPE_SINT:
    {
        ASSERT(compare_func == GpuCompareFunc_Never);
        ASSERT(!is_linear_filter);
        return SG_SAMPLERTYPE_NONFILTERING;
    }
    case SG_IMAGESAMPLETYPE_UINT:
    {
        ASSERT(compare_func == GpuCompareFunc_Never);
        ASSERT(!is_linear_filter);
        return SG_SAMPLERTYPE_NONFILTERING;
    }
    case SG_IMAGESAMPLETYPE_DEPTH:
    {
        ASSERT(compare_func != GpuCompareFunc_Never);
        return SG_SAMPLERTYPE_COMPARISON;
    }
    default: FAIL; return _SG_SAMPLERTYPE_DEFAULT;
    }
}

//#define STB_INCLUDE_IMPLEMENTATION
//#define STB_INCLUDE_LINE_NONE
//#include "stb/stb_include.h"
//bool CreateShader(Shader** shader, const char* name, const Path& vertex_filepath, const Path& pixel_filepath)//, const Path& compute_filepath)
//{
//#error load ourselves!
//    //char *stb_include_file(char *filename, char *inject, char *path_to_includes, char error[256]);
//}

//const sg_shader_desc* Blit2D_shader_desc(sg_backend backend)

ShaderID CreateShader(const ShaderParams& params, const sg_shader_desc* shader_desc)
{
    ZoneScoped;
    VALIDATE_VM(shader_desc, {}, LogLevel_Error, "Shader '%s' was not compiled for this backend", params.name.data);
    GfxShader* s = s_shaders.New();
    VALIDATE_V(s, {});
    ShaderParams& p = s->params;
    p = params;
    //
    s->shader_desc = *shader_desc;
    s->shader = sg_make_shader(s->shader_desc);
    //
    return s_shaders.IdOf(s);
}

//bool CreateShader(Shader** shader, const char* name, const ShaderParams& params)
//{
//    // VALIDATE_V(params.vertex.text || params.pixel.text || params.compute.text, false);
//    VALIDATE_V(params.vertex.text || params.pixel.text, false);
//    VALIDATE_V(params.vertex_layout.e, false);
//
//    ZoneScoped;
//    GfxShader* s = GfxGenericCreate<Shader, GfxShader>(shader, name);
//    VALIDATE_V(s, false);
//    (*shader) = s;
//
//    sg_shader_desc& desc = s->shader_desc;
//
//    //Vertex Pixel Computer files/text
//    if (params.vertex.text)
//        desc.vertex_func = ToSokol(params.vertex, "Vertex_Main", CSH_TOSTRING(D3D11_SHADER_MODEL_VERTEX));
//    if (params.pixel.text)
//        desc.fragment_func = ToSokol(params.pixel, "Pixel_Main", CSH_TOSTRING(D3D11_SHADER_MODEL_PIXEL));
//    //if (params.compute.text)
//    //    desc.compute_func = ToSokol(params.compute, "Main", CSH_TOSTRING(D3D11_SHADER_MODEL_COMPUTE));
//
//    const VertexData* vd = s_gfx.vertex_layouts.Get(params.vertex_layout);
//    VALIDATE_V(vd, false);
//    for (i32 i = 0; i < vd->count; i++)
//    {
//        desc.attrs[i] = vd->attr[i];
//    }
//
//    //Shader Constants
//    const ShaderConstantsContainer& cs = params.constants_container;
//    const u8 slot = cs.slot;
//    desc.uniform_blocks[0].size = cs.size;
//    desc.uniform_blocks[0].hlsl_register_b_n =
//        desc.uniform_blocks[0].msl_buffer_n =
//        desc.uniform_blocks[0].wgsl_group0_binding_n =
//        desc.uniform_blocks[0].spirv_set0_binding_n = slot;
//    desc.uniform_blocks[0].layout = SG_UNIFORMLAYOUT_STD140;
//    for (i32 i = 0; i < SG_MAX_UNIFORMBLOCK_MEMBERS; i++)
//    {
//        if (cs.constants[i].type == ShaderConstant_Invalid)
//            break;
//        const ShaderConstant& c = cs.constants[i];
//        desc.uniform_blocks[0].glsl_uniforms[i].type = ToSokol(c.type);
//        desc.uniform_blocks[0].glsl_uniforms[i].array_count = c.array_count;
//        desc.uniform_blocks[0].glsl_uniforms[i].glsl_name = c.name;
//    }
//
//    //NOTE(CSH): We are halving the amount of textures we can bind for ease of programming
//    // So every shader will have the textures bound to BOTH vertex AND pixel shaders
//    //TODO(CSH): seperate these and create an easy api for it OR try Sokol-SHDC
//
//    //Shader Textures
//    for (i32 i = 0; i < MAX_SHADER_TEXTURES; i++)
//    {
//        const ShaderTexture& t = params.textures[i];
//        if (!t.texture)
//            continue;
//        const GfxTexture* gt = AsGfx(t.texture);
//        const GfxSampler* gs = AsGfx(t.sampler);
//        ASSERT(gt);
//        //TEXTURE
//        //  -> Vertex
//        const sg_image_sample_type image_sample_type = GetSokolSampleType(gt->parameters.format);
//        desc.views[i].texture.stage = SG_SHADERSTAGE_VERTEX;
//        desc.views[i].texture.image_type = gt->image_desc.type;
//        desc.views[i].texture.sample_type = image_sample_type;
//        desc.views[i].texture.multisampled = gt->parameters.msaa_samples > 1;
//        desc.views[i].texture.hlsl_register_t_n =
//            desc.views[i].texture.msl_texture_n =
//            desc.views[i].texture.wgsl_group1_binding_n =
//            desc.views[i].texture.spirv_set1_binding_n = slot;
//        desc.views[i].storage_buffer; //only used for compute
//        desc.views[i].storage_image; //only used for compute
//
//        //  -> Pixel
//        const i32 pixel_view_index_offset = SG_MAX_VIEW_BINDSLOTS >> 1;
//        const i32 pvi2 = i + pixel_view_index_offset;
//        desc.views[pvi2] = desc.views[i];
//        desc.views[pvi2].texture.stage = SG_SHADERSTAGE_FRAGMENT;
//
//
//        //SAMPLER
//        //  -> Vertex
//        desc.samplers[i].stage = SG_SHADERSTAGE_VERTEX;
//        const bool is_linear_filter = gs->params.min_filter == SamplerFilter_Linear &&
//            gs->params.mag_filter == SamplerFilter_Linear &&
//            gs->params.mipmap_filter == SamplerFilter_Linear;
//        desc.samplers[i].sampler_type = GetSokolSamplerType(image_sample_type, is_linear_filter, gs->params.compare_func);
//        desc.samplers[i].hlsl_register_s_n =
//            desc.samplers[i].msl_sampler_n =
//            desc.samplers[i].wgsl_group1_binding_n =
//            desc.samplers[i].spirv_set1_binding_n = slot;
//
//        //  -> Pixel
//        const i32 pixel_sampler_index_offset = SG_MAX_SAMPLER_BINDSLOTS >> 1;
//        const i32 psi2 = i + pixel_sampler_index_offset;
//        desc.samplers[psi2] = desc.samplers[i];
//        desc.samplers[psi2].stage = SG_SHADERSTAGE_FRAGMENT;
//
//
//        //TEXTURE + SAMPLER PAIRS
//        //  -> Vertex
//        desc.texture_sampler_pairs[i].stage = SG_SHADERSTAGE_VERTEX;
//        desc.texture_sampler_pairs[i].view_slot = slot; // must be SG_VIEWTYPE_TEXTURE
//        desc.texture_sampler_pairs[i].sampler_slot = slot;
//        desc.texture_sampler_pairs[i].glsl_name = t.name;          // glsl name binding required because of GL 4.1 and WebGL2
//
//        //  -> Pixel
//        const i32 pixel_st_index_offset = SG_MAX_TEXTURE_SAMPLER_PAIRS >> 1;
//        const i32 psti2 = i + pixel_st_index_offset;
//        desc.texture_sampler_pairs[psti2] = desc.texture_sampler_pairs[i];
//        desc.texture_sampler_pairs[psti2].stage = SG_SHADERSTAGE_FRAGMENT;
//    }
//    desc.mtl_threads_per_threadgroup; //Only used for compute shaders
//    desc.label = s->name.data;
//
//    s->shader = sg_make_shader(s->shader_desc);
//    return true;
//}

void DeleteShader(ShaderID& id)
{
    ZoneScoped;
    GfxShader* p = GetShader(id);
    VALIDATE(p);
    DEBUG_LOG("GPU Shader deleted '%s': %u\n", p->params.name.data, p->shader.id);
    sg_destroy_shader(p->shader);
    s_shaders.Erase(id);
    id = {};
}





//========================
//       Pipeline
//========================

struct GfxPipeline
{
    sg_pipeline pipeline;
    sg_pipeline_desc pipe_desc;
    PipelineParams params;
};
IdArray<GfxPipeline> s_pipelines;
GfxPipeline* GetPipeline(PipelineID id)
{
    if (!id.IsValid())
        return nullptr;
    GfxPipeline* a = s_pipelines.Get(id);
    VALIDATE_VM(a, a, LogLevel_Error, "s_pipelines.Get() couldn't find id: %i:%i", id.index, id.generation);
    return a;
}

sg_stencil_op ToSokol(const StencilOp a)
{
    switch (a)
    {
        case StencilOp_Keep:        return SG_STENCILOP_KEEP;
        case StencilOp_Zero:        return SG_STENCILOP_ZERO;
        case StencilOp_Replace:     return SG_STENCILOP_REPLACE;
        case StencilOp_IncrClamp:   return SG_STENCILOP_INCR_CLAMP;
        case StencilOp_DecrClamp:   return SG_STENCILOP_DECR_CLAMP;
        case StencilOp_Invert:      return SG_STENCILOP_INVERT;
        case StencilOp_IncrWrap:    return SG_STENCILOP_INCR_WRAP;
        case StencilOp_DecrWrap:    return SG_STENCILOP_DECR_WRAP;
        case StencilOp_Count:       [[fallthrough]];
        default: FAIL;              return _SG_STENCILOP_DEFAULT;
    }
}

sg_stencil_face_state ToSokol(const StencilOpParams& a)
{
    sg_stencil_face_state r = {
        .compare = ToSokol(a.compare),
        .fail_op = ToSokol(a.fail_op),
        .depth_fail_op = ToSokol(a.depth_fail_op),
        .pass_op = ToSokol(a.pass_op),
    };
    return r;
}

sg_stencil_state ToSokol(const StencilState& a)
{
    sg_stencil_state r = {
        .enabled = a.enabled,
        .front = ToSokol(a.front_face),
        .back = ToSokol(a.back_face),
        .read_mask = a.read_mask,
        .write_mask = a.write_mask,
        .ref = a.ref_value,

    };
    return r;
}

sg_blend_factor ToSokol(const BlendFactor a)
{
    switch (a)
    {
        case BlendFactor_Zero:              return SG_BLENDFACTOR_ZERO;
        case BlendFactor_One:               return SG_BLENDFACTOR_ONE;
        case BlendFactor_SrcColor:          return SG_BLENDFACTOR_SRC_COLOR;
        case BlendFactor_OneMinusSrcColor:  return SG_BLENDFACTOR_ONE_MINUS_SRC_COLOR;
        case BlendFactor_SrcAlpha:          return SG_BLENDFACTOR_SRC_ALPHA;
        case BlendFactor_OneMinusSrcAlpha:  return SG_BLENDFACTOR_ONE_MINUS_SRC_ALPHA;
        case BlendFactor_DstColor:          return SG_BLENDFACTOR_DST_COLOR;
        case BlendFactor_OneMinusDstColor:  return SG_BLENDFACTOR_ONE_MINUS_DST_COLOR;
        case BlendFactor_DstAlpha:          return SG_BLENDFACTOR_DST_ALPHA;
        case BlendFactor_OneMinusDstAlpha:  return SG_BLENDFACTOR_ONE_MINUS_DST_ALPHA;
        case BlendFactor_SrcAlphaSaturated: return SG_BLENDFACTOR_SRC_ALPHA_SATURATED;
        case BlendFactor_BlendColor:        return SG_BLENDFACTOR_BLEND_COLOR;
        case BlendFactor_OneMinusBlendColor:return SG_BLENDFACTOR_ONE_MINUS_BLEND_COLOR;
        case BlendFactor_BlendAlpha:        return SG_BLENDFACTOR_BLEND_ALPHA;
        case BlendFactor_OneMinusBlendAlpha:return SG_BLENDFACTOR_ONE_MINUS_BLEND_ALPHA;
        case BlendFactor_Src1Color:         return SG_BLENDFACTOR_SRC1_COLOR;
        case BlendFactor_OneMinusSrc1Color: return SG_BLENDFACTOR_ONE_MINUS_SRC1_COLOR;
        case BlendFactor_Src1Alpha:         return SG_BLENDFACTOR_SRC1_ALPHA;
        case BlendFactor_OneMinusSrc1Alpha: return SG_BLENDFACTOR_ONE_MINUS_SRC1_ALPHA;
        case BlendFactor_Count:             [[fallthrough]];
        default: FAIL;                      return _SG_BLENDFACTOR_DEFAULT;
    }
}

sg_blend_op ToSokol(const BlendOp a)
{
    switch (a)
    {
    case BlendOp_Add:               return SG_BLENDOP_ADD;
    case BlendOp_Subtract:          return SG_BLENDOP_SUBTRACT;
    case BlendOp_ReverseSubtract:   return SG_BLENDOP_REVERSE_SUBTRACT;
    case BlendOp_Min:               return SG_BLENDOP_MIN;
    case BlendOp_Max:               return SG_BLENDOP_MAX;
    case BlendOp_Count:             [[fallthrough]];
    default:    FAIL;               return _SG_BLENDOP_DEFAULT;
    }
}

sg_primitive_type ToSokol(const PrimitiveType a)
{
    switch (a)
    {
        case PrimitiveType_Points:          return SG_PRIMITIVETYPE_POINTS;
        case PrimitiveType_Lines:           return SG_PRIMITIVETYPE_LINES;
        case PrimitiveType_LineStrip:       return SG_PRIMITIVETYPE_LINE_STRIP;
        case PrimitiveType_Triangles:       return SG_PRIMITIVETYPE_TRIANGLES;
        case PrimitiveType_TriangleStrip:   return SG_PRIMITIVETYPE_TRIANGLE_STRIP;
        case PrimitveType_Count:            [[fallthrough]];
        default: FAIL;                      return _SG_PRIMITIVETYPE_DEFAULT;
    }
}

sg_cull_mode ToSokol(const RenderCullMode a)
{
    switch (a)
    {
        case RenderCullMode_None:   return SG_CULLMODE_NONE;
        case RenderCullMode_Front:  return SG_CULLMODE_FRONT;
        case RenderCullMode_Back:   return SG_CULLMODE_BACK;
        case RenderCullMode_Count:  [[fallthrough]];
        default: FAIL;              return _SG_CULLMODE_DEFAULT;
    }
}

sg_blend_state ToSokol(const BlendState& a)
{
    sg_blend_state r = {
        .enabled = a.enabled,
        .src_factor_rgb = ToSokol(a.src_factor_rgb),
        .dst_factor_rgb = ToSokol(a.dst_factor_rgb),
        .op_rgb = ToSokol(a.op_rgb),
        .src_factor_alpha = ToSokol(a.src_factor_alpha),
        .dst_factor_alpha = ToSokol(a.dst_factor_alpha),
        .op_alpha = ToSokol(a.op_alpha),
    };
    return r;
}

sg_color_mask  ToSokol(const ColorMask a)
{
    switch (a)
    {
    case ColorMask_NONE:    return SG_COLORMASK_NONE;
    case ColorMask_R:       return SG_COLORMASK_R;
    case ColorMask_G:       return SG_COLORMASK_G;
    case ColorMask_RG:      return SG_COLORMASK_RG;
    case ColorMask_B:       return SG_COLORMASK_B;
    case ColorMask_RB:      return SG_COLORMASK_RB;
    case ColorMask_GB:      return SG_COLORMASK_GB;
    case ColorMask_RGB:     return SG_COLORMASK_RGB;
    case ColorMask_A:       return SG_COLORMASK_A;
    case ColorMask_RA:      return SG_COLORMASK_RA;
    case ColorMask_GA:      return SG_COLORMASK_GA;
    case ColorMask_RGA:     return SG_COLORMASK_RGA;
    case ColorMask_BA:      return SG_COLORMASK_BA;
    case ColorMask_RBA:     return SG_COLORMASK_RBA;
    case ColorMask_GBA:     return SG_COLORMASK_GBA;
    case ColorMask_RGBA:    return SG_COLORMASK_RGBA;
    case ColorMask_Count:   [[fallthrough]];
    default: FAIL;          return _SG_COLORMASK_DEFAULT;
    }
}

PipelineID CreatePipeline(const PipelineParams& params)
{
    ZoneScoped;
    //Check everything before New(), so that a failure doesn't leave a dead pipeline behind
    const GfxShader* shader = GetShader(params.shader);
    VALIDATE_VM(shader, {}, LogLevel_Error, "Pipeline '%s' has no shader", params.name.data);
    const VertexData* vertex_layout = s_gfx.vertex_layouts.Get(shader->params.vertex_layout);
    VALIDATE_VM(vertex_layout, {}, LogLevel_Error, "Pipeline '%s' has no vertex layout", params.name.data);
    const GfxTexture* depth = GetTexture(params.depth);
    VALIDATE_V(!depth || depth->image_desc.sample_count == params.msaa_sample_count, {});
    for (const RenderTarget& target : params.targets)
    {
        const GfxTexture* t = GetTexture(target.texture);
        VALIDATE_V(!t || t->image_desc.sample_count == params.msaa_sample_count, {});
    }

    GfxPipeline* pipe = s_pipelines.New();
    VALIDATE_V(pipe, {});
    PipelineParams& p = pipe->params;
    p = params;

    sg_pipeline_desc& desc = pipe->pipe_desc;
    desc = {};
    desc.shader = shader->shader;
    desc.layout = vertex_layout->state;
    desc.depth.pixel_format = SG_PIXELFORMAT_NONE; //the default is the format of the backbuffer

    //Depth
    if (depth)
    {
        desc.depth.pixel_format         = depth->image_desc.pixel_format;
        desc.depth.compare              = ToSokol(p.depth_compare_func);
        desc.depth.write_enabled        = false; //NOTE(CSH): Forced no write for now until needed
        desc.depth.bias                 = p.depth_bias;
        desc.depth.bias_slope_scale     = p.depth_bias_slope_scale;
        desc.depth.bias_clamp           = p.depth_bias_clamp;
    }

    //stencil
    desc.stencil = ToSokol(p.stencil);

    for (i32 i = 0; i < MAX_COLOR_ATTACHMENTS; i++)
    {
        const RenderTarget& target = p.targets[i];
        if (target.texture.IsValid())
        {
            if (const GfxTexture* t = GetTexture(target.texture))
            {
                sg_color_target_state& ts = desc.colors[i];
                ts.pixel_format = t->image_desc.pixel_format;
                ts.write_mask = ToSokol(target.mask);
                ts.blend = ToSokol(target.blend);

                desc.color_count = i + 1;
            }
        }
    }
    desc.primitive_type = ToSokol(p.primitive_type);
    desc.index_type = p.has_index_buffer ? SG_INDEXTYPE_UINT32 : SG_INDEXTYPE_NONE;
    desc.cull_mode = ToSokol(p.cull_mode);
    desc.face_winding = p.front_ccw_winding_order ? SG_FACEWINDING_CCW : SG_FACEWINDING_CW;
    desc.sample_count = p.msaa_sample_count;
    desc.blend_color = {}; //NOTE(CSH): Not sure what to do with this
    desc.alpha_to_coverage_enabled = p.alpha_to_coverage_enabled;
    desc.label = p.name.data;
    pipe->pipeline = sg_make_pipeline(desc);
    return s_pipelines.IdOf(pipe);
}

void DeletePipeline(PipelineID& id)
{
    ZoneScoped;
    GfxPipeline* p = GetPipeline(id);
    VALIDATE(p);
    DEBUG_LOG("GPU Pipeline deleted '%s': %u\n", p->params.name.data, p->pipeline.id);
    sg_destroy_pipeline(p->pipeline);
    s_pipelines.Erase(id);
    id = {};
}






//========================
//       UNIFORMS
//========================


struct UniformData {
    u32 slot = 0;
    u32 size = 0;
    u8 data[MAX_UNIFORM_BYTES] = {};
    DrawUniform copy = {};  //of the current value, made by the first draw call that uses it
    u64 copy_frame = 0;     //s_uniform_frame when the copy was made, 0 = no copy
};
IdArray<UniformData> s_uniforms;
static Arena s_uniform_copies;      //cleared after the draw calls were rendered
static u64 s_uniform_frame = 1;     //counts up when s_uniform_copies is cleared

//Draw calls keep this copy, so a later UpdateUniform() doesn't change them.
//Draw calls that use the same value share one copy.
static DrawUniform GetUniformCopy(UniformID id)
{
    UniformData* u = s_uniforms.Get(id);
    VALIDATE_VM(u && u->size, {}, LogLevel_Error, "Invalid or empty uniform: %u:%u", id.index, id.generation);
    if (u->copy_frame != s_uniform_frame)
    {
        if (!s_uniform_copies.data)
            s_uniform_copies = ArenaAlloc(Mebibytes(64));
        void* data = ArenaPush(&s_uniform_copies, u->size);
        VALIDATE_V(data, {});
        memcpy(data, u->data, u->size);
        u->copy = { u->slot, u->size, data };
        u->copy_frame = s_uniform_frame;
    }
    return u->copy;
}

bool _UpdateUniform(UniformData* u, ArrayView<u8> data_array, const u32 slot)
{
    ASSERT(u);
    VALIDATE_VM(data_array.Bytes() <= MAX_UNIFORM_BYTES, false, LogLevel_Error, "Uniform is too large: %llu bytes", (unsigned long long)data_array.Bytes());
    VALIDATE_VM(slot < MAX_SHADER_UNIFORMS, false, LogLevel_Error, "Invalid uniform slot: %u", slot);

    memmove(u->data, data_array.data, data_array.Bytes());
    u->size = (u32)data_array.Bytes();
    u->slot = slot;
    u->copy_frame = 0;  //the next draw call makes a new copy
    return true;
}

UniformID CreateUniform()
{
    UniformData* u = s_uniforms.New();
    VALIDATE_V(u, {});
    return s_uniforms.IdOf(u);
}
UniformID CreateUniform(ArrayView<u8> data_array, const u32 slot)
{
    UniformData* u = s_uniforms.New();
    VALIDATE_V(u, {});

    if (!_UpdateUniform(u, data_array, slot))
    {
        s_uniforms.Erase(u);
        return {};
    }
    return s_uniforms.IdOf(u);
}
void DeleteUniform(UniformID id)
{
    s_uniforms.Erase(id);
}
bool UpdateUniform(UniformID id, ArrayView<u8> data_array, const u32 slot)
{
    UniformData* u = s_uniforms.Get(id);
    if (u)
    {
        return _UpdateUniform(u, data_array, slot);
    }
    return false;
}







//========================
//        FONTS
//========================

#include "ft2build.h"
#include FT_FREETYPE_H
#include FT_SYNTHESIS_H
#include FT_ADVANCES_H

// Include in header mode to get struct definitions
#define STB_RECT_PACK_IMPLEMENTATION
#include "stb/stb_rect_pack.h"

//Shared 2D vertex stream (fonts, console and every Draw* 2D function)
#define MAX_2D_VERTS (512 * 1024)
#define FONT_MAX_ATLAS_SIZE 4096
#define FONT_WHITE_BLOCK 4      //solid white texels in every atlas so shapes can share the text batch
#define FONT_TAB_SPACES 4

static struct Render2DData {
    Arena vertices;                     //Vertex_PTC, cleared every frame after upload
    GpuBufferID vertex_buffer = {};
    PipelineID pipeline = {};
    PipelineID font_pipeline = {};      //used for R8 textures, which are font atlases
    UniformID uniform = {};
    //Texture of the most recent 2D draw and a uv inside it that samples solid white.
    //Shapes reuse it so a run of text + shapes stays a single draw call.
    TextureID last_texture = {};
    Vec2 last_white_uv = {};
    bool warned_full = false;
} s_2d;

struct Glyph
{
    SimpleRect uvs;
    Vec2I size;
    Vec2I offset;
    i32 advance_x;      //hinted, whole pixels at the atlas size
    float advance_em;   //unhinted, in ems (the same for every size of a face). Used by the *Linear text functions
};

struct CashFont
{
    TextureID texture = {};
    Glyph char_data[FONT_CHAR_COUNT] = {};
    u32 first_char = FONT_CHAR_START;
    u32 last_char = FONT_CHAR_START + FONT_CHAR_COUNT - 1;
    Vec2 white_uv = {};

    FontInfo info;
    bool ready = false;     //false while an async load is running (nothing is drawn / measured)
    bool failed = false;    //async load failed

    bool HasGlyph(u32 codepoint) const
    {
        return codepoint >= first_char && codepoint <= last_char;
    }

    //Characters outside of the loaded range are drawn as '?'
    const Glyph& GetGlyph(u32 codepoint) const
    {
        if (!HasGlyph(codepoint))
            codepoint = HasGlyph('?') ? '?' : first_char;
        return char_data[codepoint - FONT_CHAR_START];
    }
    Glyph& GetGlyph(u32 codepoint)
    {
        return const_cast<Glyph&>(static_cast<const CashFont*>(this)->GetGlyph(codepoint));
    }
};

static IdArray<CashFont> s_fonts;

void Get2DMatrix(Mat4& orthographic)
{
    const float display_pos_x = 0;
    const float display_pos_y = 0;
    const float L = display_pos_x;
    const float R = display_pos_x + gfx.window_size.x;
    const float T = display_pos_y;
    const float B = display_pos_y + gfx.window_size.y;

    orthographic =
    {
             2.0f/(R-L),   0.0f,           0.0f,       0.0f,
             0.0f,         2.0f/(T-B),     0.0f,       0.0f,
             0.0f,         0.0f,           0.5f,       0.0f,
             (R+L)/(L-R),  (T+B)/(B-T),    0.5f,       1.0f,
    };
    gb_mat4_transpose(orthographic);
}

void FontInit()
{
    ZoneScoped;
    {
        PipelineParams params = {
            .shader = gfx.blit2d_shader,
            .primitive_type = PrimitiveType_Triangles,
            .cull_mode = RenderCullMode_None,
            .msaa_sample_count = 1,
            .has_index_buffer = false,
            .front_ccw_winding_order = true,
            .alpha_to_coverage_enabled = false,
            .stencil = gfx.stencil_2d,
        };

        params.targets[0] = {
            .texture = gfx.hdr_target,
            .blend = gfx.blend_normal,
        };
        params.targets[0].mask = ColorMask_RGB;
        params.name = "2D Pipeline";

        s_2d.pipeline = CreatePipeline(params);

        params.name = "Font Pipeline";
        params.shader = gfx.font_shader;
        s_2d.font_pipeline = CreatePipeline(params);
    }
    {
        GpuBufferParams params = {
            .name = "2D Vertex Buffer",
            .flags = GpuBufferFlag_StreamUpdate,
            .type = GpuBufferType_Vertex,
            .max_size = MAX_2D_VERTS * sizeof(Vertex_PTC),
        };
        s_2d.vertex_buffer = CreateGpuBuffer(params);
    }
    s_2d.vertices = ArenaAlloc(MAX_2D_VERTS * sizeof(Vertex_PTC));

    ShaderConstants_Blit2D uniform;
    Get2DMatrix(uniform.orthographic);
    s_2d.uniform = CreateUniform(CreateArrayView((u8*)&uniform, sizeof(uniform)), 0);
}

//========================
//   2D draw call helpers
//========================

static u32 Get2DVertexCount()
{
    return (u32)(s_2d.vertices.used / sizeof(Vertex_PTC));
}

//Returns space for 'count' vertices at the end of the 2D vertex stream or nullptr when full
static Vertex_PTC* Reserve2D(u32 count)
{
    if (!s_2d.vertices.data || !count)
        return nullptr;
    if (Get2DVertexCount() + count > MAX_2D_VERTS)
    {
        if (!s_2d.warned_full)
            Log("CashRendering", LogLevel_Warning, "2D vertex buffer full (%u vertices), dropping draws this frame", MAX_2D_VERTS);
        s_2d.warned_full = true;
        return nullptr;
    }
    return (Vertex_PTC*)ArenaPush(&s_2d.vertices, count * sizeof(Vertex_PTC), alignof(Vertex_PTC));
}

//Submits the vertices [first, current end) as a 2D draw call
static void Submit2D(const char* name, u32 first, TextureID texture, const SimpleRect& scissor)
{
    const u32 end = Get2DVertexCount();
    if (end <= first)
        return;

    const GfxTexture* t = GetTexture(texture);
    VALIDATE(t);

    DrawCallParams draw = {};
    draw.pipeline = t->params.format == TextureFormat_R8_UNORM ? s_2d.font_pipeline : s_2d.pipeline;
    draw.bindings.vertex_buffer = s_2d.vertex_buffer;
    draw.bindings.read_textures.Add(texture);
    draw.bindings.samplers.Add(gfx.common_sampler);
    draw.vertex_index = (i32)first;
    draw.vertex_length = (i32)(end - first);
    draw.scissor = scissor;
    draw.uniforms.Add(s_2d.uniform);
    draw.color_targets[0] = gfx.hdr_target;
    draw.draw_to_backbuffer = false;

    CreateDrawCall(name, draw);
}

//Texture + uv used for solid color geometry. Reuses the texture of the previous 2D
//draw (font atlases contain a white block) so mixed text and shapes batch together.
static TextureID Solid2DTexture(Vec2* white_uv)
{
    if (s_2d.last_texture.IsValid())
    {
        *white_uv = s_2d.last_white_uv;
        return s_2d.last_texture;
    }
    *white_uv = { 0.5f, 0.5f };
    return gfx.plain_texture;
}

static void SetLast2DTexture(TextureID texture, Vec2 white_uv)
{
    s_2d.last_texture = texture;
    s_2d.last_white_uv = white_uv;
}

//Scissor rects of draw calls use a bottom left origin (see RenderDrawCalls).
//Returns false when the top left / y down box can't be visible inside the scissor.
static bool Visible2D(float x0, float y0, float x1, float y1, const SimpleRect& scissor)
{
    if (IsNearZero(scissor.left) && IsNearZero(scissor.bot) && IsNearZero(scissor.right) && IsNearZero(scissor.top))
        return x1 >= 0 && y1 >= 0 && x0 <= (float)gfx.window_size.x && y0 <= (float)gfx.window_size.y;
    const float h = (float)gfx.window_size.y;
    const float s_left  = Min(scissor.left, scissor.right);
    const float s_right = Max(scissor.left, scissor.right);
    const float s_top   = h - Max(scissor.bot, scissor.top);
    const float s_bot   = h - Min(scissor.bot, scissor.top);
    return x1 >= s_left && x0 <= s_right && y1 >= s_top && y0 <= s_bot;
}

SimpleRect Scissor2D(float x, float y, float w, float h)
{
    const float fb_h = (float)gfx.window_size.y;
    SimpleRect r;
    r.left  = x;
    r.right = x + Max(w, 0.0f);
    r.bot   = fb_h - (y + Max(h, 0.0f));
    r.top   = fb_h - y;
    return r;
}

static inline void Quad2D(Vertex_PTC* v, float x0, float y0, float x1, float y1, Color color, SimpleRect uv)
{
    //uv.top/left map to (x0, y0)
    const Vertex_PTC tl = { { x0, y0 }, color, { uv.left,  uv.top } };
    const Vertex_PTC bl = { { x0, y1 }, color, { uv.left,  uv.bot } };
    const Vertex_PTC tr = { { x1, y0 }, color, { uv.right, uv.top } };
    const Vertex_PTC br = { { x1, y1 }, color, { uv.right, uv.bot } };
    v[0] = tl; v[1] = bl; v[2] = tr;
    v[3] = tr; v[4] = bl; v[5] = br;
}

//========================
//        2D shapes
//========================

void DrawRect(SimpleRect rect, Color color, const SimpleRect& scissor)
{
    const float x0 = Min(rect.left, rect.right);
    const float x1 = Max(rect.left, rect.right);
    const float y0 = Min(rect.top, rect.bot);
    const float y1 = Max(rect.top, rect.bot);
    if (x1 <= x0 || y1 <= y0 || color.a <= 0.0f || !Visible2D(x0, y0, x1, y1, scissor))
        return;
    Vec2 uv;
    const TextureID texture = Solid2DTexture(&uv);
    const u32 first = Get2DVertexCount();
    Vertex_PTC* v = Reserve2D(6);
    if (!v)
        return;
    SimpleRect uvs;
    uvs.left = uvs.right = uv.x;
    uvs.top = uvs.bot = uv.y;
    Quad2D(v, x0, y0, x1, y1, color, uvs);
    Submit2D("2D Rect", first, texture, scissor);
}

void DrawTriangles2D(ArrayView<const Vertex_PTC> vertices, TextureID texture, const SimpleRect& scissor)
{
    if (vertices.count < 3)
        return;
    const u32 count = (u32)(vertices.count - vertices.count % 3);
    const u32 first = Get2DVertexCount();
    Vertex_PTC* v = Reserve2D(count);
    if (!v)
        return;
    memcpy(v, vertices.data, count * sizeof(Vertex_PTC));
    if (!texture.IsValid())
        texture = gfx.plain_texture;
    Submit2D("2D Triangles", first, texture, scissor);
}

void DrawRectOutline(SimpleRect rect, float thickness, Color color, const SimpleRect& scissor)
{
    const float x0 = Min(rect.left, rect.right);
    const float x1 = Max(rect.left, rect.right);
    const float y0 = Min(rect.top, rect.bot);
    const float y1 = Max(rect.top, rect.bot);
    const float t = Min(thickness, Min(x1 - x0, y1 - y0) * 0.5f);
    if (t <= 0.0f)
        return;
    DrawRect(MakeRect2D(x0, y0, x1 - x0, t), color, scissor);
    DrawRect(MakeRect2D(x0, y1 - t, x1 - x0, t), color, scissor);
    DrawRect(MakeRect2D(x0, y0 + t, t, (y1 - y0) - 2 * t), color, scissor);
    DrawRect(MakeRect2D(x1 - t, y0 + t, t, (y1 - y0) - 2 * t), color, scissor);
}

static Vec2 Normalize2D(float x, float y)
{
    const float d = x * x + y * y;
    if (d > 0.0f)
    {
        const float inv = 1.0f / sqrtf(d);
        return { x * inv, y * inv };
    }
    return { 0.0f, 0.0f };
}

static void Bounds2D(ArrayView<const Vec2> p, float pad, float* x0, float* y0, float* x1, float* y1)
{
    *x0 = *x1 = p[0].x;
    *y0 = *y1 = p[0].y;
    for (u64 i = 1; i < p.count; i++)
    {
        *x0 = Min(*x0, p[i].x); *x1 = Max(*x1, p[i].x);
        *y0 = Min(*y0, p[i].y); *y1 = Max(*y1, p[i].y);
    }
    *x0 -= pad; *y0 -= pad; *x1 += pad; *y1 += pad;
}

//Convex polygon with a 1px feathered (anti-aliased) edge
void DrawConvexPolygon(ArrayView<const Vec2> points, Color color, const SimpleRect& scissor)
{
    const u64 n = points.count;
    if (n < 3 || color.a <= 0.0f)
        return;
    float bx0, by0, bx1, by1;
    Bounds2D(points, 1.0f, &bx0, &by0, &bx1, &by1);
    if (!Visible2D(bx0, by0, bx1, by1, scissor))
        return;

    float area = 0.0f;
    for (u64 i = 0; i < n; i++)
    {
        const Vec2& a = points[i];
        const Vec2& b = points[(i + 1) % n];
        area += a.x * b.y - b.x * a.y;
    }
    const float side = area > 0.0f ? 1.0f : -1.0f;

    Vec2 uv;
    const TextureID texture = Solid2DTexture(&uv);
    const u32 first = Get2DVertexCount();
    Vertex_PTC* v = Reserve2D((u32)((n - 2) * 3 + n * 6));
    if (!v)
        return;

    const u64 arena_pos = ArenaPos(&g_arena);
    Vec2* inner = ArenaPushArray(&g_arena, n, Vec2);
    Vec2* outer = ArenaPushArray(&g_arena, n, Vec2);
    for (u64 i = 0; i < n; i++)
    {
        const Vec2& prev = points[(i + n - 1) % n];
        const Vec2& cur  = points[i];
        const Vec2& next = points[(i + 1) % n];
        const Vec2 e0 = Normalize2D(cur.x - prev.x, cur.y - prev.y);
        const Vec2 e1 = Normalize2D(next.x - cur.x, next.y - cur.y);
        float dx = (e0.y + e1.y) * 0.5f * side;
        float dy = -(e0.x + e1.x) * 0.5f * side;
        const float d2 = dx * dx + dy * dy;
        if (d2 > 0.000001f)
        {
            const float inv = Min(1.0f / d2, 100.0f);
            dx *= inv;
            dy *= inv;
        }
        dx *= 0.5f;
        dy *= 0.5f;
        inner[i] = { cur.x - dx, cur.y - dy };
        outer[i] = { cur.x + dx, cur.y + dy };
    }

    Color clear = color;
    clear.a = 0.0f;
    u32 at = 0;
    for (u64 i = 1; i + 1 < n; i++)
    {
        v[at++] = { inner[0],     color, uv };
        v[at++] = { inner[i],     color, uv };
        v[at++] = { inner[i + 1], color, uv };
    }
    for (u64 i = 0; i < n; i++)
    {
        const u64 j = (i + 1) % n;
        v[at++] = { inner[i], color, uv };
        v[at++] = { outer[i], clear, uv };
        v[at++] = { outer[j], clear, uv };
        v[at++] = { inner[i], color, uv };
        v[at++] = { outer[j], clear, uv };
        v[at++] = { inner[j], color, uv };
    }
    ArenaPopTo(&g_arena, arena_pos);
    Submit2D("2D Convex", first, texture, scissor);
}

//Polyline with mitered joins and a 1px feathered edge on both sides
void DrawPolyline(ArrayView<const Vec2> points, float thickness, Color color, bool closed, const SimpleRect& scissor)
{
    const u64 n = points.count;
    if (n < 2 || color.a <= 0.0f)
        return;
    float bx0, by0, bx1, by1;
    Bounds2D(points, thickness + 2.0f, &bx0, &by0, &bx1, &by1);
    if (!Visible2D(bx0, by0, bx1, by1, scissor))
        return;
    if (thickness < 1.0f)
    {
        //thin lines fade instead of getting thinner than a pixel
        color.a *= Max(thickness, 0.0f);
        thickness = 1.0f;
    }
    const u64 segments = closed ? n : n - 1;

    Vec2 uv;
    const TextureID texture = Solid2DTexture(&uv);
    const u32 first = Get2DVertexCount();
    Vertex_PTC* v = Reserve2D((u32)(segments * 18));
    if (!v)
        return;

    const u64 arena_pos = ArenaPos(&g_arena);
    Vec2* normals = ArenaPushArray(&g_arena, n, Vec2);
    Vec2* offsets = ArenaPushArray(&g_arena, n, Vec2);
    for (u64 i = 0; i < segments; i++)
    {
        const Vec2& a = points[i];
        const Vec2& b = points[(i + 1) % n];
        const Vec2 d = Normalize2D(b.x - a.x, b.y - a.y);
        normals[i] = { d.y, -d.x };
    }
    for (u64 i = 0; i < n; i++)
    {
        if (!closed && (i == 0 || i == n - 1))
        {
            offsets[i] = normals[i == 0 ? 0 : n - 2];
            continue;
        }
        const Vec2& n0 = normals[(i + segments - 1) % segments];
        const Vec2& n1 = normals[i % segments];
        float dx = (n0.x + n1.x) * 0.5f;
        float dy = (n0.y + n1.y) * 0.5f;
        const float d2 = dx * dx + dy * dy;
        if (d2 > 0.000001f)
        {
            const float inv = Min(1.0f / d2, 4.0f); //clamp sharp miters
            dx *= inv;
            dy *= inv;
        }
        offsets[i] = { dx, dy };
    }

    Color clear = color;
    clear.a = 0.0f;
    const float core = thickness * 0.5f;
    const float fringe = core + 1.0f;
    u32 at = 0;
    for (u64 s = 0; s < segments; s++)
    {
        const Vec2& pa = points[s];
        const Vec2& pb = points[(s + 1) % n];
        const Vec2 oa = offsets[s];
        const Vec2 ob = offsets[(s + 1) % n];
        const Vec2 a_out  = { pa.x + oa.x * fringe, pa.y + oa.y * fringe };
        const Vec2 a_top  = { pa.x + oa.x * core,   pa.y + oa.y * core   };
        const Vec2 a_bot  = { pa.x - oa.x * core,   pa.y - oa.y * core   };
        const Vec2 a_out2 = { pa.x - oa.x * fringe, pa.y - oa.y * fringe };
        const Vec2 b_out  = { pb.x + ob.x * fringe, pb.y + ob.y * fringe };
        const Vec2 b_top  = { pb.x + ob.x * core,   pb.y + ob.y * core   };
        const Vec2 b_bot  = { pb.x - ob.x * core,   pb.y - ob.y * core   };
        const Vec2 b_out2 = { pb.x - ob.x * fringe, pb.y - ob.y * fringe };
        //outer fringe
        v[at++] = { a_out, clear, uv }; v[at++] = { b_out, clear, uv }; v[at++] = { a_top, color, uv };
        v[at++] = { a_top, color, uv }; v[at++] = { b_out, clear, uv }; v[at++] = { b_top, color, uv };
        //core
        v[at++] = { a_top, color, uv }; v[at++] = { b_top, color, uv }; v[at++] = { a_bot, color, uv };
        v[at++] = { a_bot, color, uv }; v[at++] = { b_top, color, uv }; v[at++] = { b_bot, color, uv };
        //inner fringe
        v[at++] = { a_bot, color, uv }; v[at++] = { b_bot, color, uv }; v[at++] = { a_out2, clear, uv };
        v[at++] = { a_out2, clear, uv }; v[at++] = { b_bot, color, uv }; v[at++] = { b_out2, clear, uv };
    }
    ArenaPopTo(&g_arena, arena_pos);
    Submit2D("2D Polyline", first, texture, scissor);
}

void DrawLine(Vec2 a, Vec2 b, float thickness, Color color, const SimpleRect& scissor)
{
    //Axis aligned lines are pixel snapped rectangles so they stay crisp
    if (a.x == b.x || a.y == b.y)
    {
        const float t = Max(thickness, 1.0f);
        if (thickness < 1.0f)
            color.a *= Max(thickness, 0.0f);
        const float x0 = Min(a.x, b.x);
        const float y0 = Min(a.y, b.y);
        const float w  = fabsf(b.x - a.x);
        const float h  = fabsf(b.y - a.y);
        if (a.y == b.y)
            DrawRect(MakeRect2D(floorf(x0 - t * 0.5f + 0.5f), floorf(y0 - t * 0.5f + 0.5f), floorf(w + t + 0.5f), floorf(t + 0.5f)), color, scissor);
        else
            DrawRect(MakeRect2D(floorf(x0 - t * 0.5f + 0.5f), floorf(y0 - t * 0.5f + 0.5f), floorf(t + 0.5f), floorf(h + t + 0.5f)), color, scissor);
        return;
    }
    const Vec2 points[2] = { a, b };
    DrawPolyline(CreateArrayView(points, 2), thickness, color, false, scissor);
}

static u32 ArcSegments(float radius, float angle)
{
    const u32 n = (u32)(fabsf(angle) / 6.2831853f * Clamp(radius * 1.5f, 12.0f, 96.0f));
    return n < 3 ? 3 : n;
}

//Appends arc points to 'out' (arena array), returns the new count
static u32 PathArc(Vec2* out, u32 at, Vec2 c, float r, float a0, float a1)
{
    const u32 segments = ArcSegments(r, a1 - a0);
    for (u32 i = 0; i <= segments; i++)
    {
        const float a = a0 + (a1 - a0) * (float)i / (float)segments;
        out[at++] = { c.x + cosf(a) * r, c.y + sinf(a) * r };
    }
    return at;
}

//radii: x = top left, y = top right, z = bottom right, w = bottom left
static ArrayView<const Vec2> PathRoundedRect(float x, float y, float w, float h, Vec4 radii)
{
    const float max_r = Min(w, h) * 0.5f;
    const float r[4] = { Min(radii.x, max_r), Min(radii.y, max_r), Min(radii.z, max_r), Min(radii.w, max_r) };
    u32 cap = 4;
    for (i32 i = 0; i < 4; i++)
        cap += ArcSegments(r[i], 1.5707964f) + 1;
    Vec2* path = ArenaPushArray(&g_arena, cap, Vec2);
    const float pi = 3.14159265f;
    u32 n = 0;
    if (r[0] > 0) n = PathArc(path, n, { x + r[0],     y + r[0]     }, r[0], pi, pi * 1.5f);
    else path[n++] = { x, y };
    if (r[1] > 0) n = PathArc(path, n, { x + w - r[1], y + r[1]     }, r[1], pi * 1.5f, pi * 2.0f);
    else path[n++] = { x + w, y };
    if (r[2] > 0) n = PathArc(path, n, { x + w - r[2], y + h - r[2] }, r[2], 0.0f, pi * 0.5f);
    else path[n++] = { x + w, y + h };
    if (r[3] > 0) n = PathArc(path, n, { x + r[3],     y + h - r[3] }, r[3], pi * 0.5f, pi);
    else path[n++] = { x, y + h };
    return CreateArrayView((const Vec2*)path, (u64)n);
}

void DrawRectRounded(SimpleRect rect, Vec4 radii, Color color, const SimpleRect& scissor)
{
    const float x = Min(rect.left, rect.right);
    const float y = Min(rect.top, rect.bot);
    const float w = fabsf(rect.right - rect.left);
    const float h = fabsf(rect.bot - rect.top);
    if (w <= 0 || h <= 0 || color.a <= 0.0f)
        return;
    if (radii.x <= 0 && radii.y <= 0 && radii.z <= 0 && radii.w <= 0)
    {
        DrawRect(rect, color, scissor);
        return;
    }
    if (!Visible2D(x - 1, y - 1, x + w + 1, y + h + 1, scissor))
        return;
    const u64 arena_pos = ArenaPos(&g_arena);
    DrawConvexPolygon(PathRoundedRect(x, y, w, h, radii), color, scissor);
    ArenaPopTo(&g_arena, arena_pos);
}

void DrawRectRoundedOutline(SimpleRect rect, float radius, float thickness, Color color, const SimpleRect& scissor)
{
    const float x = Min(rect.left, rect.right);
    const float y = Min(rect.top, rect.bot);
    const float w = fabsf(rect.right - rect.left);
    const float h = fabsf(rect.bot - rect.top);
    if (w <= 0 || h <= 0 || thickness <= 0)
        return;
    if (radius <= 0)
    {
        DrawRectOutline(rect, thickness, color, scissor);
        return;
    }
    if (!Visible2D(x - thickness, y - thickness, x + w + thickness, y + h + thickness, scissor))
        return;
    //stroke centered on the inset path so the outline stays inside the rect
    const float inset = thickness * 0.5f;
    const float r = Max(radius - inset, 0.0f);
    const u64 arena_pos = ArenaPos(&g_arena);
    DrawPolyline(PathRoundedRect(x + inset, y + inset, w - inset * 2, h - inset * 2, { r, r, r, r }), thickness, color, true, scissor);
    ArenaPopTo(&g_arena, arena_pos);
}

static ArrayView<const Vec2> PathCircle(Vec2 center, float radius)
{
    const u32 segments = ArcSegments(radius, 6.2831853f);
    Vec2* path = ArenaPushArray(&g_arena, segments, Vec2);
    for (u32 i = 0; i < segments; i++)
    {
        const float a = 6.2831853f * (float)i / (float)segments;
        path[i] = { center.x + cosf(a) * radius, center.y + sinf(a) * radius };
    }
    return CreateArrayView((const Vec2*)path, (u64)segments);
}

void DrawCircle(Vec2 center, float radius, Color color, const SimpleRect& scissor)
{
    if (radius <= 0 || !Visible2D(center.x - radius - 1, center.y - radius - 1, center.x + radius + 1, center.y + radius + 1, scissor))
        return;
    const u64 arena_pos = ArenaPos(&g_arena);
    DrawConvexPolygon(PathCircle(center, radius), color, scissor);
    ArenaPopTo(&g_arena, arena_pos);
}

void DrawCircleOutline(Vec2 center, float radius, float thickness, Color color, const SimpleRect& scissor)
{
    const float pad = radius + thickness + 1;
    if (radius <= 0 || !Visible2D(center.x - pad, center.y - pad, center.x + pad, center.y + pad, scissor))
        return;
    const u64 arena_pos = ArenaPos(&g_arena);
    DrawPolyline(PathCircle(center, radius), thickness, color, true, scissor);
    ArenaPopTo(&g_arena, arena_pos);
}

void DrawArc(Vec2 center, float radius, float angle0, float angle1, float thickness, Color color, const SimpleRect& scissor)
{
    if (radius <= 0)
        return;
    const u64 arena_pos = ArenaPos(&g_arena);
    Vec2* path = ArenaPushArray(&g_arena, ArcSegments(radius, angle1 - angle0) + 1, Vec2);
    const u32 n = PathArc(path, 0, center, radius, angle0, angle1);
    DrawPolyline(CreateArrayView((const Vec2*)path, (u64)n), thickness, color, false, scissor);
    ArenaPopTo(&g_arena, arena_pos);
}

//========================
//          Text
//========================

//Decodes one UTF-8 codepoint starting at text[*i] and advances *i. Invalid bytes decode as '?'.
u32 DecodeUtf8(const char* text, u64 len, u64* i)
{
    const u8* s = (const u8*)text;
    const u8 c = s[*i];
    u32 cp = c;
    u64 extra = 0;
    if (c < 0x80)       { extra = 0; }
    else if (c >= 0xF0) { extra = 3; cp = c & 0x07; }
    else if (c >= 0xE0) { extra = 2; cp = c & 0x0F; }
    else if (c >= 0xC0) { extra = 1; cp = c & 0x1F; }
    else                { (*i)++; return '?'; }
    if (*i + extra >= len)
    {
        *i = len;
        return '?';
    }
    for (u64 k = 1; k <= extra; k++)
    {
        const u8 cc = s[*i + k];
        if ((cc & 0xC0) != 0x80)
        {
            *i += k;
            return '?';
        }
        cp = (cp << 6) | (cc & 0x3F);
    }
    *i += extra + 1;
    return cp;
}

static i32 GlyphAdvance(const CashFont* f, u32 codepoint)
{
    if (codepoint == '\t')
        return f->GetGlyph(' ').advance_x * FONT_TAB_SPACES;
    return f->GetGlyph(codepoint).advance_x;
}

//Unhinted advance in ems
static float GlyphAdvanceEm(const CashFont* f, u32 codepoint)
{
    if (codepoint == '\t')
        return f->GetGlyph(' ').advance_em * FONT_TAB_SPACES;
    //Every codepoint of the table has its advance (see FontBuildRun), even outside the rasterized range
    if (codepoint >= FONT_CHAR_START && codepoint < FONT_CHAR_START + FONT_CHAR_COUNT)
        return f->char_data[codepoint - FONT_CHAR_START].advance_em;
    return f->GetGlyph(codepoint).advance_em;
}

//Emits glyph quads with the baseline at 'baseline', returns the advance in pixels.
//linear_size > 0: the pen moves by the unhinted advances at that size (text width is exactly proportional to
//linear_size whatever atlas size draws it), otherwise by the hinted atlas advances * scale.
static float DrawTextInternal(const CashFont* f, ArrayView<const char> text, Vec2 baseline, float scale, Color color, const SimpleRect& scissor, float linear_size = 0.0f)
{
    if (!f->ready)
        return 0.0f; //async load still running
    const bool linear = linear_size > 0.0f;
    const float line_top = baseline.y - (float)f->info.ascender * scale;
    const float line_bot = baseline.y - (float)f->info.descender * scale;
    float pen = baseline.x;
    const bool snap = !linear && IsNearZero(scale - 1.0f);
    //Linear text at the atlas size: the pen stays fractional (layout) but each glyph quad lands on whole pixels (crisp)
    const bool snap_glyphs = linear && IsNearZero(scale - 1.0f);
    if (snap_glyphs)
        baseline.y = floorf(baseline.y + 0.5f);
    if (snap)
    {
        pen = floorf(pen + 0.5f);
        baseline.y = floorf(baseline.y + 0.5f);
    }
    const float start = pen;
    if (!Visible2D(pen, line_top, (float)gfx.window_size.x, line_bot, scissor) || color.a <= 0.0f)
    {
        //still report the advance for layout
        for (u64 i = 0; i < text.count;)
        {
            const u32 cp = DecodeUtf8(text.data, text.count, &i);
            pen += linear ? GlyphAdvanceEm(f, cp) * linear_size : (float)GlyphAdvance(f, cp) * scale;
        }
        return pen - start;
    }

    const u32 first = Get2DVertexCount();
    for (u64 i = 0; i < text.count;)
    {
        const u32 cp = DecodeUtf8(text.data, text.count, &i);
        const Glyph& g = f->GetGlyph(cp);
        const float advance = linear ? GlyphAdvanceEm(f, cp) * linear_size : (float)GlyphAdvance(f, cp) * scale;
        if (g.size.x > 0 && g.size.y > 0 && cp != '\t')
        {
            const float x0 = snap_glyphs ? floorf(pen + 0.5f) + (float)g.offset.x : pen + (float)g.offset.x * scale;
            const float y0 = baseline.y - (float)g.offset.y * scale;
            const float x1 = x0 + (float)g.size.x * scale;
            const float y1 = y0 + (float)g.size.y * scale;
            if (Visible2D(x0, y0, x1, y1, scissor))
            {
                Vertex_PTC* v = Reserve2D(6);
                if (!v)
                    break;
                Quad2D(v, x0, y0, x1, y1, color, g.uvs);
            }
        }
        pen += advance;
    }
    Submit2D("2D Text", first, f->texture, scissor);
    SetLast2DTexture(f->texture, f->white_uv);
    return pen - start;
}

void DrawText(ArrayView<const char> string, Vec2 bot_left_p, Color color, FontID font, const SimpleRect& scissor)
{
    const CashFont* f = s_fonts.Get(font);
    VALIDATE_M(f, LogLevel_Warning, "Trying to draw text (%.*s) with non-existant font", (i32)string.count, string.data);
    //Matches the original console layout: baseline 2 pixels above the given position
    DrawTextInternal(f, string, { bot_left_p.x, bot_left_p.y - 2.0f }, 1.0f, color, scissor);
}

void DrawString(Vec2 location, Color color, FontID font, const SimpleRect& scissor, const char* fmt, ...)
{
    va_list args;
    va_start(args, fmt);
    const char* buffer = ArenaPushArgs(&g_arena, fmt, args);
    va_end(args);

    if (buffer)
        DrawText(CreateArrayView(buffer, (u64)strlen(buffer)), location, color, font, scissor);
}
void DrawString(Vec2 location, Color color, FontID font, const SimpleRect& scissor, ArrayView<const char> text)
{
    DrawText(text, location, color, font, scissor);
}

float DrawStringTopLeft(Vec2 top_left, Color color, FontID font, const SimpleRect& scissor, ArrayView<const char> text, float scale)
{
    const CashFont* f = s_fonts.Get(font);
    if (!f || !text.count)
        return 0.0f;
    const Vec2 baseline = { top_left.x, top_left.y + (float)f->info.ascender * scale };
    return DrawTextInternal(f, text, baseline, scale, color, scissor);
}

float DrawStringTopLeftLinear(Vec2 top_left, Color color, FontID font, const SimpleRect& scissor, ArrayView<const char> text, float size_px)
{
    const CashFont* f = s_fonts.Get(font);
    if (!f || !text.count || size_px <= 0.0f || f->info.size.y <= 0)
        return 0.0f;
    const float scale = size_px / (float)f->info.size.y; //glyph bitmaps are from the atlas size
    const Vec2 baseline = { top_left.x, top_left.y + f->info.em_ascender * size_px };
    return DrawTextInternal(f, text, baseline, scale, color, scissor, size_px);
}

struct GlyphBitmap {
    u32 codepoint;
    i32 width;
    i32 height;
    u8* coverage;   //width * height, frame arena
};

FontID CreateFont(const char* name, ArrayView<u8> font_data, u32 height_in_pixels)
{
    FontParams params = {};
    params.height_in_pixels = height_in_pixels;
    return CreateFont(name, font_data, params);
}

//Result of rasterizing a font: the thread safe part of CreateFont (no GPU / font table access)
struct FontBuild {
    char name[64];
    bool ok;
    FontInfo info;
    u32 first_char;
    u32 last_char;
    Vec2 white_uv;
    Glyph glyphs[FONT_CHAR_COUNT];
    u8* atlas;              //malloc, freed by FontBuildApply / FontBuildFree
    i32 atlas_size;
    //Workers must not log (the console is not thread safe): messages are logged by FontBuildLog on the main thread
    LogLevel log_level;
    char log[256];
};

static void FontBuildSetLog(FontBuild* b, LogLevel level, const char* fmt, ...)
{
    if (b->log[0] && b->log_level == LogLevel_Error)
        return; //keep the first error
    va_list args;
    va_start(args, fmt);
    vsnprintf(b->log, sizeof(b->log), fmt, args);
    va_end(args);
    b->log_level = level;
}

static void FontBuildLog(FontBuild* b)
{
    if (b->log[0])
        Log("CashRendering", b->log_level, "%s", b->log);
    b->log[0] = 0;
}

static void FontBuildFree(FontBuild* b)
{
    free(b->atlas);
    b->atlas = nullptr;
}

//Rasterizes and packs all glyphs. Uses the calling thread's g_arena for scratch memory.
static bool HasGlyphInRange(u32 codepoint, u32 first_char, u32 last_char)
{
    return codepoint >= first_char && codepoint <= last_char;
}

static void FontBuildRun(FontBuild* b, ArrayView<u8> font_data, const FontParams& params)
{
    ZoneScoped;
    ZoneTextF("%s, %u px", b->name, params.height_in_pixels);
    b->ok = false;
    const char* name = b->name;
    const u32 first_char = Max(params.first_char, (u32)FONT_CHAR_START);
    const u32 last_char  = Min(params.last_char, (u32)(FONT_CHAR_START + FONT_CHAR_COUNT - 1));
    if (first_char > last_char || !params.height_in_pixels)
    {
        FontBuildSetLog(b, LogLevel_Error, "Invalid font params for %s", name);
        return;
    }
    const u32 glyph_count = last_char - first_char + 1;

    FT_Library ft;
    {
        ZoneScopedN("Init FreeType");
        if (FT_Init_FreeType(&ft))
        {
            FontBuildSetLog(b, LogLevel_Error, "Failed to create FreeType Library (%s)", name);
            return;
        }
    }
    Defer{ FT_Done_FreeType(ft); };
    FT_Face face;
    {
        ZoneScopedN("FreeType New Memory Face");
        if (FT_New_Memory_Face(ft, font_data.data, (FT_Long)font_data.Bytes(), 0, &face))
        {
            FontBuildSetLog(b, LogLevel_Error, "Failed to create FreeType Memory Face (%s)", name);
            return;
        }
    }
    Defer{ FT_Done_Face(face); };
    {
        ZoneScopedN("FreeType Set Pixel Faces");
        if (FT_Set_Pixel_Sizes(face, 0, params.height_in_pixels))
        {
            FontBuildSetLog(b, LogLevel_Error, "Failed to set Pixel Sizes (%s)", name);
            return;
        }
    }

    b->first_char = first_char;
    b->last_char = last_char;
    b->info.ascender = (i32)(face->size->metrics.ascender >> 6);
    b->info.descender = (i32)(face->size->metrics.descender >> 6);
    b->info.line_height = (i32)(face->size->metrics.height >> 6);
    b->info.size.x = (i32)(face->size->metrics.max_advance >> 6);
    b->info.size.y = (i32)params.height_in_pixels;
    b->info.is_mono_space = FT_IS_FIXED_WIDTH(face);
    //Size independent metrics straight from the design units (no hinting, no rounding)
    const bool scalable = FT_IS_SCALABLE(face) && face->units_per_EM > 0;
    const float units_per_em = scalable ? (float)face->units_per_EM : 0.0f;
    if (scalable)
    {
        b->info.em_ascender = (float)face->ascender / units_per_em;
        b->info.em_descender = (float)face->descender / units_per_em;
        b->info.em_line_height = (float)face->height / units_per_em;
    }
    else
    {
        const float h = (float)params.height_in_pixels;
        b->info.em_ascender = (float)b->info.ascender / h;
        b->info.em_descender = (float)b->info.descender / h;
        b->info.em_line_height = (float)b->info.line_height / h;
    }
    memset(b->glyphs, 0, sizeof(b->glyphs));
    //Rasterize every glyph once into the frame arena. The coverage is the average of
    //the LCD subpixels (same look as before, single channel).
    const u64 arena_pos = ArenaPos(&g_arena);
    Defer{ ArenaPopTo(&g_arena, arena_pos); };
    GlyphBitmap* bitmaps = ArenaPushArray(&g_arena, glyph_count, GlyphBitmap);
    const FT_Int32 flags = FT_LOAD_FORCE_AUTOHINT | FT_LOAD_TARGET_LCD;
    u64 total_area = 0;
    {
        ZoneScopedN("Load Glyphs");
        const char* zone_text = ArenaPush(&g_arena, "Glyph Count: %i", glyph_count);
        ZoneText(zone_text, strlen(zone_text));
        for (u32 i = 0; i < glyph_count; i++)
        {
            const u32 codepoint = first_char + i;
            GlyphBitmap& bm = bitmaps[i];
            bm.codepoint = codepoint;
            if (FT_Load_Char(face, codepoint, flags))
                continue;
            if (params.bold)
                FT_GlyphSlot_Embolden(face->glyph);
            if (face->glyph->format != FT_GLYPH_FORMAT_BITMAP && FT_Render_Glyph(face->glyph, FT_RENDER_MODE_LCD))
                continue;

            const FT_Bitmap& bmp = face->glyph->bitmap;
            const bool lcd = bmp.pixel_mode == FT_PIXEL_MODE_LCD;
            bm.width = (i32)(lcd ? bmp.width / 3 : bmp.width);
            bm.height = (i32)bmp.rows;

            Glyph& g = b->glyphs[codepoint - FONT_CHAR_START];
            g.size = { bm.width, bm.height };
            g.offset = { face->glyph->bitmap_left, face->glyph->bitmap_top };
            // Advance is stored in 1/64th of a pixel, so bitshift right by 6 to get true pixels
            g.advance_x = (i32)(face->glyph->advance.x >> 6);
            FT_Fixed design_advance = 0;
            if (scalable && !FT_Get_Advance(face, face->glyph->glyph_index, FT_LOAD_NO_SCALE, &design_advance))
            {
                g.advance_em = (float)design_advance / units_per_em;
                //FT_GlyphSlot_Embolden widens outline glyphs by 1/24 em
                if (params.bold && design_advance)
                    g.advance_em += 1.0f / 24.0f;
            }
            else
                g.advance_em = (float)g.advance_x / (float)params.height_in_pixels;

            if (bm.width <= 0 || bm.height <= 0 || !bmp.buffer)
                continue;
            bm.coverage = ArenaPushArray(&g_arena, (u64)bm.width * (u64)bm.height, u8);
            for (i32 row = 0; row < bm.height; row++)
            {
                const u8* src = bmp.buffer + (i64)row * bmp.pitch;
                u8* dst = bm.coverage + (i64)row * bm.width;
                for (i32 col = 0; col < bm.width; col++)
                {
                    if (lcd)
                        dst[col] = (u8)(((u32)src[col * 3 + 0] + src[col * 3 + 1] + src[col * 3 + 2]) / 3);
                    else if (bmp.pixel_mode == FT_PIXEL_MODE_GRAY)
                        dst[col] = src[col];
                    else if (bmp.pixel_mode == FT_PIXEL_MODE_MONO)
                        dst[col] = (u8)((src[col >> 3] & (0x80 >> (col & 7))) ? 255 : 0);
                }
            }
            total_area += (u64)(bm.width + 1) * (u64)(bm.height + 1);
        }
        //Linear advances for every codepoint in the table, also outside the rasterized range (those draw as '?'),
        //so linear measurements are the same for every size of a face even when the ranges differ
        const float fallback_em = b->glyphs[(HasGlyphInRange('?', first_char, last_char) ? '?' : first_char) - FONT_CHAR_START].advance_em;
        for (u32 codepoint = FONT_CHAR_START; codepoint < FONT_CHAR_START + FONT_CHAR_COUNT; codepoint++)
        {
            if (HasGlyphInRange(codepoint, first_char, last_char))
                continue;
            Glyph& g = b->glyphs[codepoint - FONT_CHAR_START];
            g.advance_em = fallback_em;
            FT_Fixed design_advance = 0;
            const FT_UInt glyph_index = FT_Get_Char_Index(face, codepoint);
            if (scalable && glyph_index && !FT_Get_Advance(face, glyph_index, FT_LOAD_NO_SCALE, &design_advance))
                g.advance_em = (float)design_advance / units_per_em + ((params.bold && design_advance) ? 1.0f / 24.0f : 0.0f);
        }
    }

    //Pack into the smallest square atlas that fits everything (last rect is the white block)
    const u32 rect_count = glyph_count + 1;
    stbrp_rect* rects = ArenaPushArray(&g_arena, rect_count, stbrp_rect);
    i32 atlas_size = 64;
    while ((u64)atlas_size * (u64)atlas_size < total_area + total_area / 4 && atlas_size < FONT_MAX_ATLAS_SIZE)
        atlas_size *= 2;
    for (;;)
    {
        for (u32 i = 0; i < glyph_count; i++)
        {
            rects[i].id = (i32)i;
            rects[i].w = bitmaps[i].coverage ? bitmaps[i].width + 1 : 0;
            rects[i].h = bitmaps[i].coverage ? bitmaps[i].height + 1 : 0;
        }
        rects[glyph_count].id = (i32)glyph_count;
        rects[glyph_count].w = FONT_WHITE_BLOCK + 1;
        rects[glyph_count].h = FONT_WHITE_BLOCK + 1;

        const u64 node_pos = ArenaPos(&g_arena);
        stbrp_node* nodes = ArenaPushArray(&g_arena, atlas_size, stbrp_node);
        stbrp_context pack_ctx;
        stbrp_init_target(&pack_ctx, atlas_size, atlas_size, nodes, atlas_size);
        const bool all_packed = stbrp_pack_rects(&pack_ctx, rects, (i32)rect_count) == 1;
        ArenaPopTo(&g_arena, node_pos);
        if (all_packed || atlas_size >= FONT_MAX_ATLAS_SIZE)
        {
            if (!all_packed)
                FontBuildSetLog(b, LogLevel_Warning, "Font %s (%upx) does not fit in a %i atlas, some glyphs are missing", name, params.height_in_pixels, atlas_size);
            break;
        }
        atlas_size *= 2;
    }

    const u64 atlas_bytes = (u64)atlas_size * (u64)atlas_size;
    u8* atlas = (u8*)calloc(1, atlas_bytes);
    if (!atlas)
    {
        FontBuildSetLog(b, LogLevel_Error, "Failed to allocate font atlas for %s", name);
        return;
    }
    const float inv = 1.0f / (float)atlas_size;
    for (u32 i = 0; i < rect_count; i++)
    {
        const stbrp_rect& r = rects[i];
        if (!r.was_packed || r.w == 0)
            continue;
        if (i == glyph_count)
        {
            for (i32 y = 0; y < FONT_WHITE_BLOCK; y++)
                for (i32 x = 0; x < FONT_WHITE_BLOCK; x++)
                    atlas[(r.y + y) * atlas_size + (r.x + x)] = 255;
            b->white_uv = { (float)(r.x + FONT_WHITE_BLOCK / 2) * inv, (float)(r.y + FONT_WHITE_BLOCK / 2) * inv };
            continue;
        }
        const GlyphBitmap& bm = bitmaps[i];
        for (i32 y = 0; y < bm.height; y++)
            memcpy(&atlas[(r.y + y) * atlas_size + r.x], &bm.coverage[y * bm.width], bm.width);
        Glyph& g = b->glyphs[bm.codepoint - FONT_CHAR_START];
        g.uvs.left  = (float)r.x * inv;
        g.uvs.top   = (float)r.y * inv;
        g.uvs.right = (float)(r.x + bm.width) * inv;
        g.uvs.bot   = (float)(r.y + bm.height) * inv;
    }
    //glyphs that did not fit are not drawn
    for (u32 i = 0; i < glyph_count; i++)
    {
        if (!rects[i].was_packed)
            b->glyphs[bitmaps[i].codepoint - FONT_CHAR_START].size = {};
    }

    b->atlas = atlas;
    b->atlas_size = atlas_size;
    b->ok = true;
}

//Main thread: copies a finished build into the font and uploads the atlas
static void FontBuildApply(CashFont* f, FontBuild* b)
{
    f->first_char = b->first_char;
    f->last_char = b->last_char;
    f->info = b->info;
    f->white_uv = b->white_uv;
    memcpy(f->char_data, b->glyphs, sizeof(f->char_data));
    TextureParams tp = {
        .size = { b->atlas_size, b->atlas_size, 0 },
        .msaa_samples = 1,
        .mip_count = 1,

        .dimension = TextureDimension_2D,
        .format = TextureFormat_R8_UNORM,   //only coverage, drawn with s_2d.font_pipeline
        .type = TextureType_Texture,
        .update = TextureUpdateType_Immutable,
    };
    const u64 atlas_bytes = (u64)b->atlas_size * (u64)b->atlas_size;
    f->texture = CreateTextureAndUpload(b->name, tp, CreateArrayView(b->atlas, atlas_bytes));
    f->ready = f->texture.IsValid();
    f->failed = !f->ready;
    FontBuildFree(b);
}

FontID CreateFont(const char* name, ArrayView<u8> font_data, const FontParams& params)
{
    ZoneScoped;
    FontBuild* b = new FontBuild();
    snprintf(b->name, sizeof(b->name), "%s", name ? name : "Font");
    FontBuildRun(b, font_data, params);
    FontBuildLog(b);
    FontID id = {};
    if (b->ok)
    {
        CashFont* f = s_fonts.New();
        if (f)
        {
            FontBuildApply(f, b);
            id = s_fonts.IdOf(f);
        }
    }
    FontBuildFree(b);
    delete b;
    return id;
}

//========================
//     Async font loads
//========================
#define MAX_FONT_LOADS 256

struct FontLoad {
    FontID id;
    FontParams params;
    ArrayView<u8> data;
    Atomic<AsyncStatus> status = {};
    bool cancelled = false;
    FontBuild build;
};

struct FontLoadJob : Job {
    FontLoad* load = nullptr;
    void RunJob() override
    {
        FontBuildRun(&load->build, load->data, load->params);
    }
};

static FontLoad* s_font_loads[MAX_FONT_LOADS];
static i32 s_font_load_count = 0;
static u32 s_font_generation = 0;

FontID CreateFontAsync(const char* name, ArrayView<u8> font_data, const FontParams& params)
{
    ZoneScoped;
    VALIDATE_VM(OnMainThread(), {}, LogLevel_Error, "%s", "CreateFontAsync() must be called from the main thread");
    if (s_font_load_count >= MAX_FONT_LOADS)
        return CreateFont(name, font_data, params);

    CashFont* f = s_fonts.New();
    VALIDATE_VM(f, {}, LogLevel_Error, "%s", "Failed to create new font");
    f->ready = false;
    f->failed = false;

    FontLoad* load = new FontLoad();
    load->id = s_fonts.IdOf(f);
    load->params = params;
    load->data = font_data;
    snprintf(load->build.name, sizeof(load->build.name), "%s", name ? name : "Font");
    s_font_loads[s_font_load_count++] = load;

    FontLoadJob* job = new FontLoadJob();
    job->load = load;
    job->status = &load->status;
    Threading::GetInstance().SubmitJob(job);
    return s_fonts.IdOf(f);
}

//Main thread, once per frame: uploads finished loads
static void FontLoadsUpdate()
{
    ZoneScoped;
    for (i32 i = 0; i < s_font_load_count;)
    {
        FontLoad* load = s_font_loads[i];
        if (load->status.load() != AsyncStatus_FetchedSuccess)
        {
            i++;
            continue;
        }
        FontBuildLog(&load->build);
        CashFont* f = load->cancelled ? nullptr : s_fonts.Get(load->id);
        if (f)
        {
            if (load->build.ok)
                FontBuildApply(f, &load->build);
            else
                f->failed = true;
            s_font_generation++;
        }
        FontBuildFree(&load->build);
        delete load;
        s_font_loads[i] = s_font_loads[--s_font_load_count];
    }
}

AsyncStatus GetAsyncStatus(FontID id)
{
    const CashFont* f = s_fonts.Get(id);
    if (!f)
        return AsyncStatus_Empty;
    if (f->ready)
        return AsyncStatus_FetchedSuccess;
    return f->failed ? AsyncStatus_FetchedFailed : AsyncStatus_Fetching;
}

u32 GetFontGeneration()
{
    return s_font_generation;
}

void DeleteFont(FontID& id)
{
    CashFont* f = s_fonts.Get(id);
    if (!f)
        return;
    //A running load keeps its memory until the job finished (freed in FontLoadsUpdate)
    for (i32 i = 0; i < s_font_load_count; i++)
    {
        if (s_font_loads[i]->id == id)
            s_font_loads[i]->cancelled = true;
    }
    if (f->texture.IsValid())
    {
        if (s_2d.last_texture == f->texture)
            s_2d.last_texture = {};
        DeleteTexture(f->texture);
    }
    s_fonts.Erase(id);
    id = {};
}

void FontRenderUpdate()
{
    ZoneScoped;
    FontLoadsUpdate();
    //Upload data to gpu
    const u32 count = Get2DVertexCount();
    if (count)
    {
        ZoneScopedN("Uploading 2D vertices");
        GpuBufferUpload(s_2d.vertex_buffer, s_2d.vertices.data, count, sizeof(Vertex_PTC));
    }
    {
        ZoneScopedN("Clearing 2D vertices");
        ArenaClear(&s_2d.vertices);
        s_2d.last_texture = {};
        s_2d.warned_full = false;
    }
}

const FontInfo& GetFontInfo(FontID id)
{
    const CashFont* f = s_fonts.Get(id);
    static const FontInfo s_no_font = {};
    VALIDATE_VM(f, s_no_font, LogLevel_Error, "Failed to get font: %u:%u", id.index, id.generation);
    return f->info;
}

i32 CalcFontWidth(FontID id, u64 count, const char* s)
{
    const CashFont* f = s_fonts.Get(id);
    VALIDATE_VM(f, 0, LogLevel_Error, "Failed to get font: %u:%u", id.index, id.generation);
    if (!f->ready)
        return 0;

    i32 width = 0;
    for (u64 i = 0; i < count && s[i];)
        width += GlyphAdvance(f, DecodeUtf8(s, count, &i));
    return width;
}

const char* FontGetCharacterAt(FontID id, const char* s, float pixel_loc)
{
    const CashFont* f = s_fonts.Get(id);
    VALIDATE_VM(f, nullptr, LogLevel_Error, "Failed to get font: %u:%u", id.index, id.generation);
    if (!f->ready)
        return nullptr;

    const u64 len = strlen(s);
    float width = 0;
    for (u64 i = 0; i < len;)
    {
        const u64 at = i;
        width += (float)GlyphAdvance(f, DecodeUtf8(s, len, &i));
        if (width > pixel_loc)
            return s + at;
    }
    return nullptr;
}

float CalcFontWidthLinear(FontID id, ArrayView<const char> text, float size_px)
{
    const CashFont* f = s_fonts.Get(id);
    if (!f || !f->ready)
        return 0.0f;
    float em = 0.0f;
    for (u64 i = 0; i < text.count;)
        em += GlyphAdvanceEm(f, DecodeUtf8(text.data, text.count, &i));
    return em * size_px;
}

u64 FontGetIndexAtXLinear(FontID id, ArrayView<const char> text, float size_px, float x)
{
    const CashFont* f = s_fonts.Get(id);
    if (!f || !f->ready || x <= 0.0f || size_px <= 0.0f)
        return 0;
    //Compared in ems so the result does not depend on size_px when x scales with it
    const float x_em = x / size_px;
    float pen = 0.0f;
    for (u64 i = 0; i < text.count;)
    {
        const u64 at = i;
        const float advance = GlyphAdvanceEm(f, DecodeUtf8(text.data, text.count, &i));
        if (x_em < pen + advance * 0.5f)
            return at;
        pen += advance;
    }
    return text.count;
}

u64 FontGetIndexAtX(FontID id, ArrayView<const char> text, float x)
{
    const CashFont* f = s_fonts.Get(id);
    if (!f || !f->ready || x <= 0.0f)
        return 0;
    float pen = 0.0f;
    for (u64 i = 0; i < text.count;)
    {
        const u64 at = i;
        const float advance = (float)GlyphAdvance(f, DecodeUtf8(text.data, text.count, &i));
        if (x < pen + advance * 0.5f)
            return at;
        pen += advance;
    }
    return text.count;
}



//========================
//       Draw Call
//========================


//Draw calls are recorded in submission order into an arena that is cleared after RenderDrawCalls()
static Arena s_draws = {};
static u64 s_draw_count = 0;

static DrawCall* GetDrawCalls()
{
    return (DrawCall*)s_draws.data;
}

static bool SameBindings(const Bindings& a, const Bindings& b)
{
    if (a.vertex_buffer != b.vertex_buffer || a.index_buffer != b.index_buffer)
        return false;
    if (a.read_textures.used != b.read_textures.used || a.samplers.used != b.samplers.used)
        return false;
    for (u64 i = 0; i < a.read_textures.used; i++)
        if (a.read_textures[i] != b.read_textures[i])
            return false;
    for (u64 i = 0; i < a.samplers.used; i++)
        if (a.samplers[i] != b.samplers[i])
            return false;
    return true;
}

static bool SameTargets(const DrawCallParams& a, const DrawCallParams& b)
{
    if (a.draw_to_backbuffer != b.draw_to_backbuffer)
        return false;
    if (a.draw_to_backbuffer)
        return true;
    for (i32 i = 0; i < MAX_COLOR_ATTACHMENTS; i++)
        if (a.color_targets[i] != b.color_targets[i])
            return false;
    return a.depth_stencil_target == b.depth_stencil_target;
}

//True when the draw call wants an attachment cleared (so it needs its own render pass)
static bool NeedsClear(const DrawCallParams& p)
{
    for (i32 i = 0; i < MAX_COLOR_ATTACHMENTS; i++)
        if (p.color_actions[i].clear_on_load && (p.draw_to_backbuffer ? i == 0 : p.color_targets[i].IsValid()))
            return true;
    const bool has_depth = p.draw_to_backbuffer || p.depth_stencil_target.IsValid();
    return has_depth && (p.depth_action.clear_on_load || p.stencil_action.clear_on_load) && !p.draw_to_backbuffer;
}

static bool SameScissor(const SimpleRect& a, const SimpleRect& b)
{
    return a.left == b.left && a.bot == b.bot && a.right == b.right && a.top == b.top;
}

//Same pipeline, bindings and uniforms: nothing has to be set again between the two draws
static bool SameState(const DrawCall& a, const DrawCallParams& b, const DrawUniform* b_uniforms)
{
    if (a.params.pipeline != b.pipeline || a.params.uniforms.used != b.uniforms.used)
        return false;
    for (u64 i = 0; i < b.uniforms.used; i++)
        if (a.uniforms[i].data != b_uniforms[i].data) //the same value has the same copy
            return false;
    return SameBindings(a.params.bindings, b.bindings);
}

//A draw call can be folded into the previous one when everything matches and its
//vertices directly follow the previous range. 2D drawing relies on this for batching.
static bool CanAppendDrawCall(const DrawCall& last, const DrawCallParams& next, const DrawUniform* next_uniforms)
{
    const DrawCallParams& prev = last.params;
    if (prev.bindings.index_buffer.IsValid() || NeedsClear(next))
        return false;
    if (prev.vertex_index + prev.vertex_length != next.vertex_index)
        return false;
    return SameScissor(prev.scissor, next.scissor) && SameTargets(prev, next) && SameState(last, next, next_uniforms);
}

//No Tracy zone: called hundreds of times per frame, the "Sokol draws" plot has the number
bool CreateDrawCall(const char* name, const DrawCallParams& params)
{
    if (!s_draws.data)
        s_draws = ArenaAlloc(Mebibytes(256));

    DrawUniform uniforms[MAX_SHADER_UNIFORMS] = {};
    for (u64 i = 0; i < params.uniforms.used; i++)
    {
        uniforms[i] = GetUniformCopy(params.uniforms[i]);
        VALIDATE_V(uniforms[i].data, false);
    }

    if (s_draw_count)
    {
        DrawCall& last = GetDrawCalls()[s_draw_count - 1];
        if (CanAppendDrawCall(last, params, uniforms))
        {
            last.params.vertex_length += params.vertex_length;
            return true;
        }
    }

    DrawCall* draw = (DrawCall*)ArenaPush(&s_draws, sizeof(DrawCall), alignof(DrawCall));
    VALIDATE_V(draw, false);
    new (draw) DrawCall();
    s_draw_count++;
    draw->name.CopyReplaceFrom(name);
    draw->params = params;
    memcpy(draw->uniforms, uniforms, sizeof(uniforms));
    return true;
}







//========================
//    General Render
//========================

void RenderDrawCalls()
{
    ZoneScoped;

    FontRenderUpdate();
    SysGpuZone gpu_zone("Draw Calls");

    sg_swapchain swapchain = {};
    SysGetRenderSwapchain(&swapchain);

    //Consecutive draw calls with the same attachments share one render pass
    const DrawCallParams* pass_params = nullptr;    //first draw call of the open pass, null when no pass is open
    const DrawCall* applied = nullptr;  //draw call that set the current pipeline, bindings and uniforms
    Vec2I pass_size = {};
    bool pass_scissored = false;

    DrawCall* draws = GetDrawCalls();
    for (u64 draw_index = 0; draw_index < s_draw_count; draw_index++)
    {
        DrawCall* draw = &draws[draw_index];
        const DrawCallParams& params = draw->params;
        const GfxPipeline* pipe = GetPipeline(params.pipeline);
        const Bindings& bind = params.bindings;
        GfxGpuBuffer* vert = GetGpuBuffer(bind.vertex_buffer);
        ASSERT(vert);
        GfxGpuBuffer* ind = GetGpuBuffer(bind.index_buffer);
        if (!vert || !pipe)
        {
            DebugPrint("No Vertex buffer or pipeline bound to draw, skipping: %s", draw->name.data);
            continue;
        }

        if (!pass_params || !SameTargets(*pass_params, params) || NeedsClear(params))
        {
            if (pass_params)
                sg_end_pass();

            sg_pass pass = {};
            pass.compute = false;
            //Set Actions
            //color
            static_assert(SG_MAX_COLOR_ATTACHMENTS == MAX_COLOR_ATTACHMENTS);
            for (i32 i = 0; i < SG_MAX_COLOR_ATTACHMENTS; i++)
            {
                pass.action.colors[i].load_action = params.color_actions[i].clear_on_load ? SG_LOADACTION_CLEAR : SG_LOADACTION_LOAD;
                pass.action.colors[i].store_action = _SG_STOREACTION_DEFAULT;
                pass.action.colors[i].clear_value = ToSokol(params.color_actions[i].clear_color);
            }
            //depth
            pass.action.depth.load_action = params.depth_action.clear_on_load ? SG_LOADACTION_CLEAR : SG_LOADACTION_LOAD;
            pass.action.depth.store_action = SG_STOREACTION_STORE;  //the default throws the depth away, a later pass or shader may need it
            pass.action.depth.clear_value = params.depth_action.clear_value;
            //stencil
            pass.action.stencil.load_action = params.stencil_action.clear_on_load ? SG_LOADACTION_CLEAR : SG_LOADACTION_LOAD;
            pass.action.stencil.store_action = SG_STOREACTION_STORE;
            pass.action.stencil.clear_value = params.stencil_action.clear_value;

            //Bind Attachments
            pass_size = {};
            if (params.draw_to_backbuffer)
            {
                //Backbuffer Render Target
                pass.swapchain = swapchain;
                pass_size = { swapchain.width, swapchain.height };
            }
            else
            {
                //Offscreen Render Target
                for (i32 i = 0; i < SG_MAX_COLOR_ATTACHMENTS; i++)
                {
                    GfxTexture* t = GetTexture(params.color_targets[i]);
                    if (t)
                    {
                        pass.attachments.colors[i] = t->write_view;
                        if (!pass_size.x)
                            pass_size = { t->params.size.x, t->params.size.y };
                    }
                }
                GfxTexture* depth_texture = GetTexture(params.depth_stencil_target);
                if (depth_texture)
                {
                    pass.attachments.depth_stencil = depth_texture->write_view;
                    if (!pass_size.x)
                        pass_size = { depth_texture->params.size.x, depth_texture->params.size.y };
                }
            }

            pass.label = draw->name.data;
            sg_begin_pass(&pass);
            pass_params = &params;
            applied = nullptr;  //a new pass starts without any state
            pass_scissored = false;
        }

        if (!applied || !SameState(*applied, params, draw->uniforms))
        {
            applied = draw;
            sg_apply_pipeline(pipe->pipeline);
            sg_bindings sb = {};
            sb.vertex_buffers[0] = vert->buffer;
            sb.vertex_buffer_offsets[0] = {};
            sb.index_buffer = ind ? ind->buffer : sg_buffer();
            sb.index_buffer_offset = {};

            for (i32 i = 0; i < bind.read_textures.used; i++)
            {
                GfxTexture* t = GetTexture(bind.read_textures[i]);
                if (!t)
                {
                    DebugPrint("Added element to read_textures but no valid texture: %i '%s'", i, draw->name.data);
                    FAIL;
                    continue;
                }
                sb.views[i] = t->read_view;
            }
            for (i32 i = 0; i < bind.samplers.used; i++)
            {
                if (bind.samplers[i].IsValid())
                {
                    GfxSampler* s = GetSampler(bind.samplers[i]);
                    if (!s)
                    {
                        DebugPrint("Added element to samplers but no valid sampler: %i '%s'", i, draw->name.data);
                        FAIL;
                        continue;
                    }
                    sb.samplers[i] = s->sampler;
                }
            }
            sg_apply_bindings(&sb);

            //Constant Buffer / Uniforms
            static_assert(SG_MAX_UNIFORMBLOCK_BINDSLOTS >= MAX_SHADER_UNIFORMS);
            for (u64 i = 0; i < params.uniforms.used; i++)
            {
                const DrawUniform& u = draw->uniforms[i];
                const sg_range range = { .ptr = u.data, .size = u.size };
                sg_apply_uniforms((i32)u.slot, &range);
            }
        }

        //Scissor rects use a bottom left origin: left/bot is the corner, right/top the opposite one.
        //An all zero rect means no scissor. Scissor state persists inside a pass, so draws without
        //a scissor reset it to the whole target when an earlier draw in the same pass set one.
        if (!IsNearZero(params.scissor.left)    ||
            !IsNearZero(params.scissor.bot)     ||
            !IsNearZero(params.scissor.right)   ||
            !IsNearZero(params.scissor.top))
        {
            //Rounded outwards: sg_apply_scissor_rectf() truncates, which cuts off partly covered pixels
            const SimpleRect& r = params.scissor;
            const i32 x0 = (i32)floorf(Min(r.left, r.right));
            const i32 y0 = (i32)floorf(Min(r.bot, r.top));
            const i32 x1 = (i32)ceilf(Max(r.left, r.right));
            const i32 y1 = (i32)ceilf(Max(r.bot, r.top));
            sg_apply_scissor_rect(x0, y0, x1 - x0, y1 - y0, false);
            pass_scissored = true;
        }
        else if (pass_scissored)
        {
            sg_apply_scissor_rect(0, 0, pass_size.x, pass_size.y, false);
            pass_scissored = false;
        }

        ASSERT(!params.bindings.index_buffer.IsValid());//not implemented yet
        sg_draw(params.vertex_index, params.vertex_length, 1);
    }
    if (pass_params)
        sg_end_pass();

    //Not inside the loop: applied points at an earlier draw call
    for (u64 draw_index = 0; draw_index < s_draw_count; draw_index++)
        draws[draw_index].~DrawCall();

    ArenaClear(&s_draws);
    s_draw_count = 0;
    ArenaClear(&s_uniform_copies);
    s_uniform_frame++;
}

//========================
//    Sokol Profiling
//========================
//Sends what sokol does to Tracy: a zone per pass and debug group, plots with the work of every frame, the memory of
//images and buffers, and a message when a buffer, shader or pipeline is created.
//Most hooks are called once per sokol call, not before and after it, so single calls can be counted but not timed.
#ifdef TRACY_ENABLE

#define MAX_SOKOL_ZONES 16

//Memory pools in Tracy
static const char* const s_sokol_image_pool = "Sokol images";
static const char* const s_sokol_buffer_pool = "Sokol buffers";

static struct SokolProfiler {
    //Reset every frame
    struct Counters {
        i64 passes;
        i64 draws;
        i64 vertices;
        i64 pipelines;
        i64 bindings;
        i64 uniforms;
        i64 scissors;
        i64 dispatches;
        i64 images_created;
        i64 upload_bytes;   //images, buffers and uniforms
    } frame;
    Counters pass_start;    //values when the current pass began

    //Open zones: passes and debug groups can be nested
    TracyCZoneCtx zones[MAX_SOKOL_ZONES];
    i32 zone_count;

    //Ids of everything alive
    std::unordered_set<u32> images;
    std::unordered_set<u32> buffers;
    std::unordered_set<u32> views;
} s_sokol_profiler;

static void SokolZoneBegin(const char* name)
{
    SokolProfiler& s = s_sokol_profiler;
    if (s.zone_count < MAX_SOKOL_ZONES)
    {
        const u64 location = ___tracy_alloc_srcloc_name(__LINE__, __FILE__, strlen(__FILE__), __FUNCTION__, strlen(__FUNCTION__), name, strlen(name), 0);
        s.zones[s.zone_count] = ___tracy_emit_zone_begin_alloc(location, true);
    }
    s.zone_count++;
}

static void SokolZoneEnd(const char* text = nullptr)
{
    SokolProfiler& s = s_sokol_profiler;
    VALIDATE(s.zone_count > 0);
    s.zone_count--;
    if (s.zone_count >= MAX_SOKOL_ZONES)
        return;
    if (text)
        ___tracy_emit_zone_text(s.zones[s.zone_count], text, strlen(text));
    ___tracy_emit_zone_end(s.zones[s.zone_count]);
}

static void SokolCreatedMessage(const char* type, const char* label, sg_resource_state state)
{
    char text[256];
    const bool failed = state == SG_RESOURCESTATE_FAILED || state == SG_RESOURCESTATE_INVALID;
    snprintf(text, sizeof(text), "Sokol: %s %s: %s", failed ? "failed to create" : "created", type, label ? label : "(no label)");
    TracyMessageC(text, strlen(text), failed ? tracy::Color::Red : tracy::Color::SkyBlue);
}

//Tracy identifies memory by its address: sokol ids are never 0 and are not reused, so they can take that place
static void* SokolMemoryAddress(u32 id)
{
    return (void*)(uintptr_t)id;
}

static u64 SokolImageBytes(const sg_image_desc& desc)
{
    u64 bytes = 0;
    for (i32 mip = 0; mip < desc.num_mipmaps; mip++)
    {
        const i32 slices = desc.type == SG_IMAGETYPE_3D ? Max(desc.num_slices >> mip, 1) : desc.num_slices;
        bytes += (u64)sg_query_surface_pitch(desc.pixel_format, Max(desc.width >> mip, 1), Max(desc.height >> mip, 1), 1) * (u64)slices;
    }
    return bytes * (u64)Max(desc.sample_count, 1);
}

static void SokolImageCreated(const sg_image_desc* desc, sg_image image)
{
    const sg_resource_state state = sg_query_image_state(image);
    if (state != SG_RESOURCESTATE_VALID && state != SG_RESOURCESTATE_UNSEALED)
    {
        SokolCreatedMessage("image", desc->label, state);
        return;
    }
    s_sokol_profiler.frame.images_created++;    //no message: there can be many
    s_sokol_profiler.frame.upload_bytes += (i64)desc->data.size;
    if (s_sokol_profiler.images.insert(image.id).second)
        TracyAllocN(SokolMemoryAddress(image.id), (size_t)SokolImageBytes(*desc), s_sokol_image_pool);
}

static void SokolImageDestroyed(sg_image image)
{
    if (s_sokol_profiler.images.erase(image.id))
        TracyFreeN(SokolMemoryAddress(image.id), s_sokol_image_pool);
}

static void SokolBufferCreated(const sg_buffer_desc* desc, sg_buffer buffer)
{
    const sg_resource_state state = sg_query_buffer_state(buffer);
    SokolCreatedMessage("buffer", desc->label, state);
    if (state != SG_RESOURCESTATE_VALID && state != SG_RESOURCESTATE_UNSEALED)
        return;
    s_sokol_profiler.frame.upload_bytes += (i64)desc->data.size;
    if (s_sokol_profiler.buffers.insert(buffer.id).second)
        TracyAllocN(SokolMemoryAddress(buffer.id), desc->size, s_sokol_buffer_pool);
}

static void SokolBufferDestroyed(sg_buffer buffer)
{
    if (s_sokol_profiler.buffers.erase(buffer.id))
        TracyFreeN(SokolMemoryAddress(buffer.id), s_sokol_buffer_pool);
}

static void SokolDraw(i32 elements, i32 instances)
{
    s_sokol_profiler.frame.draws++;
    s_sokol_profiler.frame.vertices += (i64)elements * instances;
}

static void SokolBeginPass(const sg_pass* pass)
{
    SokolProfiler& s = s_sokol_profiler;
    s.frame.passes++;
    s.pass_start = s.frame;
    SokolZoneBegin(pass->label ? pass->label : (pass->compute ? "Compute Pass" : "Render Pass"));
}

static void SokolEndPass()
{
    const SokolProfiler& s = s_sokol_profiler;
    char text[128];
    snprintf(text, sizeof(text), "%lld draws, %lld vertices", (long long)(s.frame.draws - s.pass_start.draws), (long long)(s.frame.vertices - s.pass_start.vertices));
    SokolZoneEnd(text);
}

static void SokolCommit()
{
    SokolProfiler& s = s_sokol_profiler;
    TracyPlot("Sokol passes", s.frame.passes);
    TracyPlot("Sokol draws", s.frame.draws);
    TracyPlot("Sokol vertices", s.frame.vertices);
    TracyPlot("Sokol pipeline changes", s.frame.pipelines);
    TracyPlot("Sokol binding changes", s.frame.bindings);
    TracyPlot("Sokol uniform updates", s.frame.uniforms);
    TracyPlot("Sokol scissor changes", s.frame.scissors);
    if (s.frame.dispatches)
        TracyPlot("Sokol dispatches", s.frame.dispatches);
    TracyPlot("Sokol uploads", s.frame.upload_bytes);
    TracyPlot("Sokol images created", s.frame.images_created);
    //These come from pools with a fixed size (sg_desc)
    TracyPlot("Sokol images alive", (i64)s.images.size());
    TracyPlot("Sokol views alive", (i64)s.views.size());
    TracyPlot("Sokol buffers alive", (i64)s.buffers.size());
    s.frame = {};
}

static void SokolProfilerInit()
{
    TracyPlotConfig("Sokol uploads", tracy::PlotFormatType::Memory, false, true, 0);

    //Not used: alloc_*, dealloc_* and fail_* (only handles, no work), samplers, seal_*, apply_viewport and reset_state_cache
    sg_trace_hooks hooks = {};
    hooks.make_image        = [](const sg_image_desc* desc, sg_image image, void*)          { SokolImageCreated(desc, image); };
    hooks.init_image        = [](sg_image image, const sg_image_desc* desc, void*)          { SokolImageCreated(desc, image); };
    hooks.destroy_image     = [](sg_image image, void*)                                     { SokolImageDestroyed(image); };
    hooks.uninit_image      = [](sg_image image, void*)                                     { SokolImageDestroyed(image); };
    hooks.make_buffer       = [](const sg_buffer_desc* desc, sg_buffer buffer, void*)       { SokolBufferCreated(desc, buffer); };
    hooks.init_buffer       = [](sg_buffer buffer, const sg_buffer_desc* desc, void*)       { SokolBufferCreated(desc, buffer); };
    hooks.destroy_buffer    = [](sg_buffer buffer, void*)                                   { SokolBufferDestroyed(buffer); };
    hooks.uninit_buffer     = [](sg_buffer buffer, void*)                                   { SokolBufferDestroyed(buffer); };
    hooks.make_view         = [](const sg_view_desc*, sg_view view, void*)                  { s_sokol_profiler.views.insert(view.id); };
    hooks.init_view         = [](sg_view view, const sg_view_desc*, void*)                  { s_sokol_profiler.views.insert(view.id); };
    hooks.destroy_view      = [](sg_view view, void*)                                       { s_sokol_profiler.views.erase(view.id); };
    hooks.uninit_view       = [](sg_view view, void*)                                       { s_sokol_profiler.views.erase(view.id); };
    hooks.make_shader       = [](const sg_shader_desc* desc, sg_shader shader, void*)       { SokolCreatedMessage("shader", desc->label, sg_query_shader_state(shader)); };
    hooks.init_shader       = [](sg_shader shader, const sg_shader_desc* desc, void*)       { SokolCreatedMessage("shader", desc->label, sg_query_shader_state(shader)); };
    hooks.make_pipeline     = [](const sg_pipeline_desc* desc, sg_pipeline pipeline, void*) { SokolCreatedMessage("pipeline", desc->label, sg_query_pipeline_state(pipeline)); };
    hooks.init_pipeline     = [](sg_pipeline pipeline, const sg_pipeline_desc* desc, void*) { SokolCreatedMessage("pipeline", desc->label, sg_query_pipeline_state(pipeline)); };

    hooks.write_buffer_unsealed = [](const sg_write_buffer_desc* desc, void*)               { s_sokol_profiler.frame.upload_bytes += (i64)(desc->size ? desc->size : desc->src.data.size); };
    hooks.write_image_unsealed  = [](const sg_write_image_desc* desc, void*)                { s_sokol_profiler.frame.upload_bytes += (i64)desc->src.data.size; };
    hooks.write_buffer_transient = hooks.write_buffer_unsealed;
    hooks.write_image_transient  = hooks.write_image_unsealed;

    hooks.begin_pass        = [](const sg_pass* pass, void*)                                { SokolBeginPass(pass); };
    hooks.end_pass          = [](void*)                                                     { SokolEndPass(); };
    hooks.apply_scissor_rect = [](int, int, int, int, bool, void*)                          { s_sokol_profiler.frame.scissors++; };
    hooks.apply_pipeline    = [](sg_pipeline, void*)                                        { s_sokol_profiler.frame.pipelines++; };
    hooks.apply_bindings    = [](const sg_bindings*, void*)                                 { s_sokol_profiler.frame.bindings++; };
    hooks.apply_uniforms    = [](int, const sg_range* data, void*)                          { s_sokol_profiler.frame.uniforms++; s_sokol_profiler.frame.upload_bytes += (i64)data->size; };
    hooks.draw              = [](int, int elements, int instances, void*)                   { SokolDraw(elements, instances); };
    hooks.draw_ex           = [](int, int elements, int instances, int, int, void*)         { SokolDraw(elements, instances); };
    hooks.dispatch          = [](int, int, int, void*)                                      { s_sokol_profiler.frame.dispatches++; };
    hooks.commit            = [](void*)                                                     { SokolCommit(); };
    hooks.push_debug_group  = [](const char* name, void*)                                   { SokolZoneBegin(name); };
    hooks.pop_debug_group   = [](void*)                                                     { SokolZoneEnd(); };
    sg_install_trace_hooks(&hooks);
}

#else

static void SokolProfilerInit() {}

#endif

bool RenderInitSokol()
{
    ZoneScoped;
    SysRenderInitDesc sys_desc = {};
    sys_desc.size = gfx.window_size;
    sys_desc.sample_count = 1;
    sys_desc.no_depth_buffer = true;

#ifdef WIN32
    gfx.backend = CashRenderBackend_D3D11;
#elif defined(LINUX)
    gfx.backend = CashRenderBackend_Vulkan;
#elif defined(MACOS)
    gfx.backend = CashRenderBackend_Metal_Macos;
#else
#error what is this OS supposed to support?
#endif

    sys_desc.backend = gfx.backend;
    if (!SysRenderInit(&sys_desc))
        return false;   //without a device sg_setup() would crash

    sg_desc desc = { };
    //desc.environment.defaults.color_format = SG_PIXELFORMAT_RGBA8;
    //desc.environment.defaults.depth_format = SG_PIXELFORMAT_DEPTH_STENCIL;
    SysGetRenderEnvironment(&desc.environment);
    //TODO(CSH): override allocator with custom frame temp memory?
    desc.allocator;     // optional memory allocation hooks.  Default is malloc and free
    desc.logger = { SgLogFunc, nullptr };
    //Every font size is its own texture (image + view), the defaults (128 images, 256 views) run out quickly
    desc.image_pool_size = 1024;
    desc.view_pool_size = 2048;
    //Vulkan only: the StreamUpdate buffers and ImGui (vertices and font texture) of one frame have to fit in here.
    //The default (16 MB) is too small for a full 2D vertex buffer and ImGui
    desc.vulkan.transient_staging_buffer_size = (int)(MAX_2D_VERTS * sizeof(Vertex_PTC) + Mebibytes(16));
    sg_setup(&desc);
    SokolProfilerInit();
    return sg_isvalid();
}
void RenderDestroySokol()
{
    if (sg_isvalid())
        sg_shutdown();
    SysRenderDestroy();
}

void UpdateBackbuffers()
{
    const Vec3I win = Vec3I(gfx.window_size, 1);
    if (gfx.hdr_target.IsValid())
    {
        GfxTexture* tex = GetTexture(gfx.hdr_target);
        if (tex->params.size.xy != win.xy)
            TextureResize(gfx.hdr_target, win);
    }
    else
    {
        TextureParams params = {
            .size = win,
            .msaa_samples = 1,
            .mip_count = 1,
            .dimension = TextureDimension_2D,
            .format = TextureFormat_RGBA16_FLOAT,
            .type = TextureFlag_ColorTarget,
            .update = TextureUpdateType_Immutable,
        };
        gfx.hdr_target = CreateTextureAndUpload("HDR Render Target", params, {});
    }
}

//The images are files (png, ...) of the same icon in different sizes, in any order
static void SetWindowIcon(ArrayView<const ArrayView<const u8>> app_icons)
{
    ZoneScoped;
    //On Windows SDL already uses the icon of the exe and Windows picks the size it needs from it. SDL_SetWindowIcon()
    //would replace it with one image that is scaled for everything, so it is only for programs without such an icon.
    if (OSHasExeIcon())
        return;

    std::vector<SDL_Surface*> surfaces;
    std::vector<stbi_uc*> images;
    //SDL wants the size for a display without scaling first (32 pixels), the others are for high DPI displays
    const i32 normal_size = 32;
    u64 first = 0;
    for (u64 i = 0; i < app_icons.count; i++)
    {
        const ArrayView<const u8> icon = app_icons[i];
        if (!icon.IsValid())
            continue;
        Vec2I size;
        stbi_uc* pixels = stbi_load_from_memory(icon.data, (i32)icon.Bytes(), &size.x, &size.y, nullptr, 4);
        if (!pixels)
        {
            DebugPrint("Warning: Failed to get the pixels of icon: %i", (i32)i);
            FAIL;
            continue;
        }
        images.push_back(pixels);
        SDL_Surface* surface = SDL_CreateSurfaceFrom(size.x, size.y, SDL_PIXELFORMAT_RGBA32, pixels, sizeof(u32) * size.x);
        if (!surface)
            continue;
        surfaces.push_back(surface);
        //the smallest one that is large enough, else the largest one
        const i32 best = surfaces[first]->w;
        if (best < normal_size ? size.x > best : (size.x >= normal_size && size.x < best))
            first = surfaces.size() - 1;
    }

    if (surfaces.size())
    {
        for (u64 i = 0; i < surfaces.size(); i++)
        {
            if (i != first)
                SDL_AddSurfaceAlternateImage(surfaces[first], surfaces[i]);
        }
        if (!SDL_SetWindowIcon(gfx.window, surfaces[first]))
            DebugPrint("Warning: Failed to set the window icon: %s", SDL_GetError());
    }

    for (SDL_Surface* surface : surfaces)
        SDL_DestroySurface(surface);
    for (stbi_uc* pixels : images)
        stbi_image_free(pixels);
}

bool CashRenderInit(const char* app_name, ArrayView<const ArrayView<const u8>> app_icons)
{
    ZoneScoped;
    VALIDATE_VM(SDL_Init(SDL_INIT_VIDEO), false, LogLevel_Error, "SDL_Init failed: %s", SDL_GetError());

    {
        const float normalRatio = 16.0f / 9.0f;
        SDL_Rect screen_size = {};
        SDL_GetDisplayBounds(SDL_GetPrimaryDisplay(), &screen_size);
        gfx.screen_size = { screen_size.w, screen_size.h };
#if 1
        //gfx.window_size = { 1280, 720 };
        gfx.window_size = { 1024, 600 };
        gfx.window_size = gfx.window_size * SysMonitorScale();
#else
        float screen_scale = 1.5;
        if (displayRatio < normalRatio)
        {
            window_size.x = i32(float(mode->width) / screen_scale);
            window_size.y = i32(float(mode->width) / normalRatio);
        }
        else
        {
            window_size.y = i32(mode->height / screen_scale);
            window_size.x = i32(normalRatio * window_size.y);
        }
#endif
    }


    u32 window_flags = SDL_WINDOW_HIDDEN | SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY;
#ifdef LINUX
    window_flags |= SDL_WINDOW_VULKAN;
#endif
    gfx.window = SDL_CreateWindow(app_name, gfx.window_size.x, gfx.window_size.y, window_flags);
    if (!gfx.window)
    {
        DebugPrint("Failed to create window: %s", SDL_GetError());
        FAIL;
        return false;
    }
    SDL_GetWindowSizeInPixels(gfx.window, &gfx.window_size.x, &gfx.window_size.y);

#if 1
    VALIDATE_VM(RenderInitSokol(), false, LogLevel_Error, "Failed to create the renderer");
#else
#if defined(WIN32)
    SDL_SetHint(SDL_HINT_RENDER_DRIVER, "direct3d11");
#elif defined(LINUX)
    SDL_SetHint(SDL_HINT_RENDER_DRIVER, "vulkan");
#else
    #error "Unsupported platform for render driver configuration!"
#endif
    gfx.context = SDL_CreateRenderer(gfx.window, nullptr);
    if (!gfx.context)
    {
        DebugPrint("Error: SDL_CreateRenderer(): %s\n", SDL_GetError());
        return false;
    }
    SDL_SetRenderVSync(gfx.context, 1);
#endif

    {// Vertex_PTC
        VertexParams params[] = {
            { 0, 0, offsetof(Vertex_PTC, position),  VertexFormat_Float2,    VertexSemantic_Position,    0, VertexStep_Vertex, 0 },
            { 1, 0, offsetof(Vertex_PTC, color),     VertexFormat_Float4,    VertexSemantic_Color,       0, VertexStep_Vertex, 0 },
            { 2, 0, offsetof(Vertex_PTC, uv),        VertexFormat_Float2,    VertexSemantic_TexCoord,    0, VertexStep_Vertex, 0 },
        };
        gfx.vertex_2d_layout = CreateVertexLayout(CreateArrayView(params));
    }
    {// Vertex_PNTC
        VertexParams params[] = {
            { 0, 0, offsetof(Vertex_PNTC, position), VertexFormat_Float3,   VertexSemantic_Position,    0, VertexStep_Vertex, 0 },
            { 1, 0, offsetof(Vertex_PNTC, normal),   VertexFormat_Float3,   VertexSemantic_Normal,      0, VertexStep_Vertex, 0 },
            { 2, 0, offsetof(Vertex_PNTC, uv),       VertexFormat_Float2,   VertexSemantic_TexCoord,    0, VertexStep_Vertex, 0 },
            { 3, 0, offsetof(Vertex_PNTC, color),    VertexFormat_Float4,   VertexSemantic_Color,       0, VertexStep_Vertex, 0 },
        };
        gfx.vertex_pntc_layout = CreateVertexLayout(CreateArrayView(params));
    }

    {
        Vertex_PTC verts[] = {
            { { -1.0f, +1.0f }, White, { 0.0f, 0.0f }, },  // Top Left
            { { -1.0f, -3.0f }, White, { 0.0f, 2.0f }, },  // Bot Left
            { { +3.0f, +1.0f }, White, { 2.0f, 0.0f }, }   // Top Right
        };

        {
            GpuBufferParams params = {
                .name = "Fullscreen Triangle VB",
                .flags = GpuBufferFlag_Immutable,
                .type = GpuBufferType_Vertex,
            };
            gfx.vertex_2d_verts = CreateGpuBuffer(params);
        }
        GpuBufferUpload(gfx.vertex_2d_verts, verts);
    }

    s_gfx.pass_action.colors[0].load_action = SG_LOADACTION_CLEAR;
    s_gfx.pass_action.colors[0].clear_value = ToSokol(background_color);

    {
        const sg_shader_desc* desc = Blit2D_shader_desc(ToSokol(gfx.backend));
        const ShaderParams params = {
            .name = "Blit 2D Shader",
            .vertex_layout = gfx.vertex_2d_layout,
        };
        gfx.blit2d_shader = CreateShader(params, desc);
    }
    {
        const sg_shader_desc* desc = Font2D_shader_desc(ToSokol(gfx.backend));
        const ShaderParams params = {
            .name = "Font Shader",
            .vertex_layout = gfx.vertex_2d_layout,
        };
        gfx.font_shader = CreateShader(params, desc);
    }
    VALIDATE_V(gfx.blit2d_shader.IsValid() && gfx.font_shader.IsValid(), false);

    gfx.blend_normal = {
        .enabled = true,
        .src_factor_rgb = BlendFactor_SrcAlpha,
        .dst_factor_rgb = BlendFactor_OneMinusSrcAlpha,
        .op_rgb      = BlendOp_Add,
        .src_factor_alpha = BlendFactor_One,
        .dst_factor_alpha = BlendFactor_OneMinusSrcAlpha,
        .op_alpha    = BlendOp_Add,
    };

    gfx.blend_no_color_write = {
        .enabled = false,
        .src_factor_rgb = BlendFactor_SrcAlpha,
        .dst_factor_rgb = BlendFactor_OneMinusSrcAlpha,
        .op_rgb      = BlendOp_Add,
        .src_factor_alpha = BlendFactor_One,
        .dst_factor_alpha = BlendFactor_One,
        .op_alpha    = BlendOp_Add,
    };

    gfx.stencil_2d = {
        .enabled = false,
        .front_face = {
            .compare = GpuCompareFunc_Always,
            .fail_op        = StencilOp_Keep,
            .depth_fail_op  = StencilOp_Keep,
            .pass_op        = StencilOp_Replace,
        },
        .back_face = {
            .compare = GpuCompareFunc_Always,
            .fail_op        = StencilOp_Keep,
            .depth_fail_op  = StencilOp_DecrClamp,
            .pass_op        = StencilOp_Keep,
        },
        .read_mask    = 0,
        .write_mask   = 0,
        .ref_value    = 0,
    };

    UpdateBackbuffers();

    {
        sg_swapchain swapchain;
        SysGetRenderSwapchain(&swapchain);
        GfxShader* shader = GetShader(gfx.blit2d_shader);

        VertexData* vertex_layout = s_gfx.vertex_layouts.Get(shader->params.vertex_layout);
        sg_pipeline_desc desc = {
            .shader = shader->shader,
            .layout = vertex_layout->state,
            .color_count = 1,
            .primitive_type = SG_PRIMITIVETYPE_TRIANGLES,
            .index_type = SG_INDEXTYPE_NONE,
            .cull_mode = SG_CULLMODE_NONE,
            .face_winding = SG_FACEWINDING_CCW,
            .sample_count = 1,
            .label = "Resolve Backbuffer Pipeline",
        };
        desc.depth.compare = SG_COMPAREFUNC_ALWAYS; //ignore depth
        desc.colors[0].pixel_format = swapchain.color_format;
        desc.colors[0].write_mask   = SG_COLORMASK_RGBA;
        desc.colors[0].blend        = ToSokol(gfx.blend_normal);
        desc.colors[0].blend.enabled = false;
        s_gfx.final_render_pipeline = sg_make_pipeline(&desc);
    }
    {
        sg_sampler_desc desc = {
            .min_filter = SG_FILTER_LINEAR,
            .mag_filter = SG_FILTER_LINEAR,
        };
        s_gfx.final_render_sampler = sg_make_sampler(&desc);
    }

    {
        SamplerParams params = {
        .min_filter = SamplerFilter_Linear,
        .mag_filter = SamplerFilter_Linear,
        .mipmap_filter = SamplerFilter_Linear,
        .wrap_u = SamplerWrap_Repeat,
        .wrap_v = SamplerWrap_Repeat,
        .wrap_w = SamplerWrap_Repeat,
        .min_lod = 0.0f,
        .max_lod = FLT_MAX,
        .border_color = SamplerBorderColor_TransparentBlack,
        .compare_func = GpuCompareFunc_Never,
        .max_anisotropy = 16,
        };
        params.name = "Basic Anisotropic Sampler";
        gfx.common_anisotropic_sampler = CreateSampler(params);
        params.max_anisotropy = 1;
        params.name = "Basic Sampler";
        gfx.common_sampler = CreateSampler(params);
    }
    {
        u8 pixel_texture_data[] = { 255, 255, 255, 255 };
        TextureParams params = {
            .size = { 1, 1, 0 },
            .msaa_samples = 1,
            .mip_count = 1,
            .dimension = TextureDimension_2D,
            .format = TextureFormat_RGBA8_UNORM_SRGB,

            .type = TextureType_Texture,
            .update = TextureUpdateType_Immutable,
        };
        gfx.plain_texture = CreateTextureAndUpload("Plain Texture", params, CreateArrayView(pixel_texture_data));
    }

    SDL_SetWindowPosition(gfx.window, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED);

    SetWindowIcon(app_icons);

    FontInit();

    SDL_ShowWindow(gfx.window);
    return true;
}

void CashRenderUpdate(double delta_time)
{
    ZoneScoped;

    SysRenderUpdate(gfx.window_size);
    UpdateBackbuffers();
    Console_OnWindowSize(gfx.window_size);

    ShaderConstants_Blit2D uniform;
    Get2DMatrix(uniform.orthographic);
    UpdateUniform(s_2d.uniform, CreateArrayView((u8*)&uniform, sizeof(uniform)), 0);

    {
        ZoneScopedN("ImGui SDL3 New Frame");
        ImGui_ImplSDL3_NewFrame();
    }
    {
        ZoneScopedN("ImGui SDL Renderer3 New Frame");
        simgui_frame_desc_t desc = {};
        desc.width = gfx.window_size.x;
        desc.height = gfx.window_size.y;
        desc.delta_time = delta_time;
        desc.dpi_scale = SDL_GetWindowPixelDensity(gfx.window); //the mouse events of SDL are in points, the window size in pixels
        simgui_new_frame(&desc);
    }
}

static struct ImguiInputHandler : InputHandler {
    virtual bool OnKeyDown(const SDL_KeyboardEvent& event) override
    {
        // ImGui_ImplSDL3_ProcessEvent requires a SDL_Event and I don't want to pass that around since its mostly unneccesary
        const SDL_Event e = { .key = event };
        ImGui_ImplSDL3_ProcessEvent(&e);
        return ImGui::GetIO().WantCaptureKeyboard;
        // You can read the io.WantCaptureMouse, io.WantCaptureKeyboard flags to tell if dear imgui wants to use your inputs.
        // - When io.WantCaptureMouse is true, do not dispatch mouse input data to your main application, or clear/overwrite your copy of the mouse data.
        // - When io.WantCaptureKeyboard is true, do not dispatch keyboard input data to your main application, or clear/overwrite your copy of the keyboard data.
        // Generally you may always pass all inputs to dear imgui, and hide them from your application based on those two flags.
        //DebugPrint("Event: %i", event.type);
    }
    virtual void OnKeyUp(const SDL_KeyboardEvent& event) override
    {
        const SDL_Event e = { .key = event };
        ImGui_ImplSDL3_ProcessEvent(&e);
    }
    virtual bool OnTextInput(const SDL_TextInputEvent& event) override
    {
        const SDL_Event e = { .text = event };
        ImGui_ImplSDL3_ProcessEvent(&e);
        return ImGui::GetIO().WantTextInput;
    }
    virtual bool OnMouseMotion(const SDL_MouseMotionEvent& event) override
    {
        const SDL_Event e = { .motion = event };
        ImGui_ImplSDL3_ProcessEvent(&e);
        return ImGui::GetIO().WantCaptureMouse;
    }
    virtual bool OnMouseDown(const SDL_MouseButtonEvent& event) override
    {
        const SDL_Event e = { .button = event };
        ImGui_ImplSDL3_ProcessEvent(&e);
        return ImGui::GetIO().WantCaptureMouse;
    }
    virtual void OnMouseUp(const SDL_MouseButtonEvent& event) override
    {
        const SDL_Event e = { .button = event };
        ImGui_ImplSDL3_ProcessEvent(&e);
    }
    virtual bool OnMouseWheel(const SDL_MouseWheelEvent&  event) override
    {
        const SDL_Event e = { .wheel = event };
        ImGui_ImplSDL3_ProcessEvent(&e);
        return ImGui::GetIO().WantCaptureMouse;
    }

    virtual bool OnGeneral(const SDL_Event& event) override
    {
        ImGui_ImplSDL3_ProcessEvent(&event);
        return false;   //window events are for everyone
    }
} s_imgui_input_handler;

void CashImguiInit()
{
    ZoneScoped;
    IMGUI_CHECKVERSION();

    //Creates the ImGui context, so it has to be first
    simgui_desc_t desc = {};
    desc.color_format = GetTexture(gfx.hdr_target)->image_desc.pixel_format;
    desc.depth_format = SG_PIXELFORMAT_NONE;
    desc.sample_count = 1;
    desc.no_default_font = true;
    desc.logger = { SgLogFunc, nullptr };
    simgui_setup(&desc);
    ImGui_ImplSDL3_InitForOther(gfx.window);

    ImGuiIO& io = ImGui::GetIO();
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableGamepad;
    io.IniFilename = NULL;

    ImGui::StyleColorsDark();
    const float main_scale = SysMonitorScale();
    ImGuiStyle& style = ImGui::GetStyle();
    style.ScaleAllSizes(main_scale);
    style.FontScaleDpi = main_scale;

    AddInputHandler(&s_imgui_input_handler);
}
void CashImguiDestroy()
{
    ImGui_ImplSDL3_Shutdown();
    simgui_shutdown();
}

void CashImguiNewFrame(double delta_time)
{
}

//TODO(CSH): Clean this up
// This needs to all be done under RenderDrawCalls
// the imgui pass needs to be done in RenderDrawCalls to the gfx.hdr_target
void CashRender()
{
    ZoneScoped;

    ConsoleRun();

    sg_swapchain swapchain = {};
    SysGetRenderSwapchain(&swapchain);
    {
        ZoneScopedN("ImGui Render");
        SysGpuZone gpu_zone("ImGui");
        sg_pass pass = {};
#if 1
        pass.compute = false;

        //First pass of the frame on hdr_target, so it clears the target.
        //Draw calls (2D, console) are rendered after this on top of ImGui.
        pass.action.colors[0].load_action = SG_LOADACTION_CLEAR;
        pass.action.colors[0].store_action = SG_STOREACTION_STORE;
        pass.action.colors[0].clear_value = ToSokol(gfx.clear_color);
        pass.attachments.colors[0] = GetTexture(gfx.hdr_target)->write_view;
        pass.swapchain;
        pass.label = "ImGui Render Pass";
#else

        pass.action = s_gfx.pass_action;
        pass.swapchain = swapchain;
#endif
        simgui_flush();     //ImGui::Render() and the uploads, has to be outside of a pass
        sg_begin_pass(&pass);

        simgui_draw();
        sg_end_pass();
    }

    RenderDrawCalls();

    {
        //Resolve hdr_target to backbuffer
        SysGpuZone gpu_zone("Resolve (waits for vsync)");    //first use of the backbuffer: blocks until it is free
        sg_pass pass = {};

        pass.action.colors[0].load_action = SG_LOADACTION_DONTCARE; //the triangle covers every pixel
        pass.action.colors[0].store_action = SG_STOREACTION_STORE;

        //pass.attachments.colors[0] = AsGfx(gfx.hdr_target)->view;
        pass.swapchain = swapchain;
        pass.label = "Resolve HDR to Backbuffer";

        sg_begin_pass(&pass);

        sg_apply_pipeline(s_gfx.final_render_pipeline);
        sg_bindings bindings = {};
        bindings.vertex_buffers[0] = GetGpuBuffer(gfx.vertex_2d_verts)->buffer;
        bindings.views[0] = GetTexture(gfx.hdr_target)->read_view;
        bindings.samplers[0] = s_gfx.final_render_sampler;
        sg_apply_bindings(&bindings);

        static_assert(sizeof(ShaderConstants_Blit2D) == sizeof(ShaderConstants_2D_t));
        ShaderConstants_Blit2D uniform = {};
#if 1
        uniform.orthographic = gb_mat4_identity();
#else
        const Vec2 pos = {};
        const Vec2 size = ToVec2(gfx.window_size);
        float L = pos.x;
        float R = pos.x + size.x;
        float T = pos.y;
        float B = pos.y + size.y;
        uniform.orthographic = {
            2.0f/(R-L),   0.0f,           0.0f,       0.0f ,
            0.0f,         2.0f/(T-B),     0.0f,       0.0f ,
            0.0f,         0.0f,           0.5f,       0.0f ,
            (R+L)/(L-R),  (T+B)/(B-T),    0.5f,       1.0f ,};
#endif

        const sg_range range = { &uniform, sizeof(ShaderConstants_Blit2D) };
        sg_apply_uniforms(UB_ShaderConstants_2D, &range);
        sg_draw(0, 3, 1);
        sg_end_pass();
    }
    {
        ZoneScopedN("Commit");
        sg_commit();
    }

    SysRenderPresent();
}

void CashRenderDestroy()
{
    RenderDestroySokol();   //the window is destroyed by OSDestroy()
}