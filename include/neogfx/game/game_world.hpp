// game_world.hpp
/*
  neogfx C++ App/Game Engine
  Copyright (c) 2018, 2020 Leigh Johnston.  All Rights Reserved.
  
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

#include <neolib/ecs/chrono.hpp>

#include <neogfx/core/event.hpp>
#include <neogfx/game/system.hpp>

namespace neogfx::game
{
    // what steps the physics: the ECS applying its systems (Event; the default), or the application calling
    // simple_physics::step() (Step; e.g. once per frame for the steps that frame is owed)
    enum class physics_pump
    {
        Event,
        Step
    };

    class game_world : public game::system<>
    {
    public:
        define_event(ApplyingPhysics, applying_physics, step_time)
        define_event(PhysicsApplied, physics_applied, step_time)
    public:
        game_world(game::i_ecs& aEcs);
        ~game_world();
    public:
        const system_id& id() const override;
        const i_string& name() const override;
    public:
        bool apply() override;
    public:
        void set_time_step(double aTimestep_s);
        bool universal_gravitation_enabled() const;
        void enable_universal_gravitation();
        void disable_universal_gravitation();
        game::physics_pump physics_pump() const;
        void set_physics_pump(game::physics_pump aPump);
    public:
        struct meta
        {
            static const neolib::uuid& id()
            {
                static const neolib::uuid sId = { 0x60495660, 0x7da9, 0x4016, 0x841, { 0x7f, 0x3a, 0xae, 0x7d, 0x1e, 0x53 } };
                return sId;
            }
            static const i_string& name()
            {
                static const string sName = "Game";
                return sName;
            }
        };
    private:
        bool iUniversalGravitationEnabled;
        game::physics_pump iPhysicsPump;
    };
}