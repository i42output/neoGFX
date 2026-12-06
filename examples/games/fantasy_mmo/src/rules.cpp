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

#include <fantasy_mmo/rules.hpp>

#include <algorithm>
#include <cmath>

namespace fantasy_mmo
{
    namespace
    {
        constexpr std::array<class_def, static_cast<std::size_t>(hero_class::COUNT)> sClasses{ {
            {
                "Warrior", 180, 80, 4.2f, 1.9f, 1.6f, 9, 13, visual::Slash,
                { {
                    { "Cleave", "A wide swing: hits the target and any foe beside it.", ability_target::Enemy, visual::Slash,
                        1.9f, 1.4f, 4.0f, 0, 16, 22 },
                    { "Shield Bash", "Stuns the target for 1.5s.", ability_target::Enemy, visual::Bash,
                        1.9f, 0.0f, 8.0f, 15, 8, 12, 0, 1.5f },
                    { "Charge", "Rush the target, hitting and slowing it.", ability_target::Enemy, visual::Charge,
                        8.0f, 0.0f, 10.0f, 10, 10, 14, 0, 0.0f, 2.0f, 0.5f, true },
                    { "Second Wind", "Restore your own health.", ability_target::Self, visual::Heal,
                        0.0f, 0.0f, 20.0f, 20, 0, 0, 50 }
                } }
            },
            {
                "Mage", 110, 160, 4.0f, 8.0f, 1.8f, 7, 10, visual::Firebolt,
                { {
                    { "Firebolt", "Hurl fire at the target.", ability_target::Enemy, visual::Firebolt,
                        9.0f, 0.0f, 2.5f, 8, 20, 27 },
                    { "Frost Nova", "Freeze every foe around you, slowing them.", ability_target::Self, visual::FrostNova,
                        0.0f, 3.2f, 10.0f, 25, 10, 14, 0, 0.0f, 3.0f, 0.4f },
                    { "Blink", "Teleport towards the cursor.", ability_target::Direction, visual::Blink,
                        6.0f, 0.0f, 12.0f, 20 },
                    { "Meteor", "Call down fire at the cursor, stunning those beneath.", ability_target::Point, visual::Meteor,
                        10.0f, 2.6f, 18.0f, 45, 38, 50, 0, 0.75f }
                } }
            },
            {
                "Ranger", 130, 120, 4.6f, 11.0f, 1.7f, 8, 12, visual::Arrow,
                { {
                    { "Aimed Shot", "A well placed arrow.", ability_target::Enemy, visual::Arrow,
                        11.0f, 0.0f, 3.0f, 6, 14, 19 },
                    { "Crippling Shot", "An arrow that slows the target.", ability_target::Enemy, visual::Arrow,
                        11.0f, 0.0f, 7.0f, 12, 8, 11, 0, 0.0f, 3.0f, 0.5f },
                    { "Volley", "Rain arrows on the cursor.", ability_target::Point, visual::Volley,
                        11.0f, 2.4f, 9.0f, 22, 12, 17 },
                    { "Mend", "Heal a friend (or yourself).", ability_target::FriendlyOrSelf, visual::Heal,
                        9.0f, 0.0f, 12.0f, 25, 0, 0, 45 }
                } }
            }
        } };

        // (the zone's monsters: keys as its monster_spawn components name them)
        constexpr std::array<monster_def, 6> sMonsters{ {
            { "wolf",          "Wolf",          55,  5,  8, 1.3f, 1.3f, 4.4f, 6.0f, 14.0f, 0.40f, 0.8f,  30, visual::Bite,  0x7A7470 },
            { "dire_wolf",     "Dire Wolf",    240, 12, 17, 1.6f, 1.5f, 4.8f, 8.0f, 16.0f, 0.60f, 1.1f, 160, visual::Bite,  0x4A4644 },
            { "boar",          "Boar",          45,  4,  7, 1.3f, 1.5f, 3.6f, 4.0f, 12.0f, 0.45f, 0.7f,  22, visual::Smash, 0x8A5A3A },
            { "bandit",        "Bandit",        85,  7, 11, 1.5f, 1.6f, 3.8f, 7.0f, 14.0f, 0.35f, 1.7f,  55, visual::Club,  0x6A5A40 },
            { "skeleton",      "Skeleton",      70,  6,  9, 7.0f, 2.0f, 3.2f, 8.0f, 12.0f, 0.35f, 1.8f,  65, visual::Arrow, 0xD8D4C4 },
            { "skeleton_lord", "Skeleton Lord", 520, 18, 28, 1.9f, 2.4f, 3.0f, 9.0f, 10.0f, 0.60f, 2.4f, 400, visual::Smash, 0xB8B0FF }
        } };
    }

    class_def const& class_info(hero_class aClass)
    {
        return sClasses.at(static_cast<std::size_t>(aClass));
    }

    monster_def const& monster_info(std::string_view aKey)
    {
        for (auto const& m : sMonsters)
            if (m.key == aKey)
                return m;
        return sMonsters[0];
    }

    float level_scale(int aLevel)
    {
        return 1.0f + 0.12f * static_cast<float>(std::clamp(aLevel, 1, MaxLevel) - 1);
    }

    int xp_to_next(int aLevel)
    {
        return aLevel >= MaxLevel ? 0 : 80 * aLevel + 40 * aLevel * aLevel;
    }

    int max_hp(hero_class aClass, int aLevel)
    {
        return static_cast<int>(std::round(static_cast<float>(class_info(aClass).baseHp) * level_scale(aLevel)));
    }

    int max_mp(hero_class aClass, int aLevel)
    {
        return static_cast<int>(std::round(static_cast<float>(class_info(aClass).baseMp) * level_scale(aLevel)));
    }
}
