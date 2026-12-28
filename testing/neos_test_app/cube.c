// cube.c
// neoGFX from C, run by neos:
//
//   neos --plugin neogfx cube.c

#include <stdio.h>
#include <neogfx.h>

static int scene, cube, speed;
static double direction = 1.0;

static void spin(void)
{
    double const rate = neogfx_slider_value(speed) * direction;
    neogfx_scene_set_spin(scene, cube, 0.6 * rate, rate, 0.0);
}

// (handlers, called by their names: not static)
void on_speed(void)
{
    spin();
}

void on_reverse(void)
{
    direction = -direction;
    printf("reversed (%s)\n", neogfx_event_name());
    spin();
}

int main(void)
{
    int const window = neogfx_window_new("neoGFX from C", 560, 480);
    int const layout = neogfx_vertical_layout_new(window);
    scene = neogfx_scene_new(layout);
    neogfx_scene_set_camera(scene, 2, 2, 4, 0, 0, 0);
    cube = neogfx_scene_add_box(scene, 1.5, 1.5, 1.5, "Crimson, Orange, Gold, SeaGreen, DodgerBlue, MediumOrchid", 0);

    int const row = neogfx_horizontal_layout_new(layout);
    neogfx_label_new(row, "Speed");
    speed = neogfx_slider_new(row, 0, 5, 1);
    int const reverse = neogfx_push_button_new(row, "Reverse");
    neogfx_object_on_call(speed, "value_changed", "on_speed");
    neogfx_object_on_call(reverse, "clicked", "on_reverse");
    spin();

    neogfx_exec();
    printf("finished\n");
    return 0;
}
