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

#include "channel.hpp"

#include "plugin-support.h"
#include "twitch_checker.hpp"

#include <obs-frontend-api.h>
#include <obs-module.h>
#include <util/config-file.h>

#include <cstring>

namespace tc {

namespace {

std::string SafeString(const char *s)
{
	return s ? std::string(s) : std::string();
}

// Twitch stream keys look like live_<numeric user id>_<secret>.
bool ExtractUserIdFromKey(const std::string &key, std::string &outId)
{
	if (key.rfind("live_", 0) != 0)
		return false;

	size_t underscore = key.find('_', 5);
	if (underscore == std::string::npos || underscore <= 5)
		return false;

	std::string id = key.substr(5, underscore - 5);
	if (id.empty())
		return false;
	for (unsigned char c : id) {
		if (c < '0' || c > '9')
			return false;
	}

	outId = id;
	return true;
}

} // namespace

ChannelHint GatherChannelHint()
{
	ChannelHint hint;

	obs_service_t *service = obs_frontend_get_streaming_service();
	if (service) {
		hint.serviceId = SafeString(obs_service_get_id(service));

		obs_data_t *settings = obs_service_get_settings(service);
		if (settings) {
			hint.streamKey = SafeString(obs_data_get_string(settings, "key"));
			hint.serviceName = SafeString(obs_data_get_string(settings, "service"));
			obs_data_release(settings);
		}
	}
	hint.hasKey = !hint.streamKey.empty();

	config_t *profile = obs_frontend_get_profile_config();
	if (profile) {
		const char *name = config_get_string(profile, "Twitch", "Name");
		if (name && *name)
			hint.profileName = name;
	}

	return hint;
}

bool IsTwitchTarget(const ChannelHint &hint)
{
	// A Twitch stream key is proof enough on its own.
	std::string unused;
	if (ExtractUserIdFromKey(hint.streamKey, unused))
		return true;

	// Otherwise trust the configured service name. "rtmp_custom" and any
	// non-Twitch service must not be touched, even if the profile still holds
	// a stale linked Twitch account.
	if (hint.serviceId == "rtmp_common" && hint.serviceName == "Twitch")
		return true;

	return false;
}

bool ResolveChannel(const ChannelHint &hint, std::string &outLogin, std::string &outBroadcasterId)
{
	outLogin.clear();
	outBroadcasterId.clear();

	std::string userId;
	if (ExtractUserIdFromKey(hint.streamKey, userId)) {
		outBroadcasterId = userId;

		TwitchChecker checker;
		std::string login;
		if (checker.GetChannelLoginFromId(userId, login) && !login.empty()) {
			outLogin = login;
			obs_log(LOG_INFO, "Resolved broadcaster id to Twitch login: %s", login.c_str());
			return true;
		}
		obs_log(LOG_WARNING, "Could not resolve the broadcaster id to a login, falling back to the profile");
	}

	if (!hint.profileName.empty()) {
		outLogin = hint.profileName;
		obs_log(LOG_INFO, "Using the Twitch account linked to this profile: %s", outLogin.c_str());
		// Note: without a broadcaster id, chat messages cannot be sent. The
		// caller warns about that rather than silently skipping them.
		return true;
	}

	return false;
}

} // namespace tc
