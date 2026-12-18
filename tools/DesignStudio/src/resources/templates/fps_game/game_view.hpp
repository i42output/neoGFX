// %NAME%
#pragma once

#include <chrono>
#include <optional>
#include <string>

#include <neogfx/game/scene_graph_canvas.hpp>
#include <neogfx/gui/widget/timer.hpp>

namespace %NAMESPACE%
{
    // The game's scene (a glTF file: edit it in Design Studio), seen through the player's eyes.
    // Click to look with the mouse (Esc frees it); W/A/S/D or the arrow keys walk.
    class %class:game view% : public neogfx::scene_graph_canvas
    {
    public:
        static constexpr neogfx::scalar EyeHeight = 1.7; // metres
        static constexpr neogfx::scalar WalkSpeed = 5.0; // metres per second
        static constexpr neogfx::scalar LookSensitivity = 0.0022; // radians per mouse count
    public:
        %class:game view%(neogfx::i_layout& %param:layout%, std::string const& %param:scene file%);
        ~%class:game view%();
    public:
        void mouse_button_clicked(neogfx::mouse_button %param:button%, neogfx::point const& %param:position%, neogfx::key_modifier %param:key modifier%) override;
    private:
        // a frame: %param:elapsed% seconds after the last one
        void %function:update game%(neogfx::scalar %param:elapsed%);
        bool %function:mouse look%() const;
    private:
        neogfx::vec3 %member:player%{ 0.0, 0.0, 5.0 }; // (where its feet are)
        neogfx::scalar %member:player yaw% = 0.0; // radians about +y (0 looks along -z)
        neogfx::scalar %member:player pitch% = -0.2;
        std::chrono::steady_clock::time_point %member:last frame%;
        neogfx::sink %member:mouse sink%;
        std::optional<neogfx::widget_timer> %member:frame timer%;
    };
}
