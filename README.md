# Twitch Transcode Checker (OBS Plugin)

Twitch Transcode Checker is a native C++ OBS plugin designed to ensure your Twitch stream always has transcoding enabled (quality options like 720p, 480p, etc.). It acts as an automated watchdog that monitors your stream upon starting and performs automatic restarts if the transcoding options are missing, ensuring the best possible viewing experience for your audience regardless of their internet connection.

## Features
- Automatic stream monitoring 10 seconds after going live.
- HLS manifest analysis to detect available quality variants.
- Automatic stream restart if only the source stream is available.
- Chat message delivery via Helix API during restart attempts or upon success.
- Integrated configuration interface in OBS (Tools > Twitch Transcode Checker).
- Master switch to enable or disable the plugin globally.

## Settings
The plugin settings are accessible via the **Tools > Twitch Transcode Checker** menu in OBS Studio. You can configure the maximum number of restart attempts, customize the chat messages for different states, and toggle the plugin logic.

### Token
The plugin uses the Twitch Helix API to send messages to your chat. To function, it requires an Access Token (OAuth Token) with the `user:write:chat` scope. 

The token recovery principle relies on using the `twitchtokengenerator.com` site via a pre-configured "Quick Token" link (available via the "Generate" button in the settings). This third-party service allows you to obtain a token with the minimum necessary permissions without having to manually create a developer application on the Twitch portal. The plugin then validates this token in real-time via the official Twitch validation endpoint to extract the account ID and verify permissions.

## Installation

### Automatic Method (Recommended)
1. Download the `TwitchTranscodeChecker_Setup.exe` installer from the [Latest Releases](https://github.com/Mouchoir/Twitch-Transcode-Checker/releases/latest) page.
2. Run the executable and follow the instructions. The installer automatically detects your OBS Studio folder.

### Manual Method
1. Download the `obs-transcode-checker.dll` from the [Latest Releases](https://github.com/Mouchoir/Twitch-Transcode-Checker/releases/latest) page.
2. Copy the file into the OBS plugins folder, typically located here:
   `C:\Program Files\obs-studio\obs-plugins\64bit\`
3. Restart OBS.

## Uninstallation
- **Via Windows**: Go to Settings > Apps > Installed Apps, search for "Twitch Transcode Checker" and select Uninstall.
- **Manual**: Delete the `obs-transcode-checker.dll` file from the OBS Studio `obs-plugins\64bit` folder.

## Compilation
The plugin requires C++20, Libobs, and Qt6.
```bash
cmake -B build -A x64 -DENABLE_FRONTEND_API=ON -DENABLE_QT=ON
cmake --build build --config Release
```

## Credits 
The HLS detection logic was inspired by the [Streamlink](https://github.com/streamlink/streamlink) project's reverse-engineering of the Twitch Usher API. This plugin is a specialized C++ implementation of those concepts for OBS Studio.
