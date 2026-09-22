/*
Twitch Transcode Checker
Copyright (C) 2026 EmptyProfile

This program is free software; you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation; either version 2 of the License, or
(at your option) any later version.

This program is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.

You should have received a copy of the GNU General Public License along
with this program. If not, see <https://www.gnu.org/licenses/>
*/

#pragma once

#include <string>

namespace tc {
namespace config {

// ---- Defaults ----
// The initial delay is deliberately longer than the 10s the first version used:
// Twitch regularly needs more than that to publish the HLS manifest.
constexpr int kDefaultMaxRetry = 3;
constexpr int kDefaultInitialDelaySec = 15;
constexpr int kDefaultCheckWindowSec = 45;
// After a restart the manifest takes much longer to come back, so the window
// has to be wider or every restart is misread as "stream offline".
constexpr int kDefaultRestartWindowSec = 120;
constexpr int kDefaultStopTimeoutSec = 30;
// Extra slack on top of the stream delay before declaring the stop lost. The
// stop request cannot be withdrawn, so waiting beats abandoning the user off air.
constexpr int kStopGraceSec = 120;
// How long OBS has to acknowledge a start request before we conclude it dropped
// it (it does so silently while the Settings window is open).
constexpr int kStartConfirmSec = 15;

constexpr int kMinCheckWindowSec = 15;
constexpr int kMaxCheckWindowSec = 180;
constexpr int kMinRestartWindowSec = 30;
constexpr int kMaxRestartWindowSec = 300;
constexpr int kMinInitialDelaySec = 5;
constexpr int kMaxInitialDelaySec = 120;
constexpr int kMaxRetryLimit = 20;

extern const char *const kDefaultFirstMsg;
extern const char *const kDefaultRetryMsg;
extern const char *const kDefaultSuccessMsg;

// IMPORTANT: every function in this namespace must be called from the OBS UI
// thread only. obs_frontend_get_profile_config() hands back a bare pointer to
// the frontend's active config object, and a profile switch destroys it on the
// UI thread with no lock or refcount. Background work takes a Settings snapshot
// made on the UI thread instead of reading the config itself.

// Registers every default on the profile that is current right now. OBS swaps in
// a brand new config object on each profile change, which drops the defaults, so
// this must be called again on OBS_FRONTEND_EVENT_PROFILE_CHANGED.
void InitDefaults();

bool IsEnabled();
int MaxRetry();
int InitialDelaySec();
int CheckWindowSec();
int RestartWindowSec();

std::string OAuthToken();
std::string SenderId();
std::string SenderLogin();

bool FirstMsgEnabled();
std::string FirstMsgText();
bool RetryMsgEnabled();
std::string RetryMsgText();
bool SuccessMsgEnabled();
std::string SuccessMsgText();

struct Settings {
	bool enabled = true;
	int maxRetry = kDefaultMaxRetry;
	int initialDelaySec = kDefaultInitialDelaySec;
	int checkWindowSec = kDefaultCheckWindowSec;
	int restartWindowSec = kDefaultRestartWindowSec;
	std::string token;
	std::string senderId;
	std::string senderLogin;
	bool firstMsgEnabled = true;
	std::string firstMsgText;
	bool retryMsgEnabled = false;
	std::string retryMsgText;
	bool successMsgEnabled = false;
	std::string successMsgText;
};

Settings Load();
void Save(const Settings &s);

} // namespace config
} // namespace tc
