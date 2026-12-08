// box2d_physics.hpp
/*
  neogfx C++ App/Game Engine
  Copyright (c) 2026 Leigh Johnston.  All Rights Reserved.
  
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

#include <memory>

#include <neogfx/game/engine_physics.hpp>

namespace neogfx::game
{
    // Box2D (MIT; https://github.com/erincatto/box2d; version 3) as the physics of an ECS in 2D (x and y; turning about z): see
    // engine_physics. (Built when NEOGFX_PHYSICS_BOX2D is on: defines NEOGFX_PHYSICS_BOX2D.) A collider is its hull's box.
    class box2d_physics_2d : public engine_physics<box_collider_2d>
    {
    public:
        box2d_physics_2d(i_ecs& aEcs);
        ~box2d_physics_2d();
    public:
        const system_id& id() const override;
        const i_string& name() const override;
    protected:
        void create_body(engine_body const& aBody) override;
        void destroy_body(entity_id aEntity) override;
        void set_body_state(engine_body const& aBody) override;
        void add_force(entity_id aEntity, vec3f const& aForce) override;
        void set_gravity(vec3f const& aGravity) override;
        void simulate(float aTimeStep, std::vector<engine_contact>& aContacts) override;
        void get_body_state(engine_body& aBody) const override;
    public:
        struct meta
        {
            static const neolib::uuid& id()
            {
                static const neolib::uuid sId = { 0x653d729d, 0xf4d4, 0x4acf, 0x9cb7, { 0x17, 0xb0, 0xc2, 0x7d, 0xe8, 0xf7 } };
                return sId;
            }
            static const i_string& name()
            {
                static const string sName = "Box2D (2D)";
                return sName;
            }
        };
    private:
        struct engine;
        std::unique_ptr<engine> iEngine;
    };
}
