# Twitch Transcode Checker (OBS Plugin)

![Made with Heart](https://img.shields.io/badge/Made%20with-♥-9146ff.svg)
![OBS Version](https://img.shields.io/badge/OBS-30.0%2B-blue.svg)

A powerful, native C++ OBS plugin designed to ensure your Twitch stream always has transcoding enabled (multiple quality options).

## 🎯 The Problem
Twitch doesn't always grant transcoding (quality options like 720p, 480p) to non-partnered streamers immediately. Streaming in "Source Only" at high bitrates can exclude viewers with poor internet connections.

## 🚀 The Solution
This plugin acts as an automated watchdog. When you start streaming:
1. It waits for the stream to propagate (approx. 10s).
2. It analyzes the Twitch HLS manifest to see if quality variants are available.
3. If transcoding is missing, it **automatically restarts** the stream until quality options are granted.
4. It can notify your viewers via **Twitch Chat** during the process.

## ✨ Key Features
- **Auto-Restart Engine**: Configurable maximum attempts to "fish" for transcoding.
- **Twitch Chat Integration**: Built-in Helix API client to send custom messages on:
    - First restart attempt (to warn viewers).
    - Every restart attempt (with `{n}/{max}` placeholders).
    - Success (when transcoding is finally acquired).
- **OAuth Management**: 
    - One-click token generation via a dedicated web link.
    - **Live Validation**: Real-time check of token expiry and required scopes (`user:write:chat`).
    - **Sender Detection**: Automatically detects the account name and ID linked to the token.
- **Configurable Control**:
    - Master "Enable/Disable" switch to quickly toggle the plugin.
    - Full GUI integrated into OBS via `Tools > Twitch Transcode Checker`.
- **Pure Native Build**: High-performance C++20 code with minimal overhead.

## 🛠️ Installation
1. Download the latest `obs-transcode-checker.dll`.
2. Place it in your OBS plugin directory:
   - Typically: `C:\Program Files\obs-studio\obs-plugins\64bit\`
3. Restart OBS.
4. Go to **Tools > Twitch Transcode Checker** to configure your settings.

## ⚙️ Configuration
- **Max auto-restart attempts**: How many times the plugin should try to restart before giving up (default: 3).
- **Twitch Chat Authentication**:
    - Click **Generate** to get your Access Token.
    - Paste the token in the field; the plugin will instantly validate it.
- **Chat Messages**: Customize the messages sent to your chat for each state.

## 🏗️ Technical Architecture & Build
For developers looking to compile or extend the project:
- **Language**: C++20.
- **Frameworks**: Libobs, Qt6, WinHTTP (Native Windows).
- **Dependencies**: `nlohmann/json` (included).

### Compilation (Windows)
```bash
# Generate the Visual Studio project with Qt6 enabled
cmake -B build -A x64 -DENABLE_FRONTEND_API=ON -DENABLE_QT=ON

# Build the Release binary
cmake --build build --config Release
```

## 📜 Credits & Acknowledgments
The HLS detection logic was inspired by the [Streamlink](https://github.com/streamlink/streamlink) project's reverse-engineering of the Twitch Usher API. This plugin is a specialized C++ implementation of those concepts for OBS Studio.

---
Made with ♥ by [EmptyProfile](https://www.twitch.tv/emptyprofile)
