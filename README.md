# Raw Pointer

![Raw Pointer](docs/header.png)

The Windows cursor in Cyberpunk 2077's menus. The pointer itself moves at your monitor's
refresh rate, not the game's frame rate, Frame Generation or not. It turns into the
pointing hand over anything clickable. Highlights and hover effects are still drawn by the
game, so they keep the game's own frame timing.

Requires RED4ext. Built and tested on patch 2.51. It does not pin itself to one game patch.

## How it works

- In menus the game draws its own cursor, at game frame rate, while the Windows cursor is
  hidden but free. Its position already follows the Windows cursor: every raw mouse event
  the game reads carries the Windows cursor position (`GetMessagePos`). So the Windows
  cursor can simply stand in for the drawn one.
- `scripts/RawPointer.reds` wraps `CursorGameController`: when the game shows its mouse
  cursor, the drawn cursor is hidden and the plugin is told, together with the cursor's
  context (`Hover` = hand, `Pan` = move, `InvalidAction` = no). A hand also needs a
  clickable widget under the cursor (`UISystem.GetInteractableWidgetUnderCursor`), because
  some screens say `Hover` and never take it back.
- `src/main.cpp` patches entries in the game exe's import table (other DLLs are not affected):
  - `SetCursor`: the game's "no cursor" becomes the Windows arrow or hand;
  - `ClipCursor`: while our cursor is up, the Windows cursor stays inside the game window.
- In-world screens (computers) pin the Windows cursor every frame and map it onto the
  screen in 3D. When the game pins while its cursor is up, the plugin leaves that screen
  to the game and its own cursor.
- No engine addresses or byte patterns are used, so the plugin declares RED4ext's "any
  patch" runtime and loads on a new patch without a rebuild. Trade-off: it still uses the
  SDK's script registration, which RED4ext resolves per patch. If a future patch broke that,
  the game could crash at boot instead of RED4ext skipping the plugin. Update RED4ext
  first after a patch; that is normally enough.

`RawPointer.log` next to the DLL says whether the plugin loaded and hooked in. Please attach
it to bug reports.

## Build

Needs VS 2022 Build Tools (C++). The RED4ext SDK goes in `deps/`:

```
git clone --depth 1 https://github.com/WopsS/RED4ext.SDK deps/RED4ext.SDK
powershell -File build.ps1
```

## Not done yet

The Windows cursor on in-world computers and keypads, cursor styles and settings,
loading screens, and HUD lens distortion.

## Licence

MIT, see `LICENSE`. Raw Pointer is not affiliated with ReWIRE or its author; no code or assets
from it were used.
