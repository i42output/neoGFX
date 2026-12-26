// box3d_physics.hpp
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
    // Box3D (MIT; https://github.com/erincatto/box3d; Box2D's 3D successor, alpha (v0.1)) as the physics of an ECS: see
    // engine_physics. (Built when NEOGFX_PHYSICS_BOX3D is on: defines NEOGFX_PHYSICS_BOX3D.) Its hulls aren't rounded: a
    // collider's radius rounds only spheres and capsules.
    class box3d_physics_3d : public engine_physics<box_collider_3d>
    {
    public:
        box3d_physics_3d(i_ecs& aEcs);
        ~box3d_physics_3d();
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
        bool body_asleep(entity_id aEntity) const override;
        void sleep_body(entity_id aEntity) override;
        void create_joint(engine_joint const& aJoint) override;
        void destroy_joint(entity_id aJoint) override;
        void update_joint(engine_joint const& aJoint) override;
    public:
        struct meta
        {
            static const neolib::uuid& id()
            {
                static const neolib::uuid sId = { 0xbfb0265d, 0x0d4b, 0x49ec, 0xbb36, { 0x0d, 0xde, 0x93, 0xdf, 0xe6, 0x8d } };
                return sId;
            }
            static const i_string& name()
            {
                static const string sName = "Box3D";
                return sName;
            }
        };
    private:
        struct engine;
        std::unique_ptr<engine> iEngine;
    };
}
