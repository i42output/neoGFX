# neoGFX icons

Except `neoGFX.png` (the neoGFX logo), `reverse.svg`, `reversepartial.svg` and the message box icons (`information.svg`,
`question.svg`, `warning.svg`, `stop.svg` and `error.svg`), these are Fluent UI System Icons (regular style,
20 px design; `bookmark_small.svg` uses the 16 px design) from the `@fluentui/svg-icons` package, version 1.1.345, licensed under
the MIT License (see `LICENSE` in this directory).

Modified for neoGFX: each icon's width and height were changed to the size of the PNG icon it replaces
and each shape was given a fill colour: a pastel (200 shade) from the Material Design colour palette, or white for
the icons neoGFX tints with the theme's text colour (bookmark, bookmark_small, delete, eye-outline, reverse and
reversepartial).

The file icons (new, open, openfolder, save and print) share one colour (blue, #6EC0FF), as do the clipboard icons
(cut, copy and paste: white).

| neoGFX icon | Fluent icon | Colour | Size (px) |
|---|---|---|---|
| `bold.svg` | `text_bold` | blue | 32 |
| `italic.svg` | `text_italic` | blue | 32 |
| `bookmark.svg` | `bookmark` | white | 128 |
| `bookmark_small.svg` | `bookmark` (16 px design) | white | 12 |
| `colour.svg` | `color` | pink | 32 |
| `copy.svg` | `copy` | white | 32 |
| `cut.svg` | `cut` | white | 32 |
| `paste.svg` | `clipboard_paste` | white | 32 |
| `delete.svg` | `backspace` | white | 128 |
| `eye-outline.svg` | `eye` | white | 64 |
| `eyedropper.svg` | `eyedropper` | purple | 32 |
| `gamecontroller.svg` | `games` | green | 32 |
| `new.svg` | `document_add` | blue (#6EC0FF) | 32 |
| `open.svg` | `folder_open` | blue (#6EC0FF) | 32 |
| `openfolder.svg` | `folder_open` | blue (#6EC0FF) | 32 |
| `print.svg` | `print` | blue (#6EC0FF) | 32 |
| `undo.svg` | `arrow_undo` | blue | 32 |
| `redo.svg` | `arrow_redo` | blue | 32 |
| `error.svg`, `stop.svg` | (not Fluent: drawn for neoGFX) | red | 128 |
| `warning.svg` | (not Fluent: drawn for neoGFX) | amber | 128 |
| `information.svg` | (not Fluent: drawn for neoGFX) | blue | 128 |
| `question.svg` | (not Fluent: drawn for neoGFX) | indigo | 128 |
| `reverse.svg` | (not Fluent: drawn for neoGFX after the original PNG) | white | 32 |
| `reversepartial.svg` | (not Fluent: drawn for neoGFX after the original PNG) | white | 32 |
| `save.svg` | `save` | blue (#6EC0FF) | 32 |
| `search.svg` | `search` | cyan | 32 |
| `settings.svg` | `settings` | indigo | 64 |

The message box icons are shown at 32 DIP: they are larger so that they are always scaled down, even on a high DPI display. They are
drawn on a 32 unit grid with 2 unit lines, so that their straight edges are on whole pixels at 32, 64 and 128 pixels.
