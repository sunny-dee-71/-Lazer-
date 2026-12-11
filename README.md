<div align="center">

<img src="docs/media/logo.svg" width="72" alt="">

# Lazer

**A Meta Quest emulator for PC VR.**

Play the Meta Quest games you own on your PC headset, at full PC speed and resolution.<br>
No virtual machine. Free and open source.

[**Download**](https://github.com/sunny-dee-71/LazerVr/releases/latest) · [Upstream website](https://venture-emu.org/) · [Report an issue](https://github.com/sunny-dee-71/LazerVr/issues) · [Upstream community](https://discord.gg/Ey9hHszvwa)

<a href="https://ko-fi.com/Villagers654"><img src="https://ko-fi.com/img/githubbutton_sm.svg" alt="Support on Ko-fi"></a>

<img src="docs/media/launcher.webp" width="760" alt="Venture upstream launcher screenshot; Lazer keeps the same layout with its green palette">

</div>

## Why Lazer

- **Fast.** Lazer is designed to play Quest games on PC, with steady frame times.
- **Compatible.** Runs all 25 games tested upstream; see the [upstream compatibility wiki](https://github.com/Villagers654/Venture/wiki/Compatibility). The next best runs 7.
- **Straight to your hardware.** Every game runs as an ordinary PC process that renders on your GPU and talks to your headset through OpenXR.
- **Simple.** Sign in with Meta, install, press Play. Your games can show up in your Steam library too.

<img src="docs/media/perf.jpg" alt="Upstream Venture comparison: average fps in seven games">

<img src="docs/media/lows.jpg" alt="Upstream Venture comparison: 1% low fps in seven games">

<img src="docs/media/compat.jpg" alt="Upstream Venture compatibility results">

### Install and play

1. Download `Lazer-windows64-setup.exe` from [Lazer releases](https://github.com/sunny-dee-71/LazerVr/releases/latest) and run it.
   On Linux, install the Lazer package for your distribution (`.deb`, `.rpm`, AUR `lazer-bin`, AppImage or Flatpak), or extract the `.tar.gz` anywhere.
2. Start Lazer and choose Sign in with Meta and use the account that owns your Quest games.
   If Meta's sign-in window doesn't open, or you'd rather use your own browser, choose **Sign in manually** under it.
3. Pick a game in your library and choose **Install**.
4. Start your headset's runtime, then choose **Play**.

On the first normal launch, Lazer downloads the latest stable x64 rclone release
for Windows or Linux, verifies its SHA-256 digest, and installs it under
`RCLONE` in Lazer's per-user app-data folder. This requires an internet
connection and does not install anything system-wide. You can continue using
Lazer while setup runs; if it fails, Lazer reports the error and retries the
next time it starts online.

### vrSrc catalog

The optional **Download from vrSrc** page uses the source endpoint configured
in **Settings → vrSrc**. The public client API key is kept in
[`src/lazer/launcher/vr_source_config.h`](src/lazer/launcher/vr_source_config.h) for easy
editing. Paste the script's `CONFIG_PASSWORD_B64` value into the Archive
password field; Lazer decodes it and stores it through the encrypted credential
store, not in `settings.json`. `LAZER_7ZIP`
can point to a 7-Zip executable if it is not installed in a standard location.
The catalog is sorted by its Downloads popularity field. Selected games are
queued as imports and installed into the configured games folder. The catalog
refresh shows rclone transfer progress; game downloads use the first 90% for
the archive and the final 10% for importing into the library. vrSrc installs
record their release hash in the game manifest. Once the catalog has been
refreshed, newer releases appear as library updates and can be installed from
the library or the game's catalog page; the page also offers reinstall.
Installations created before release tracking are not automatically attributed
to vrSrc; reinstall them from the catalog page to enable future update checks.
When rclone is available, Lazer refreshes the vrSrc catalog in the background
at startup so update checks don't require opening the catalog page first.

### Games from somewhere else

The **Import** page adds games that aren't in your Meta library:

- **From a headset:** connect a Quest with developer mode on (USB, or Wi-Fi debugging) and choose **Scan headset**. Nothing on the headset is changed.
- **From this computer:** choose or drop an APK, a ZIP, or a folder with the APK and its data.

### Play from Steam

Turn on **Add games to Steam** in Settings. Installed games appear in Steam and SteamVR the next time Steam starts.

### Mods

Mods that replace a game's expansion file (OBB), such as RE4 VR Definitive Edition, go in the game's mods folder: open the game in your library and choose **Open folder** next to **Mods**, then put the mod's file there under the same name as the installed file (for example `main.203.com.Armature.VR4.obb`). It is used from the next launch; your installation is not changed, and deleting the file goes back to the original.

### Mixed reality (passthrough)

Games that use Quest passthrough show your surroundings when your VR runtime or
headset can: through the runtime's own passthrough (`XR_FB_passthrough` or
`XR_HTC_passthrough`), its see-through blend mode, the headset's cameras through
SteamVR, or (for now) the Steam Link native passthrough companion. A color key
for streaming tools that key a color can be chosen instead. It is on by default;
**Settings → Runtime → Passthrough (mixed reality)** keeps every game in VR. See [upstream mixed reality documentation](https://github.com/Villagers654/Venture/wiki/Mixed-Reality) for known setups.

### Something wrong?

If a game crashes, click **Report issue** on the banner that appears. Otherwise, use **Upload debug report** in Settings. Either way, Lazer collects the launcher and game logs from your last launch into one debug report, uploads it as an unlisted paste that expires after 90 days, and gives you a link to copy. If the upload fails, attach the report file instead (**Show file**). The report starts with what happened in the last run and its likely cause; `venture-cli report [GAME] --upload` writes the same from a terminal.
If a game crashes, click **Report issue** on the banner that appears. Otherwise, use **Upload debug report** in Settings. Either way, Lazer collects the launcher and game logs from your last launch into one debug report, uploads it as an unlisted paste that expires after 90 days, and gives you a link to copy. If the upload fails, attach the report file instead (**Show file**). The report starts with what happened in the last run and its likely cause; `venture-cli report [GAME] --upload` writes the same from a terminal. See the [CLI reference](docs/CLI.md) for all commands and application integration details.

[Open a Lazer issue](https://github.com/sunny-dee-71/LazerVr/issues/new/choose) with the game, what happened, how to make it happen again and the debug report link. To watch a game's output live, turn on **Show runtime console** in Settings. For help or to chat, join the [upstream Discord](https://discord.gg/Ey9hHszvwa).

### Build (Windows)

For a small GUI to choose a Debug or Release build, Release ZIP, installer EXE,
or both release packages, run `.\build.ps1` from this repository after
bootstrapping the toolchain. Installer builds require NSIS `makensis.exe`.

```sh
python tools/bootstrap.py --jdk --angle      # pinned toolchain, JDK and ANGLE into .deps/
.deps/cmake/bin/cmake --preset windows-release
.deps/cmake/bin/cmake --build --preset windows-release
```

### Build (Linux)

```sh
python3 tools/bootstrap.py --jdk             # pinned CMake, Ninja and JDK into .deps/
.deps/cmake/bin/cmake --preset linux-release
.deps/cmake/bin/cmake --build --preset linux-release
```

### Build release files (Windows + Linux)

On Windows, run `build.ps1` and choose **[A] Build all release files**. It builds
the Windows ZIP/setup installer, then uses WSL 2 with Ubuntu 22.04 for the
Linux release and packages. On first use, WSL may require administrator
approval, a reboot, and Ubuntu's initial username setup. The script installs
the Linux build/package prerequisites in Ubuntu.

The combined files are collected in `dist/release-upload` (with AUR metadata
in its `aur` subfolder). Linux sources and caches are kept in WSL's Linux
filesystem for reliable builds; only the completed Linux packages are copied
back into the Windows checkout. Copy the combined folder's contents to the
release assets.

## License

Lazer is licensed under GPL-3.0-or-later: see [LICENSE](LICENSE).

It's built on other people's work, and we're grateful for it. Code from these projects is used under their own licenses, kept in [LICENSES/](LICENSES):

| License | Whose code |
|---|---|
| [GPL-3.0-or-later](LICENSE) | [Eden](https://eden-emu.dev/)'s fork of Dynarmic, by the Eden Emulator Project |
| [0BSD](LICENSES/0BSD.txt) | [Dynarmic](https://github.com/merryhime/dynarmic), by merryhime (MerryMage) and its contributors |
| [MIT](LICENSES/MIT.txt) | [musl](https://musl.libc.org/), by Rich Felker et al. |
| [LGPL-2.1](LICENSES/LGPL-2.1.txt) | [FFmpeg](https://ffmpeg.org/), by the FFmpeg developers |

Thank you to the Eden Emulator Project, whose Dynarmic fork the upstream Venture JIT is built on; to merryhime and everyone who has worked on Dynarmic, which made a fast, accurate ARM JIT possible; and to the emulator projects it grew up with and borrows from, yuzu, Citra and Dolphin (Gekko). Thank you also to AXRB for pioneering Quest emulation on PC VR.

Lazer is not affiliated with Meta; see [DISCLAIMER.md](DISCLAIMER.md).

## Star history

<a href="https://www.star-history.com/?type=date&repos=Villagers654%2FVenture">
 <picture>
   <source media="(prefers-color-scheme: dark)" srcset="https://api.star-history.com/chart?repos=Villagers654/Venture&type=date&theme=dark&legend=top-left" />
   <source media="(prefers-color-scheme: light)" srcset="https://api.star-history.com/chart?repos=Villagers654/Venture&type=date&legend=top-left" />
   <img alt="Star History Chart" src="https://api.star-history.com/chart?repos=Villagers654/Venture&type=date&legend=top-left" />
 </picture>
</a>
