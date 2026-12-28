// subclass.js
// Widgets of a program's own, made from neoGFX's by extending them, from JavaScript, run by neos:
//
//   neos --plugin neogfx subclass.js

class counter extends neogfx.push_button {
    #count = 0;
    constructor(parent, name) {
        super(parent, `${name}: 0`);
        this.name = name;
    }
    // (a method named on_<event> handles the event)
    on_clicked() {
        this.text = `${this.name}: ${++this.#count}`;
    }
}

// a widget that draws itself: where the mouse is
class pointer extends neogfx.canvas {
    draw(x, y) {
        this.clear("White");
        this.fill_circle(x, y, 12, "Crimson");
        this.draw_text(8, 8, `${Math.round(x)}, ${Math.round(y)}`, "Black");
        this.present();
    }
    on_resized(width, height) { this.draw(width / 2, height / 2); }
    on_mouse_move(x, y) { this.draw(x, y); }
}

const window = new neogfx.window("neoGFX widgets of JavaScript's own", 420, 320);
const button = new counter(window, "Clicks");
new pointer(window);
button.on_clicked();
console.log(button.text, button instanceof neogfx.push_button, button instanceof neogfx.widget);
neogfx.exec();
console.log("finished");
