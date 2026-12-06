// opengl_shader_program.hpp
/*
  neogfx C++ App/Game Engine
  Copyright (c) 2019, 2020 Leigh Johnston.  All Rights Reserved.
  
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

#include <unordered_map>
#include <neogfx/gfx/shader_program.hpp>
#include <neogfx/gfx/standard_shader_program.hpp>
#include "../native_buffer.hpp"
#include "opengl.hpp"

namespace neogfx
{
    template <typename T>
    class opengl_ssbo : public ssbo<T>, public native_buffer<ssbo_element_t<T>>, private native_buffer_owner
    {
    public:
        using typename ssbo<T>::value_type;
        using typename ssbo<T>::size_type;
        using buffer_type = native_buffer<ssbo_element_t<T>>;
    public:
        opengl_ssbo(i_string const& aName, ssbo_id aId, size_type aCapacity = 0u);
        ~opengl_ssbo();
    public:
        ssbo_range alloc(size_type aSize) final;
        void free(ssbo_range aRange) final;
        void* lock(ssbo_range aRange) final;
        void unlock(ssbo_range aRange) final;
        void reclaim() final;
        void flush() final;
    private:
        void buffer_grown() final;
    private:
        std::uint32_t iLockCount = 0u;
    };

    template <typename Base = shader_program<>>
    class basic_opengl_shader_program : public Base
    {
        using base_type = Base;
    private:
        typedef std::vector<GLubyte> ubo_block_buffer_t;
    public:
        basic_opengl_shader_program(std::string const& aName);
        ~basic_opengl_shader_program();
    public:
        void compile() final;
        void link() final;
        void use() final;
        void update_uniform_storage() final;
        void update_uniform_locations() final;
        void update_uniforms(const i_rendering_context& aContext) final;
        std::size_t ssbo_count() const final;
        i_ssbo const& ssbo(std::size_t aIndex) const final;
        i_ssbo& ssbo(std::size_t aIndex) final;
        void create_ssbo(i_string const& aName, shader_data_type aDataType, i_ref_ptr<i_ssbo>& aSsbo) final;
        void deactivate() final;
    private:
        GLuint gl_handle() const;
        ubo_block_buffer_t& ubo_block_buffer(shader_type aShaderType);
        GLuint ubo_handle(shader_type aShaderType) const;
        struct ubo
        {
            ubo_block_buffer_t uniformBlockBuffer;
            std::unordered_map<std::ptrdiff_t, GLint> arrayStrides; // by offset
            mutable std::optional<GLuint> uboHandle;
        } iUbos[static_cast<std::size_t>(shader_type::COUNT)];
        neolib::std_vector_jar<weak_ref_ptr<i_ssbo>> iSsbos;
        // the fragment shader's per pixel variant, if it uses per sample built-ins (gl_SampleID, gl_SamplePosition), which make
        // it run for each sample: the same without them (each sample index 0), linked with the other stages' shaders into a
        // second program, used instead when per pixel shading is set (see i_graphics_backend::set_per_pixel_shading); its
        // uniform blocks are the program's (bound at the same binding points: their layout, "shared", is the same) and its
        // singular uniforms (samplers) are set with the program's
        GLuint iPerPixelShader = 0u;
        GLuint iPerPixelProgram = 0u;
        std::unordered_map<GLint, GLint> iPerPixelLocations; // by the program's location
        GLuint iInUse = 0u;
    };

    using opengl_shader_program = basic_opengl_shader_program<>;

    class opengl_standard_shader_program : public basic_opengl_shader_program<standard_shader_program>
    {
        using base_type = basic_opengl_shader_program<standard_shader_program>;
    public:
        opengl_standard_shader_program() :
            base_type{ "standard_shader_program" }
        {
        }
    };
}