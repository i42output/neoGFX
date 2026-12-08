// native_renderer.hpp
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

#include <set>
#include <map>
#include <mutex>
#include <unordered_map>

#include <neogfx/gui/widget/timer.hpp>
#include <neogfx/gfx/i_rendering_engine.hpp>
#include <neogfx/gfx/text/font_manager.hpp>
#include <neogfx/gfx/i_standard_shader_program.hpp>
#include "i_graphics_backend.hpp"
#include <neogfx/gfx/texture_manager.hpp>
#include "native_vertex.hpp"

namespace neogfx
{
    class frame_counter
    {
    public:
        frame_counter(std::chrono::milliseconds const& aDuration);
    public:
        std::uint32_t counter() const;
    public:
        void add(i_widget& aWidget);
        void remove(i_widget& aWidget);
    private:
        neolib::callback_timer iTimer;
        std::uint32_t iCounter;
        std::vector<i_widget*> iWidgets;
    };

    class native_renderer : public i_rendering_engine
    {
        // events
    public:
        define_declared_event(SubpixelRenderingChanged, subpixel_rendering_changed)
        // types
    public:
        typedef neolib::vector<neolib::ref_ptr<i_shader_program>> shader_program_list;
        class ping_pong_buffer : public i_ping_pong_buffer
        {
        public:
            ping_pong_buffer(i_texture const& aTexture, neogfx::size const& aSize) :
                iTexture{ aTexture }, iSize{ aSize }
            {
            }
        public:
            i_texture& texture() final
            {
                return iTexture;
            }
            neogfx::size const& size() const final
            {
                return iSize;
            }
            void set_size(neogfx::size const& aSize)
            {
                iSize = aSize;
            }
            void release() final
            {
                if (!iInUse)
                    throw std::logic_error("neogfx::native_renderer::ping_pong_buffer::release");
                iInUse = false;
            }
        public:
            bool in_use() const
            {
                return iInUse;
            }
            void use()
            {
                if (iInUse)
                    throw std::logic_error("neogfx::native_renderer::ping_pong_buffer::use");
                iInUse = true;
            }
        private:
            neogfx::texture iTexture;
            neogfx::size iSize;
            bool iInUse = false;
        };
        typedef std::multimap<std::pair<texture_sampling, size>, ping_pong_buffer> ping_pong_buffers_t;
        typedef i_rendering_engine::handle native_context;
        // construction
    public:
        native_renderer(neogfx::renderer aRenderer);
        ~native_renderer();
    public:
        const i_device_metrics& default_screen_metrics() const override;
    public:
        neogfx::renderer renderer() const override;
        void initialize() override;
        void cleanup() override;
    public:
        const shader_program_list& shader_programs() const override;
        const i_shader_program& shader_program(const neolib::i_string& aName) const override;
        i_shader_program& shader_program(const neolib::i_string& aName) override;
        i_shader_program& add_shader_program(const neolib::i_ref_ptr<i_shader_program>& aShaderProgram) override;
        bool is_shader_program_active() const override;
        i_shader_program& active_shader_program() override;
    public:
        const i_standard_shader_program& default_shader_program() const override;
        i_standard_shader_program& default_shader_program() override;
    public:
        handle create_shader_program_object() override;
        void destroy_shader_program_object(handle aShaderProgramObject) override;
        handle create_shader_object(shader_type aShaderType) override;
        void destroy_shader_object(handle aShaderObject) override;
    public:
        i_font_manager& font_manager() override;
        i_texture_manager& texture_manager() override;
    public:
        bool vertex_buffer_allocated(i_vertex_provider& aProvider) const override;
        i_vertex_buffer& allocate_vertex_buffer(i_vertex_provider& aProvider, vertex_buffer_type aType = vertex_buffer_type::Default) override;
        void deallocate_vertex_buffer(i_vertex_provider& aProvider) override;
        const i_vertex_buffer& vertex_buffer(i_vertex_provider& aProvider) const override;
        i_vertex_buffer& vertex_buffer(i_vertex_provider& aProvider) override;
        void execute_vertex_buffers() override;
        void clear_non_cacheable_vertex_buffers() override;
        i_vertex_provider* vertex_provider(neolib::ecs::i_ecs const& aEcs) const override;
        void set_vertex_provider(neolib::ecs::i_ecs const& aEcs, i_vertex_provider* aProvider) override;
    public:
        i_ping_pong_buffer& ping_pong_buffer1(const size& aExtents, size& aPreviousExtents, texture_sampling aSampling = texture_sampling::Multisample) override;
        i_ping_pong_buffer& ping_pong_buffer2(const size& aExtents, size& aPreviousExtents, texture_sampling aSampling = texture_sampling::Multisample) override;
    public:
        bool is_stencil_based_invalidation_on() const override;
        void stencil_based_invalidation_on() override;
        void stencil_based_invalidation_off() override;
    public:
        bool is_rendering_queue_optimization_on() const override;
        void rendering_queue_optimization_on() override;
        void rendering_queue_optimization_off() override;
    public:
        bool is_subpixel_rendering_on() const override;
        void subpixel_rendering_on() override;
        void subpixel_rendering_off() override;
    public:
        neogfx::scene_depth scene_depth() const override;
        void set_scene_depth(neogfx::scene_depth aSceneDepth) override;
        neogfx::depth_precision depth_precision() const override;
        void set_depth_precision(neogfx::depth_precision aDepthPrecision) override;
    public:
        bool frame_rate_limited() const override;
        void enable_frame_rate_limiter(bool aEnable) override;
        std::uint32_t frame_rate_limit() const override;
        void set_frame_rate_limit(std::uint32_t aFps) override;
    public:
        bool process_events() override;
    public:
        void register_frame_counter(i_widget& aWidget, std::chrono::milliseconds const& aDuration) override;
        void unregister_frame_counter(i_widget& aWidget, std::chrono::milliseconds const& aDuration) override;
        std::uint32_t frame_counter(std::chrono::milliseconds const& aDuration) const override;
        i_ping_pong_buffer& create_ping_pong_buffer(ping_pong_buffers_t& aBufferList, const size& aExtents, size& aPreviousExtents, texture_sampling aSampling);
    public:
        i_graphics_backend& backend() const;
        std::uint64_t frame() const;
    protected:
        // the next renderer of the fallback route (see native_renderer.cpp), if the current one fails to initialize
        bool fall_back(std::exception const& aFailure);
    private:
        neogfx::renderer iRenderer;
        std::unique_ptr<i_graphics_backend> iBackend;
        mutable std::unique_ptr<neogfx::texture_manager> iTextureManager;
        std::uint64_t iFrame = 0u;
        mutable std::optional<neogfx::font_manager> iFontManager;
        mutable shader_program_list iShaderPrograms;
        bool iLimitFrameRate;
        std::uint32_t iFrameRateLimit;
        bool iStencilBasedInvalidation;
        bool iRenderQueueOptimisation;
        bool iSubpixelRendering;
        neogfx::scene_depth iSceneDepth = neogfx::scene_depth::Standard;
        neogfx::depth_precision iDepthPrecision = neogfx::depth_precision::Fixed24;
        typedef std::unordered_map<i_vertex_provider*, native_vertex_buffer<>> vertex_buffers_map;
        mutable vertex_buffers_map iVertexBuffers;
        mutable std::optional<vertex_buffers_map::iterator> iLastVertexBufferUsed;
        mutable std::mutex iVertexProvidersMutex; // (an ECS may be made or destroyed on any thread)
        std::unordered_map<neolib::ecs::i_ecs const*, i_vertex_provider*> iVertexProviders;
        std::map<std::chrono::milliseconds, neogfx::frame_counter> iFrameCounters;
        mutable std::optional<ping_pong_buffers_t> iPingPongBuffer1s;
        mutable std::optional<ping_pong_buffers_t> iPingPongBuffer2s;
        ref_ptr<i_standard_shader_program> iDefaultShaderProgram;
    };
}