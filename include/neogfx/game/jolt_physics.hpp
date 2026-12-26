// jolt_physics.hpp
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
    // Jolt Physics (MIT; https://github.com/jrouwe/JoltPhysics) as the physics of an ECS: see engine_physics. (Built when
    // NEOGFX_PHYSICS_JOLT is on: defines NEOGFX_PHYSICS_JOLT.) Its job system's threads: the hardware's, less one.
    class jolt_physics_3d : public engine_physics<box_collider_3d>
    {
    public:
        jolt_physics_3d(i_ecs& aEcs);
        ~jolt_physics_3d();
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
                static const neolib::uuid sId = { 0x64f5e7e1, 0x8599, 0x465d, 0xa739, { 0x44, 0xfd, 0xfe, 0xff, 0x4f, 0xcd } };
                return sId;
            }
            static const i_string& name()
            {
                static const string sName = "Jolt Physics (3D)";
                return sName;
            }
        };
    private:
        struct engine;
        std::unique_ptr<engine> iEngine;
    };
}
