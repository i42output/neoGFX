// native_renderer.cpp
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
#include <ShellScalingApi.h>
#include <D2d1.h>
#pragma comment(lib, "Shcore.lib")
#endif

#include <neolib/task/thread.hpp>
#include <neolib/app/i_power.hpp>

#include <neogfx/core/numerical.hpp>
#include <neogfx/hid/i_display.hpp>
#include <neogfx/hid/i_surface_manager.hpp>
#include <neogfx/hid/i_window_manager.hpp>
#include <neogfx/gfx/i_rendering_engine.hpp>
#include <neogfx/app/i_basic_services.hpp>
#include <neogfx/app/i_app.hpp>
#include <neogfx/gui/widget/i_widget.hpp>
#include <neogfx/gui/window/i_window.hpp>

#include "native_renderer.hpp"
#include "opengl/opengl_surface.hpp"
#include "opengl/opengl_shader_program.hpp"
#include "opengl/opengl_graphics_backend.hpp"
#include "vulkan/vulkan_graphics_backend.hpp"
#ifdef _WIN32
#include "d3d12/d3d12_graphics_backend.hpp"
#endif
#include "i_native_texture.hpp"

#include <neogfx/gfx/vertex_shader.hpp>
#include <neogfx/gfx/fragment_shader.hpp>

namespace neogfx
{
    namespace
    {
        std::unique_ptr<i_graphics_backend> create_graphics_backend(neogfx::renderer aRenderer)
        {
            switch (aRenderer)
            {
            case neogfx::renderer::Vulkan:
                return std::make_unique<vulkan_graphics_backend>();
#ifdef _WIN32
            case neogfx::renderer::DirectX:
                return std::make_unique<d3d12_graphics_backend>();
            // n.b. software rendering is DirectX on WARP (see d3d12_graphics_backend::create_device)
            case neogfx::renderer::Software:
                return std::make_unique<d3d12_graphics_backend>();
#else
            // n.b. software rendering is Vulkan on a CPU device, e.g. lavapipe (see vulkan_graphics_backend::create_device)
            case neogfx::renderer::Software:
                return std::make_unique<vulkan_graphics_backend>();
#endif
            default:
                return std::make_unique<opengl_graphics_backend>(aRenderer);
            }
        }
    }

    i_graphics_backend& graphics_backend()
    {
        return static_cast<native_renderer&>(service<i_rendering_engine>()).backend();
    }

    std::uint64_t native_frame()
    {
        return static_cast<native_renderer&>(service<i_rendering_engine>()).frame();
    }

    frame_counter::frame_counter(std::chrono::milliseconds const& aDuration) : iTimer{ service<i_async_task>(), [this](neolib::callback_timer& aTimer)
        {
            aTimer.again();
            ++iCounter;
            for (auto w : iWidgets)
                w->update();
        }, aDuration }, iCounter{ 0 }
    {
    }

    std::uint32_t frame_counter::counter() const
    {
        return iCounter;
    }

    void frame_counter::add(i_widget& aWidget)
    {
        auto iterWidget = std::find(iWidgets.begin(), iWidgets.end(), &aWidget);
        if (iterWidget == iWidgets.end())
            iWidgets.push_back(&aWidget);
    }

    void frame_counter::remove(i_widget& aWidget)
    {
        auto iterWidget = std::find(iWidgets.begin(), iWidgets.end(), &aWidget);
        if (iterWidget != iWidgets.end())
            iWidgets.erase(iterWidget);
    }

    native_renderer::native_renderer(neogfx::renderer aRenderer) :
        iRenderer{ aRenderer },
        iBackend{ create_graphics_backend(aRenderer) },
        iLimitFrameRate{ true },
        iFrameRateLimit{ 60u },
        iStencilBasedInvalidation{ false },
        iRenderQueueOptimisation{ false },
        iSubpixelRendering{ false }
    {
#ifdef _WIN32
        ::SetProcessDpiAwareness(PROCESS_PER_MONITOR_DPI_AWARE);
#endif
    }

    native_renderer::~native_renderer()
    {
    }

    const i_device_metrics& native_renderer::default_screen_metrics() const
    {
        // the display the main window is on
        auto const mainWindow = find_main_window();
        if (mainWindow != nullptr && mainWindow->has_native_window())
            return mainWindow->device_metrics();
        // no main window yet: the primary display (the one at the desktop's origin), as that is where a window is made
        auto& basicServices = service<i_basic_services>();
        for (std::uint32_t i = 0; i < basicServices.display_count(); ++i)
            if (basicServices.display(i).rect().contains(point{}))
                return basicServices.display(i).metrics();
        return basicServices.display().metrics();
    }

    renderer native_renderer::renderer() const
    {
        return iRenderer;
    }

    void native_renderer::initialize()
    {
        backend().initialize();

        iDefaultShaderProgram = add_shader_program(backend().create_standard_shader_program()).as<i_standard_shader_program>();
    }

    bool native_renderer::fall_back(std::exception const& aFailure)
    {
        // the route: Vulkan, then DirectX (Windows), then OpenGL (only when Vulkan is the default rather than a renderer being
        // asked for (--vk or --dx))
        auto const& options = service<i_app>().program_options().options();
        if (options.count("vk") != 0 || options.count("dx") != 0)
            return false;
        neogfx::renderer next;
        switch (iRenderer)
        {
        case neogfx::renderer::Vulkan:
#ifdef _WIN32
            next = neogfx::renderer::DirectX;
#else
            next = neogfx::renderer::OpenGL;
#endif
            break;
        case neogfx::renderer::DirectX:
            next = neogfx::renderer::OpenGL;
            break;
        default:
            return false;
        }
        service<debug::logger>() << neolib::logger::severity::Debug << (iRenderer == neogfx::renderer::Vulkan ? "Vulkan" : "DirectX") <<
            " unavailable (" << aFailure.what() << "): using " << (next == neogfx::renderer::DirectX ? "DirectX" : "OpenGL") << std::endl;
        iDefaultShaderProgram.reset();
        iShaderPrograms.clear();
        iTextureManager = nullptr;
        iRenderer = next;
        iBackend = create_graphics_backend(iRenderer);
        return true;
    }

    void native_renderer::cleanup()
    {
        // We explictly destroy these OpenGL objects here when context should still exist
        iVertexBuffers.clear();
        iFontManager = std::nullopt;
        iPingPongBuffer1s = std::nullopt;
        iPingPongBuffer2s = std::nullopt;
        iTextureManager = nullptr;
        iShaderPrograms.clear();
        iDefaultShaderProgram.reset();
        backend().cleanup();
    }

    const native_renderer::shader_program_list& native_renderer::shader_programs() const
    {
        return iShaderPrograms;
    }

    const i_shader_program& native_renderer::shader_program(const neolib::i_string& aName) const
    {
        for (auto const& s : shader_programs())
            if (s->name() == aName)
                return *s;
        throw shader_program_not_found();
    }

    i_shader_program& native_renderer::shader_program(const neolib::i_string& aName)
    {
        return const_cast<i_shader_program&>(to_const(*this).shader_program(aName));
    }

    i_shader_program& native_renderer::add_shader_program(const neolib::i_ref_ptr<i_shader_program>& aShaderProgram)
    {
        iShaderPrograms.push_back(aShaderProgram);
        return *aShaderProgram;
    }

    bool native_renderer::is_shader_program_active() const
    {
        for (auto const& shaderProgram : shader_programs())
            if (shaderProgram->active())
                return true;
        return false;
    }

    i_shader_program& native_renderer::active_shader_program()
    {
        for (auto const& shaderProgram : shader_programs())
            if (shaderProgram->active())
                return *shaderProgram;
        throw no_shader_program_active();
    }

    const i_standard_shader_program& native_renderer::default_shader_program() const
    {
        return *iDefaultShaderProgram;
    }

    i_standard_shader_program& native_renderer::default_shader_program()
    {
        return *iDefaultShaderProgram;
    }

    native_renderer::handle native_renderer::create_shader_program_object()
    {
        return backend().create_shader_program_object();
    }

    void native_renderer::destroy_shader_program_object(handle aShaderProgramObject)
    {
        backend().destroy_shader_program_object(aShaderProgramObject);
    }

    native_renderer::handle native_renderer::create_shader_object(shader_type aShaderType)
    {
        return backend().create_shader_object(aShaderType);
    }

    void native_renderer::destroy_shader_object(handle aShaderObject)
    {
        backend().destroy_shader_object(aShaderObject);
    }
      
    i_font_manager& native_renderer::font_manager()
    {
        if (iFontManager == std::nullopt)
            iFontManager.emplace();
        return *iFontManager;
    }

    i_texture_manager& native_renderer::texture_manager()
    {
        if (iTextureManager == nullptr)
            iTextureManager = backend().create_texture_manager();
        return *iTextureManager;
    }

    bool native_renderer::vertex_buffer_allocated(i_vertex_provider& aProvider) const
    {
        return iVertexBuffers.find(&aProvider) != iVertexBuffers.end();
    }

    i_vertex_buffer& native_renderer::allocate_vertex_buffer(i_vertex_provider& aProvider, vertex_buffer_type aType)
    {
        auto existing = iVertexBuffers.find(&aProvider);
        if (existing == iVertexBuffers.end())
            return iVertexBuffers.try_emplace(&aProvider, aProvider, aType).first->second;
        else
            throw consumer_exists();
    }

    void native_renderer::deallocate_vertex_buffer(i_vertex_provider& aProvider)
    {
        auto existing = iVertexBuffers.find(&aProvider);
        if (existing != iVertexBuffers.end())
        {
            if (iLastVertexBufferUsed && iLastVertexBufferUsed == existing)
                iLastVertexBufferUsed = std::nullopt;
            iVertexBuffers.erase(existing);
        }
        else
            throw consumer_not_found();
    }

    const i_vertex_buffer& native_renderer::vertex_buffer(i_vertex_provider& aProvider) const
    {
        auto existing = iVertexBuffers.find(&aProvider);
        if (existing != iVertexBuffers.end())
        {
            if (iLastVertexBufferUsed && iLastVertexBufferUsed != existing)
            {
                auto& currentBuffer = (**iLastVertexBufferUsed).second;
                currentBuffer.flush();
            }
            iLastVertexBufferUsed = existing;
            return existing->second;
        }
        throw consumer_not_found();
    }

    i_vertex_buffer& native_renderer::vertex_buffer(i_vertex_provider& aProvider)
    {
        return const_cast<i_vertex_buffer&>(to_const(*this).vertex_buffer(aProvider));
    }

    i_vertex_provider* native_renderer::vertex_provider(neolib::ecs::i_ecs const& aEcs) const
    {
        std::scoped_lock lock{ iVertexProvidersMutex };
        auto existing = iVertexProviders.find(&aEcs);
        return existing != iVertexProviders.end() ? existing->second : nullptr;
    }

    void native_renderer::set_vertex_provider(neolib::ecs::i_ecs const& aEcs, i_vertex_provider* aProvider)
    {
        std::scoped_lock lock{ iVertexProvidersMutex };
        if (aProvider != nullptr)
            iVertexProviders[&aEcs] = aProvider;
        else
            iVertexProviders.erase(&aEcs);
    }

    void native_renderer::execute_vertex_buffers()
    {
        for (auto& vb : iVertexBuffers)
        {
            auto& buffer = vb.second;
            bool const bufferMapped = buffer.vertices().mapped();
            if (bufferMapped)
                buffer.flush();
        }
    }

    void native_renderer::clear_non_cacheable_vertex_buffers()
    {
        // n.b. a new frame: the non-cacheable vertex buffers' storage, if the GPU may still be reading it, is replaced (see
        // native_buffer::clear) and the blocks reclaimed are those reclaimed frames ago (see native_buffer::blocks_to_free)
        ++iFrame;
        for (auto& vb : iVertexBuffers)
        {
            auto& buffer = vb.second;
            if (!buffer.vertex_provider().cacheable())
                buffer.vertices().clear();
            else
                buffer.reclaim();
        }
        for (std::size_t ssboIndex = 0u; ssboIndex < default_shader_program().ssbo_count(); ++ssboIndex)
            default_shader_program().ssbo(ssboIndex).reclaim();
    }

    i_ping_pong_buffer& native_renderer::ping_pong_buffer1(const size& aExtents, size& aPreviousExtents, texture_sampling aSampling)
    {
        if (!iPingPongBuffer1s)
            iPingPongBuffer1s.emplace();
        auto& pingPongBuffer = create_ping_pong_buffer(*iPingPongBuffer1s, aExtents, aPreviousExtents, aSampling);
        return pingPongBuffer;
    }

    i_ping_pong_buffer& native_renderer::ping_pong_buffer2(const size& aExtents, size& aPreviousExtents, texture_sampling aSampling)
    {
        if (!iPingPongBuffer2s)
            iPingPongBuffer2s.emplace();
        auto& pingPongBuffer = create_ping_pong_buffer(*iPingPongBuffer2s, aExtents, aPreviousExtents, aSampling);
        return pingPongBuffer;
    }

    bool native_renderer::is_stencil_based_invalidation_on() const
    {
        return iStencilBasedInvalidation;
    }

    void native_renderer::stencil_based_invalidation_on()
    {
        iStencilBasedInvalidation = true;
    }

    void native_renderer::stencil_based_invalidation_off()
    {
        iStencilBasedInvalidation = false;
    }

    bool native_renderer::is_rendering_queue_optimization_on() const
    {
        return iRenderQueueOptimisation;
    }

    void native_renderer::rendering_queue_optimization_on()
    {
        iRenderQueueOptimisation = true;
    }

    void native_renderer::rendering_queue_optimization_off()
    {
        iRenderQueueOptimisation = false;
    }

    bool native_renderer::is_subpixel_rendering_on() const
    {
        return iSubpixelRendering;
    }
    
    void native_renderer::subpixel_rendering_on()
    {
        if (!iSubpixelRendering)
        {
            iSubpixelRendering = true;
            SubpixelRenderingChanged();
        }
    }

    void native_renderer::subpixel_rendering_off()
    {
        if (iSubpixelRendering)
        {
            iSubpixelRendering = false;
            SubpixelRenderingChanged();
        }
    }

    neogfx::scene_depth native_renderer::scene_depth() const
    {
        return iSceneDepth;
    }

    void native_renderer::set_scene_depth(neogfx::scene_depth aSceneDepth)
    {
        iSceneDepth = aSceneDepth;
    }

    neogfx::depth_precision native_renderer::depth_precision() const
    {
        return iDepthPrecision;
    }

    void native_renderer::set_depth_precision(neogfx::depth_precision aDepthPrecision)
    {
        iDepthPrecision = aDepthPrecision;
    }

    bool native_renderer::frame_rate_limited() const
    {
        return iLimitFrameRate && neolib::service<neolib::i_power>().green_mode_active(); 
    }

    void native_renderer::enable_frame_rate_limiter(bool aEnable)
    {
        iLimitFrameRate = aEnable;
    }

    std::uint32_t native_renderer::frame_rate_limit() const
    {
        return iFrameRateLimit;
    }

    void native_renderer::set_frame_rate_limit(std::uint32_t aFps)
    {
        iFrameRateLimit = aFps;
    }

    bool native_renderer::process_events()
    {
        bool didSome = false;
        auto lastRenderTime = neolib::this_process::elapsed_ms();
        bool finished = false;
        while (!finished)
        {    
            finished = true;
            for (std::size_t s = 0; s < service<i_surface_manager>().surface_count(); ++s)
            {
                auto& surface = service<i_surface_manager>().surface(s);
                scoped_units su{ surface, units::Pixels };
                if (surface.has_native_surface() && surface.as_surface_window().native_window().pump_event())
                {
                    didSome = true;
                    finished = false;
                }
            }
            if (neolib::this_process::elapsed_ms() - lastRenderTime > 10)
            {
                lastRenderTime = neolib::this_process::elapsed_ms();
                render_now();
            }
        }
        return didSome;
    }

    void native_renderer::register_frame_counter(i_widget& aWidget, std::chrono::milliseconds const& aDuration)
    {
        auto iterFrameCounter = iFrameCounters.find(aDuration);
        if (iterFrameCounter == iFrameCounters.end())
            iterFrameCounter = iFrameCounters.emplace(aDuration, aDuration).first;
        iterFrameCounter->second.add(aWidget);
    }

    void native_renderer::unregister_frame_counter(i_widget& aWidget, std::chrono::milliseconds const& aDuration)
    {
        auto iterFrameCounter = iFrameCounters.find(aDuration);
        if (iterFrameCounter != iFrameCounters.end())
            iterFrameCounter->second.remove(aWidget);
    }

    std::uint32_t native_renderer::frame_counter(std::chrono::milliseconds const& aDuration) const
    {
        auto iterFrameCounter = iFrameCounters.find(aDuration);
        if (iterFrameCounter != iFrameCounters.end())
            return iterFrameCounter->second.counter();
        return 0;
    }    
    
    i_ping_pong_buffer& native_renderer::create_ping_pong_buffer(ping_pong_buffers_t& aBufferList, const size& aExtents, size& aPreviousExtents, texture_sampling aSampling)
    {
        for (auto existing = aBufferList.lower_bound(std::make_pair(aSampling, aExtents)); existing != aBufferList.end(); ++existing)
        {
            if (existing->first.first == aSampling && existing->first.second.greater_than_or_equal(aExtents) && !existing->second.in_use())
            {
                auto& pingPongBuffer = existing->second;
                aPreviousExtents = pingPongBuffer.size();
                pingPongBuffer.set_size(aExtents);
                pingPongBuffer.use();
                return pingPongBuffer;
            }
        }
        auto const sizeMultiple = 1024;
        basic_size<std::int32_t> idealSize{ (((static_cast<std::int32_t>(aExtents.cx) - 1) / sizeMultiple) + 1) * sizeMultiple, (((static_cast<std::int32_t>(aExtents.cy) - 1) / sizeMultiple) + 1) * sizeMultiple };
        auto newBuffer = aBufferList.emplace(std::make_pair(aSampling, idealSize), ping_pong_buffer{ texture{ idealSize, 1.0, aSampling }, aExtents });
        aPreviousExtents = idealSize;
        auto& pingPongBuffer = newBuffer->second;
        pingPongBuffer.use();
        return pingPongBuffer;
    }

    i_graphics_backend& native_renderer::backend() const
    {
        return *iBackend;
    }

    std::uint64_t native_renderer::frame() const
    {
        return iFrame;
    }
}