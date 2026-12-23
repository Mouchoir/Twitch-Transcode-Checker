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

#include "config.hpp"

#include <obs-frontend-api.h>
#include <util/config-file.h>

#include <algorithm>

namespace tc {
namespace config {

const char *const kDefaultFirstMsg =
	"Hello! I'm trying to get the transcoder, so I will be restarting the stream until I get it!";
const char *const kDefaultRetryMsg = "Restarting stream... (attempt {n}/{max})";
const char *const kDefaultSuccessMsg = "Transcoding acquired! Enjoy the stream in multiple qualities.";

namespace {

constexpr const char *kSection = "TranscodeChecker";
constexpr const char *kEnabled = "Enabled";
constexpr const char *kMaxRetry = "MaxRetry";
constexpr const char *kInitialDelay = "InitialDelaySec";
constexpr const char *kCheckWindow = "CheckWindowSec";
constexpr const char *kRestartWindow = "RestartWindowSec";
constexpr const char *kOAuthToken = "OAuthToken";
constexpr const char *kSenderId = "SenderID";
constexpr const char *kSenderLogin = "SenderLogin";
constexpr const char *kFirstMsgEnabled = "FirstMsgEnabled";
constexpr const char *kFirstMsgText = "FirstMsgText";
constexpr const char *kRetryMsgEnabled = "RetryMsgEnabled";
constexpr const char *kRetryMsgText = "RetryMsgText";
constexpr const char *kSuccessMsgEnabled = "SuccessMsgEnabled";
constexpr const char *kSuccessMsgText = "SuccessMsgText";

config_t *Cfg()
{
	return obs_frontend_get_profile_config();
}

// config_get_bool/int return false/0 when a key has neither a value nor a
// registered default. Because OBS replaces the config object on every profile
// switch, the getters must carry their own fallback instead of trusting that
// InitDefaults() ever ran for the profile that is current now.
bool GetBool(const char *name, bool fallback)
{
	config_t *c = Cfg();
	if (!c)
		return fallback;
	if (!config_has_user_value(c, kSection, name) && !config_has_default_value(c, kSection, name))
		return fallback;
	return config_get_bool(c, kSection, name);
}

int GetInt(const char *name, int fallback, int lo, int hi)
{
	config_t *c = Cfg();
	if (!c)
		return fallback;
	if (!config_has_user_value(c, kSection, name) && !config_has_default_value(c, kSection, name))
		return fallback;
	int v = static_cast<int>(config_get_int(c, kSection, name));
	return std::clamp(v, lo, hi);
}

std::string GetString(const char *name, const char *fallback)
{
	config_t *c = Cfg();
	// Same rule as the int/bool getters: if the key exists at all, honour it
	// verbatim - including an empty value, which is how a user clears a chat
	// message. Only a key that was never registered falls back to the default.
	if (c && (config_has_user_value(c, kSection, name) || config_has_default_value(c, kSection, name))) {
		const char *v = config_get_string(c, kSection, name);
		// The pointer is owned by the config object, so copy it out immediately
		// rather than holding on to it.
		return v ? std::string(v) : std::string();
	}
	return fallback ? std::string(fallback) : std::string();
}

} // namespace

void InitDefaults()
{
	config_t *c = Cfg();
	if (!c)
		return;

	config_set_default_bool(c, kSection, kEnabled, true);
	config_set_default_int(c, kSection, kMaxRetry, kDefaultMaxRetry);
	config_set_default_int(c, kSection, kInitialDelay, kDefaultInitialDelaySec);
	config_set_default_int(c, kSection, kCheckWindow, kDefaultCheckWindowSec);
	config_set_default_int(c, kSection, kRestartWindow, kDefaultRestartWindowSec);
	config_set_default_string(c, kSection, kOAuthToken, "");
	config_set_default_string(c, kSection, kSenderId, "");
	config_set_default_string(c, kSection, kSenderLogin, "");
	config_set_default_bool(c, kSection, kFirstMsgEnabled, true);
	config_set_default_string(c, kSection, kFirstMsgText, kDefaultFirstMsg);
	config_set_default_bool(c, kSection, kRetryMsgEnabled, false);
	config_set_default_string(c, kSection, kRetryMsgText, kDefaultRetryMsg);
	config_set_default_bool(c, kSection, kSuccessMsgEnabled, false);
	config_set_default_string(c, kSection, kSuccessMsgText, kDefaultSuccessMsg);
}

bool IsEnabled()
{
	return GetBool(kEnabled, true);
}

int MaxRetry()
{
	return GetInt(kMaxRetry, kDefaultMaxRetry, 0, kMaxRetryLimit);
}

int InitialDelaySec()
{
	return GetInt(kInitialDelay, kDefaultInitialDelaySec, kMinInitialDelaySec, kMaxInitialDelaySec);
}

int CheckWindowSec()
{
	return GetInt(kCheckWindow, kDefaultCheckWindowSec, kMinCheckWindowSec, kMaxCheckWindowSec);
}

int RestartWindowSec()
{
	return GetInt(kRestartWindow, kDefaultRestartWindowSec, kMinRestartWindowSec, kMaxRestartWindowSec);
}

std::string OAuthToken()
{
	return GetString(kOAuthToken, "");
}

std::string SenderId()
{
	return GetString(kSenderId, "");
}

std::string SenderLogin()
{
	return GetString(kSenderLogin, "");
}

bool FirstMsgEnabled()
{
	return GetBool(kFirstMsgEnabled, true);
}

std::string FirstMsgText()
{
	return GetString(kFirstMsgText, kDefaultFirstMsg);
}

bool RetryMsgEnabled()
{
	return GetBool(kRetryMsgEnabled, false);
}

std::string RetryMsgText()
{
	return GetString(kRetryMsgText, kDefaultRetryMsg);
}

bool SuccessMsgEnabled()
{
	return GetBool(kSuccessMsgEnabled, false);
}

std::string SuccessMsgText()
{
	return GetString(kSuccessMsgText, kDefaultSuccessMsg);
}

Settings Load()
{
	Settings s;
	s.enabled = IsEnabled();
	s.maxRetry = MaxRetry();
	s.initialDelaySec = InitialDelaySec();
	s.checkWindowSec = CheckWindowSec();
	s.restartWindowSec = RestartWindowSec();
	s.token = OAuthToken();
	s.senderId = SenderId();
	s.senderLogin = SenderLogin();
	s.firstMsgEnabled = FirstMsgEnabled();
	s.firstMsgText = FirstMsgText();
	s.retryMsgEnabled = RetryMsgEnabled();
	s.retryMsgText = RetryMsgText();
	s.successMsgEnabled = SuccessMsgEnabled();
	s.successMsgText = SuccessMsgText();
	return s;
}

void Save(const Settings &s)
{
	config_t *c = Cfg();
	if (!c)
		return;

	config_set_bool(c, kSection, kEnabled, s.enabled);
	config_set_int(c, kSection, kMaxRetry, std::clamp(s.maxRetry, 0, kMaxRetryLimit));
	config_set_int(c, kSection, kInitialDelay,
		       std::clamp(s.initialDelaySec, kMinInitialDelaySec, kMaxInitialDelaySec));
	config_set_int(c, kSection, kCheckWindow, std::clamp(s.checkWindowSec, kMinCheckWindowSec, kMaxCheckWindowSec));
	config_set_int(c, kSection, kRestartWindow,
		       std::clamp(s.restartWindowSec, kMinRestartWindowSec, kMaxRestartWindowSec));
	config_set_string(c, kSection, kOAuthToken, s.token.c_str());
	config_set_string(c, kSection, kSenderId, s.senderId.c_str());
	config_set_string(c, kSection, kSenderLogin, s.senderLogin.c_str());
	config_set_bool(c, kSection, kFirstMsgEnabled, s.firstMsgEnabled);
	config_set_string(c, kSection, kFirstMsgText, s.firstMsgText.c_str());
	config_set_bool(c, kSection, kRetryMsgEnabled, s.retryMsgEnabled);
	config_set_string(c, kSection, kRetryMsgText, s.retryMsgText.c_str());
	config_set_bool(c, kSection, kSuccessMsgEnabled, s.successMsgEnabled);
	config_set_string(c, kSection, kSuccessMsgText, s.successMsgText.c_str());
	config_save(c);
}

} // namespace config
} // namespace tc
