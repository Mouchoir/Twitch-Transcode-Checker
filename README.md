# Twitch Transcode Checker (OBS Plugin)

Twitch Transcode Checker is a native C++ OBS plugin that makes sure your Twitch stream actually gets transcoding (the 720p / 480p / 360p quality options). It watches for you going live, inspects the HLS manifest Twitch publishes for your channel, and if only the source quality is available it restarts the stream and tries again - so your viewers are not stuck on a bitrate their connection cannot handle.

## Features

- Automatic check after you go live, with a configurable delay and polling window.
- HLS manifest analysis that counts real video renditions and ignores the `audio_only` track.
- Automatic stream restart when only the source quality is served, up to a configurable number of attempts.
- Optional chat messages through the Twitch Helix API on the first retry, on every retry, and on success.
- A **Check now** button so you can test the whole pipeline without going live, and a **Send a test message** button for the chat setup.
- A live status line showing what the plugin is currently doing.
- Master switch to disable the plugin without uninstalling it.

## Settings

Everything lives under **Tools > Twitch Transcode Checker** in OBS Studio.

| Setting | Default | What it does |
| --- | --- | --- |
| Max auto-restart attempts | 3 | How many restarts are allowed while chasing a transcoder. `0` means detect and report only, never restart. |
| Wait before the first check | 15 s | How long to wait after going live before looking at the manifest. |
| Give up checking after | 45 s | How long to keep polling for a usable answer on a normal check. |
| Check window after a restart | 120 s | Same, but after the plugin restarted the stream. Twitch needs noticeably longer to republish the manifest, which is why this is much larger. |

Settings are stored per OBS profile.

### Token

Chat messages use the Twitch Helix API and need an access token carrying the `user:write:chat` scope. Chat is entirely optional - leave the token empty and the plugin still does its job.

The **Generate** button opens a pre-configured `twitchtokengenerator.com` link that requests only that one scope. Be aware that this is a third-party service: it mints the token, so it sees it. The plugin then validates the token against Twitch's official `id.twitch.tv/oauth2/validate` endpoint to read back the account id and confirm the scope.

The token is stored in plain text in the OBS profile's `basic.ini`. Keep that in mind before zipping and sharing a profile folder for support - revoke the token at <https://www.twitch.tv/settings/connections> if you ever do.

## Installation

### Automatic (recommended)

1. Download `TwitchTranscodeChecker_Setup.exe` from the [latest release](https://github.com/Mouchoir/Twitch-Transcode-Checker/releases/latest).
2. Run it. The installer detects your OBS Studio folder and installs both the plugin and its locale files.

### Manual

1. Download `obs-transcode-checker.dll` and the `locale` folder from the [latest release](https://github.com/Mouchoir/Twitch-Transcode-Checker/releases/latest).
2. Copy the DLL to `C:\Program Files\obs-studio\obs-plugins\64bit\`.
3. Copy the locale files to `C:\Program Files\obs-studio\data\obs-plugins\obs-transcode-checker\locale\`.
4. Restart OBS.

Without the locale folder the plugin still works, but the settings dialog shows raw lookup keys instead of labels.

## Uninstallation

- **Installer**: Settings > Apps > Installed Apps, find "Twitch Transcode Checker", Uninstall.
- **Manual**: delete `obs-plugins\64bit\obs-transcode-checker.dll` and `data\obs-plugins\obs-transcode-checker\`.

## Building

Requires Windows, Visual Studio 2022 with the C++ toolset, and CMake 3.28+. Qt6 and libobs are downloaded and built automatically by the configure step, verified against the hashes in `buildspec.json`.

```bash
cmake --preset windows-x64
cmake --build build_x64 --config Release
```

The plugin lands in `build_x64/Release/obs-transcode-checker.dll`.

### Tests

The HLS parser is pure logic and is covered by a standalone test target running against real captured Twitch playlists in `tests/fixtures/`.

```bash
cmake --preset windows-x64 -DENABLE_TESTS=ON
cmake --build build_x64 --config Release
ctest --test-dir build_x64 -C Release --output-on-failure
```

The same build also produces `live_probe.exe`, which runs the plugin's real Twitch code outside OBS. Give it channels that are live right now and compare with the quality menu of the Twitch player:

```bash
build_x64/Release/live_probe.exe some_big_channel some_small_channel
```

It is not part of `ctest` because it needs the network, and it is the quickest way to tell whether Twitch changed its private API.

### Installer

Requires [Inno Setup 6](https://jrsoftware.org/isdl.php). Build the plugin first, then:

```bash
ISCC installer.iss
```

The result is written to `installer_output/`. The installer removes the files of any previous version before copying the new ones, and never closes OBS by itself: close OBS first.

### Releasing

```powershell
.\release.ps1 -Version 2.1.0
```

This bumps the version, builds, runs the tests, commits, tags `v2.1.0` and pushes. The tag makes CI build the installer and attach it to a GitHub release. The script then installs that same version in the local OBS Studio (Windows asks for admin rights) and checks that the installed DLL is the one it just built, so the published version and the one you stream with stay the same. It refuses to start while OBS is running.

`.\release.ps1 -InstallOnly` builds and installs the current tree without publishing anything.

## Platform support

Windows only. The HTTP layer is built on WinHTTP and the plugin drives the OBS frontend API; there is currently no Linux or macOS build.

## Credits

The HLS detection approach is based on the [Streamlink](https://github.com/streamlink/streamlink) project's reverse-engineering of the Twitch Usher API. This plugin is a specialised C++ implementation of those concepts for OBS Studio.

Note that the transcode check relies on Twitch's private GraphQL endpoint, which is undocumented and can change without notice - the same caveat that applies to Streamlink.

## License

GPL-2.0-or-later. See [LICENSE](LICENSE).
