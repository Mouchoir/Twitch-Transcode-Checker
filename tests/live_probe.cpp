/*
Twitch Transcode Checker - live probe

Runs the plugin's real Twitch code path (WinHTTP + GQL + usher + HLS parser)
outside OBS, so an API change on Twitch's side shows up without going live.

  live_probe <login or numeric user id> [...]

Exit code 0 when every argument got an answer from Twitch (ok, source only or
offline), 1 when at least one ended in an error.
*/

#include "http.hpp"
#include "twitch_checker.hpp"

#include <cstdarg>
#include <cstdio>
#include <string>

// Stand-ins for plugin-support.c, which needs libobs to link.
extern "C" {
const char *PLUGIN_NAME = "live_probe";
const char *PLUGIN_VERSION = "probe";

void obs_log(int, const char *format, ...)
{
	va_list args;
	va_start(args, format);
	std::printf("    ");
	std::vprintf(format, args);
	std::printf("\n");
	va_end(args);
}
}

int main(int argc, char **argv)
{
	if (argc < 2) {
		std::printf("usage: live_probe <login or numeric user id> [...]\n");
		return 2;
	}

	tc::TwitchChecker checker;
	int errors = 0;

	for (int i = 1; i < argc; ++i) {
		std::string login = argv[i];

		// A numeric argument goes through the same id -> login lookup the plugin
		// does with the id found in the stream key.
		if (login.find_first_not_of("0123456789") == std::string::npos) {
			std::string resolved;
			if (!checker.GetChannelLoginFromId(login, resolved)) {
				std::printf("%s: ERROR could not resolve the user id\n", argv[i]);
				++errors;
				continue;
			}
			login = resolved;
		}

		tc::TranscodeResult res = checker.CheckChannelLive(login);
		const char *verdict = "ERROR";
		switch (res.status) {
		case tc::TranscodeStatus::Ok:
			verdict = "TRANSCODED";
			break;
		case tc::TranscodeStatus::NoTranscode:
			verdict = "SOURCE ONLY";
			break;
		case tc::TranscodeStatus::Offline:
			verdict = "OFFLINE";
			break;
		case tc::TranscodeStatus::Error:
			++errors;
			break;
		}
		std::printf("%s: %s (video renditions: %d) %s\n", login.c_str(), verdict, res.videoVariants,
			    res.detail.c_str());
	}

	tc::Shutdown();
	return errors ? 1 : 0;
}
