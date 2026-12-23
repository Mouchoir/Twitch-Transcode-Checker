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
#include <vector>

namespace tc {

// The old code folded "channel offline", "network error" and "zero variants"
// into a single FAILED value, which is why a restart was misreported as
// "stream truly offline". These are now distinct so the caller can decide
// whether to keep waiting or to stop.
enum class TranscodeStatus {
	Ok,          // two or more video renditions
	NoTranscode, // exactly one video rendition (source)
	Offline,     // Twitch reports the channel as not live
	Error,       // transport failure, API change, rate limit - verdict unknown
};

struct TranscodeResult {
	TranscodeStatus status = TranscodeStatus::Error;
	int videoVariants = 0;
	std::string detail;

	// True when the answer is trustworthy enough to act on.
	bool conclusive() const { return status == TranscodeStatus::Ok || status == TranscodeStatus::NoTranscode; }
};

struct TokenInfo {
	bool valid = false;
	bool hasChatScope = false;
	std::string userId;
	std::string login;
	long expiresIn = 0;
	std::string error;
};

struct ChatSendResult {
	bool sent = false;
	std::string error;
};

class TwitchChecker {
public:
	TwitchChecker() = default;

	// Resolves a numeric Twitch user id to its channel login.
	bool GetChannelLoginFromId(const std::string &numericUserId, std::string &outLogin);

	// Fetches the HLS master playlist and classifies the transcoding state.
	TranscodeResult CheckChannelLive(const std::string &channelLogin);

	// Posts a chat message through the Helix API.
	ChatSendResult SendChatMessage(const std::string &broadcasterId, const std::string &senderId,
				       const std::string &oauthToken, const std::string &message);

	// Validates an OAuth token and reports the scopes it carries.
	TokenInfo ValidateToken(const std::string &oauthToken);

private:
	struct PlaybackAccessToken {
		std::string signature;
		std::string value;
	};

	// outOffline distinguishes "Twitch says this channel is not live" from a
	// genuine failure to reach the API.
	bool GetPlaybackAccessToken(const std::string &channel, PlaybackAccessToken &outToken, bool &outOffline,
				    std::string &outError);

	bool DownloadMasterPlaylist(const std::string &channel, const PlaybackAccessToken &token, std::string &outM3u8,
				    bool &outOffline, std::string &outError);
};

// Helix caps chat messages at 500 characters; longer messages are rejected.
constexpr size_t kMaxChatMessageLength = 500;

} // namespace tc
