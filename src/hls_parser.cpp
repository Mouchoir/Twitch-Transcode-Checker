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

#include "hls_parser.hpp"

#include <cstdlib>
#include <sstream>

namespace tc {

namespace {

constexpr const char *kStreamInf = "#EXT-X-STREAM-INF:";

void TrimEol(std::string &line)
{
	while (!line.empty() && (line.back() == '\r' || line.back() == '\n'))
		line.pop_back();
}

std::string Unquote(std::string v)
{
	if (v.size() >= 2 && v.front() == '"' && v.back() == '"')
		return v.substr(1, v.size() - 2);
	return v;
}

// Splits an EXT-X-STREAM-INF attribute list on commas that are not inside a
// quoted string - CODECS="avc1.64002A,mp4a.40.2" must stay a single attribute.
std::vector<std::string> SplitAttributes(const std::string &attrs)
{
	std::vector<std::string> out;
	std::string current;
	bool inQuotes = false;

	for (char c : attrs) {
		if (c == '"') {
			inQuotes = !inQuotes;
			current += c;
		} else if (c == ',' && !inQuotes) {
			out.push_back(current);
			current.clear();
		} else {
			current += c;
		}
	}
	if (!current.empty())
		out.push_back(current);
	return out;
}

void ApplyAttributes(const std::string &attrs, HlsVariant &variant)
{
	for (const auto &attr : SplitAttributes(attrs)) {
		size_t eq = attr.find('=');
		if (eq == std::string::npos)
			continue;

		std::string key = attr.substr(0, eq);
		std::string value = Unquote(attr.substr(eq + 1));

		// Keys can carry leading whitespace after a comma.
		size_t first = key.find_first_not_of(" \t");
		if (first == std::string::npos)
			continue;
		key = key.substr(first);

		if (key == "VIDEO") {
			variant.groupId = value;
		} else if (key == "BANDWIDTH") {
			variant.bandwidth = std::strtoll(value.c_str(), nullptr, 10);
		} else if (key == "RESOLUTION") {
			size_t x = value.find('x');
			if (x != std::string::npos) {
				variant.width = std::atoi(value.substr(0, x).c_str());
				variant.height = std::atoi(value.substr(x + 1).c_str());
			}
		}
	}
}

} // namespace

std::vector<HlsVariant> ParseHlsVariants(const std::string &m3u8Content)
{
	std::vector<HlsVariant> variants;
	std::istringstream stream(m3u8Content);
	std::string line;

	bool pendingVariant = false;
	HlsVariant pending;

	while (std::getline(stream, line)) {
		TrimEol(line);

		if (line.rfind(kStreamInf, 0) == 0) {
			// A second STREAM-INF before a URI means the previous one was
			// malformed; drop it and keep the newer descriptor.
			pending = HlsVariant();
			ApplyAttributes(line.substr(std::char_traits<char>::length(kStreamInf)), pending);
			pendingVariant = true;
			continue;
		}

		if (line.empty())
			continue;

		// Comments and tags between the descriptor and the URI are legal and
		// must not cancel the pending variant.
		if (line[0] == '#')
			continue;

		if (pendingVariant) {
			pending.uri = line;
			variants.push_back(pending);
			pending = HlsVariant();
			pendingVariant = false;
		}
	}

	return variants;
}

int CountVideoVariants(const std::vector<HlsVariant> &variants)
{
	int count = 0;
	for (const auto &v : variants) {
		if (!v.isAudioOnly())
			++count;
	}
	return count;
}

bool LooksLikePlaylist(const std::string &body)
{
	// Skip a UTF-8 BOM and any leading whitespace before deciding.
	size_t i = 0;
	if (body.size() >= 3 && static_cast<unsigned char>(body[0]) == 0xEF &&
	    static_cast<unsigned char>(body[1]) == 0xBB && static_cast<unsigned char>(body[2]) == 0xBF)
		i = 3;
	while (i < body.size() && (body[i] == ' ' || body[i] == '\r' || body[i] == '\n' || body[i] == '\t'))
		++i;

	return body.compare(i, 7, "#EXTM3U") == 0;
}

} // namespace tc
