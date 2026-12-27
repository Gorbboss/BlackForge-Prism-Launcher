# BlackForge Launcher

<img src="docs/screenshot.png" alt="BlackForge Launcher with a left sidebar and large instance cards">

A Minecraft launcher based on [Prism Launcher](https://github.com/PrismLauncher/PrismLauncher) 12.0.0, with a sidebar layout and large modpack cards.

> **BlackForge is not Prism Launcher.** It is an unofficial fork and is not endorsed by or affiliated with the Prism Launcher project, CurseForge, Mojang or Microsoft. Please report BlackForge problems here, not to Prism Launcher.

## What's different

- **Forge Layout** is built in and is the default theme
- The main toolbar sits on the left as a sidebar, and can be docked on any side
- Instances show as large artwork cards. Themes control the size with `InstanceView { qproperty-cardSize: 160; }` (80 to 320, or 0 for small icons)
- Its own data folder, so it doesn't touch an existing Prism Launcher install
- The automatic updater is turned off

Every other theme from Prism Launcher is still under Settings > Appearance.

## Download

Test builds are under the **Actions** tab: open the latest *Windows build* and download `BlackForge-Windows-Portable`. Builds are unsigned, so Windows may show a warning.

## API keys

Prism Launcher's API keys belong to that project, so this fork doesn't include them. Add your own as repository secrets (Settings > Secrets and variables > Actions):

| Secret | Without it |
| --- | --- |
| `MSA_CLIENT_ID` | Players can't sign in with a Microsoft account, so they can't play |
| `CURSEFORGE_API_KEY` | CurseForge downloads are hidden; Modrinth and the others still work |

These values are compiled into the program, so anyone who has a build can read them.

## Building

    git clone --recursive https://github.com/Gorbboss/BlackForge-Prism-Launcher
    cmake --preset default
    cmake --build --preset default --config Release

Prism Launcher's [build instructions](https://prismlauncher.org/wiki/development/build-instructions/) list the required tools.

## License

Code is GPL-3.0-only, the same as Prism Launcher. See [LICENSE](LICENSE) and [COPYING.md](COPYING.md) for the original authors' notices.
