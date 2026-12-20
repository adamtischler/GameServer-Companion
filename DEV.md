# Developing GameServer Companion on this PC

GameServer Companion is our fork of [Nonary's moonlight-qt](https://github.com/Nonary/moonlight-qt). Nonary's fork adds
VRR capture and the PyroWave codec, and it is the client that matches GameServer (our Vibepollo fork, in
`C:\Users\AdamL\Project-Streamer-Server`).

- Repo: https://github.com/adamtischler/GameServer-Companion (a GitHub fork of Nonary/moonlight-qt)
- Local copy: `C:\Users\AdamL\moonlight-qt`. `origin` = our repo, `upstream` = Nonary/moonlight-qt.

## Rebuild and run (one command)

```powershell
powershell -ExecutionPolicy Bypass -File dev\build.ps1 -Run
```

This does an incremental x64 build (release with debug info), copies it into `build\dev-x64\run\` and starts
`build\dev-x64\run\Moonlight.exe`. If that copy is already running, it closes it first. A QML-only change rebuilds in
seconds. The first build takes a few minutes.

| Flag | When |
|---|---|
| *(none)* | build only |
| `-Run` | build, then start the app |
| `-Reconfigure` | after editing a `.pro`/`.pri` file or adding/removing source or QML files (reruns qmake) |
| `-Redeploy` | after changing Qt or `libs\windows` (recopies DLLs and QML modules into the run folder) |
| `-Clean` | wipe `build\dev-x64` and build from scratch |

`build\` and `libs\` are git-ignored. Settings and paired hosts live in the registry under
`HKCU\Software\Moonlight Game Streaming Project`. Every Moonlight build on this PC shares them.

## Where the UI lives

The UI is Qt Quick (QML) using the Qt Quick Controls **Material** style, forced dark, in `app\gui\`. The QML is compiled
into the exe (`app\qml.qrc`, which qmlcachegen precompiles in release builds). Every QML change therefore needs
`dev\build.ps1 -Run`; a plain restart won't pick it up.

| File | What it is |
|---|---|
| `app\gui\main.qml` | Main window: top toolbar (Home / Settings / PCs), the `StackView` that switches pages, the controller hint footer, global dialogs |
| `app\gui\ConsoleStyle.js` | **Design tokens**: colors, type sizes, `px()` scaling (relative to 1280x720). Imported as `Style` by ~30 files |
| `app\gui\PcView.qml` | Host (PC) grid: pairing, wake, online/offline state |
| `app\gui\AppView.qml` | Home: game library for a host, with `GameShelf.qml` rows (recent games etc.) |
| `app\gui\GameActionView.qml`, `FullscreenLaunchView.qml` | Per-game actions and the launch screen |
| `app\gui\StreamSegue.qml`, `QuitSegue.qml` | "Starting stream" / "Quitting" transitions |
| `app\gui\SettingsView.qml` | Settings (about 3,000 lines, one file) |
| `app\gui\Console*.qml` | The fork's controller-friendly control set: button, checkbox, slider, spin box, text field, setting row, on-screen keyboard |
| `app\gui\Navigable*.qml` | Menus/dialogs that work with keyboard and gamepad focus |
| `app\gui\*.cpp` | Models the QML binds to: `computermodel` (hosts), `appmodel` (games), `recentappsmodel` |
| `app\res\` | Icons and images (in `app\resources.qrc`) |
| `app\main.cpp` | Sets the Material style and registers the C++ types with QML |

Text is wrapped in `qsTr()`. Translations are in `app\languages\qml_*.ts`.

## Toolchain (installed 2026-12-20)

- **VS 2022 Build Tools 17.14**: MSVC 14.44 x64 + Windows SDK 10.0.26100, in
  `C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools`. `dev\build.ps1` finds it with `scripts\vswhere.exe`.
- **Qt 6.11.1 msvc2022_64** at `C:\Qt\6.11.1\msvc2022_64`. To use a different Qt, set `$env:MOONLIGHT_QT`. Installed
  with the same aqtinstall version CI uses (the PyPI release didn't know 6.11.1 yet):
  `uvx --from "git+https://github.com/miurahr/aqtinstall.git@073e34d7c2ab4ae6961ed7cca690b3abd5ba5a7e" aqt install-qt windows desktop 6.11.1 win64_msvc2022_64 -O C:/Qt`
- **Prebuilt deps** (FFmpeg, SDL2, OpenSSL, opus, libplacebo, dav1d, ...) in `libs\windows`, from
  `moonlight-stream/moonlight-qt-deps` release v8. `.\setup-deps.ps1` fetches them; it also fetches ARM64, which we
  don't need.
- MinGW/MSYS2 is **not** supported by this project.

After pulling upstream changes: `git submodule update --init --recursive`, and rerun `setup-deps.ps1` if its `$Tag`
changed. Then `dev\build.ps1 -Reconfigure -Run`.

Upstream's `scripts\build-fast-windows.cmd` and `scripts\windows-link.cmd` hardcode the upstream author's own paths
(`C:\Users\Chase\...`); use `dev\build.ps1` instead. `scripts\build-arch.bat release` (inside a VS x64 prompt with Qt on
PATH) is the full release and installer build. It needs 7-Zip and WiX.
