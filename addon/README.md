# BlackForge layouts for Prism Launcher

An unofficial add-on that gives a normal Prism Launcher install two new layouts:

- **BlackForge Cards**: tabs, large artwork cards and a page for each modpack, arranged like the CurseForge app
- **BlackForge Library**: a compact library with a round play button, arranged like the Modrinth app

It is a Qt style plugin plus two themes. It doesn't change Prism Launcher's program files, accounts or modpacks, and isn't affiliated with Prism Launcher, CurseForge or Modrinth.

## Install (Windows, Prism Launcher 12.0.0, MSVC version)

1. Close Prism Launcher.
2. Copy `styles\blackforgestyle.dll` into `%LocalAppData%\Programs\PrismLauncher\styles`.
3. Copy the two folders in `themes` into `%AppData%\PrismLauncher\themes`.
4. Start Prism Launcher and choose the theme under Settings > Appearance. *Flat (White)* icons suit both.

To remove it, choose another theme and delete those files.

Plugins only load when their Qt version matches the launcher's (6.11.2 for Prism Launcher 12.0.0), so an update to Prism Launcher may need a new build.

GPL-3.0-only.
