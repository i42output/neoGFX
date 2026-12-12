#!/usr/bin/env python3
# design_studio_mcp.py
#
# An MCP server (stdio) that lets an AI agent drive and inspect a running neoGFX app (e.g. Design Studio started with
# --automation): it forwards each tool call, as one line of JSON, to the app's automation server on 127.0.0.1 (see
# include/neogfx/app/automation.hpp) and returns the reply. Python 3.8+, standard library only.
#
# Usage: python design_studio_mcp.py [--port 47612]   (or the environment variable NEOGFX_AUTOMATION_PORT)

import base64
import json
import os
import socket
import sys

PROTOCOL_VERSION = "2025-06-18"
DEFAULT_PORT = 47612
TIMEOUT_S = 30.0

# ---- the tools: each forwarded to the app's method of the same name ----

POINT = {
    "path": {"type": "string", "description": "A widget's handle (\"#<hex>\": lasts while the widget does) or path "
                                              "(\"<window>:<i>/<j>/...\": changes as widgets come and go), as tree and find give: its centre"},
    "x": {"type": "number", "description": "X in pixels, in the window's client area (with y, instead of path)"},
    "y": {"type": "number", "description": "Y in pixels, in the window's client area"},
    "window": {"type": "integer", "description": "The window x and y are in (as windows gives); default 0"},
}
MODIFIERS = {"type": "string", "description": "Keys held, e.g. \"Ctrl\", \"Shift\", \"Ctrl+Shift\""}

TOOLS = [
    {
        "name": "windows",
        "description": "List the app's windows (top-level and nested): index, title, whether active, and rect.",
        "inputSchema": {"type": "object", "properties": {}},
    },
    {
        "name": "tree",
        "description": "Widgets with their path, type, id, text, rect, visibility, enabled, focus and checked state, size policy, "
                       "minimum and maximum size and layout type. Visible widgets only unless all is true. Use path and depth "
                       "to limit it: a whole window's tree is large.",
        "inputSchema": {"type": "object", "properties": {
            "window": {"type": "integer", "description": "Only this window"},
            "path": {"type": "string", "description": "Only this widget and its descendants"},
            "depth": {"type": "integer", "description": "How many levels below it"},
            "all": {"type": "boolean", "description": "Include hidden widgets"},
        }},
    },
    {
        "name": "find",
        "description": "Find widgets whose own text (or a toolbar button's action's text), type name or id contains the text given "
                       "(case ignored). Returns their paths and rects (at most 200).",
        "inputSchema": {"type": "object", "properties": {
            "text": {"type": "string"},
            "type": {"type": "string", "description": "e.g. \"push_button\", \"line_edit\", \"radio_button\""},
            "id": {"type": "string"},
            "window": {"type": "integer"},
            "all": {"type": "boolean", "description": "Include hidden widgets"},
        }},
    },
    {
        "name": "actions",
        "description": "The actions in the app's menus and toolbars: text, where, enabled, checked (if checkable) and shortcut.",
        "inputSchema": {"type": "object", "properties": {}},
    },
    {
        "name": "trigger",
        "description": "Trigger an action by its text (case and '&' ignored), as clicking its menu item or toolbar button would.",
        "inputSchema": {"type": "object", "properties": {"action": {"type": "string"}}, "required": ["action"]},
    },
    {
        "name": "click",
        "description": "Click (or double-click) a widget's centre or a point.",
        "inputSchema": {"type": "object", "properties": dict(POINT, **{
            "button": {"type": "string", "enum": ["left", "right", "middle"]},
            "double": {"type": "boolean"},
            "modifiers": MODIFIERS,
        })},
    },
    {
        "name": "drag",
        "description": "Press at from, move to to in steps (paced, so what is dragged sees time pass), release: e.g. a gizmo, a "
                       "splitter, a rubber band, a pane's title bar (to float or dock it). For a drag with stops, use press, move, "
                       "wait and release.",
        "inputSchema": {"type": "object", "properties": {
            "from": {"type": "object", "properties": POINT},
            "to": {"type": "object", "properties": POINT},
            "button": {"type": "string", "enum": ["left", "right", "middle"]},
            "steps": {"type": "integer", "description": "Moves between (default 10)"},
            "interval": {"type": "number", "description": "Milliseconds between steps (default 16)"},
            "modifiers": MODIFIERS,
        }, "required": ["from", "to"]},
    },
    {
        "name": "press",
        "description": "Press a mouse button at a widget or point and hold it (until release); move then drags.",
        "inputSchema": {"type": "object", "properties": dict(POINT, **{
            "button": {"type": "string", "enum": ["left", "right", "middle"]},
            "modifiers": MODIFIERS,
        })},
    },
    {
        "name": "release",
        "description": "Release the button held by press: where the pointer is now, unless a widget or point is given.",
        "inputSchema": {"type": "object", "properties": dict(POINT, **{
            "button": {"type": "string", "enum": ["left", "right", "middle"]},
        })},
    },
    {
        "name": "move",
        "description": "Move the mouse to a widget's centre or a point (hover; drags if a button is held by press).",
        "inputSchema": {"type": "object", "properties": dict(POINT, **{"modifiers": MODIFIERS})},
    },
    {
        "name": "scroll",
        "description": "Scroll the wheel over a widget or point: delta in notches, positive up (or right if horizontal).",
        "inputSchema": {"type": "object", "properties": dict(POINT, **{
            "delta": {"type": "number"},
            "horizontal": {"type": "boolean"},
            "modifiers": MODIFIERS,
        })},
    },
    {
        "name": "key",
        "description": "Press and release a key (with modifiers) in the active window, e.g. \"Escape\", \"Ctrl+A\", \"Delete\", \"F2\", \"1\".",
        "inputSchema": {"type": "object", "properties": {"keys": {"type": "string"}}, "required": ["keys"]},
    },
    {
        "name": "key_down",
        "description": "Press a key and hold it (until key_up), e.g. \"Shift\" or \"Ctrl\" while clicking or dragging.",
        "inputSchema": {"type": "object", "properties": {"keys": {"type": "string"}}, "required": ["keys"]},
    },
    {
        "name": "key_up",
        "description": "Release a key held by key_down.",
        "inputSchema": {"type": "object", "properties": {"keys": {"type": "string"}}, "required": ["keys"]},
    },
    {
        "name": "type",
        "description": "Type text into the active window's focused widget.",
        "inputSchema": {"type": "object", "properties": {"text": {"type": "string"}}, "required": ["text"]},
    },
    {
        "name": "focus",
        "description": "Give a widget the keyboard focus.",
        "inputSchema": {"type": "object", "properties": {"path": {"type": "string"}}, "required": ["path"]},
    },
    {
        "name": "text",
        "description": "Get a text widget's text, or set it if text is given.",
        "inputSchema": {"type": "object", "properties": {"path": {"type": "string"}, "text": {"type": "string"}}, "required": ["path"]},
    },
    {
        "name": "capture",
        "description": "Capture what a widget, an area (x, y, cx, cy) or a whole window shows, as a PNG image. Capture a widget or "
                       "small area where you can: a whole window costs far more.",
        "inputSchema": {"type": "object", "properties": {
            "path": {"type": "string"},
            "x": {"type": "number"}, "y": {"type": "number"}, "cx": {"type": "number"}, "cy": {"type": "number"},
            "window": {"type": "integer"},
        }},
    },
    {
        "name": "wait",
        "description": "Let the app run (lay out, render, animate) for ms milliseconds (default 100, at most 10000).",
        "inputSchema": {"type": "object", "properties": {"ms": {"type": "number"}}},
    },
]


class App:
    """The connection to the app's automation server (made when first needed, and again if lost)."""

    def __init__(self, port):
        self.port = port
        self.sock = None
        self.buffer = b""
        self.next_id = 1

    def _connect(self):
        self.sock = socket.create_connection(("127.0.0.1", self.port), timeout=TIMEOUT_S)
        self.buffer = b""

    def _read_line(self):
        while b"\n" not in self.buffer:
            chunk = self.sock.recv(65536)
            if not chunk:
                raise ConnectionError("the app closed the connection")
            self.buffer += chunk
        line, self.buffer = self.buffer.split(b"\n", 1)
        return line.rstrip(b"\r")

    def call(self, method, params):
        request_id = self.next_id
        self.next_id += 1
        message = (json.dumps({"id": request_id, "method": method, "params": params}) + "\r\n").encode("utf-8")
        for attempt in range(2):
            try:
                if self.sock is None:
                    self._connect()
                self.sock.sendall(message)
                while True:
                    line = self._read_line()
                    if not line.strip():
                        continue
                    reply = json.loads(line.decode("utf-8"))
                    if reply.get("id") == request_id:
                        return reply
            except (OSError, ConnectionError) as e:
                if self.sock is not None:
                    try:
                        self.sock.close()
                    except OSError:
                        pass
                self.sock = None
                if attempt == 1 or isinstance(e, socket.timeout):
                    raise ConnectionError(
                        "can't reach the app on 127.0.0.1:%d (is it running with --automation?): %s" % (self.port, e))


def tool_result(text=None, image_png_base64=None, is_error=False):
    content = []
    if image_png_base64 is not None:
        content.append({"type": "image", "data": image_png_base64, "mimeType": "image/png"})
    if text is not None:
        content.append({"type": "text", "text": text})
    return {"content": content, "isError": is_error}


def call_tool(app, name, arguments):
    if name not in {t["name"] for t in TOOLS}:
        return tool_result("unknown tool: " + name, is_error=True)
    try:
        reply = app.call(name, arguments or {})
    except ConnectionError as e:
        return tool_result(str(e), is_error=True)
    if "error" in reply:
        return tool_result(reply["error"], is_error=True)
    result = reply.get("result")
    if name == "capture" and isinstance(result, dict) and "png" in result:
        png = result.pop("png")
        try:
            base64.b64decode(png, validate=True)
        except Exception:
            return tool_result("the app returned an invalid image", is_error=True)
        return tool_result(json.dumps(result), image_png_base64=png)
    return tool_result(json.dumps(result, separators=(",", ":")))


def main():
    port = int(os.environ.get("NEOGFX_AUTOMATION_PORT", DEFAULT_PORT))
    args = sys.argv[1:]
    if "--port" in args:
        port = int(args[args.index("--port") + 1])
    app = App(port)
    out = sys.stdout

    def send(message):
        out.write(json.dumps(message, separators=(",", ":")) + "\n")
        out.flush()

    for line in sys.stdin:
        line = line.strip()
        if not line:
            continue
        try:
            message = json.loads(line)
        except ValueError:
            send({"jsonrpc": "2.0", "id": None, "error": {"code": -32700, "message": "parse error"}})
            continue
        method = message.get("method")
        message_id = message.get("id")
        if message_id is None:
            continue  # (a notification, e.g. notifications/initialized)
        params = message.get("params") or {}
        if method == "initialize":
            send({"jsonrpc": "2.0", "id": message_id, "result": {
                "protocolVersion": params.get("protocolVersion", PROTOCOL_VERSION),
                "capabilities": {"tools": {}},
                "serverInfo": {"name": "neogfx-design-studio", "version": "1.0.0"},
                "instructions": "Drives and inspects a running neoGFX Design Studio (started with --automation). Find widgets "
                                "with find or tree and address them by handle (\"#<hex>\", lasts while the widget does); act with "
                                "click, drag, press/move/release, key, key_down/key_up, type and trigger; then check with tree or "
                                "capture (prefer capturing a widget to a whole window).",
            }})
        elif method == "ping":
            send({"jsonrpc": "2.0", "id": message_id, "result": {}})
        elif method == "tools/list":
            send({"jsonrpc": "2.0", "id": message_id, "result": {"tools": TOOLS}})
        elif method == "tools/call":
            send({"jsonrpc": "2.0", "id": message_id, "result": call_tool(app, params.get("name"), params.get("arguments"))})
        else:
            send({"jsonrpc": "2.0", "id": message_id, "error": {"code": -32601, "message": "method not found: %s" % method}})


if __name__ == "__main__":
    main()
