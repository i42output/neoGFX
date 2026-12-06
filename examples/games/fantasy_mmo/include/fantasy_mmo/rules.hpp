/*
neogfx C++ App/Game Engine - Examples - Games - Fantasy MMO
Copyright(C) 2026 Leigh Johnston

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

#include <array>
#include <cstdint>
#include <string>
#include <string_view>

namespace fantasy_mmo
{
    // The game's rules: its classes (each with four abilities) and monsters. Distances are metres, times seconds.

    inline constexpr int MaxLevel = 10;
    inline constexpr float GlobalCooldown = 0.5f;

    enum class hero_class : std::uint8_t
    {
        Warrior,
        Mage,
        Ranger,
        COUNT
    };

    // who (or where) an ability is aimed at
    enum class ability_target : std::uint8_t
    {
        Enemy,          // the current target, which must be hostile
        FriendlyOrSelf, // the current target if friendly (else the caster)
        Self,           // centred on the caster
        Point,          // the ground under the cursor (within range)
        Direction       // towards the ground under the cursor (e.g. a blink)
    };

    // what is drawn when an ability (or an attack) is used
    enum class visual : std::uint8_t
    {
        Slash,
        Bash,
        Charge,
        Heal,
        Firebolt,
        FrostNova,
        Blink,
        Meteor,
        Arrow,
        Volley,
        Bite,
        Club,
        Smash
    };

    struct ability_def
    {
        std::string_view name;
        std::string_view description;
        ability_target target;
        visual effect;
        float range = 0.0f;         // (Enemy, FriendlyOrSelf, Point); distance (Direction)
        float radius = 0.0f;        // area of effect around the target/point/caster (0: single target)
        float cooldown = 0.0f;
        int manaCost = 0;
        int minDamage = 0;
        int maxDamage = 0;
        int heal = 0;
        float stun = 0.0f;
        float slow = 0.0f;
        float slowFactor = 1.0f;    // speed multiplier while slowed
        bool dashToTarget = false;  // the caster closes the distance first (Charge)
    };

    struct class_def
    {
        std::string_view name;
        int baseHp;
        int baseMp;
        float speed;
        // its attack (used automatically on its target when it's in range)
        float attackRange;
        float attackInterval;
        int attackMin;
        int attackMax;
        visual attack;
        std::array<ability_def, 4> abilities;
    };

    struct monster_def
    {
        std::string_view key;       // as in the level's monster_spawn components ("monster")
        std::string_view name;
        int baseHp;
        int minDamage;
        int maxDamage;
        float attackRange;
        float attackInterval;
        float speed;
        float aggroRadius;
        float leashRadius;          // how far it chases from where it spawned
        float radius;               // its size (and collision)
        float height;
        int xp;
        visual attack;
        std::uint32_t color;        // 0xRRGGBB
    };

    class_def const& class_info(hero_class aClass);
    // the monster of a level's monster_spawn component ("monster"): a wolf for one it doesn't know
    monster_def const& monster_info(std::string_view aKey);

    float level_scale(int aLevel);  // health, mana and damage multiplier
    int xp_to_next(int aLevel);     // 0 at MaxLevel
    int max_hp(hero_class aClass, int aLevel);
    int max_mp(hero_class aClass, int aLevel);
}
