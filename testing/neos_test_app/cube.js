// cube.js
// neoGFX from JavaScript, run by neos:
//
//   neos --plugin neogfx cube.js

const window = new neogfx.window("neoGFX from JavaScript", 560, 480);
const layout = new neogfx.vertical_layout(window);
const scene = new neogfx.scene(layout);
scene.set_camera(2, 2, 4);
const cube = scene.add_box(1.5, 1.5, 1.5, "Crimson, Orange, Gold, SeaGreen, DodgerBlue, MediumOrchid");

const row = new neogfx.horizontal_layout(layout);
new neogfx.label(row, "Speed");
const speed = new neogfx.slider(row, 0, 5, 1);
const reverse = new neogfx.push_button(row, "Reverse");
let direction = 1;

function spin() {
    scene.set_spin(cube, 0.6 * speed.value * direction, speed.value * direction, 0);
}

speed.value_changed(value => spin());
reverse.clicked(() => {
    direction = -direction;
    console.log("reversed");
    spin();
});
spin();

neogfx.exec();
console.log("finished");
