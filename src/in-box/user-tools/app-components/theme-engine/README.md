# Theme engine

A theme engine for the WinUI 3 tools. Windows MIDI Sequencer uses it first; other tools can build the folder as it is. A theme is a JSON file with a light look and a dark look, written in CSS's terms: colors, `oklch(from tint …)`, gradients, box shadows, borders, radii. The engine resolves it for light or dark and the user's window color, recolors the app's XAML brushes, and draws "parts" (clips, launcher pads, keys, readouts) with Win2D the way a browser draws the same CSS, so a theme ported from an HTML comp looks like the comp.

## Files

| File | What it does | Needs |
|---|---|---|
| `ThemeColor` | Colors: sRGB, linear, OKLab, OKLCH, CSS `color-mix`, contrast | plain C++ |
| `ThemeSyntax` | Reads CSS-like values: colors with names and `from` syntax, `calc`, backgrounds, shadows, lines, corners, edges, filters | plain C++ |
| `ThemeStyle` | A part's look: what's set, and what it resolves to | plain C++ |
| `ThemeDefinition` | Loads and checks a theme file | Windows.Data.Json |
| `ThemeResolver` | A theme for light or dark and a window color: tokens, numbers, metrics, fonts, parts (cached), resources | Windows.Data.Json |
| `ThemeLibrary` | Themes from the app's RCDATA resources | Windows.Data.Json |
| `ThemeXaml` | Sets the theme's brushes in a resource dictionary's theme dictionaries | the app's `pch.h` (WinUI) |
| `ThemePainter` | Draws a part with Win2D: shadows (cached nine-slice blurs), backgrounds, borders, outlines, opacity, filters | the app's `pch.h` (Win2D) |
| `ThemePlates` | Draws parts behind XAML controls, in their states, and gives the controls the part's text color and font | the app's `pch.h` |
| `ThemePixels`, `ThemeCanvas` | Keeps a Win2D canvas at a size it draws steadily at (below) | none; the app's `pch.h` |

The first six compile without the app's precompiled header (`NotUsing`), so unit tests can take
them. The last three include the consuming app's `pch.h`, as the files in `midi-app-shared` do.

## A theme file

```json
{
    "themeEngine": 1,
    "id": "aluminum",
    "name": "Aluminum",
    "description": "…",
    "backdrops": [ "solid" ],
    "windowColor": "material",
    "light": {
        "numbers": { "anodize": 1 },
        "tokens": { "plate": "#D3D3CF", "text": "#1B1B1D", "accent": "#3B6FD6" },
        "tinted": { "plate": "oklch(from tint 0.86 calc(min(c * 0.38, 0.014) * anodize) h)" },
        "trackColors": { "#FF8A65": "#E0672C" },
        "shadows": { "crisp": "inset 0 1px 0 rgba(255, 255, 255, .35), 0 2px 3px rgba(0, 0, 0, .35)" },
        "fonts": { "label": "Bahnschrift SemiCondensed" },
        "metrics": { "transportHeight": 56 },
        "parts": {
            "launcher.cell": {
                "background": "radial-gradient(circle at 35% 30%, #5A5A60, #2A2A2D 72%)",
                "border-top": "2px solid track",
                "box-shadow": "crisp",
                "states": { "playing": { "box-shadow": "pressed, 0 0 10px track" } }
            }
        },
        "resources": { "SeqWindowSurfaceBrush": "plate" }
    },
    "dark": { "extends": "light", "tokens": { "plate": "oklch(0.335 0.003 100)" } }
}
```

- **windowColor**: `material` uses the user's window color as `tint` in `tinted`, which replaces
  tokens of the same name; `backdrop` leaves the color to the window's backdrop (Night drive).
- **Names**: a token, a number, a shadow, `tint` (in `tinted`), `track` (in a part or a track
  token, the track's color as the theme shows it), and only `transparent`, `white` and `black` of
  CSS's named colors. Every name is checked when the file loads, and problems are reported with
  their path, such as `dark.parts.launcher.cell.box-shadow`.
- **Parts**: CSS properties (`background`, `border`, `border-top` …, `border-radius`,
  `box-shadow`, `outline`, `outline-offset`, `opacity`, `filter`, `color`, `font-family`,
  `font-size`, `font-weight`, `width`, `height`, `margin`), plus values of the app's own: a key
  ending in `color` is a color, a length is a number, anything else a word (`"numerals": "lining"`).
  States are merged in the order they're asked for; later ones win.
- **Keys starting with `$`** are comments.
- **dark** can extend **light**; `tinted` isn't inherited.

## ThemeResources and XAML

`XamlThemeResources::Apply` recolors brushes in place, so every `{ThemeResource}` that took one follows. A key it adds, or whose value it replaces, is only seen after a theme change, so the caller changes the host's `RequestedTheme` to the other theme and back when `Apply` returns true. Dialogs and pop-ups aren't under the host, so they keep the app's own resources.

A key a theme adds is never taken away from the host's theme dictionaries again. A `{ThemeResource}` keeps the resource dictionary it found its key through: the host's, or one holding a copy of it, such as a template's. When the theme changes and the key isn't found up the element tree, it looks there again (in the dictionaries merged into it and its theme dictionaries too), and WinUI ends the app if the key is gone.

So when a later theme leaves out a key that only themes set, `Apply` shows the app's own values for it instead. It looks for them in the `fallback` it's given (normally `Application.Resources`) the way WinUI does: a dictionary's own entries first, then its merged dictionaries from the last one, then the theme dictionary WinUI would use for that look. That's "Light", "Dark" or "Default" for light and dark. In high contrast it's "HighContrastWhite" or "HighContrastBlack" (for a subtree that asked for light or dark), then "HighContrast", and only if there's none of those the light or dark one. The values go in a dictionary `Apply` merges into the host, with a theme dictionary each for light, dark and high contrast. Merged dictionaries come before the host's own theme dictionaries, so that's what elements find, and WinUI picks high contrast's value in high contrast, just as it would from the app's resources. The values are shared with the app's resources, so they're never recolored. When a theme sets the key again, it comes back out of that dictionary, and the host's own theme dictionaries, which still have it, show the theme's value.

"A dictionary's own entries" means exactly the ones it holds itself. `HasKey` and `Lookup` can't tell those apart: they also search its merged and theme dictionaries and WinUI's built-in theme resources, and an entry of its own can be the same brush, or an equal color, as one of those. So `Apply` reads them the way WinUI keeps them. A dictionary with no merged or theme dictionaries can only find its own entry for a key WinUI's built-in resources don't have, so a lookup is enough. Any other dictionary is listed (iterating it gives only its own keys), once per `Apply`. Listing a dictionary loads every entry it had deferred, such as `XamlControlsResources`' own entries, the first time a key has to be put back.

For the same reason, `Apply` only recolors a brush the host's theme dictionary holds itself, never one a lookup finds somewhere else. If that brush is WinUI's own value for the key (the same object), it's replaced instead, and put back as it was.

`TextFillColorPrimaryBrush`, `TextFillColorSecondaryBrush` and `TextFillColorTertiaryBrush`, the keys behind the style-change crash, aren't WinUI's built-in theme resources. They come from `XamlControlsResources` in `Application.Resources`, which has "Default", "Light" and "HighContrast" values for them. That's also why the crash happened: once a style took them out of the host, nothing WinUI searches on a theme change had them. So they take the path above. After a style that set them, the next one that doesn't shows WinUI's usual text colors again, light, dark and high contrast.

Some cases keep an older behavior:

- If a theme still sets the key for light or dark only, or the app has no value of its own for one of the looks, the host's light or dark dictionary gets the app's value for that look, or keeps the theme's value if the app has none. The host has no high-contrast dictionary, so high contrast shows that light or dark value.
- WinUI's built-in theme resources, such as its system colors and `SystemControl…` brushes, can't be read for each look, so a key they have keeps the last theme's value when a theme leaves it out. A key counts as one of theirs when a lookup in an empty dictionary finds it. `Apply` never recolors their brushes: a theme's value for such a key goes in front of WinUI's.
- A theme that sets a key shows its own value in high contrast too, as it always has.

## Plates

A `PlateLayer` is one Win2D canvas at the back of a panel. It redraws when the layout moves an
element; an element moved by a render transform or faded by its opacity needs `Invalidate`. A
plate is drawn as see-through as its element and what holds it. Rows that are built again often
(the Sequencer's track headers) go in a `Group`, taken off together with `Remove` before they're
built again. A key's light (`led-color`, and `led-size`, `led-top`, `led-right`, `led-bottom`,
`led-glow` for where and whether it glows) is the app's own decoration, drawn by `Decorate`.

## Canvases at 125%, 150% and 175%

Text on a Win2D `CanvasControl` that's drawn again and again, as a sequencer's is while it plays,
can shake: by a pixel at some sizes
([microsoft/Win2D#989](https://github.com/microsoft/Win2D/issues/989), open), and by a quarter
pixel at others. The control draws through a translation, to where XAML keeps its picture, that's
exact one time and a hair off the next; shapes don't show that, but Direct2D places glyphs
differently. Two things in `ThemeCanvas.h` stop it, and a canvas drawn often needs both:

- `KeepWholePixels(canvas)` sizes the canvas to the largest whole number of DIPs and pixels that
  fits where layout puts it (`ThemePixels.h`: a multiple of 4 DIPs at 125% and 175%, 2 at 150%),
  at the top left, and keeps it so.
- `SteadyCanvas::Draw(sender, args, draw)`, in the Draw handler, draws into a picture of the
  canvas's own size, where the translation is exact, and copies it over pixel for pixel.

Plate layers do the first themselves; they're drawn seldom, so they don't need the second.

## Taking it into another app

Build the folder where it is rather than copying it. Add `app-components\theme-engine` to the include path, compile the first six files without the precompiled header (`NotUsing`) and the other four `.cpp` files with it, and make sure the app's `pch.h` includes WinUI and Win2D (`Microsoft.Graphics.Canvas`, `.Effects`, `.UI.Xaml`). `midisequencer.vcxproj` shows the project items. The Sequencer's `MainWindowStyle.cpp` and `MainWindowPlates.cpp` show the app's side: which themes it carries, how it applies them, and which controls get plates.
