// i_rendering_engine.hpp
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

#pragma once

#include <neogfx/neogfx.hpp>

#include <neogfx/core/numerical.hpp>
#include <neogfx/core/geometrical.hpp>
#include <neogfx/gui/window/window_bits.hpp>
#include <neogfx/gui/window/i_native_window.hpp>
#include <neogfx/hid/video_mode.hpp>
#include <neogfx/hid/i_surface_window.hpp>
#include <neogfx/hid/i_native_surface.hpp>
#include <neogfx/gfx/i_shader.hpp>
#include <neogfx/gfx/i_standard_shader_program.hpp>
#include <neogfx/gfx/i_vertex_buffer.hpp>
#include <neogfx/gfx/i_ping_pong_buffer.hpp>

namespace neolib::ecs
{
    class i_ecs;
}

namespace neogfx
{
    class i_surface_manager;
    class i_rendering_context;
    class i_font_manager;
    class i_texture_manager;
    class i_render_target;
    class i_vertex_buffer;
    class i_vertex_provider;

    enum class renderer
    {
        OpenGL,
        DirectX,
        Vulkan,
        Software,
        None
    };

    // the depth ordering of scenes (scene canvases' entities: see i_graphics_context::draw_entities) 
    enum class scene_depth : std::uint32_t
    {
        Standard,   // the far plane at 1
        Reversed    // reversed depth: the far plane at 0 (with Float32 depth precision: precision (nearly) independent of distance; 
                    // OpenGL: with clip control (4.5, or GL_ARB_clip_control))
    };

    // the precision of depth buffers (render targets': windows' and render textures')
    enum class depth_precision : std::uint32_t
    {
        Fixed24,    // 24-bit fixed point
        Float32     // 32-bit float (where supported): with Reversed scene depth, precision (nearly) independent of distance, at the 
                    // cost of the larger depth buffer's bandwidth
    };

    class i_rendering_engine : public i_service
    {
        // events
    public:
        declare_event(subpixel_rendering_changed)
        // exceptions
    public:
        struct failed_to_initialize : std::runtime_error { failed_to_initialize() : std::runtime_error("neogfx::i_rendering_engine::failed_to_initialize") {} };
        struct context_exists : std::logic_error { context_exists() : std::logic_error("neogfx::i_rendering_engine::context_exists") {} };
        struct context_not_found : std::logic_error { context_not_found() : std::logic_error("neogfx::i_rendering_engine::context_not_found") {} };
        struct consumer_exists : std::logic_error { consumer_exists() : std::logic_error("neogfx::i_rendering_engine::consumer_exists") {} };
        struct consumer_not_found : std::logic_error { consumer_not_found() : std::logic_error("neogfx::i_rendering_engine::consumer_not_found") {} };
        struct failed_to_create_shader_program : std::runtime_error { failed_to_create_shader_program(string const& aReason) : std::runtime_error("neogfx::i_rendering_engine::failed_to_create_shader_program: " + aReason.to_std_string()) {} };
        struct no_shader_program_active : std::logic_error { no_shader_program_active() : std::logic_error("neogfx::i_rendering_engine::no_shader_program_active") {} };
        struct shader_program_not_found : std::logic_error { shader_program_not_found() : std::logic_error("neogfx::i_rendering_engine::shader_program_not_found") {} };
        struct shader_program_error : std::runtime_error { shader_program_error(string const& aError) : std::runtime_error("neogfx::i_rendering_engine::shader_program_error: " + aError.to_std_string()) {} };
        // types
    public:
        typedef void* handle;
        typedef neolib::i_vector<neolib::i_ref_ptr<i_shader_program>> shader_program_list;
        // construction
    public:
        virtual ~i_rendering_engine() = default;
        // operations
    public:
        virtual const i_device_metrics& default_screen_metrics() const = 0;
    public:
        virtual neogfx::renderer renderer() const = 0;
        virtual bool vsync_enabled() const = 0;
        virtual void enable_vsync() = 0;
        virtual void disable_vsync() = 0;
        virtual void initialize() = 0;
        virtual void cleanup() = 0;
        virtual pixel_format_t set_pixel_format(const i_render_target& aTarget) = 0;
        virtual void push_target(const i_render_target& aTarget) = 0;
        virtual void pop_target() = 0;
        virtual const i_render_target* active_target() const = 0;
        virtual void activate_context(const i_render_target& aTarget) = 0;
        virtual void deactivate_context() = 0;
        virtual handle create_context(const i_render_target& aTarget) = 0;
        virtual void destroy_context(handle aContext) = 0;
        virtual void remove_target(const i_render_target& aTarget) = 0;
        virtual std::uint64_t target_activation_counter(render_target_type aTargetType) const = 0;
    public:
        virtual neogfx::viewport viewport() const = 0;
        virtual std::optional<rect> scissor() const = 0;
    public:
        virtual const shader_program_list& shader_programs() const = 0;
        virtual const i_shader_program& shader_program(const neolib::i_string& aName) const = 0;
        virtual i_shader_program& shader_program(const neolib::i_string& aName) = 0;
        virtual i_shader_program& add_shader_program(const neolib::i_ref_ptr<i_shader_program>& aShaderProgram) = 0;
        virtual bool is_shader_program_active() const = 0;
        virtual i_shader_program& active_shader_program() = 0;
    public:
        virtual const i_standard_shader_program& default_shader_program() const = 0;
        virtual i_standard_shader_program& default_shader_program() = 0;
    public:
        virtual handle create_shader_program_object() = 0;
        virtual void destroy_shader_program_object(handle aShaderProgramObject) = 0;
        virtual handle create_shader_object(shader_type aShaderType) = 0;
        virtual void destroy_shader_object(handle aShaderObject) = 0;
    public:
        virtual void create_window(i_surface_manager& aSurfaceManager, i_surface_window& aWindow, const video_mode& aVideoMode, i_string const& aWindowTitle, window_style aStyle, i_ref_ptr<i_native_window>& aResult) = 0;
        virtual void create_window(i_surface_manager& aSurfaceManager, i_surface_window& aWindow, const size& aDimensions, i_string const& aWindowTitle, window_style aStyle, i_ref_ptr<i_native_window>& aResult) = 0;
        virtual void create_window(i_surface_manager& aSurfaceManager, i_surface_window& aWindow, const point& aPosition, const size& aDimensions, i_string const& aWindowTitle, window_style aStyle, i_ref_ptr<i_native_window>& aResult) = 0;
        virtual void create_window(i_surface_manager& aSurfaceManager, i_surface_window& aWindow, i_native_window& aParent, const video_mode& aVideoMode, i_string const& aWindowTitle, window_style aStyle, i_ref_ptr<i_native_window>& aResult) = 0;
        virtual void create_window(i_surface_manager& aSurfaceManager, i_surface_window& aWindow, i_native_window& aParent, const size& aDimensions, i_string const& aWindowTitle, window_style aStyle, i_ref_ptr<i_native_window>& aResult) = 0;
        virtual void create_window(i_surface_manager& aSurfaceManager, i_surface_window& aWindow, i_native_window& aParent, const point& aPosition, const size& aDimensions, i_string const& aWindowTitle, window_style aStyle, i_ref_ptr<i_native_window>& aResult) = 0;
        ref_ptr<i_native_window> create_window(i_surface_manager& aSurfaceManager, i_surface_window& aWindow, const video_mode& aVideoMode, string const& aWindowTitle, window_style aStyle = window_style::Default)
        {
            ref_ptr<i_native_window> result;
            create_window(aSurfaceManager, aWindow, aVideoMode, aWindowTitle, aStyle, result);
            return result;
        }
        ref_ptr<i_native_window> create_window(i_surface_manager& aSurfaceManager, i_surface_window& aWindow, const size& aDimensions, string const& aWindowTitle, window_style aStyle = window_style::Default)
        {
            ref_ptr<i_native_window> result;
            create_window(aSurfaceManager, aWindow, aDimensions, aWindowTitle, aStyle, result);
            return result;
        }
        ref_ptr<i_native_window> create_window(i_surface_manager& aSurfaceManager, i_surface_window& aWindow, const point& aPosition, const size& aDimensions, string const& aWindowTitle, window_style aStyle = window_style::Default)
        {
            ref_ptr<i_native_window> result;
            create_window(aSurfaceManager, aWindow, aPosition, aDimensions, aWindowTitle, aStyle, result);
            return result;
        }
        ref_ptr<i_native_window> create_window(i_surface_manager& aSurfaceManager, i_surface_window& aWindow, i_native_window& aParent, const video_mode& aVideoMode, string const& aWindowTitle, window_style aStyle = window_style::Default)
        {
            ref_ptr<i_native_window> result;
            create_window(aSurfaceManager, aWindow, aParent, aVideoMode, aWindowTitle, aStyle, result);
            return result;
        }
        ref_ptr<i_native_window> create_window(i_surface_manager& aSurfaceManager, i_surface_window& aWindow, i_native_window& aParent, const size& aDimensions, string const& aWindowTitle, window_style aStyle = window_style::Default)
        {
            ref_ptr<i_native_window> result;
            create_window(aSurfaceManager, aWindow, aParent, aDimensions, aWindowTitle, aStyle, result);
            return result;
        }
        ref_ptr<i_native_window> create_window(i_surface_manager& aSurfaceManager, i_surface_window& aWindow, i_native_window& aParent, const point& aPosition, const size& aDimensions, string const& aWindowTitle, window_style aStyle = window_style::Default)
        {
            ref_ptr<i_native_window> result;
            create_window(aSurfaceManager, aWindow, aParent, aPosition, aDimensions, aWindowTitle, aStyle, result);
            return result;
        }
        virtual bool creating_window() const = 0;
        virtual i_font_manager& font_manager() = 0;
        virtual i_texture_manager& texture_manager() = 0;
    public:
        virtual bool vertex_buffer_allocated(i_vertex_provider& aProvider) const = 0;
        virtual i_vertex_buffer& allocate_vertex_buffer(i_vertex_provider& aProvider, vertex_buffer_type aType = vertex_buffer_type::Default) = 0;
        virtual void deallocate_vertex_buffer(i_vertex_provider& aProvider) = 0;
        virtual const i_vertex_buffer& vertex_buffer(i_vertex_provider& aProvider) const = 0;
        virtual i_vertex_buffer& vertex_buffer(i_vertex_provider& aProvider) = 0;
        virtual void execute_vertex_buffers() = 0;
        virtual void clear_non_cacheable_vertex_buffers() = 0;
        // the vertex provider (with a vertex buffer of cached vertices) of an ECS (e.g. a game::ecs), or nullptr; kept by the 
        // rendering engine (a service) so that an ECS made in one module (e.g. a plugin's) is drawn as such by another (the 
        // app's), each of which has its own copy of any static
        virtual i_vertex_provider* vertex_provider(neolib::ecs::i_ecs const& aEcs) const = 0;
        virtual void set_vertex_provider(neolib::ecs::i_ecs const& aEcs, i_vertex_provider* aProvider) = 0;
    public:
        virtual i_ping_pong_buffer& ping_pong_buffer1(const size& aExtents, size& aPreviousExtents, texture_sampling aSampling = texture_sampling::Multisample) = 0;
        virtual i_ping_pong_buffer& ping_pong_buffer2(const size& aExtents, size& aPreviousExtents, texture_sampling aSampling = texture_sampling::Multisample) = 0;
    public:
        virtual bool is_stencil_based_invalidation_on() const = 0;
        virtual void stencil_based_invalidation_on() = 0;
        virtual void stencil_based_invalidation_off() = 0;
    public:
        virtual bool is_rendering_queue_optimization_on() const = 0;
        virtual void rendering_queue_optimization_on() = 0;
        virtual void rendering_queue_optimization_off() = 0;
    public:
        virtual bool is_subpixel_rendering_on() const = 0;
        virtual void subpixel_rendering_on() = 0;
        virtual void subpixel_rendering_off() = 0;
    public:
        virtual neogfx::scene_depth scene_depth() const = 0;
        virtual void set_scene_depth(neogfx::scene_depth aSceneDepth) = 0;
        // (changed, depth buffers are made again, in its format, as their render targets are next used)
        virtual neogfx::depth_precision depth_precision() const = 0;
        virtual void set_depth_precision(neogfx::depth_precision aDepthPrecision) = 0;
    public:
        virtual void sync() = 0;
        virtual void render_now() = 0;
        virtual bool frame_rate_limited() const = 0;
        virtual void enable_frame_rate_limiter(bool aEnable) = 0;
        virtual std::uint32_t frame_rate_limit() const = 0;
        virtual void set_frame_rate_limit(std::uint32_t aFps) = 0;
        virtual bool use_rendering_priority() const = 0;
    public:
        virtual bool process_events() = 0;
    public:
        virtual void register_frame_counter(i_widget& aWidget, std::chrono::milliseconds const& aDuration) = 0;
        virtual void unregister_frame_counter(i_widget& aWidget, std::chrono::milliseconds const& aDuration) = 0;
        virtual std::uint32_t frame_counter(std::chrono::milliseconds const& aDuration) const = 0;
    public:
        static uuid const& iid() { static uuid const sIid{ 0x692d5ef5, 0xe7b0, 0x497c, 0xaea6, { 0x3f, 0x39, 0xc9, 0xec, 0xef, 0xb4 } }; return sIid; }
    };
}