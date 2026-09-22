/*
Twitch Transcode Checker - HLS parser tests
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

#include "hls_parser.hpp"

#include <cstdio>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>

namespace {

int g_failures = 0;
int g_checks = 0;

#ifndef TEST_FIXTURE_DIR
#define TEST_FIXTURE_DIR "tests/fixtures"
#endif

// Overridable from argv[1] so the binary can be run from anywhere.
std::string g_fixtureDir = TEST_FIXTURE_DIR;

void Check(bool condition, const std::string &what)
{
	++g_checks;
	if (!condition) {
		++g_failures;
		std::cerr << "FAIL: " << what << "\n";
	}
}

template<typename A, typename B> void CheckEq(const A &actual, const B &expected, const std::string &what)
{
	++g_checks;
	if (!(actual == expected)) {
		++g_failures;
		std::cerr << "FAIL: " << what << " (got " << actual << ", expected " << expected << ")\n";
	}
}

std::string LoadFixture(const std::string &name)
{
	const std::string path = g_fixtureDir + "/" + name;
	std::ifstream in(path, std::ios::binary);
	if (!in) {
		std::cerr << "FAIL: cannot open fixture " << path << "\n";
		++g_failures;
		return {};
	}
	std::ostringstream ss;
	ss << in.rdbuf();
	return ss.str();
}

// A real transcoded channel: five video renditions, no audio-only.
void TestTranscoded()
{
	auto variants = tc::ParseHlsVariants(LoadFixture("transcoded.m3u8"));
	CheckEq(variants.size(), size_t(5), "transcoded: variant count");
	CheckEq(tc::CountVideoVariants(variants), 5, "transcoded: video rendition count");
	Check(tc::CountVideoVariants(variants) >= 2, "transcoded: reported as transcoding");
}

// A real non-transcoded channel: source only. This must stay at exactly one, or
// the plugin would never restart anything.
void TestSourceOnly()
{
	auto variants = tc::ParseHlsVariants(LoadFixture("source_only.m3u8"));
	CheckEq(variants.size(), size_t(1), "source_only: variant count");
	CheckEq(tc::CountVideoVariants(variants), 1, "source_only: video rendition count");
	Check(variants[0].isSource(), "source_only: rendition is the chunked source");
	Check(!variants[0].isAudioOnly(), "source_only: source is not audio-only");
}

// The regression that matters: Twitch declares audio_only as TYPE=VIDEO with
// GROUP-ID="audio_only" and no RESOLUTION. Counting raw STREAM-INF entries would
// see two renditions here and wrongly report that transcoding is active.
void TestSourceOnlyWithAudioOnly()
{
	auto variants = tc::ParseHlsVariants(LoadFixture("source_only_with_audio_only.m3u8"));
	CheckEq(variants.size(), size_t(2), "source+audio: raw variant count");
	CheckEq(tc::CountVideoVariants(variants), 1, "source+audio: audio_only must not count as video");
	Check(variants[1].isAudioOnly(), "source+audio: second rendition detected as audio-only");
}

void TestTranscodedWithAudioOnly()
{
	auto variants = tc::ParseHlsVariants(LoadFixture("transcoded_with_audio_only.m3u8"));
	CheckEq(variants.size(), size_t(6), "transcoded+audio: raw variant count");
	CheckEq(tc::CountVideoVariants(variants), 5, "transcoded+audio: video rendition count");
}

// usher answers an offline channel with a JSON array, not a playlist. Treating
// that as an empty playlist is what produced "stream truly offline" after a
// restart, so the shape check has to reject it.
void TestNonPlaylistBodies()
{
	const std::string offline = LoadFixture("usher_offline.json");
	Check(!tc::LooksLikePlaylist(offline), "usher error body is not a playlist");
	CheckEq(tc::ParseHlsVariants(offline).size(), size_t(0), "usher error body yields no variants");

	Check(!tc::LooksLikePlaylist(""), "empty body is not a playlist");
	Check(tc::LooksLikePlaylist("#EXTM3U\n"), "minimal playlist is recognised");
	Check(tc::LooksLikePlaylist("\xEF\xBB\xBF#EXTM3U\n"), "playlist with a BOM is recognised");
	Check(tc::LooksLikePlaylist("\n  #EXTM3U\n"), "playlist with leading whitespace is recognised");
}

void TestAttributeParsing()
{
	// CODECS contains a comma inside quotes; splitting naively would corrupt
	// every attribute after it.
	const std::string doc = "#EXTM3U\n"
				"#EXT-X-STREAM-INF:BANDWIDTH=1234,RESOLUTION=1920x1080,"
				"CODECS=\"avc1.64002A,mp4a.40.2\",VIDEO=\"chunked\",FRAME-RATE=60.000\n"
				"https://example.net/a.m3u8\n";
	auto variants = tc::ParseHlsVariants(doc);
	CheckEq(variants.size(), size_t(1), "attrs: one variant");
	CheckEq(variants[0].groupId, std::string("chunked"), "attrs: VIDEO parsed past the quoted comma");
	CheckEq(variants[0].width, 1920, "attrs: width");
	CheckEq(variants[0].height, 1080, "attrs: height");
	CheckEq(variants[0].bandwidth, 1234LL, "attrs: bandwidth");
	CheckEq(variants[0].uri, std::string("https://example.net/a.m3u8"), "attrs: uri");
}

void TestMalformedInput()
{
	// A descriptor with no URI must not swallow the next one.
	const std::string twoDescriptors = "#EXTM3U\n"
					   "#EXT-X-STREAM-INF:BANDWIDTH=1,RESOLUTION=100x100,VIDEO=\"a\"\n"
					   "#EXT-X-STREAM-INF:BANDWIDTH=2,RESOLUTION=200x200,VIDEO=\"b\"\n"
					   "https://example.net/b.m3u8\n";
	auto variants = tc::ParseHlsVariants(twoDescriptors);
	CheckEq(variants.size(), size_t(1), "malformed: dangling descriptor dropped");
	CheckEq(variants[0].groupId, std::string("b"), "malformed: newer descriptor wins");

	// Comments between the descriptor and the URI are legal.
	const std::string withComment = "#EXTM3U\n"
					"#EXT-X-STREAM-INF:BANDWIDTH=1,RESOLUTION=100x100,VIDEO=\"a\"\n"
					"#EXT-X-SOMETHING:1\n"
					"https://example.net/a.m3u8\n";
	auto v2 = tc::ParseHlsVariants(withComment);
	CheckEq(v2.size(), size_t(1), "malformed: comment before the URI is skipped");
	CheckEq(v2[0].uri, std::string("https://example.net/a.m3u8"), "malformed: uri still captured");

	// CRLF line endings.
	const std::string crlf = "#EXTM3U\r\n"
				 "#EXT-X-STREAM-INF:BANDWIDTH=1,RESOLUTION=100x100,VIDEO=\"a\"\r\n"
				 "https://example.net/a.m3u8\r\n";
	auto v3 = tc::ParseHlsVariants(crlf);
	CheckEq(v3.size(), size_t(1), "malformed: CRLF handled");
	CheckEq(v3[0].uri, std::string("https://example.net/a.m3u8"), "malformed: CRLF uri trimmed");

	// Only media tags, no stream info.
	const std::string mediaOnly = "#EXTM3U\n#EXT-X-MEDIA:TYPE=VIDEO,GROUP-ID=\"chunked\"\n";
	CheckEq(tc::ParseHlsVariants(mediaOnly).size(), size_t(0), "malformed: media-only yields nothing");
}

} // namespace

int main(int argc, char **argv)
{
	if (argc > 1)
		g_fixtureDir = argv[1];

	TestTranscoded();
	TestSourceOnly();
	TestSourceOnlyWithAudioOnly();
	TestTranscodedWithAudioOnly();
	TestNonPlaylistBodies();
	TestAttributeParsing();
	TestMalformedInput();

	if (g_failures == 0) {
		std::cout << "All " << g_checks << " checks passed.\n";
		return 0;
	}
	std::cerr << g_failures << " of " << g_checks << " checks failed.\n";
	return 1;
}
