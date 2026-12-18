// %NAME%

#include "%class:game view%.hpp"

#include <algorithm>

#include <neogfx/hid/i_keyboard.hpp>
#include <neogfx/support/file/gfx/gltf.hpp>

namespace %NAMESPACE%
{
    %class:game view%::%class:game view%(neogfx::i_layout& %param:layout%, std::string const& %param:scene file%) :
        neogfx::scene_graph_canvas{ %param:layout% },
        %member:last frame%{ std::chrono::steady_clock::now() }
    {
        set_graph(neogfx::file::gltf{ %param:scene file% }.shared_model());
        set_size_policy(neogfx::size_constraint::Expanding);
        set_focus_policy(neogfx::focus_policy::ClickFocus);
        set_mouse_camera_control(false);
        set_lighting_model(neogfx::scene_lighting::PhysicallyBased);
        set_shadows(true);
        set_background_color(neogfx::color::CornflowerBlue);

        // the game is updated as each frame is rendered; the timer requests the frames
        Animating([this]()
        {
            auto const %local:now% = std::chrono::steady_clock::now();
            auto const %local:seconds% = std::chrono::duration<neogfx::scalar>(%local:now% - %member:last frame%).count();
            %member:last frame% = %local:now%;
            %function:update game%(std::min(%local:seconds%, 0.1));
        });
        %member:frame timer%.emplace(*this, [this](neogfx::widget_timer& %param:timer%)
        {
            %param:timer%.again();
            update();
        }, std::chrono::milliseconds{ 1 });
    }

    void %class:game view%::%function:update game%(neogfx::scalar %param:elapsed%)
    {
        using neogfx::scene_graph::scene_graph_3d;
        using neogfx::vec3;

        auto const %local:rotation% = scene_graph_3d::multiply(
            scene_graph_3d::axis_angle(vec3{ 0.0, 1.0, 0.0 }, neogfx::to_rad(CameraYaw)),
            scene_graph_3d::axis_angle(vec3{ 1.0, 0.0, 0.0 }, neogfx::to_rad(CameraPitch)));
        auto const %local:axes% = neogfx::scene_graph::i_node::to_matrix({ vec3{}, %local:rotation% });
        vec3 const %local:right% = %local:axes%[0].xyz;
        vec3 %local:up% = %local:axes%[1].xyz;
        if constexpr (CameraPitch != 0.0)
        {
            // (looking down: along the ground)
            %local:up%.y = 0.0;
            %local:up% = %local:up%.normalized();
        }

        auto const& %local:keyboard% = neogfx::service<neogfx::i_keyboard>();
        auto const %local:pressed% = [&](neogfx::scan_code_e %param:key%, neogfx::scan_code_e %param:alternative%)
        {
            return has_focus() && (%local:keyboard%.is_key_pressed(%param:key%) || %local:keyboard%.is_key_pressed(%param:alternative%));
        };
        vec3 %local:direction%;
        if (%local:pressed%(neogfx::ScanCode_W, neogfx::ScanCode_UP))
            %local:direction% += %local:up%;
        if (%local:pressed%(neogfx::ScanCode_S, neogfx::ScanCode_DOWN))
            %local:direction% -= %local:up%;
        if (%local:pressed%(neogfx::ScanCode_D, neogfx::ScanCode_RIGHT))
            %local:direction% += %local:right%;
        if (%local:pressed%(neogfx::ScanCode_A, neogfx::ScanCode_LEFT))
            %local:direction% -= %local:right%;
        if (%local:direction%.magnitude() > 0.0)
            %member:camera target% += %local:direction%.normalized() * (CameraSpeed * %param:elapsed%);

        vec3 const %local:backward% = %local:axes%[2].xyz;
        set_camera_view(camera_view{
            neogfx::scene_graph::i_node::to_matrix({ %member:camera target% + %local:backward% * CameraDistance, %local:rotation% }),
            neogfx::to_rad(45.0), 0.1, 1000.0, CameraHalfHeight });
    }
}
