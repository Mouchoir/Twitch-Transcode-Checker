#include <obs-module.h>
#include <obs-properties.h>
#include <obs-frontend-api.h>
#include <string>
#include <thread>
#include <atomic>
#include <chrono>
#include <util/config-file.h>
#include "twitch_checker.hpp"
#include "settings-dialog.hpp"

OBS_DECLARE_MODULE()
OBS_MODULE_USE_DEFAULT_LOCALE("obs-transcode-checker", "en-US")
MODULE_EXPORT const char *obs_module_description(void)
{
	return "Twitch Transcode Checker Native OBS Plugin";
}

// Global state for POC V2 operations
std::atomic<bool> g_check_running{false};
std::atomic<int> g_restart_count{0};

// Helper: replace {n} and {max} placeholders in a message template
static std::string format_retry_msg(const std::string& tmpl, int n, int max) {
    std::string out = tmpl;
    size_t pos;
    while ((pos = out.find("{n}")) != std::string::npos) out.replace(pos, 3, std::to_string(n));
    while ((pos = out.find("{max}")) != std::string::npos) out.replace(pos, 5, std::to_string(max));
    return out;
}

// Background transcode workflow
static void run_background_transcode_check(std::string channel_login, std::string broadcaster_id) {
    // Wait 10 seconds to allow Twitch ingest to settle
    std::this_thread::sleep_for(std::chrono::seconds(10));

    blog(LOG_INFO, "[Transcode-POC] Starting transcode check for channel: %s", channel_login.c_str());

    // Retry the HLS check up to 3 times if we get FAILED (0 variants = stream not visible yet)
    TwitchChecker checker;
    TranscodeResult res = TranscodeResult::FAILED;
    for (int hls_attempt = 0; hls_attempt < 3; hls_attempt++) {
        res = checker.CheckChannelLive(channel_login);
        if (res != TranscodeResult::FAILED) {
            break; // Got a real answer (OK or NO_TRANSCODE), stop retrying
        }
        blog(LOG_WARNING, "[Transcode-POC] HLS not ready yet (attempt %d/3), retrying in 5s...", hls_attempt + 1);
        std::this_thread::sleep_for(std::chrono::seconds(5));
    }

    // Read chat config once
    std::string oauth_token = transcode_get_oauth_token();
    std::string sender_id = transcode_get_sender_id();
    bool has_chat = !oauth_token.empty() && !broadcaster_id.empty() && !sender_id.empty();

    if (res == TranscodeResult::OK) {
        blog(LOG_INFO, "[Transcode-POC] Result: OK (Transcode available).");

        // Send success chat message
        if (has_chat && transcode_get_success_msg_enabled()) {
            std::string msg = transcode_get_success_msg_text();
            blog(LOG_INFO, "[Transcode-POC] Sending success chat message...");
            checker.SendChatMessage(broadcaster_id, sender_id, oauth_token, msg);
        }

        g_restart_count = 0; // Reset
    } else if (res == TranscodeResult::NO_TRANSCODE) {
        blog(LOG_INFO, "[Transcode-POC] Result: NO_TRANSCODE (Only source quality found).");
        
        // Auto Restart Logic (configurable max attempts)
        int max_retry = transcode_get_max_retry();
        int current_count = g_restart_count.load();
        if (current_count < max_retry) {
            int attempt_num = current_count + 1;

            // Send first-retry message (only on first attempt)
            if (has_chat && current_count == 0 && transcode_get_first_msg_enabled()) {
                std::string msg = transcode_get_first_msg_text();
                blog(LOG_INFO, "[Transcode-POC] Sending first-retry chat message...");
                checker.SendChatMessage(broadcaster_id, sender_id, oauth_token, msg);
            }

            // Send each-retry message
            if (has_chat && transcode_get_retry_msg_enabled()) {
                std::string msg = format_retry_msg(transcode_get_retry_msg_text(), attempt_num, max_retry);
                blog(LOG_INFO, "[Transcode-POC] Sending retry chat message...");
                checker.SendChatMessage(broadcaster_id, sender_id, oauth_token, msg);
            }

            blog(LOG_WARNING, "[Transcode-POC] Attempting auto-restart %d/%d...", attempt_num, max_retry);
            g_restart_count++;
            
            // Stop stream
            obs_frontend_streaming_stop();
            
            // Wait a few seconds for actual stop
            std::this_thread::sleep_for(std::chrono::seconds(4));
            
            // Start stream again
            blog(LOG_WARNING, "[Transcode-POC] Restarting stream now...");
            obs_frontend_streaming_start();
        } else {
            blog(LOG_ERROR, "[Transcode-POC] Max restarts reached (%d). Giving up.", max_retry);
            g_restart_count = 0;
        }
    } else {
        blog(LOG_ERROR, "[Transcode-POC] Result: FAILED after all HLS retries (Stream truly offline).");
        g_restart_count = 0;
    }

    g_check_running = false;
}

static void on_frontend_event(enum obs_frontend_event event, void* private_data) {
    if (event == OBS_FRONTEND_EVENT_STREAMING_STARTED) {
        if (!transcode_is_enabled()) {
            blog(LOG_INFO, "[Transcode-POC] Plugin is disabled in settings, skipping check.");
            return;
        }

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

        // Log service type for diagnostics
        const char *service_id = obs_service_get_id(service);
        blog(LOG_INFO, "[Transcode-POC] Service type: %s", service_id ? service_id : "unknown");

        // Read service settings
        obs_data_t *settings = obs_service_get_settings(service);
        std::string stream_key = "";
        if (settings) {
            stream_key = obs_data_get_string(settings, "key");
            obs_data_release(settings);
        }

        std::string channel_name = "";
        std::string broadcaster_id = "";

        // Also check what basic.ini says
        std::string profile_name = "";
        config_t* profile = obs_frontend_get_profile_config();
        if (profile) {
            const char* name = config_get_string(profile, "Twitch", "Name");
            if (name && strlen(name) > 0) {
                profile_name = name;
            }
        }
        blog(LOG_INFO, "[Transcode-POC] Stream key present: %s | Profile linked account: %s",
             stream_key.empty() ? "NO" : "YES",
             profile_name.empty() ? "(none)" : profile_name.c_str());

        // Attempt 1: Extract Numeric ID from Stream Key and resolve via GQL
        if (!stream_key.empty()) {
            size_t live_pos = stream_key.find("live_");
            if (live_pos == 0) {
                size_t underscore_pos = stream_key.find('_', 5);
                if (underscore_pos != std::string::npos) {
                    broadcaster_id = stream_key.substr(5, underscore_pos - 5);
                    blog(LOG_INFO, "[Transcode-POC] Extracted Twitch User ID from key: %s. Fetching login...", broadcaster_id.c_str());
                    
                    TwitchChecker checker;
                    if (checker.GetChannelLoginFromId(broadcaster_id, channel_name)) {
                        blog(LOG_INFO, "[Transcode-POC] Resolved ID %s to Twitch login: %s", broadcaster_id.c_str(), channel_name.c_str());
                    }
                }
            }
        }

        // Attempt 2: Fallback to reading from Basic Profile (OAuth Linked Account)
        if (channel_name.empty() && !profile_name.empty()) {
            channel_name = profile_name;
            blog(LOG_INFO, "[Transcode-POC] Using linked Twitch account from profile: %s", channel_name.c_str());
        }

        if (channel_name.empty()) {
            blog(LOG_ERROR, "[Transcode-POC] Could not determine Twitch channel name. Cannot check transcode!");
            g_check_running = false;
            return;
        }

        // Launch background thread with broadcaster_id for chat messaging
        std::thread worker(run_background_transcode_check, channel_name, broadcaster_id);
        worker.detach();
    }
}

// ---------------------------------------------------------

// Tools menu callback
static void on_tools_menu_clicked(void *data) {
    QWidget *main_window = static_cast<QWidget*>(obs_frontend_get_main_window());
    TranscodeSettingsDialog *dialog = new TranscodeSettingsDialog(main_window);
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->show();
}

bool obs_module_load(void)
{
    // Initialize config defaults
    transcode_init_config();

    // Register the frontend event watcher for automated checks
    obs_frontend_add_event_callback(on_frontend_event, nullptr);

    // Register Tools menu entry
    obs_frontend_add_tools_menu_item("Twitch Transcode Checker", on_tools_menu_clicked, nullptr);

    blog(LOG_INFO, "[Transcode-POC] Plugin loaded successfully. Background watcher active. Max retry: %d", transcode_get_max_retry());

	return true;
}

void obs_module_unload(void)
{
}
