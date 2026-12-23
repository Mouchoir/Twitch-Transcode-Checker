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

// Everything the channel resolution needs that can only be read from the OBS
// UI thread. Gathering is cheap; resolving is not, hence the split.
struct ChannelHint {
	std::string serviceId;   // e.g. "rtmp_common"
	std::string serviceName; // the "service" setting, e.g. "Twitch"
	std::string streamKey;
	std::string profileName; // [Twitch] Name from the profile, if any
	bool hasKey = false;
};

// Must be called on the OBS UI thread. Performs no network I/O.
ChannelHint GatherChannelHint();

// True when this hint describes a Twitch stream. Prevents the plugin from
// checking - and restarting - a YouTube or custom RTMP stream just because the
// profile still remembers a linked Twitch account.
bool IsTwitchTarget(const ChannelHint &hint);

// Resolves the channel login and, when available, the numeric broadcaster id.
// May block on the network, so never call this on the UI thread.
// broadcasterId stays empty when the stream key does not carry it; chat
// messages need it, the transcode check does not.
bool ResolveChannel(const ChannelHint &hint, std::string &outLogin, std::string &outBroadcasterId);

} // namespace tc
