// %NAME%

#include "%class:game view%.hpp"

#include <algorithm>

#include <neogfx/hid/i_keyboard.hpp>
#include <neogfx/hid/i_mouse.hpp>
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
        set_environment_background(neogfx::pbr_background_source::Prefiltered);

        // (the mouse's own motion, while the pointer is locked to this view: see mouse_button_clicked)
        %member:mouse sink% += neogfx::service<neogfx::i_mouse>().moved_relative()([this](neogfx::delta const& %param:motion%)
        {
            if (!%function:mouse look%())
                return;
            %member:player yaw% -= %param:motion%.dx * LookSensitivity;
            %member:player pitch% = std::clamp(%member:player pitch% - %param:motion%.dy * LookSensitivity, -1.45, 1.45);
        });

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

    %class:game view%::~%class:game view%()
    {
        if (%function:mouse look%())
            neogfx::service<neogfx::i_mouse>().unlock_pointer();
    }

    void %class:game view%::mouse_button_clicked(neogfx::mouse_button %param:button%, neogfx::point const& %param:position%, neogfx::key_modifier %param:key modifier%)
    {
        neogfx::scene_graph_canvas::mouse_button_clicked(%param:button%, %param:position%, %param:key modifier%);
        if (%param:button% == neogfx::mouse_button::Left && !%function:mouse look%())
            neogfx::service<neogfx::i_mouse>().lock_pointer(real_surface());
    }

    bool %class:game view%::%function:mouse look%() const
    {
        auto const& %local:mouse% = neogfx::service<neogfx::i_mouse>();
        return has_surface() && %local:mouse%.pointer_locked() && &%local:mouse%.pointer_lock_target() == &real_surface();
    }

    void %class:game view%::%function:update game%(neogfx::scalar %param:elapsed%)
    {
        using neogfx::scene_graph::scene_graph_3d;
        using neogfx::vec3;

        auto const& %local:keyboard% = neogfx::service<neogfx::i_keyboard>();
        auto const %local:pressed% = [&](neogfx::scan_code_e %param:key%, neogfx::scan_code_e %param:alternative%)
        {
            return has_focus() && (%local:keyboard%.is_key_pressed(%param:key%) || %local:keyboard%.is_key_pressed(%param:alternative%));
        };
        if (%local:pressed%(neogfx::ScanCode_ESCAPE, neogfx::ScanCode_ESCAPE) && %function:mouse look%())
            neogfx::service<neogfx::i_mouse>().unlock_pointer();

        auto const %local:heading% = scene_graph_3d::axis_angle(vec3{ 0.0, 1.0, 0.0 }, %member:player yaw%);
        auto const %local:axes% = neogfx::scene_graph::i_node::to_matrix({ vec3{}, %local:heading% });
        vec3 const %local:right% = %local:axes%[0].xyz;
        vec3 const %local:backward% = %local:axes%[2].xyz;
        vec3 %local:direction%;
        if (%local:pressed%(neogfx::ScanCode_W, neogfx::ScanCode_UP))
            %local:direction% -= %local:backward%;
        if (%local:pressed%(neogfx::ScanCode_S, neogfx::ScanCode_DOWN))
            %local:direction% += %local:backward%;
        if (%local:pressed%(neogfx::ScanCode_D, neogfx::ScanCode_RIGHT))
            %local:direction% += %local:right%;
        if (%local:pressed%(neogfx::ScanCode_A, neogfx::ScanCode_LEFT))
            %local:direction% -= %local:right%;
        if (%local:direction%.magnitude() > 0.0)
            %member:player% += %local:direction%.normalized() * (WalkSpeed * %param:elapsed%);

        auto const %local:rotation% = scene_graph_3d::multiply(%local:heading%, scene_graph_3d::axis_angle(vec3{ 1.0, 0.0, 0.0 }, %member:player pitch%));
        set_camera_view(camera_view{
            neogfx::scene_graph::i_node::to_matrix({ %member:player% + vec3{ 0.0, EyeHeight, 0.0 }, %local:rotation% }),
            neogfx::to_rad(75.0), 0.05, 1000.0 });
    }
}
