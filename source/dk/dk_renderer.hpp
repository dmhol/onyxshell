// NanoVG for deko3d — from https://github.com/Adubbz/nanovg-deko3d (zlib, see LICENSE in this folder).
// ALTERED for Onyx Shell (this is not the original software):
//   - uses Onyx Shell's own NanoVG (../nanovg/nanovg.h);
//   - texture uploads no longer stall the GPU queue (batched copies, staging memory freed by fence);
//   - fragment uniform buffer size fixed, blend state uses dstAlpha for the alpha channel;
//   - render-target textures (any format) and descriptors for passes outside NanoVG (shader background, thumbnails).
#pragma once

#include <deko3d.hpp>
#include <array>
#include <memory>
#include <optional>
#include <unordered_map>
#include <vector>

#include "framework/CDescriptorSet.h"
#include "framework/CMemPool.h"
#include "framework/CShader.h"
#include "framework/CCmdMemRing.h"
#include "../nanovg/nanovg.h"

// Create flags
enum NVGcreateFlags {
    NVG_ANTIALIAS       = 1<<0,
    NVG_STENCIL_STROKES = 1<<1,
    NVG_DEBUG           = 1<<2,
};

enum VKNVGshaderType {
    NSVG_SHADER_FILLGRAD,
    NSVG_SHADER_FILLIMG,
    NSVG_SHADER_SIMPLE,
    NSVG_SHADER_IMG
};

struct DKNVGtextureDescriptor {
    int width, height;
    int type;
    int flags;
};

struct DKNVGblend {
    int srcRGB;
    int dstRGB;
    int srcAlpha;
    int dstAlpha;
};

enum DKNVGcallType {
    DKNVG_NONE = 0,
    DKNVG_FILL,
    DKNVG_CONVEXFILL,
    DKNVG_STROKE,
    DKNVG_TRIANGLES,
};

struct DKNVGcall {
    int type;
    int image;
    int pathOffset;
    int pathCount;
    int triangleOffset;
    int triangleCount;
    int uniformOffset;
    DKNVGblend blendFunc;
};

struct DKNVGpath {
    int fillOffset;
    int fillCount;
    int strokeOffset;
    int strokeCount;
};

struct DKNVGfragUniforms {
    float scissorMat[12]; // matrices are actually 3 vec4s
    float paintMat[12];
    struct NVGcolor innerCol;
    struct NVGcolor outerCol;
    float scissorExt[2];
    float scissorScale[2];
    float extent[2];
    float radius;
    float feather;
    float strokeMult;
    float strokeThr;
    int texType;
    int type;
};

namespace nvg {
    class DkRenderer;
}

struct DKNVGcontext {
    nvg::DkRenderer *renderer;
    float view[2];
    int fragSize;
    int flags;
    DKNVGcall* calls;
    int ccalls;
    int ncalls;
    DKNVGpath* paths;
    int cpaths;
    int npaths;
    struct NVGvertex* verts;
    int cverts;
    int nverts;
    unsigned char* uniforms;
    int cuniforms;
    int nuniforms;
};

namespace nvg {

    class Texture {
        private:
            const int m_id;
            dk::Image m_image;
            dk::ImageDescriptor m_image_descriptor;
            CMemPool::Handle m_image_mem;
            DKNVGtextureDescriptor m_texture_descriptor;
            DkImageFormat m_format = DkImageFormat_RGBA8_Unorm;
        public:
            Texture(int id);
            ~Texture();

            // render — the image can also be a render target (shader background, thumbnails)
            void Initialize(CMemPool &image_pool, dk::Device device, int type, int w, int h, int image_flags, DkImageFormat format, bool render);

            int GetId() const { return m_id; }
            const DKNVGtextureDescriptor &GetDescriptor() const { return m_texture_descriptor; }
            DkImageFormat GetFormat() const { return m_format; }
            dk::Image &GetImage() { return m_image; }
            dk::ImageDescriptor &GetImageDescriptor() { return m_image_descriptor; }
    };

    class DkRenderer {
        public:
            enum SamplerType : u8 {
                SamplerType_MipFilter = 1 << 0,
                SamplerType_Nearest   = 1 << 1,
                SamplerType_RepeatX   = 1 << 2,
                SamplerType_RepeatY   = 1 << 3,
                SamplerType_Total     = 0x10,
            };
        private:
            static constexpr size_t DynamicCmdSize = 0x20000;
            static constexpr size_t UploadCmdSize = 0x10000;
            static constexpr size_t FragmentUniformSize = sizeof(DKNVGfragUniforms) + 4 - sizeof(DKNVGfragUniforms) % 4;
            static constexpr size_t MaxImages = 0x1000;

            dk::Device m_device;
            dk::Queue m_queue;
            CMemPool &m_image_mem_pool;
            CMemPool &m_code_mem_pool;
            CMemPool &m_data_mem_pool;

            dk::UniqueCmdBuf m_dyn_cmd_buf;
            CCmdMemRing<1> m_dyn_cmd_mem;
            std::optional<CMemPool::Handle> m_vertex_buffer;
            CShader m_vertex_shader;
            CShader m_fragment_shader;
            CMemPool::Handle m_view_uniform_buffer;
            CMemPool::Handle m_frag_uniform_buffer;

            // Texture uploads: copies are recorded here and submitted before the next draw (queue order keeps them first).
            // Staging memory lives until the fence of its batch is signalled.
            dk::UniqueCmdBuf m_upload_cmd_buf;
            CCmdMemRing<4> m_upload_cmd_mem;
            bool m_upload_open = false;
            struct Staging { CMemPool::Handle mem; std::shared_ptr<dk::Fence> fence; };
            std::vector<CMemPool::Handle> m_staging_open;
            std::vector<Staging> m_staging_busy;
            // Deleted textures live until the GPU has finished every frame that could sample them (fence), instead of
            // the CPU waiting for an idle queue on each delete: scrolling a big library frees dozens of covers in a row.
            struct Doomed { std::shared_ptr<Texture> texture; int image; std::shared_ptr<dk::Fence> fence; };
            std::vector<Doomed> m_doomed;

            u32 m_next_texture_id = 1;
            std::unordered_map<int, std::shared_ptr<Texture>> m_textures;   // за номером: шукаємо на кожен виклик малювання
            CDescriptorSet<MaxImages> m_image_descriptor_set;
            CDescriptorSet<SamplerType_Total> m_sampler_descriptor_set;
            std::array<int, MaxImages> m_image_descriptor_mappings;
            int m_last_image_descriptor = 0;

            int AcquireImageDescriptor(dk::CmdBuf cmd, Texture &texture, int image);
            void FreeImageDescriptor(int image);
            void SetUniforms(const DKNVGcontext &ctx, int offset, int image);
            void UpdateVertexBuffer(const void *data, size_t size);
            void UploadImage(Texture &texture, int x, int y, int w, int h, const u8 *data);
            void ReclaimStaging();
            void ReclaimTextures();

            void DrawFill(const DKNVGcontext &ctx, const DKNVGcall &call);
            void DrawConvexFill(const DKNVGcontext &ctx, const DKNVGcall &call);
            void DrawStroke(const DKNVGcontext &ctx, const DKNVGcall &call);
            void DrawTriangles(const DKNVGcontext &ctx, const DKNVGcall &call);

            Texture *FindTexture(int id);
            Texture &NewTexture(int type, int w, int h, int image_flags, DkImageFormat format, bool render);
        public:
            DkRenderer(dk::Device device, dk::Queue queue, CMemPool &image_mem_pool, CMemPool &code_mem_pool, CMemPool &data_mem_pool);
            ~DkRenderer();

            int Create(DKNVGcontext &ctx);
            int CreateTexture(const DKNVGcontext &ctx, int type, int w, int h, int image_flags, const u8 *data);
            int DeleteTexture(const DKNVGcontext &ctx, int id);
            int UpdateTexture(const DKNVGcontext &ctx, int id, int x, int y, int w, int h, const u8 *data);
            int GetTextureSize(const DKNVGcontext &ctx, int id, int *w, int *h);
            const DKNVGtextureDescriptor *GetTextureDescriptor(const DKNVGcontext &ctx, int id);

            void Flush(DKNVGcontext &ctx);

            // Submit pending texture copies now (before own command lists that sample those textures).
            void SubmitUploads();
            // A texture NanoVG can draw (image id) that is also a render target, in any format.
            int CreateRenderTexture(int w, int h, DkImageFormat format, int image_flags);
            dk::Image *GetImage(int id);
            // Handle for sampling a texture in an own pass; the descriptor update goes into cmd.
            DkResHandle TextureHandle(dk::CmdBuf cmd, int id, u8 sampler);
    };

}
