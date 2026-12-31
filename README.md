# Trevor's Ultimate App for Screen Sharing His PS5

[**Download TrevorSetup.exe for Windows x64**](https://github.com/teejksd/trevors-ps5-studio/releases/latest/download/TrevorSetup.exe)

Close other capture apps first. Run the installer once, then use **Trevor's PS5 Studio** from the desktop or Start menu. Share the app window in your chat client. The app does not broadcast on its own.

## Automatic updates

The installed shortcut checks GitHub at startup and every four hours while open. New releases download in the background. The launcher verifies an RSA signature and the installer SHA-256 digest, then installs the update after the preview exits. Open the shortcut again to use the new version. No GitHub account required. Check `%LOCALAPPDATA%\TrevorPS5Studio\update.log` for status. Remove the app via Windows Installed apps.

The EXE has no Windows Authenticode certificate. Windows may show an unknown publisher warning. Only use the official release linked here. The update signature is separate from Windows publisher verification.

## Hardware

Supports Elgato Game Capture Neo, HD60 X, HD60 S and HD60 S+. Press **D** or click the card name to choose a detected device. Auto-detect is the default at launch. For an original HD60 S, install the [Elgato Windows driver](https://help.elgato.com/hc/en-us/articles/360027961152-Elgato-Hardware-Drivers) if needed, then press F5. HD60 X and S+ use Windows UVC drivers. Hardware verification so far covers the Neo. HD60 series detection and frame conversion have been tested with simulated inputs.

The app requests 1080p video in YUY2, NV12 or UYVY, preferring 60 Hz and falling back to supported rates down to 30 Hz. Requires a Direct3D 11 GPU and .NET Framework 4.8 on Windows 10/11. Uses the default Windows audio output. Recording and PNG snapshots require FFmpeg on PATH. MP4 recording also requires AMD AMF H.264 support. Tested on a Radeon RX 5500 XT. Captures go to Videos / Trevor PS5.

| Key | Action |
| --- | --- |
| C / F11 / Esc | Clean view / fullscreen / restore |
| D / F5 | Choose card / reconnect |
| M | Mute game monitoring |
| G | Cycle Frame Gen through Motion, Blend and Off |
| K | Kira mode with animated rainbow edges and music |
| V | Adjust saturation and contrast |
| R / S | Record / screenshot |
| F1 | Help |

### Frame generation

Use a 60 Hz capture feed with a game delivering repeated 30 fps frames. Click Frame Gen or press **G** to cycle modes. Both modes sync presentation to the display and skip interpolation on irregular frame sequences and detected hard cuts. The GEN FPS counter counts only intermediate frames. It can read zero on native 60 fps video or a still image.

- **Motion** estimates camera movement and combines overlapping local estimates. Try this first for pans. Fast objects and HUD edges can still distort.
- **Blend** mixes successive frames without moving blocks. Fast motion can leave double edges.
- **Off** is the default and preserves the low-latency presentation path.

Both modes use custom Direct3D 11 shaders. No DLSS or FSR integration is required. They affect preview and window sharing only, and can add latency.

Preview effects do not alter saved clips. For the lowest delay leave Frame Gen off.

## Build and release

With Zig 0.13.0 and Windows PowerShell or PowerShell 7, run `./Build.ps1 -Version 1.0.0`. The installer appears under dist. Only the publisher's Windows profile contains the release key. The public key in this repo verifies updates. Forks should replace the key, app identity and repository URLs before distribution.

For the original publisher, commit on main and run `./Build.ps1 -Version 1.0.1 -Publish` with GitHub CLI authenticated, increasing the version each time. Use -Zig and -Gh for custom tool locations. Keep the signing key backed up securely. Losing it requires a new manually installed trust anchor.
