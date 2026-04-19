# Twitch Transcode Checker (OBS Plugin POC V2)

A lightweight, native C++ OBS plugin (built without the Qt framework). 
Its mission: to silently verify if your live Twitch stream has acquired transcoding capabilities (multiple quality options) 10 seconds after going live. If Twitch transcoding (HLS) is not detected, the plugin automatically forces your stream to stop and restart ("Auto-Restart") until transcoding is achieved (limited to 3 attempts maximum).

## 🚀 "Dark Mode" Background Operation
This plugin requires no user interface or panels. It acts as a silent background watchdog:
1. You click "Start Streaming" in OBS.
2. The plugin is activated via the `OBS_FRONTEND_EVENT_STREAMING_STARTED` event.
3. It automatically intercepts your Stream Key or reads the linked Twitch profile (`basic.ini`).
4. It extracts the numerical identifier from the key (`live_123456...`) and retrieves the account name ("Login") via a lightweight **GraphQL** query.
5. After exactly 10 seconds, an asynchronous thread fetches and parses the channel's **Usher Playlist (HLS Manifest)**.
6. Business logic: it ignores "Audio Only" streams. If there is more than 1 video variant, the result is "OK". If there is only one quality available (Source), the result is `NO_TRANSCODE`.
7. In case of `NO_TRANSCODE`, an internal call to the OBS frontend API forcefully stops and restarts the stream.

---

## 🛠️ Project Handover & Architecture

For any developer looking to maintain or expand this project, here is the exact architecture and state of the repository:

### 1. Code Architecture
- `src/plugin-main.cpp`: Entry point of the OBS plugin. Contains `obs_module_load`, the frontend listener registration, and the Auto-Restart system logic (the atomic variables `g_restart_count` reside here). No UI abstraction exists here.
- `src/twitch_checker.hpp/cpp`: The business logic brain. Performs the GQL request, forges the GQL signature token, generates HTTP headers via the native Windows `WinHTTP` library, and parses the `.m3u8` manifest returned by Usher.
- `third_party/nlohmann_json/`: Contains the single third-party dependency (`json.hpp`) used to deserialize API responses (header-only).

### 2. Build & CMake Specifics
This project has been heavily cleaned up from the original `obs-plugintemplate` bloat.
- **CMake**: It requires the command `cmake -B build -A x64 -DENABLE_FRONTEND_API=ON` to force the inclusion of the frontend library (mandatory for events and stream stop/starts). 
- **Qt6**: The build is STRICTLY done without Qt (the `ENABLE_QT` option is left at OFF by default in CMake). This is why a formal OBS "Settings" page is not implemented, saving massive download sizes and compile times.

### 3. How to Compile (Windows)
```bash
# Generate the Visual Studio project (forcing the OBS Frontend API integration)
cmake -B build -A x64 -DENABLE_FRONTEND_API=ON

# Compile the final binary
cmake --build build --config Release
```
The resulting DLL will be located in `build/Release/obs-transcode-checker.dll`.

### 4. Future Improvements (V3)
If a Settings page needs to be added (to customize the `max_retry` from `3` to X), the best integrated solution **without requiring the heavy Qt dependencies** is:
- Expose an `obs_properties_t` with an adjustable integer field.
- Allow the user to add this as a Dummy Source in any Scene to access this menu.
- Persist the parameter in the static global configuration using `obs_frontend_get_global_config()`.

## 📜 Credits & Acknowledgments
The logic sequence used to retrieve the Twitch HLS Playback Tokens and Usher Manifest URLs was heavily inspired by the incredible work of the [Streamlink](https://github.com/streamlink/streamlink) project. While no Python code was directly used or copied, their reverse-engineering of the Twitch GraphQL and HTTP ingest process served as the technical roadmap for this C++ rewrite. Streamlink is licensed under the BSD 2-Clause License.
