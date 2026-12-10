# Scene editor toolbar icons

Drawn for neoGFX in the Material Design style: a 24 dp grid, 2 dp strokes with round caps and joins (the aeroplane is a
filled shape), at 32 px. Each group of actions shares a pastel (200 shade) from the Material Design colour palette; the
resources are themable (see `neogfx::image`).

| Icon | Action | Colour |
|---|---|---|
| `save.svg` | Save | blue (#6EC0FF, as neoGFX's file icons) |
| `undo.svg`, `redo.svg`, `revert.svg` | Undo, Redo, Revert (to the scene as last saved) | blue (#90CAF9) |
| `select.svg`, `move.svg`, `rotate.svg`, `scale.svg` | the Select, Move, Rotate and Scale tools | amber (#FFE082) |
| `snap.svg` | Snap | teal (#80CBC4) |
| `grid.svg` | Show the grid | green (#A5D6A7) |
| `orbit.svg`, `fly.svg` | The camera's mode (orbit or fly; the button shows the current one) | light blue (#81D4FA) |
| `frame.svg` | Frame the selection | cyan (#80DEEA) |
| `brush.svg` | Brush mode (a click in the view puts a brush) | orange (#FFCC80) |
| `spawn_point.svg` | Add a spawn point | red (#EF9A9A) |
| `light.svg` | Add a light | yellow (#FFF59D) |
| `empty.svg` | Add an empty node | blue grey (#B0BEC5) |
| `model.svg` | Add a model (a reference to a glTF file) | light green (#C5E1A5) |
| `duplicate.svg` | Duplicate | purple (#CE93D8) |
| `delete.svg` | Delete | red (#EF9A9A) |
| `collapse_all.svg`, `expand_all.svg` | Collapse and expand the hierarchy | indigo (#9FA8DA) |

The inspector's mouse wheel lock (to the left of each transformation box's step buttons; the padlock closed or open), drawn the
same way at 12 dip:

| Icon | State | Colour |
|---|---|---|
| `wheel_locked.svg` | locked: the wheel and step buttons change every locked box of the row | amber (#FFCA28) |
| `wheel_unlocked.svg` | unlocked: the wheel scrolls the inspector | blue grey (#90A4AE) |

The brush shapes (the Toolbox shows them while a scene editor is in brush mode), drawn as solid shapes: each brush's own
triangles (`scene_template_detail::brush_triangles`, at a new brush's proportions) seen from above and to one side, lit from
above left, in the brush's orange (#FFCC80):

| Icon | Shape |
|---|---|
| `brush_box.svg` | Box |
| `brush_wedge.svg` | Wedge (a triangular prism: a ramp) |
| `brush_cylinder.svg` | Cylinder |
| `brush_cone.svg` | Cone |
| `brush_sphere.svg` | Sphere |
| `brush_capsule.svg` | Capsule |
| `brush_torus.svg` | Torus |
| `brush_pipe.svg` | Pipe (a hollow cylinder) |
| `brush_arch.svg` | Arch |
| `brush_doorway.svg` | Doorway (a wall with a doorway) |
| `brush_stairs.svg` | Stairs |
| `brush_curved_stairs.svg` | Curved stairs (a quarter turn) |
| `brush_spiral_stairs.svg` | Spiral stairs (a whole turn round a newel post) |
| `brush_plane.svg` | Plane |
