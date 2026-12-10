// settings.hpp
/*
  neoGFX Design Studio
  Copyright(C) 2020 Leigh Johnston
  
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

#include <neogfx/tools/DesignStudio/DesignStudio.hpp>
#include <neogfx/gfx/color.hpp>
#include <neogfx/gfx/text/font.hpp>
#include <neogfx/app/settings.hpp>
#include <vector>

namespace neogfx::DesignStudio
{
    enum class workspace_grid : std::int32_t
    {
        None    = 0x00000000,
        Lines   = 0x00000001,
        Quads   = 0x00000002,
        Points  = 0x00000003
    };

    enum class toolbar_icon_size : std::int32_t
    {
        Size8x8   = -1,         ///< (the others' values are as they were: the enumerators are listed in the order of their values)
        Size16x16 = 0x00000000,
        Size24x24 = 0x00000001,
        Size32x32 = 0x00000002,
        Size48x48 = 0x00000003,
        Size64x64 = 0x00000004
    };

    enum class widget_skin : std::int32_t
    {
        Default = 0x00000000,
        Native  = 0x00000001,
        Neotif  = 0x00000002
    };

    // the physics engines (neoGFX's own and those it was built with: see NEOGFX_PHYSICS_JOLT etc.) that the scene editor's player 
    // (in its first and third person views) is kept out of the scene's colliders by
    enum class physics_engine : std::int32_t
    {
        NeoGfx  = 0x00000000,
        Jolt    = 0x00000001,
        Bullet  = 0x00000002,
        PhysX   = 0x00000003,
        Box3D   = 0x00000004
    };

    inline std::vector<physics_engine> const& available_physics_engines()
    {
        static std::vector<physics_engine> const sAvailable
        {
            physics_engine::NeoGfx,
#ifdef NEOGFX_PHYSICS_JOLT
            physics_engine::Jolt,
#endif
#ifdef NEOGFX_PHYSICS_BULLET
            physics_engine::Bullet,
#endif
#ifdef NEOGFX_PHYSICS_PHYSX
            physics_engine::PhysX,
#endif
#ifdef NEOGFX_PHYSICS_BOX3D
            physics_engine::Box3D,
#endif
        };
        return sAvailable;
    }
}

begin_declare_enum(neogfx::DesignStudio::workspace_grid)
declare_enum_string(neogfx::DesignStudio::workspace_grid, None)
declare_enum_string(neogfx::DesignStudio::workspace_grid, Lines)
declare_enum_string(neogfx::DesignStudio::workspace_grid, Quads)
declare_enum_string(neogfx::DesignStudio::workspace_grid, Points)
end_declare_enum(neogfx::DesignStudio::workspace_grid)

begin_declare_enum(neogfx::DesignStudio::toolbar_icon_size)
declare_enum_string(neogfx::DesignStudio::toolbar_icon_size, Size8x8)
declare_enum_string(neogfx::DesignStudio::toolbar_icon_size, Size16x16)
declare_enum_string(neogfx::DesignStudio::toolbar_icon_size, Size24x24)
declare_enum_string(neogfx::DesignStudio::toolbar_icon_size, Size32x32)
declare_enum_string(neogfx::DesignStudio::toolbar_icon_size, Size48x48)
declare_enum_string(neogfx::DesignStudio::toolbar_icon_size, Size64x64)
end_declare_enum(neogfx::DesignStudio::toolbar_icon_size)

begin_declare_enum(neogfx::DesignStudio::widget_skin)
declare_enum_string(neogfx::DesignStudio::widget_skin, Default)
declare_enum_string(neogfx::DesignStudio::widget_skin, Native)
declare_enum_string(neogfx::DesignStudio::widget_skin, Neotif)
end_declare_enum(neogfx::DesignStudio::widget_skin)

// (the engines available: the setting chooses from these)
begin_declare_enum(neogfx::DesignStudio::physics_engine)
declare_enum_string(neogfx::DesignStudio::physics_engine, NeoGfx)
#ifdef NEOGFX_PHYSICS_JOLT
declare_enum_string(neogfx::DesignStudio::physics_engine, Jolt)
#endif
#ifdef NEOGFX_PHYSICS_BULLET
declare_enum_string(neogfx::DesignStudio::physics_engine, Bullet)
#endif
#ifdef NEOGFX_PHYSICS_PHYSX
declare_enum_string(neogfx::DesignStudio::physics_engine, PhysX)
#endif
#ifdef NEOGFX_PHYSICS_BOX3D
declare_enum_string(neogfx::DesignStudio::physics_engine, Box3D)
#endif
end_declare_enum(neogfx::DesignStudio::physics_engine)

namespace neogfx::DesignStudio
{
    class settings : public neogfx::settings
    {
        typedef neogfx::settings base_type;
    public:
        settings();
        ~settings();
    };
}