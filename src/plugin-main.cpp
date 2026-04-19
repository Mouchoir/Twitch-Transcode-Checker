#include <obs-module.h>
#include <obs-properties.h>
#include <obs-frontend-api.h>
#include <string>
#include <thread>
#include <atomic>
#include <chrono>
#include <util/config-file.h>
#include <chrono>
#include "twitch_checker.hpp"

OBS_DECLARE_MODULE()
OBS_MODULE_USE_DEFAULT_LOCALE("obs-transcode-checker", "en-US")
MODULE_EXPORT const char *obs_module_description(void)
{
	return "Twitch Transcode Checker Native OBS Plugin";
}

// Global state for POC V2 operations
std::atomic<bool> g_check_running{false};
std::atomic<int> g_restart_count{0};

// Background transcode workflow
static void run_background_transcode_check(std::string channel_login) {
    // We delay the check by 10 seconds to allow Twitch ingest to settle
    std::this_thread::sleep_for(std::chrono::seconds(10));

    blog(LOG_INFO, "[Transcode-POC] Starting transcode check for channel: %s", channel_login.c_str());

    TwitchChecker checker;
    TranscodeResult res = checker.CheckChannelLive(channel_login);

    if (res == TranscodeResult::OK) {
        blog(LOG_INFO, "[Transcode-POC] Result: OK (Transcode available).");
        g_restart_count = 0; // Reset
    } else if (res == TranscodeResult::NO_TRANSCODE) {
        blog(LOG_INFO, "[Transcode-POC] Result: NO_TRANSCODE (Only source quality found).");
        
        // Auto Restart Logic (Max 3 attempts)
        int current_count = g_restart_count.load();
        if (current_count < 3) {
            blog(LOG_WARNING, "[Transcode-POC] Attempting auto-restart %d/3...", current_count + 1);
            g_restart_count++;
            
            // Stop stream
            obs_frontend_streaming_stop();
            
            // Wait a few seconds for actual stop
            std::this_thread::sleep_for(std::chrono::seconds(4));
            
            // Start stream again
            blog(LOG_WARNING, "[Transcode-POC] Restarting stream now...");
            obs_frontend_streaming_start();
        } else {
            blog(LOG_ERROR, "[Transcode-POC] Max restarts reached (3). Giving up.");
            g_restart_count = 0;
        }
    } else {
        blog(LOG_ERROR, "[Transcode-POC] Result: FAILED (Stream link unavailable or offline).");
        g_restart_count = 0;
    }

    g_check_running = false;
}

static void on_frontend_event(enum obs_frontend_event event, void* private_data) {
    if (event == OBS_FRONTEND_EVENT_STREAMING_STARTED) {
        blog(LOG_INFO, "[Transcode-POC] Streaming started event caught!");

        if (g_check_running.exchange(true)) {
            blog(LOG_WARNING, "[Transcode-POC] Check already running, ignoring.");
            return;
        }

        obs_service_t *service = obs_frontend_get_streaming_service();
        if (!service) {
            blog(LOG_ERROR, "[Transcode-POC] No streaming service found!");
            g_check_running = false;
            return;
        }

        obs_data_t *settings = obs_service_get_settings(service);
        std::string stream_key = "";
        if (settings) {
            stream_key = obs_data_get_string(settings, "key");
            obs_data_release(settings);
        }

        std::string channel_name = "";

        // Attempt 1: Extract Numeric ID from Stream Key and resolve via GQL
        if (!stream_key.empty()) {
            size_t live_pos = stream_key.find("live_");
            if (live_pos == 0) {
                size_t underscore_pos = stream_key.find('_', 5);
                if (underscore_pos != std::string::npos) {
                    std::string numeric_id = stream_key.substr(5, underscore_pos - 5);
                    blog(LOG_INFO, "[Transcode-POC] Extracted Twitch User ID from key: %s. Fetching login...", numeric_id.c_str());
                    
                    TwitchChecker checker;
                    if (checker.GetChannelLoginFromId(numeric_id, channel_name)) {
                        blog(LOG_INFO, "[Transcode-POC] Resolved ID %s to Twitch login: %s", numeric_id.c_str(), channel_name.c_str());
                    }
                }
            }
        }

        // Attempt 2: Fallback to reading from Basic Profile (OAuth Linked Account)
        if (channel_name.empty()) {
            config_t* profile = obs_frontend_get_profile_config();
            if (profile) {
                const char* name = config_get_string(profile, "Twitch", "Name");
                if (name && strlen(name) > 0) {
                    channel_name = name;
                    blog(LOG_INFO, "[Transcode-POC] Fallback to linked Twitch account: %s", channel_name.c_str());
                }
            }
        }

        if (channel_name.empty()) {
            blog(LOG_ERROR, "[Transcode-POC] Could not determine Twitch channel name (not linked and generic key). Cannot check transcode!");
            g_check_running = false;
            return;
        }

        // Launch background thread
        std::thread worker(run_background_transcode_check, channel_name);
        worker.detach();
    }
}

// ---------------------------------------------------------

bool obs_module_load(void)
{
    // Register the frontend event watcher for automated checks
    obs_frontend_add_event_callback(on_frontend_event, nullptr);
    blog(LOG_INFO, "[Transcode-POC] Plugin loaded successfully. Background watcher active.");

	return true;
}

void obs_module_unload(void)
{
}
