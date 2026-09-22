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

struct HlsVariant {
	std::string groupId; // VIDEO="..."
	std::string uri;
	int width = 0;
	int height = 0;
	long long bandwidth = 0;

	// Twitch declares its audio-only rendition as
	//   #EXT-X-MEDIA:TYPE=VIDEO,GROUP-ID="audio_only"
	// with a STREAM-INF carrying no RESOLUTION, so a TYPE=AUDIO filter never
	// matches it. Detect it by group id and by the absence of a resolution.
	bool isAudioOnly() const { return groupId == "audio_only" || (width == 0 && height == 0); }

	bool isSource() const { return groupId == "chunked"; }
};

// Parses a Twitch/HLS master playlist. Returns every #EXT-X-STREAM-INF that is
// followed by a URI line, audio-only renditions included - filtering is the
// caller's decision.
std::vector<HlsVariant> ParseHlsVariants(const std::string &m3u8Content);

// Number of renditions that actually carry video. This is what decides whether
// transcoding is active: >= 2 means Twitch is producing alternative qualities.
int CountVideoVariants(const std::vector<HlsVariant> &variants);

// True when the document looks like an HLS playlist at all, as opposed to the
// JSON error array usher returns for an offline or unknown channel.
bool LooksLikePlaylist(const std::string &body);

} // namespace tc
