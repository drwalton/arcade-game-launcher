# Arcade Launcher (initial prototype)

Windows-only SDL3/C++17 game launcher with JSON catalogue, PNG icons, controller navigation, and Win32 process management.

## Requirements
- Visual Studio 2022 with C++ and CMake
- SDL3, SDL3_image, SDL3_ttf, nlohmann-json (recommended: vcpkg)

Example installation:

```powershell
vcpkg install sdl3 sdl3-image sdl3-ttf nlohmann-json:x64-windows
cmake -S . -B build -DCMAKE_TOOLCHAIN_FILE="C:/path/to/vcpkg/scripts/buildsystems/vcpkg.cmake"
cmake --build build --config Release
```

Copy `font.ttf` (a font you are licensed to distribute) beside the built `ArcadeLauncher.exe`. Copy `icons/` and `games/` folders beside the executable and edit the copied `games.json` as required. The build automatically copies the example `games.json`, but not icons or games.

Run `ArcadeLauncher.exe`. Use keyboard arrows / gamepad D-pad / left stick to navigate, Return / gamepad south (A on Xbox) to launch, and Escape to quit the menu.

## Important limitations
- This is an initial prototype, not a hardened public kiosk. It has not been compiled or tested on Windows here.
- `SetForegroundWindow` can be denied by Windows. Launchers, elevated processes, splash windows, and child-process games need additional handling.
- The current implementation only tracks the initial launched process. If it exits after spawning a different game process, the menu may return early.
- A game that never creates a visible window leaves the launcher visible. A game that remains running but loses focus after the initial ten seconds will not automatically be re-focused.
- Windows or Steam Input desktop controller mappings must be disabled separately.
- There is no controller exit-game shortcut yet, and the launcher intentionally does not kill running games.
- The menu is a basic vertically scrolling-free prototype: large catalogues will require paging/scrolling.
