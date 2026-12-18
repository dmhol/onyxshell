// NanoVG for deko3d — from https://github.com/Adubbz/nanovg-deko3d (zlib, see LICENSE in this folder).
// ALTERED for Onyx Shell — see dk_renderer.hpp for the list of changes.
#include "dk_renderer.hpp"

#include <cstring>
#include <switch.h>

namespace nvg {

    namespace {

        constexpr std::array VertexBufferState = { DkVtxBufferState{sizeof(NVGvertex), 0}, };

        constexpr std::array VertexAttribState = {
            DkVtxAttribState{0, 0, offsetof(NVGvertex, x), DkVtxAttribSize_2x32, DkVtxAttribType_Float, 0},
            DkVtxAttribState{0, 0, offsetof(NVGvertex, u), DkVtxAttribSize_2x32, DkVtxAttribType_Float, 0},
        };

        struct View { float size[2]; };

        // Завантажуємо лише текстури NanoVG: RGBA8 чи R8 (атлас шрифту)
        u32 bytesPerPixel(DkImageFormat f) { return f == DkImageFormat_R8_Unorm ? 1 : 4; }

    }

    Texture::Texture(int id) : m_id(id) { }

    Texture::~Texture() {
        m_image_mem.destroy();
    }

    void Texture::Initialize(CMemPool &image_pool, dk::Device device, int type, int w, int h, int image_flags, DkImageFormat format, bool render) {
        m_texture_descriptor = { .width = w, .height = h, .type = type, .flags = image_flags };
        m_format = format;
        dk::ImageLayout layout;
        dk::ImageLayoutMaker{device}
            .setFlags(render ? DkImageFlags_UsageRender : 0)
            .setFormat(format)
            .setDimensions(w, h)
            .initialize(layout);
        m_image_mem = image_pool.allocate(layout.getSize(), layout.getAlignment());
        m_image.initialize(layout, m_image_mem.getMemBlock(), m_image_mem.getOffset());
        m_image_descriptor.initialize(m_image);
    }

    DkRenderer::DkRenderer(dk::Device device, dk::Queue queue, CMemPool &image_mem_pool, CMemPool &code_mem_pool, CMemPool &data_mem_pool) :
        m_device(device), m_queue(queue), m_image_mem_pool(image_mem_pool), m_code_mem_pool(code_mem_pool), m_data_mem_pool(data_mem_pool), m_image_descriptor_mappings({0})
    {
        m_dyn_cmd_buf = dk::CmdBufMaker{m_device}.create();
        m_dyn_cmd_mem.allocate(m_data_mem_pool, DynamicCmdSize);
        m_upload_cmd_buf = dk::CmdBufMaker{m_device}.create();
        m_upload_cmd_mem.allocate(m_data_mem_pool, UploadCmdSize);

        m_image_descriptor_set.allocate(m_data_mem_pool);
        m_sampler_descriptor_set.allocate(m_data_mem_pool);

        m_view_uniform_buffer = m_data_mem_pool.allocate(sizeof(View), DK_UNIFORM_BUF_ALIGNMENT);
        m_frag_uniform_buffer = m_data_mem_pool.allocate(FragmentUniformSize, DK_UNIFORM_BUF_ALIGNMENT);   // was sizeof(FragmentUniformSize)

        /* Create and bind preset samplers. */
        dk::UniqueCmdBuf init_cmd_buf = dk::CmdBufMaker{m_device}.create();
        CMemPool::Handle init_cmd_mem = m_data_mem_pool.allocate(DK_MEMBLOCK_ALIGNMENT);
        init_cmd_buf.addMemory(init_cmd_mem.getMemBlock(), init_cmd_mem.getOffset(), init_cmd_mem.getSize());

        for (u8 i = 0; i < SamplerType_Total; i++) {
            const DkFilter filter = (i & SamplerType_Nearest) ? DkFilter_Nearest : DkFilter_Linear;
            const DkMipFilter mip_filter = (i & SamplerType_Nearest) ? DkMipFilter_Nearest : DkMipFilter_Linear;
            const DkWrapMode u_wrap_mode = (i & SamplerType_RepeatX) ? DkWrapMode_Repeat : DkWrapMode_ClampToEdge;
            const DkWrapMode v_wrap_mode = (i & SamplerType_RepeatY) ? DkWrapMode_Repeat : DkWrapMode_ClampToEdge;

            auto sampler = dk::Sampler{};
            auto sampler_descriptor = dk::SamplerDescriptor{};
            sampler.setFilter(filter, filter, (i & SamplerType_MipFilter) ? mip_filter : DkMipFilter_None);
            sampler.setWrapMode(u_wrap_mode, v_wrap_mode);
            sampler_descriptor.initialize(sampler);
            m_sampler_descriptor_set.update(init_cmd_buf, i, sampler_descriptor);
        }

        init_cmd_buf.barrier(DkBarrier_None, DkInvalidateFlags_Descriptors);
        m_sampler_descriptor_set.bindForSamplers(init_cmd_buf);
        m_image_descriptor_set.bindForImages(init_cmd_buf);

        m_queue.submitCommands(init_cmd_buf.finishList());
        m_queue.waitIdle();

        init_cmd_mem.destroy();
        init_cmd_buf.destroy();
    }

    DkRenderer::~DkRenderer() {
        m_queue.waitIdle();
        for (auto& s : m_staging_busy) s.mem.destroy();
        for (auto& m : m_staging_open) m.destroy();
        m_doomed.clear();
        if (m_vertex_buffer) m_vertex_buffer->destroy();
        m_view_uniform_buffer.destroy();
        m_frag_uniform_buffer.destroy();
        m_textures.clear();
    }

    int DkRenderer::AcquireImageDescriptor(dk::CmdBuf cmd, Texture &texture, int image) {
        int free_image_descriptor = m_last_image_descriptor + 1;

        for (int desc = 0; desc <= m_last_image_descriptor; desc++) {
            const int mapping = m_image_descriptor_mappings[desc];
            if (mapping == image) return desc;
            if (mapping == 0 && free_image_descriptor == m_last_image_descriptor + 1) free_image_descriptor = desc;
        }

        if (free_image_descriptor >= static_cast<int>(MaxImages)) return -1;

        m_image_descriptor_set.update(cmd, free_image_descriptor, texture.GetImageDescriptor());
        cmd.barrier(DkBarrier_None, DkInvalidateFlags_Descriptors);

        m_image_descriptor_mappings[free_image_descriptor] = image;
        if (free_image_descriptor > m_last_image_descriptor) m_last_image_descriptor = free_image_descriptor;
        return free_image_descriptor;
    }

    void DkRenderer::FreeImageDescriptor(int image) {
        for (int desc = 0; desc <= m_last_image_descriptor; desc++)
            if (m_image_descriptor_mappings[desc] == image) m_image_descriptor_mappings[desc] = 0;
    }

    void DkRenderer::UpdateVertexBuffer(const void *data, size_t size) {
        if (m_vertex_buffer && m_vertex_buffer->getSize() < size) {
            m_vertex_buffer->destroy();
            m_vertex_buffer.reset();
        }
        if (!m_vertex_buffer) m_vertex_buffer = m_data_mem_pool.allocate(size + size / 2);   // із запасом: не переробляти щокадру, поки вмісту більшає
        if (m_vertex_buffer) memcpy(m_vertex_buffer->getCpuAddr(), data, size);
    }

    // Copy pixels into the texture with the next submitted batch; the CPU never waits for the GPU here.
    void DkRenderer::UploadImage(Texture &texture, int x, int y, int w, int h, const u8 *data) {
        if (!data || w <= 0 || h <= 0) return;
        const size_t size = size_t(w) * h * bytesPerPixel(texture.GetFormat());
        CMemPool::Handle staging = m_data_mem_pool.allocate(size, DK_IMAGE_LINEAR_STRIDE_ALIGNMENT);
        if (!staging) return;
        memcpy(staging.getCpuAddr(), data, size);
        if (!m_upload_open) { m_upload_cmd_mem.begin(m_upload_cmd_buf); m_upload_open = true; }
        dk::ImageView view{texture.GetImage()};
        m_upload_cmd_buf.copyBufferToImage({ staging.getGpuAddr() }, view, { u32(x), u32(y), 0, u32(w), u32(h), 1 });
        m_staging_open.push_back(staging);
    }

    void DkRenderer::SubmitUploads() {
        if (!m_upload_open) return;
        m_upload_open = false;
        m_upload_cmd_buf.barrier(DkBarrier_Full, DkInvalidateFlags_Image | DkInvalidateFlags_L2Cache);
        auto fence = std::make_shared<dk::Fence>();
        m_upload_cmd_buf.signalFence(*fence);
        m_queue.submitCommands(m_upload_cmd_mem.end(m_upload_cmd_buf));
        for (auto& m : m_staging_open) m_staging_busy.push_back({ m, fence });
        m_staging_open.clear();
    }

    void DkRenderer::ReclaimStaging() {
        for (auto it = m_staging_busy.begin(); it != m_staging_busy.end();) {
            if (it->fence->wait(0) == DkResult_Success) { it->mem.destroy(); it = m_staging_busy.erase(it); }
            else ++it;
        }
    }

    void DkRenderer::SetUniforms(const DKNVGcontext &ctx, int offset, int image) {
        m_dyn_cmd_buf.pushConstants(m_frag_uniform_buffer.getGpuAddr(), m_frag_uniform_buffer.getSize(), 0, ctx.fragSize, ctx.uniforms + offset);
        m_dyn_cmd_buf.bindUniformBuffer(DkStage_Fragment, 0, m_frag_uniform_buffer.getGpuAddr(), m_frag_uniform_buffer.getSize());

        if (image == 0) return;                                  // без текстури — шукати нічого
        Texture *texture = this->FindTexture(image);
        if (texture == nullptr) return;

        const int image_desc_id = this->AcquireImageDescriptor(m_dyn_cmd_buf, *texture, image);
        if (image_desc_id == -1) return;

        const int image_flags = texture->GetDescriptor().flags;
        uint32_t sampler_id = 0;
        if (image_flags & NVG_IMAGE_GENERATE_MIPMAPS) sampler_id |= SamplerType_MipFilter;
        if (image_flags & NVG_IMAGE_NEAREST)          sampler_id |= SamplerType_Nearest;
        if (image_flags & NVG_IMAGE_REPEATX)          sampler_id |= SamplerType_RepeatX;
        if (image_flags & NVG_IMAGE_REPEATY)          sampler_id |= SamplerType_RepeatY;

        m_dyn_cmd_buf.bindTextures(DkStage_Fragment, 0, dkMakeTextureHandle(image_desc_id, sampler_id));
    }

    void DkRenderer::DrawFill(const DKNVGcontext &ctx, const DKNVGcall &call) {
        DKNVGpath *paths = &ctx.paths[call.pathOffset];
        int npaths = call.pathCount;

        m_dyn_cmd_buf.setStencil(DkFace_FrontAndBack, 0xFF, 0x0, 0xFF);

        auto depth_stencil_state = dk::DepthStencilState{}
            .setDepthTestEnable(false)
            .setDepthWriteEnable(false)
            .setStencilTestEnable(true)
            .setStencilFrontCompareOp(DkCompareOp_Always)
            .setStencilFrontFailOp(DkStencilOp_Keep)
            .setStencilFrontDepthFailOp(DkStencilOp_Keep)
            .setStencilFrontPassOp(DkStencilOp_IncrWrap)
            .setStencilBackCompareOp(DkCompareOp_Always)
            .setStencilBackFailOp(DkStencilOp_Keep)
            .setStencilBackDepthFailOp(DkStencilOp_Keep)
            .setStencilBackPassOp(DkStencilOp_DecrWrap);
        m_dyn_cmd_buf.bindDepthStencilState(depth_stencil_state);

        m_dyn_cmd_buf.bindColorWriteState(dk::ColorWriteState{}.setMask(0, 0));
        this->SetUniforms(ctx, call.uniformOffset, 0);
        m_dyn_cmd_buf.bindRasterizerState(dk::RasterizerState{}.setCullMode(DkFace_None));

        for (int i = 0; i < npaths; i++)
            m_dyn_cmd_buf.draw(DkPrimitive_TriangleFan, paths[i].fillCount, 1, paths[i].fillOffset, 0);

        m_dyn_cmd_buf.bindColorWriteState(dk::ColorWriteState{});
        this->SetUniforms(ctx, call.uniformOffset + ctx.fragSize, call.image);
        m_dyn_cmd_buf.bindRasterizerState(dk::RasterizerState{}.setCullMode(DkFace_None));

        if (ctx.flags & NVG_ANTIALIAS) {
            depth_stencil_state
                .setStencilFrontCompareOp(DkCompareOp_Equal)
                .setStencilFrontFailOp(DkStencilOp_Keep)
                .setStencilFrontDepthFailOp(DkStencilOp_Keep)
                .setStencilFrontPassOp(DkStencilOp_Keep)
                .setStencilBackCompareOp(DkCompareOp_Equal)
                .setStencilBackFailOp(DkStencilOp_Keep)
                .setStencilBackDepthFailOp(DkStencilOp_Keep)
                .setStencilBackPassOp(DkStencilOp_Keep);
            m_dyn_cmd_buf.bindDepthStencilState(depth_stencil_state);
            for (int i = 0; i < npaths; i++)
                m_dyn_cmd_buf.draw(DkPrimitive_TriangleStrip, paths[i].strokeCount, 1, paths[i].strokeOffset, 0);
        }

        depth_stencil_state
            .setStencilFrontCompareOp(DkCompareOp_NotEqual)
            .setStencilFrontFailOp(DkStencilOp_Zero)
            .setStencilFrontDepthFailOp(DkStencilOp_Zero)
            .setStencilFrontPassOp(DkStencilOp_Zero)
            .setStencilBackCompareOp(DkCompareOp_NotEqual)
            .setStencilBackFailOp(DkStencilOp_Zero)
            .setStencilBackDepthFailOp(DkStencilOp_Zero)
            .setStencilBackPassOp(DkStencilOp_Zero);
        m_dyn_cmd_buf.bindDepthStencilState(depth_stencil_state);
        m_dyn_cmd_buf.draw(DkPrimitive_TriangleStrip, call.triangleCount, 1, call.triangleOffset, 0);

        m_dyn_cmd_buf.bindDepthStencilState(dk::DepthStencilState{}.setDepthTestEnable(false).setDepthWriteEnable(false));
    }

    void DkRenderer::DrawConvexFill(const DKNVGcontext &ctx, const DKNVGcall &call) {
        DKNVGpath *paths = &ctx.paths[call.pathOffset];
        int npaths = call.pathCount;
        this->SetUniforms(ctx, call.uniformOffset, call.image);
        for (int i = 0; i < npaths; i++) {
            m_dyn_cmd_buf.draw(DkPrimitive_TriangleFan, paths[i].fillCount, 1, paths[i].fillOffset, 0);
            if (paths[i].strokeCount > 0)
                m_dyn_cmd_buf.draw(DkPrimitive_TriangleStrip, paths[i].strokeCount, 1, paths[i].strokeOffset, 0);
        }
    }

    void DkRenderer::DrawStroke(const DKNVGcontext &ctx, const DKNVGcall &call) {
        DKNVGpath* paths = &ctx.paths[call.pathOffset];
        int npaths = call.pathCount;

        if (ctx.flags & NVG_STENCIL_STROKES) {
            m_dyn_cmd_buf.setStencil(DkFace_Front, 0xFF, 0x0, 0xFF);
            auto depth_stencil_state = dk::DepthStencilState{}
                .setDepthTestEnable(false)
                .setDepthWriteEnable(false)
                .setStencilTestEnable(true)
                .setStencilFrontCompareOp(DkCompareOp_Equal)
                .setStencilFrontFailOp(DkStencilOp_Keep)
                .setStencilFrontDepthFailOp(DkStencilOp_Keep)
                .setStencilFrontPassOp(DkStencilOp_Incr);
            m_dyn_cmd_buf.bindDepthStencilState(depth_stencil_state);
            this->SetUniforms(ctx, call.uniformOffset + ctx.fragSize, call.image);
            for (int i = 0; i < npaths; i++)
                m_dyn_cmd_buf.draw(DkPrimitive_TriangleStrip, paths[i].strokeCount, 1, paths[i].strokeOffset, 0);

            depth_stencil_state.setStencilFrontPassOp(DkStencilOp_Keep);
            m_dyn_cmd_buf.bindDepthStencilState(depth_stencil_state);
            this->SetUniforms(ctx, call.uniformOffset, call.image);
            for (int i = 0; i < npaths; i++)
                m_dyn_cmd_buf.draw(DkPrimitive_TriangleStrip, paths[i].strokeCount, 1, paths[i].strokeOffset, 0);

            depth_stencil_state
                .setStencilTestEnable(true)
                .setStencilFrontCompareOp(DkCompareOp_Always)
                .setStencilFrontFailOp(DkStencilOp_Zero)
                .setStencilFrontDepthFailOp(DkStencilOp_Zero)
                .setStencilFrontPassOp(DkStencilOp_Zero);
            m_dyn_cmd_buf.bindDepthStencilState(depth_stencil_state);
            m_dyn_cmd_buf.bindColorWriteState(dk::ColorWriteState{}.setMask(0, 0));   // clearing the stencil only (as in nanovg_gl)
            for (int i = 0; i < npaths; i++)
                m_dyn_cmd_buf.draw(DkPrimitive_TriangleStrip, paths[i].strokeCount, 1, paths[i].strokeOffset, 0);
            m_dyn_cmd_buf.bindColorWriteState(dk::ColorWriteState{});

            m_dyn_cmd_buf.bindDepthStencilState(dk::DepthStencilState{}.setDepthTestEnable(false).setDepthWriteEnable(false));
        } else {
            this->SetUniforms(ctx, call.uniformOffset, call.image);
            for (int i = 0; i < npaths; i++)
                m_dyn_cmd_buf.draw(DkPrimitive_TriangleStrip, paths[i].strokeCount, 1, paths[i].strokeOffset, 0);
        }
    }

    void DkRenderer::DrawTriangles(const DKNVGcontext &ctx, const DKNVGcall &call) {
        this->SetUniforms(ctx, call.uniformOffset, call.image);
        m_dyn_cmd_buf.draw(DkPrimitive_Triangles, call.triangleCount, 1, call.triangleOffset, 0);
    }

    int DkRenderer::Create(DKNVGcontext &ctx) {
        if (!m_vertex_shader.load(m_code_mem_pool, "romfs:/shaders/fill_vsh.dksh")) return 0;
        if (!m_fragment_shader.load(m_code_mem_pool, (ctx.flags & NVG_ANTIALIAS) ? "romfs:/shaders/fill_aa_fsh.dksh" : "romfs:/shaders/fill_fsh.dksh")) return 0;
        ctx.fragSize = FragmentUniformSize;
        return 1;
    }

    Texture *DkRenderer::FindTexture(int id) {
        const auto it = m_textures.find(id);
        return it == m_textures.end() ? nullptr : it->second.get();
    }

    Texture &DkRenderer::NewTexture(int type, int w, int h, int image_flags, DkImageFormat format, bool render) {
        const int id = int(m_next_texture_id++);
        auto texture = std::make_shared<Texture>(id);
        texture->Initialize(m_image_mem_pool, m_device, type, w, h, image_flags, format, render);
        return *(m_textures[id] = std::move(texture));
    }

    int DkRenderer::CreateTexture(const DKNVGcontext &ctx, int type, int w, int h, int image_flags, const unsigned char* data) {
        Texture &texture = this->NewTexture(type, w, h, image_flags, type == NVG_TEXTURE_RGBA ? DkImageFormat_RGBA8_Unorm : DkImageFormat_R8_Unorm, false);
        if (data) this->UploadImage(texture, 0, 0, w, h, data);
        return texture.GetId();
    }

    int DkRenderer::CreateRenderTexture(int w, int h, DkImageFormat format, int image_flags) {
        return this->NewTexture(NVG_TEXTURE_RGBA, w, h, image_flags, format, true).GetId();
    }

    dk::Image *DkRenderer::GetImage(int id) {
        Texture *texture = this->FindTexture(id);
        return texture ? &texture->GetImage() : nullptr;
    }

    DkResHandle DkRenderer::TextureHandle(dk::CmdBuf cmd, int id, u8 sampler) {
        Texture *texture = this->FindTexture(id);
        if (!texture) return 0;
        const int desc = this->AcquireImageDescriptor(cmd, *texture, id);
        return desc < 0 ? 0 : dkMakeTextureHandle(desc, sampler);
    }

    int DkRenderer::DeleteTexture(const DKNVGcontext &ctx, int image) {
        // The GPU may still sample it in a frame in flight: the texture and its descriptor slot are released only when
        // the fence placed after all work submitted so far is signalled (ReclaimTextures), without stalling the CPU.
        const auto it = m_textures.find(image);
        if (it == m_textures.end()) return 0;
        this->SubmitUploads();
        auto fence = std::make_shared<dk::Fence>();
        m_queue.signalFence(*fence, true);
        m_doomed.push_back({ std::move(it->second), image, fence });
        m_textures.erase(it);
        return 1;
    }

    void DkRenderer::ReclaimTextures() {
        for (auto it = m_doomed.begin(); it != m_doomed.end();) {
            if (it->fence->wait(0) == DkResult_Success) { this->FreeImageDescriptor(it->image); it = m_doomed.erase(it); }
            else ++it;
        }
    }

    int DkRenderer::UpdateTexture(const DKNVGcontext &ctx, int image, int x, int y, int w, int h, const unsigned char *data) {
        Texture *texture = this->FindTexture(image);
        if (texture == nullptr) return 0;
        // NanoVG passes the whole image; copy full rows of the changed band
        const DKNVGtextureDescriptor &tex_desc = texture->GetDescriptor();
        data += size_t(y) * tex_desc.width * bytesPerPixel(texture->GetFormat());
        this->UploadImage(*texture, 0, y, tex_desc.width, h, data);
        return 1;
    }

    int DkRenderer::GetTextureSize(const DKNVGcontext &ctx, int image, int *w, int *h) {
        const auto descriptor = this->GetTextureDescriptor(ctx, image);
        if (descriptor == nullptr) return 0;
        *w = descriptor->width;
        *h = descriptor->height;
        return 1;
    }

    const DKNVGtextureDescriptor *DkRenderer::GetTextureDescriptor(const DKNVGcontext &ctx, int id) {
        Texture *texture = this->FindTexture(id);
        return texture ? &texture->GetDescriptor() : nullptr;
    }

    void DkRenderer::Flush(DKNVGcontext &ctx) {
        this->SubmitUploads();                                   // textures first: same queue, so they land before the draws
        this->ReclaimStaging();
        this->ReclaimTextures();
        if (ctx.ncalls > 0) {
            m_dyn_cmd_mem.begin(m_dyn_cmd_buf);                  // waits for the previous flush: the vertex buffer is reused
            this->UpdateVertexBuffer(ctx.verts, ctx.nverts * sizeof(NVGvertex));

            m_dyn_cmd_buf.bindColorState(dk::ColorState{}.setBlendEnable(0, true));
            m_dyn_cmd_buf.bindRasterizerState(dk::RasterizerState{}.setCullMode(DkFace_None));
            m_dyn_cmd_buf.bindDepthStencilState(dk::DepthStencilState{}.setDepthTestEnable(false).setDepthWriteEnable(false));
            m_dyn_cmd_buf.bindShaders(DkStageFlag_GraphicsMask, { m_vertex_shader, m_fragment_shader });
            m_dyn_cmd_buf.bindVtxAttribState(VertexAttribState);
            m_dyn_cmd_buf.bindVtxBufferState(VertexBufferState);
            m_dyn_cmd_buf.bindVtxBuffer(0, m_vertex_buffer->getGpuAddr(), m_vertex_buffer->getSize());

            const View view{ { ctx.view[0], ctx.view[1] } };     // розмір з nvgBeginFrame: кадр 1280×720 чи мініатюра
            m_dyn_cmd_buf.pushConstants(m_view_uniform_buffer.getGpuAddr(), m_view_uniform_buffer.getSize(), 0, sizeof(view), &view);
            m_dyn_cmd_buf.bindUniformBuffer(DkStage_Vertex, 0, m_view_uniform_buffer.getGpuAddr(), m_view_uniform_buffer.getSize());

            for (int i = 0; i < ctx.ncalls; i++) {
                const DKNVGcall &call = ctx.calls[i];
                m_dyn_cmd_buf.bindBlendStates(0, { dk::BlendState{}.setFactors(static_cast<DkBlendFactor>(call.blendFunc.srcRGB), static_cast<DkBlendFactor>(call.blendFunc.dstRGB),
                                                                               static_cast<DkBlendFactor>(call.blendFunc.srcAlpha), static_cast<DkBlendFactor>(call.blendFunc.dstAlpha)) });
                if (call.type == DKNVG_FILL) this->DrawFill(ctx, call);
                else if (call.type == DKNVG_CONVEXFILL) this->DrawConvexFill(ctx, call);
                else if (call.type == DKNVG_STROKE) this->DrawStroke(ctx, call);
                else if (call.type == DKNVG_TRIANGLES) this->DrawTriangles(ctx, call);
            }

            m_queue.submitCommands(m_dyn_cmd_mem.end(m_dyn_cmd_buf));
        }
        ctx.nverts = 0;
        ctx.npaths = 0;
        ctx.ncalls = 0;
        ctx.nuniforms = 0;
    }

}
