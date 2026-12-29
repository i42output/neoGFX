// opengl_surface.cpp
/*
  neogfx C++ App/Game Engine
  Copyright (c) 2015, 2020 Leigh Johnston.  All Rights Reserved.
  
  This program is free software: you can redistribute it and / or modify
  it under the terms of the GNU General Public License as published by
  the Free Software Foundation, either version 3 of the License, or
  (at your option) any later version.
  
  This program is distributed in the hope that it will be useful,
  but WITHOUT ANY WARRANTY; without even the implied warranty of
  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
  GNU General Public License for more details.
  
  You should have received a copy of the GNU General Public License
  along with this program.  If not, see <http://www.gnu.org/licenses/>.
*/

#include <neogfx/neogfx.hpp>

#ifdef _WIN32
#include <D2d1.h>
#endif
#include <numeric>
#include <neolib/task/thread.hpp>

#include <neogfx/app/i_app.hpp>
#include <neogfx/hid/i_surface_manager.hpp>
#include <neogfx/hid/i_surface_window.hpp>
#include <neogfx/gfx/i_rendering_context.hpp>
#include "opengl_surface.hpp"
#include "../native_vertex.hpp"
#include "opengl_texture.hpp"
#include "../native_rendering_context.hpp"

namespace neogfx
{
    opengl_surface::opengl_surface(i_rendering_engine& aRenderingEngine, i_surface_window& aWindow) :
        native_surface{ aRenderingEngine, aWindow }
    {
    }

    opengl_surface::~opengl_surface()
    {
        set_destroyed();
    }

    const i_texture& opengl_surface::target_texture() const
    {
        if (iFrameBufferTexture == std::nullopt || iFrameBufferTexture->extents() != iFrameBufferExtents)
        {
            iFrameBufferTexture = std::nullopt;
            iFrameBufferTexture.emplace(iFrameBufferExtents, 1.0, texture_sampling::Multisample);
        }
        return *iFrameBufferTexture;
    }

    void opengl_surface::do_activate_target() const
    {
        glCheck(glEnable(GL_MULTISAMPLE));
        glCheck(glEnable(GL_BLEND));
        glCheck(glEnable(GL_DEPTH_TEST));
        glCheck(glDepthFunc(GL_LEQUAL));

        if (need_to_create_frame_buffer())
            create_frame_buffer();
        update_depth_stencil_buffer();

        GLint currentFramebuffer;
        glCheck(glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &currentFramebuffer));
        if (static_cast<GLuint>(currentFramebuffer) != iFrameBuffer)
        {
            glCheck(glBindFramebuffer(GL_FRAMEBUFFER, iFrameBuffer));
        }

        std::optional<GLint> attachedFboTexture;
        GLint queryResult = 0;
        glCheck(glGetFramebufferAttachmentParameteriv(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_FRAMEBUFFER_ATTACHMENT_OBJECT_TYPE, &queryResult));
        if (queryResult == GL_TEXTURE)
        {
            glCheck(glGetFramebufferAttachmentParameteriv(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_FRAMEBUFFER_ATTACHMENT_OBJECT_NAME, &queryResult));
            attachedFboTexture = queryResult;
        }
        auto const fboTexture = static_cast<GLint>(iFrameBufferTexture->native_texture().native_handle());
        if (attachedFboTexture == std::nullopt || attachedFboTexture.value() != fboTexture)
        {
            glCheck(glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D_MULTISAMPLE, fboTexture, 0));
        }

        glCheck(glBindRenderbuffer(GL_RENDERBUFFER, iDepthStencilBuffer));
        
        apply_viewport();
        
        GLenum drawBuffers[] = { GL_COLOR_ATTACHMENT0 };
        glCheck(glDrawBuffers(sizeof(drawBuffers) / sizeof(drawBuffers[0]), drawBuffers));
    }

    color opengl_surface::read_pixel(const point& aPosition, bool aCreateCache) const
    {
        if (target_texture().sampling() != neogfx::texture_sampling::Multisample)
        {
            scoped_render_target srt{ *this };
            avec4u8 pixel;
            basic_point<GLint> pos{ aPosition };
            glCheck(glReadPixels(pos.x, pos.y, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, &pixel));
            return color{ pixel[0], pixel[1], pixel[2], pixel[3] };
        }
        else
            throw std::logic_error("opengl_surface::read_pixel: not yet implemented for multisample render targets");
    }

    int nViewport = 0;

    viewport opengl_surface::apply_viewport() const
    {
        GLint currentViewport[4];
        glCheck(glGetIntegerv(GL_VIEWPORT, currentViewport));
        auto previousViewport = to_gui_rect(game_rect{ point_i32{ currentViewport[0], currentViewport[1] }.as<scalar>(), size_i32{ currentViewport[2], currentViewport[3] }.as<scalar>() }, extents().cy);

        auto const ourViewport = to_game_rect(viewport(), extents().cy).as<std::int32_t>();
        glCheck(glViewport(ourViewport.x, ourViewport.y, static_cast<GLsizei>(ourViewport.cx), static_cast<GLsizei>(ourViewport.cy)));

        return neogfx::viewport{ previousViewport };
    }
    
    void opengl_surface::do_render()
    {
        sync();

        rendering_engine().clear_non_cacheable_vertex_buffers();

        if (need_to_create_frame_buffer())
            create_frame_buffer();
        update_depth_stencil_buffer();

        glCheck(glBindFramebuffer(GL_FRAMEBUFFER, iFrameBuffer));
        glCheck(glBindRenderbuffer(GL_RENDERBUFFER, iDepthStencilBuffer));

        GLenum status;
        glCheck(status = glCheckFramebufferStatus(GL_DRAW_FRAMEBUFFER));
        if (status != GL_NO_ERROR && status != GL_FRAMEBUFFER_COMPLETE)
            throw failed_to_create_framebuffer(glErrorString(status));
        
        // (through the backend: it enables depth writes for the clear, which is otherwise masked if a frame ended without them)
        graphics_backend().clear_depth_buffer(1.0f);

        apply_viewport();
        
        GLenum drawBuffers[] = { GL_COLOR_ATTACHMENT0 };
        glCheck(glDrawBuffers(sizeof(drawBuffers) / sizeof(drawBuffers[0]), drawBuffers));

        glCheck(surface_window().native_window_render(invalidated_areas()));

        rendering_engine().execute_vertex_buffers();

        glCheck(glDisable(GL_SCISSOR_TEST));

        glCheck(glBindFramebuffer(GL_DRAW_FRAMEBUFFER, 0));
        glCheck(glBindFramebuffer(GL_READ_FRAMEBUFFER, iFrameBuffer));
        glCheck(glBlitFramebuffer(0, 0, static_cast<GLint>(extents().cx), static_cast<GLint>(extents().cy), 0, 0, static_cast<GLint>(extents().cx), static_cast<GLint>(extents().cy), GL_COLOR_BUFFER_BIT, GL_NEAREST));

        create_sync();
    }

    std::unique_ptr<i_rendering_context> opengl_surface::create_rendering_context(blending_mode aBlendingMode) const
    {
        return std::make_unique<native_rendering_context>(*this, aBlendingMode);
    }

    std::unique_ptr<i_rendering_context> opengl_surface::create_rendering_context(const i_widget& aWidget, blending_mode aBlendingMode) const
    {
        return std::make_unique<native_rendering_context>(*this, aWidget, aBlendingMode);
    }

    void opengl_surface::set_destroying()
    {
        if (!is_alive())
            return;
        if (iFrameBufferExtents != size{})
        {
            scoped_render_target srt{ *this };
            glCheck(glDeleteRenderbuffers(1, &iDepthStencilBuffer));
            iFrameBufferTexture = std::nullopt;
            glCheck(glDeleteFramebuffers(1, &iFrameBuffer));
        }
        native_surface::set_destroying();
    }

    void opengl_surface::set_destroyed()
    {
        native_surface::set_destroyed();
    }

    bool opengl_surface::need_to_create_frame_buffer() const
    {
        return iFrameBufferTexture == std::nullopt ||
            iFrameBufferExtents.cx < static_cast<double>(extents().cx) || iFrameBufferExtents.cy < static_cast<double>(extents().cy);
    }

    void opengl_surface::create_frame_buffer() const
    {
        if (!need_to_create_frame_buffer())
            return;

        if (iFrameBufferTexture != std::nullopt)
        {
            glCheck(glDeleteRenderbuffers(1, &iDepthStencilBuffer));
            iFrameBufferTexture = std::nullopt;
            glCheck(glDeleteFramebuffers(1, &iFrameBuffer));
        }

        // (the exact size at first, as most windows are never made bigger; with room to grow once one is, so that dragging its edge
        // doesn't create a frame buffer for every size on the way, but not to more than its display's size: a window seldom is)
        size const newExtents = iFrameBufferExtents == size{} ? extents() :
            (extents() * 1.5).min(service<i_surface_manager>().display(surface_window()).rect().extents()).max(extents());
        iFrameBufferExtents = size{
            iFrameBufferExtents.cx < extents().cx ? newExtents.cx : iFrameBufferExtents.cx,
            iFrameBufferExtents.cy < extents().cy ? newExtents.cy : iFrameBufferExtents.cy }.max(size{ 32, 32 }).ceil();

        glCheck(glGenFramebuffers(1, &iFrameBuffer));
        glCheck(glBindFramebuffer(GL_FRAMEBUFFER, iFrameBuffer));

        // n.b. the depth/stencil buffer is the size of the colour texture's storage (which includes its bleed guard): attachments
        // of different sizes are valid GL but not every driver handles them (e.g. VMware's)
        auto const storageExtents = target_texture().storage_extents();

        iDepthStencilFormat = opengl_depth_stencil_format();
        glCheck(glGenRenderbuffers(1, &iDepthStencilBuffer));
        glCheck(glBindRenderbuffer(GL_RENDERBUFFER, iDepthStencilBuffer));
        glCheck(glRenderbufferStorageMultisample(GL_RENDERBUFFER, 4, iDepthStencilFormat, static_cast<GLsizei>(storageExtents.cx), static_cast<GLsizei>(storageExtents.cy)));
        glCheck(glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, iDepthStencilBuffer));
        glCheck(glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_STENCIL_ATTACHMENT, GL_RENDERBUFFER, iDepthStencilBuffer));
    }

    void opengl_surface::update_depth_stencil_buffer() const
    {
        // (its storage specified again when the rendering engine's depth precision has changed: see i_rendering_engine::depth_precision)
        auto const format = opengl_depth_stencil_format();
        if (iDepthStencilFormat == format)
            return;
        iDepthStencilFormat = format;
        auto const storageExtents = target_texture().storage_extents();
        glCheck(glBindRenderbuffer(GL_RENDERBUFFER, iDepthStencilBuffer));
        glCheck(glRenderbufferStorageMultisample(GL_RENDERBUFFER, 4, iDepthStencilFormat, static_cast<GLsizei>(storageExtents.cx), static_cast<GLsizei>(storageExtents.cy)));
    }

    void opengl_surface::sync()
    {
        auto const lastFrame = iFrame % FRAMES_IN_FLIGHT;

        if (iFences[lastFrame])
        {
            glClientWaitSync(iFences[lastFrame], GL_SYNC_FLUSH_COMMANDS_BIT, GL_TIMEOUT_IGNORED);
            glDeleteSync(iFences[lastFrame]);
        }
    }
    void opengl_surface::create_sync()
    {
        auto const currentFrame = iFrame++ % FRAMES_IN_FLIGHT;

        iFences[currentFrame] = glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
    }
}