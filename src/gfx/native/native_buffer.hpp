// native_buffer.hpp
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

#include <vector>
#include <algorithm>
#include <bit>

#include <neogfx/gfx/i_rendering_engine.hpp>
#include "i_graphics_backend.hpp"

namespace neogfx
{
    class native_buffer_owner
    {
    public:
        virtual void buffer_grown() = 0;
    };

    // By default a buffer is persistently mapped and written through the mapping (suited to data rewritten every
    // frame). A device local buffer (e.g. cached scene meshes, mostly unchanged from frame to frame) lives in GPU
    // memory and is written with write(): it cannot be mapped.
    template <typename T>
    class native_buffer
    {
    private:
        static constexpr std::size_t kRingBufferSize = 3u;
    public:
        using value_type = T;
        using const_reference = value_type const&;
        using reference = value_type&;
        using const_pointer = value_type const*;
        using pointer = value_type*;
        using const_iterator = const_pointer;
        using iterator = pointer;
        using size_type = std::size_t;
    public:
        struct no_owner : std::logic_error { no_owner() : std::logic_error{ "neogfx::native_buffer::no_owner" } {} };
    private:
        using free_block = std::pair<size_type, size_type>;
        using free_blocks = std::vector<free_block>;
    public:
        native_buffer(bool aCacheable, size_type aCapacity, bool aDeviceLocal = false);
        native_buffer(native_buffer_owner& aOwner, bool aCacheable, size_type aCapacity = 0u, bool aDeviceLocal = false);
        ~native_buffer();
    public:
        size_type capacity() const;
        bool empty() const;
        size_type size() const;
        const_iterator cbegin() const;
        const_iterator cend() const;
        const_iterator begin() const;
        const_iterator end() const;
        iterator begin();
        iterator end();
    public:
        void reserve(size_type aCapacity);
        void resize(size_type aSize);
    public:
        const_reference operator[](size_type aOffset) const;
        reference operator[](size_type aOffset);
        const_reference back() const;
        reference back();
        size_type find_space_for(size_type aCount);
        void push_back(const_reference aValue);
        template <typename... Args>
        void emplace_back(Args&&... aArgs)
        {
            need(1);
            new (map() + iSize) value_type{ std::forward<Args>(aArgs)... };
            ++iSize;
        }
        void pop_back();
        void clear();
    public:
        gpu_buffer handle() const;
        bool mapped() const;
        const_pointer map() const;
        pointer map();
        void flush(size_type aOffset, size_type aElements);
        void unmap();
        void write(size_type aOffset, const_pointer aData, size_type aElements);
    public:
        size_type room() const;
        bool room_for(size_type aExtra) const;
        void need(size_type aExtra);
    public:
        void reclaim(size_type aStartIndex, size_type aEndIndex);
        void reclaim();
    private:
        std::array<free_blocks, 32u>& blocks_to_free();
        std::optional<std::pair<free_blocks const*, free_blocks::const_iterator>> find_free_block(size_type aCount) const;
        std::optional<std::pair<free_blocks*, free_blocks::iterator>> find_free_block(size_type aCount);
        void grow(size_type aCapacity);
    private:
        gpu_buffer iBufferName = no_gpu_buffer;
        size_type iCapacity = 0;
        size_type iSize = 0;
        mutable pointer iMemory = nullptr;
        native_buffer_owner* iOwner = nullptr;
        bool iCacheable;
        bool iDeviceLocal;
        // n.b. by frame (see native_frame): reclaimed blocks are reused kRingBufferSize frames later, when the GPU is done with them
        std::array<std::array<free_blocks, 32u>, kRingBufferSize> iBlocksToFree;
        std::array<free_blocks, 32u> iFreeBlocks;
    };
}
