// %NAME%
#pragma once

#include <chrono>
#include <optional>
#include <string>

#include <neogfx/game/scene_graph_canvas.hpp>
#include <neogfx/gui/widget/timer.hpp>

namespace %NAMESPACE%
{
    // The game's scene (a glTF file: edit it in Design Studio), seen through a camera that looks at it from a fixed direction.
    // W/A/S/D or the arrow keys move the camera.
    class %class:game view% : public neogfx::scene_graph_canvas
    {
    public:
        static constexpr neogfx::scalar CameraYaw = %CAMERA_YAW%; // degrees about +y (0 looks along -z)
        static constexpr neogfx::scalar CameraPitch = %CAMERA_PITCH%; // degrees (negative looks down)
        static constexpr neogfx::scalar CameraDistance = 12.0; // from what it looks at (metres)
        static constexpr neogfx::scalar CameraSpeed = 5.0; // metres per second
        static constexpr std::optional<neogfx::scalar> CameraHalfHeight = %CAMERA_HALF_HEIGHT%; // half the height of an orthographic camera's view (metres); std::nullopt: a perspective camera
    public:
        %class:game view%(neogfx::i_layout& %param:layout%, std::string const& %param:scene file%);
    private:
        // a frame: %param:elapsed% seconds after the last one
        void %function:update game%(neogfx::scalar %param:elapsed%);
    private:
        neogfx::vec3 %member:camera target%;
        std::chrono::steady_clock::time_point %member:last frame%;
        std::optional<neogfx::widget_timer> %member:frame timer%;
    };
}
