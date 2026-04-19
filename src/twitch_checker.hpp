#pragma once

#include <string>
#include <vector>

enum class TranscodeStatus {
    OK,
    NO_TRANSCODE,
    FAILED
};

// Aliasing for compatibility with plugin-main.cpp
using TranscodeResult = TranscodeStatus;

class TwitchChecker {
public:
    TwitchChecker() = default;
    
    // Resolves a Numeric Twitch User ID to a Channel Login string
    bool GetChannelLoginFromId(const std::string& numericUserId, std::string& outLogin);

    // Checks if the given channel has transcoding active
    TranscodeResult CheckChannelLive(const std::string& channelLogin);

    // Sends a message to a Twitch channel's chat via Helix API
    bool SendChatMessage(const std::string& broadcasterId, const std::string& senderId, const std::string& oauthToken, const std::string& message);

    // Validates an OAuth token and checks for required scopes
    bool ValidateToken(const std::string& oauthToken, std::vector<std::string>& outScopes, long& outExpiresIn, std::string& outUserId, std::string& outLogin, std::string& outError);

private:
    // Structures to hold the access token
    struct PlaybackAccessToken {
        std::string signature;
        std::string value; // The token
    };

    // Does a POST to GQL to get the Playback Access Token
    bool GetPlaybackAccessToken(const std::string& channel, PlaybackAccessToken& outToken);

    // Downloads the master playlist m3u8 using the token and signature
    bool DownloadMasterPlaylist(const std::string& channel, const PlaybackAccessToken& token, std::string& outM3u8);
};
