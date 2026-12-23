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

#include "twitch_checker.hpp"

#include "hls_parser.hpp"
#include "http.hpp"
#include "plugin-support.h"

#include <nlohmann_json/json.hpp>
#include <obs-module.h>

using json = nlohmann::json;

namespace tc {

namespace {

// Public web client id, the same one Streamlink uses to reach the private
// GraphQL endpoint that exposes playback tokens.
constexpr const char *kWebClientId = "kimne78kx3ncx6brgo4mv6wki5h1ko";
// Client id used for the Helix chat endpoint.
constexpr const char *kHelixClientId = "gp762nuuoqcoxypju8c569th9wz7q5";
// Persisted query hash for the live PlaybackAccessToken operation.
constexpr const char *kPlaybackTokenHash = "0828119ded1c13477966434e15800ff57ddacf13ba1911c129dc2200705b0712";

std::string StripOAuthPrefix(const std::string &token)
{
	if (token.rfind("oauth:", 0) == 0)
		return token.substr(6);
	return token;
}

// Twitch logins are [A-Za-z0-9_]. Rejecting anything else keeps a hand-edited
// profile name or an odd stream key from breaking out of the usher URL.
bool IsValidChannelLogin(const std::string &login)
{
	if (login.empty() || login.size() > 32)
		return false;
	for (unsigned char c : login) {
		bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_';
		if (!ok)
			return false;
	}
	return true;
}

std::string HttpFailureDetail(const HttpResponse &res, const char *what)
{
	if (!res.transportOk)
		return std::string(what) + ": " + res.error;
	return std::string(what) + ": HTTP " + std::to_string(res.status);
}

} // namespace

bool TwitchChecker::GetPlaybackAccessToken(const std::string &channel, PlaybackAccessToken &outToken, bool &outOffline,
					   std::string &outError)
{
	outOffline = false;

	json reqJson;
	reqJson["operationName"] = "PlaybackAccessToken";
	reqJson["extensions"]["persistedQuery"]["version"] = 1;
	reqJson["extensions"]["persistedQuery"]["sha256Hash"] = kPlaybackTokenHash;

	json vars;
	vars["isLive"] = true;
	vars["login"] = channel;
	vars["isVod"] = false;
	vars["vodID"] = "";
	vars["playerType"] = "embed";
	reqJson["variables"] = vars;

	HttpResponse res = Request(L"gql.twitch.tv", L"/gql", true, reqJson.dump(),
				   {{"Client-Id", kWebClientId}, {"Content-Type", "application/json"}});

	if (!res.ok()) {
		outError = HttpFailureDetail(res, "GQL playback token");
		return false;
	}

	try {
		auto parsed = json::parse(res.body);
		if (!parsed.contains("data") || !parsed["data"].contains("streamPlaybackAccessToken")) {
			outError = "GQL response missing streamPlaybackAccessToken";
			return false;
		}

		auto tokenData = parsed["data"]["streamPlaybackAccessToken"];
		if (tokenData.is_null()) {
			// Twitch nulls the token for a channel that is not live.
			outOffline = true;
			outError = "channel is not live";
			return false;
		}

		outToken.signature = tokenData.value("signature", "");
		outToken.value = tokenData.value("value", "");
		if (outToken.signature.empty() || outToken.value.empty()) {
			outError = "GQL returned an empty playback token";
			return false;
		}
		return true;
	} catch (const std::exception &e) {
		outError = std::string("GQL parse error: ") + e.what();
		return false;
	}
}

bool TwitchChecker::GetChannelLoginFromId(const std::string &numericUserId, std::string &outLogin)
{
	json reqJson;
	reqJson["query"] = "query($id: ID!) { user(id: $id) { login } }";
	reqJson["variables"]["id"] = numericUserId;

	HttpResponse res = Request(L"gql.twitch.tv", L"/gql", true, reqJson.dump(),
				   {{"Client-Id", kWebClientId}, {"Content-Type", "application/json"}});

	if (!res.ok()) {
		obs_log(LOG_WARNING, "Could not resolve user id %s (%s)", numericUserId.c_str(),
			HttpFailureDetail(res, "GQL user lookup").c_str());
		return false;
	}

	try {
		auto parsed = json::parse(res.body);
		if (parsed.contains("data") && parsed["data"].contains("user") && !parsed["data"]["user"].is_null()) {
			std::string login = parsed["data"]["user"].value("login", "");
			if (!login.empty()) {
				outLogin = login;
				return true;
			}
		}
	} catch (const std::exception &e) {
		obs_log(LOG_WARNING, "Failed to parse GQL user lookup: %s", e.what());
	}

	return false;
}

bool TwitchChecker::DownloadMasterPlaylist(const std::string &channel, const PlaybackAccessToken &token,
					   std::string &outM3u8, bool &outOffline, std::string &outError)
{
	outOffline = false;

	// Both the signature and the token are attacker-influenced strings coming
	// back from the API, so percent-encode them instead of splicing them in.
	std::string pathStr = "/api/channel/hls/" + channel + ".m3u8" + "?sig=" + UrlEncode(token.signature) +
			      "&token=" + UrlEncode(token.value) + "&allow_source=true&fast_bread=true";

	HttpResponse res = Request(L"usher.ttvnw.net", Widen(pathStr), false, "",
				   {{"Referer", "https://player.twitch.tv"}, {"Origin", "https://player.twitch.tv"}});

	if (!res.transportOk) {
		outError = "usher request failed: " + res.error;
		return false;
	}

	// usher answers 404 with a JSON error array for an offline or unknown
	// channel. Reading the status is what keeps this from being reported as
	// "stream truly offline" after every restart.
	if (res.status == 404) {
		outOffline = true;
		outError = "usher: channel not found (404)";
		return false;
	}

	if (!res.ok()) {
		outError = "usher: HTTP " + std::to_string(res.status);
		return false;
	}

	if (!LooksLikePlaylist(res.body)) {
		outError = "usher returned a non-playlist body";
		return false;
	}

	outM3u8 = std::move(res.body);
	return true;
}

TranscodeResult TwitchChecker::CheckChannelLive(const std::string &channelLogin)
{
	TranscodeResult result;

	if (!IsValidChannelLogin(channelLogin)) {
		result.status = TranscodeStatus::Error;
		result.detail = "invalid channel login";
		return result;
	}

	PlaybackAccessToken token;
	bool offline = false;
	std::string error;

	if (!GetPlaybackAccessToken(channelLogin, token, offline, error)) {
		result.status = offline ? TranscodeStatus::Offline : TranscodeStatus::Error;
		result.detail = error;
		return result;
	}

	std::string m3u8;
	if (!DownloadMasterPlaylist(channelLogin, token, m3u8, offline, error)) {
		result.status = offline ? TranscodeStatus::Offline : TranscodeStatus::Error;
		result.detail = error;
		return result;
	}

	auto variants = ParseHlsVariants(m3u8);
	int videoCount = CountVideoVariants(variants);
	result.videoVariants = videoCount;

	obs_log(LOG_INFO, "Playlist for %s: %d video rendition(s), %d total", channelLogin.c_str(), videoCount,
		static_cast<int>(variants.size()));
	for (const auto &v : variants) {
		obs_log(LOG_DEBUG, "  rendition group=%s %dx%d audioOnly=%d", v.groupId.c_str(), v.width, v.height,
			v.isAudioOnly() ? 1 : 0);
	}

	if (videoCount >= 2) {
		result.status = TranscodeStatus::Ok;
	} else if (videoCount == 1) {
		result.status = TranscodeStatus::NoTranscode;
	} else {
		// A playlist with no video rendition means Twitch has accepted the
		// ingest but has not published the manifest yet. That is transient,
		// not "offline", so the caller keeps polling.
		result.status = TranscodeStatus::Error;
		result.detail = "playlist has no video rendition yet";
	}

	return result;
}

ChatSendResult TwitchChecker::SendChatMessage(const std::string &broadcasterId, const std::string &senderId,
					      const std::string &oauthToken, const std::string &message)
{
	ChatSendResult out;

	if (oauthToken.empty() || broadcasterId.empty() || senderId.empty() || message.empty()) {
		out.error = "missing token, broadcaster id, sender id or message";
		return out;
	}

	// Twitch's limit is 500 CHARACTERS, not bytes, so count code points: a
	// byte-based cut would halve an accented or emoji-heavy message for no
	// reason. Cutting mid-sequence would also leave invalid UTF-8, and
	// nlohmann::json::dump() throws on that - aborting the whole check, not
	// just the message.
	std::string text = message;
	{
		size_t chars = 0;
		size_t i = 0;
		while (i < text.size() && chars < kMaxChatMessageLength) {
			// Continuation bytes (10xxxxxx) never start a character.
			if ((static_cast<unsigned char>(text[i]) & 0xC0) != 0x80)
				++chars;
			++i;
			// Absorb the continuation bytes belonging to this character.
			while (i < text.size() && (static_cast<unsigned char>(text[i]) & 0xC0) == 0x80)
				++i;
		}
		if (i < text.size()) {
			obs_log(LOG_WARNING, "Chat message truncated to %zu characters", chars);
			text.resize(i);
		}
	}

	std::string payload;
	try {
		json body;
		body["broadcaster_id"] = broadcasterId;
		body["sender_id"] = senderId;
		body["message"] = text;
		payload = body.dump();
	} catch (const std::exception &e) {
		// A hand-edited config can hold bytes that are not valid UTF-8.
		out.error = std::string("could not encode the message: ") + e.what();
		return out;
	}

	HttpResponse res = Request(L"api.twitch.tv", L"/helix/chat/messages", true, payload,
				   {{"Authorization", "Bearer " + StripOAuthPrefix(oauthToken)},
				    {"Client-Id", kHelixClientId},
				    {"Content-Type", "application/json"}});

	if (!res.transportOk) {
		out.error = "chat request failed: " + res.error;
		return out;
	}

	// Helix answers 200 with is_sent=false and a drop_reason when the message
	// is rejected by channel settings, so a 2xx alone is not success.
	try {
		auto parsed = json::parse(res.body);

		if (!res.ok()) {
			std::string msg = parsed.value("message", "");
			out.error = "Helix HTTP " + std::to_string(res.status) + (msg.empty() ? "" : ": " + msg);
			return out;
		}

		if (parsed.contains("data") && parsed["data"].is_array() && !parsed["data"].empty()) {
			const auto &entry = parsed["data"][0];
			if (entry.value("is_sent", false)) {
				out.sent = true;
				return out;
			}
			std::string reason;
			if (entry.contains("drop_reason") && !entry["drop_reason"].is_null())
				reason = entry["drop_reason"].value("message", entry["drop_reason"].value("code", ""));
			out.error = "message dropped by Twitch" + (reason.empty() ? "" : ": " + reason);
			return out;
		}

		out.error = "unexpected Helix response";
	} catch (const std::exception &e) {
		// Keep the status code: an error page from a proxy is not JSON, and
		// "failed to parse" alone would hide a 401 or a 429.
		out.error = "Helix HTTP " + std::to_string(res.status) + " with an unreadable body (" + e.what() + ")";
	}

	return out;
}

TokenInfo TwitchChecker::ValidateToken(const std::string &oauthToken)
{
	TokenInfo info;

	if (oauthToken.empty()) {
		info.error = "Empty token";
		return info;
	}

	HttpResponse res = Request(L"id.twitch.tv", L"/oauth2/validate", false, "",
				   {{"Authorization", "Bearer " + StripOAuthPrefix(oauthToken)}});

	if (!res.transportOk) {
		info.error = "No response from Twitch (" + res.error + ")";
		return info;
	}

	if (res.status == 401) {
		info.error = "Invalid or expired token";
		return info;
	}

	if (!res.ok()) {
		info.error = "Twitch returned HTTP " + std::to_string(res.status);
		return info;
	}

	try {
		auto parsed = json::parse(res.body);

		info.userId = parsed.value("user_id", "");
		info.login = parsed.value("login", "");
		info.expiresIn = parsed.value("expires_in", 0L);

		if (parsed.contains("scopes") && parsed["scopes"].is_array()) {
			for (const auto &s : parsed["scopes"]) {
				if (s.is_string() && s.get<std::string>() == "user:write:chat")
					info.hasChatScope = true;
			}
		}

		if (info.userId.empty()) {
			info.error = "Token is not tied to a user account";
			return info;
		}

		info.valid = true;
	} catch (const std::exception &e) {
		info.error = std::string("Failed to parse validation response: ") + e.what();
	}

	return info;
}

} // namespace tc
