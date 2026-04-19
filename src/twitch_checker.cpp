#include "twitch_checker.hpp"
#include <windows.h>
#include <winhttp.h>
#include <nlohmann_json/json.hpp>
#include <obs-module.h>
#include <iostream>

#pragma comment(lib, "winhttp.lib")

using json = nlohmann::json;

// Forward declaration of parse function
std::vector<std::string> ParseHlsVariants(const std::string& m3u8Content);

static std::string PerformHttpRequest(
    const std::wstring& host,
    const std::wstring& path,
    bool isPost,
    const std::string& postData,
    const std::wstring& extraHeaders)
{
    HINTERNET hSession = WinHttpOpen(L"OBS Transcode Checker POC/1.0",
                                     WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
                                     WINHTTP_NO_PROXY_NAME,
                                     WINHTTP_NO_PROXY_BYPASS, 0);
    if (!hSession) return "";

    HINTERNET hConnect = WinHttpConnect(hSession, host.c_str(), INTERNET_DEFAULT_HTTPS_PORT, 0);
    if (!hConnect) { WinHttpCloseHandle(hSession); return ""; }

    LPCWSTR verb = isPost ? L"POST" : L"GET";
    HINTERNET hRequest = WinHttpOpenRequest(hConnect, verb, path.c_str(),
                                            NULL, WINHTTP_NO_REFERER,
                                            WINHTTP_DEFAULT_ACCEPT_TYPES,
                                            WINHTTP_FLAG_SECURE);
    if (!hRequest) {
        WinHttpCloseHandle(hConnect);
        WinHttpCloseHandle(hSession);
        return "";
    }

    bool bResults = false;
    if (isPost && !postData.empty()) {
        bResults = WinHttpSendRequest(hRequest,
                                      extraHeaders.empty() ? WINHTTP_NO_ADDITIONAL_HEADERS : extraHeaders.c_str(),
                                      (DWORD)-1,
                                      (LPVOID)postData.c_str(),
                                      (DWORD)postData.size(),
                                      (DWORD)postData.size(), 0);
    } else {
        bResults = WinHttpSendRequest(hRequest,
                                      extraHeaders.empty() ? WINHTTP_NO_ADDITIONAL_HEADERS : extraHeaders.c_str(),
                                      (DWORD)-1, WINHTTP_NO_REQUEST_DATA, 0, 0, 0);
    }

    std::string responseString = "";
    if (bResults) {
        bResults = WinHttpReceiveResponse(hRequest, NULL);
    }

    if (bResults) {
        DWORD dwSize = 0;
        do {
            dwSize = 0;
            if (!WinHttpQueryDataAvailable(hRequest, &dwSize)) {
                break;
            }
            if (dwSize == 0) break;

            char* outBuffer = new char[dwSize + 1];
            ZeroMemory(outBuffer, dwSize + 1);

            DWORD dwDownloaded = 0;
            if (WinHttpReadData(hRequest, (LPVOID)outBuffer, dwSize, &dwDownloaded)) {
                responseString.append(outBuffer, dwDownloaded);
            }
            delete[] outBuffer;
        } while (dwSize > 0);
    }

    WinHttpCloseHandle(hRequest);
    WinHttpCloseHandle(hConnect);
    WinHttpCloseHandle(hSession);

    return responseString;
}

bool TwitchChecker::GetPlaybackAccessToken(const std::string& channel, PlaybackAccessToken& outToken)
{
    // Build GQL Query
    json reqJson;
    reqJson["operationName"] = "PlaybackAccessToken";
    reqJson["extensions"]["persistedQuery"]["version"] = 1;
    reqJson["extensions"]["persistedQuery"]["sha256Hash"] = "0828119ded1c13477966434e15800ff57ddacf13ba1911c129dc2200705b0712"; // Standard hash for live PlaybackAccessToken
    
    json vars;
    vars["isLive"] = true;
    vars["login"] = channel;
    vars["isVod"] = false;
    vars["vodID"] = "";
    vars["playerType"] = "embed";
    reqJson["variables"] = vars;

    std::string postData = reqJson.dump();

    std::wstring host = L"gql.twitch.tv";
    std::wstring path = L"/gql";
    
    // Client-ID from Streamlink/Twitch standard embed
    std::wstring headers = L"Client-Id: kimne78kx3ncx6brgo4mv6wki5h1ko\r\nContent-Type: application/json\r\n";

    std::string resp = PerformHttpRequest(host, path, true, postData, headers);
    if (resp.empty()) {
        blog(LOG_ERROR, "[Transcode-POC] GQL Request failed or empty.");
        return false;
    }

    try {
        auto parsed = json::parse(resp);
        if (parsed.contains("data") && parsed["data"].contains("streamPlaybackAccessToken")) {
            auto tokenData = parsed["data"]["streamPlaybackAccessToken"];
            if (tokenData.is_null()) {
                blog(LOG_ERROR, "[Transcode-POC] Channel might be offline (token is null).");
                return false;
            }
            outToken.signature = tokenData["signature"].get<std::string>();
            outToken.value = tokenData["value"].get<std::string>();
            return true;
        }
    } catch (const std::exception& e) {
        blog(LOG_ERROR, "[Transcode-POC] Failed to parse GQL JSON: %s", e.what());
    }

    return false;
}

bool TwitchChecker::GetChannelLoginFromId(const std::string& numericUserId, std::string& outLogin)
{
    json reqJson;
    reqJson["query"] = "query($id: ID!) { user(id: $id) { login } }";
    reqJson["variables"]["id"] = numericUserId;

    std::string postData = reqJson.dump();

    std::wstring host = L"gql.twitch.tv";
    std::wstring path = L"/gql";
    std::wstring headers = L"Client-Id: kimne78kx3ncx6brgo4mv6wki5h1ko\r\nContent-Type: application/json\r\n";

    std::string resp = PerformHttpRequest(host, path, true, postData, headers);
    if (resp.empty()) {
        blog(LOG_ERROR, "[Transcode-POC] GQL GetChannelLoginFromId failed or empty.");
        return false;
    }

    try {
        auto parsed = json::parse(resp);
        if (parsed.contains("data") && parsed["data"].contains("user") && !parsed["data"]["user"].is_null()) {
            if (parsed["data"]["user"].contains("login")) {
                outLogin = parsed["data"]["user"]["login"].get<std::string>();
                return true;
            }
        }
    } catch (const std::exception& e) {
        blog(LOG_ERROR, "[Transcode-POC] Failed to parse GQL JSON for user ID: %s", e.what());
    }

    return false;
}

bool TwitchChecker::DownloadMasterPlaylist(const std::string& channel, const PlaybackAccessToken& token, std::string& outM3u8)
{
    // Build Usher URL path
    // Format: /api/channel/hls/{channel}.m3u8?sig={sig}&token={token}&allow_source=true&fast_bread=true
    
    // Quick url-encoding for the token string
    auto urlEncode = [](const std::string& value) {
        std::string escaped;
        escaped.reserve(value.length());
        for (char c : value) {
            if (isalnum((unsigned char)c) || c == '-' || c == '_' || c == '.' || c == '~') {
                escaped += c;
            } else {
                char buf[5];
                snprintf(buf, sizeof(buf), "%%%02X", (unsigned char)c);
                escaped += buf;
            }
        }
        return escaped;
    };

    std::string pathStr = "/api/channel/hls/" + channel + ".m3u8"
                        + "?sig=" + token.signature
                        + "&token=" + urlEncode(token.value)
                        + "&allow_source=true&fast_bread=true";

    std::wstring host = L"usher.ttvnw.net";
    std::wstring path(pathStr.begin(), pathStr.end());
    
    std::wstring headers = L"Referer: https://player.twitch.tv\r\nOrigin: https://player.twitch.tv\r\n";

    outM3u8 = PerformHttpRequest(host, path, false, "", headers);
    
    if (outM3u8.empty()) {
        blog(LOG_ERROR, "[Transcode-POC] Usher returned empty response.");
        return false;
    }
    
    return true;
}

TranscodeResult TwitchChecker::CheckChannelLive(const std::string& channelLogin)
{
    PlaybackAccessToken token;
    if (!GetPlaybackAccessToken(channelLogin, token)) {
        return TranscodeResult::FAILED;
    }

    std::string m3u8_text;
    if (!DownloadMasterPlaylist(channelLogin, token, m3u8_text)) {
        return TranscodeResult::FAILED;
    }

    auto variants = ParseHlsVariants(m3u8_text);
    blog(LOG_INFO, "[Transcode-POC] Found %zu video variants.", variants.size());
    for (const auto& v : variants) {
        blog(LOG_INFO, "[Transcode-POC] Variant: %s", v.c_str());
    }

    if (variants.size() >= 2) {
        return TranscodeResult::OK;
    } else if (variants.size() == 1) {
        return TranscodeResult::NO_TRANSCODE;
    }

    return TranscodeResult::FAILED;
}

bool TwitchChecker::SendChatMessage(const std::string& broadcasterId, const std::string& senderId, const std::string& oauthToken, const std::string& message)
{
    if (oauthToken.empty() || broadcasterId.empty() || message.empty() || senderId.empty()) {
        blog(LOG_WARNING, "[Transcode-POC] SendChatMessage: missing token, broadcaster ID, sender ID, or message.");
        return false;
    }

    // Strip "oauth:" prefix if present
    std::string token = oauthToken;
    if (token.rfind("oauth:", 0) == 0) {
        token = token.substr(6);
    }

    // Build JSON body
    json body;
    body["broadcaster_id"] = broadcasterId;
    body["sender_id"] = senderId; // Use the actual token holder's ID
    body["message"] = message;
    std::string postData = body.dump();

    // Build auth headers
    std::wstring headers = L"Authorization: Bearer ";
    // Convert token to wide string
    std::wstring wtoken(token.begin(), token.end());
    headers += wtoken;
    headers += L"\r\nClient-Id: gp762nuuoqcoxypju8c569th9wz7q5\r\nContent-Type: application/json\r\n";

    std::string resp = PerformHttpRequest(L"api.twitch.tv", L"/helix/chat/messages", true, postData, headers);

    if (resp.empty()) {
        blog(LOG_ERROR, "[Transcode-POC] SendChatMessage: Empty response from Helix API.");
        return false;
    }

    blog(LOG_INFO, "[Transcode-POC] SendChatMessage response: %s", resp.c_str());

    try {
        auto parsed = json::parse(resp);
        if (parsed.contains("data")) {
            blog(LOG_INFO, "[Transcode-POC] Chat message sent successfully.");
            return true;
        }
        if (parsed.contains("error")) {
            blog(LOG_ERROR, "[Transcode-POC] Helix error: %s", parsed["message"].get<std::string>().c_str());
        }
    } catch (...) {
        blog(LOG_ERROR, "[Transcode-POC] Failed to parse Helix chat response.");
    }

    return false;
}

bool TwitchChecker::ValidateToken(const std::string& oauthToken, std::vector<std::string>& outScopes, long& outExpiresIn, std::string& outUserId, std::string& outLogin, std::string& outError)
{
    if (oauthToken.empty()) {
        outError = "Empty token";
        return false;
    }

    std::string token = oauthToken;
    if (token.rfind("oauth:", 0) == 0) {
        token = token.substr(6);
    }

    std::wstring headers = L"Authorization: Bearer ";
    std::wstring wtoken(token.begin(), token.end());
    headers += wtoken;
    headers += L"\r\n";

    std::string resp = PerformHttpRequest(L"id.twitch.tv", L"/oauth2/validate", false, "", headers);

    if (resp.empty()) {
        outError = "No response from Twitch";
        return false;
    }

    try {
        auto parsed = json::parse(resp);
        if (parsed.contains("status")) {
            // Error response (e.g. 401)
            if (parsed.contains("message")) outError = parsed["message"].get<std::string>();
            else outError = "Invalid token";
            return false;
        }

        if (parsed.contains("scopes")) {
            for (auto& s : parsed["scopes"]) {
                outScopes.push_back(s.get<std::string>());
            }
        }
        if (parsed.contains("expires_in")) {
            outExpiresIn = parsed["expires_in"].get<long>();
        }
        if (parsed.contains("user_id")) {
            outUserId = parsed["user_id"].get<std::string>();
        }
        if (parsed.contains("login")) {
            outLogin = parsed["login"].get<std::string>();
        }

        return true;
    } catch (...) {
        outError = "Failed to parse validation response";
    }

    return false;
}
