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

#include "status.hpp"

#include <mutex>

namespace tc {

namespace {
std::mutex g_mutex;
Status g_status;
} // namespace

Status StatusGet()
{
	std::lock_guard<std::mutex> lock(g_mutex);
	return g_status;
}

void StatusSet(const Status &s)
{
	std::lock_guard<std::mutex> lock(g_mutex);
	g_status = s;
}

void StatusSetState(State state, const std::string &detail)
{
	std::lock_guard<std::mutex> lock(g_mutex);
	g_status.state = state;
	g_status.detail = detail;
}

std::string StatusSummary()
{
	Status s = StatusGet();

	std::string channel = s.channel.empty() ? std::string() : (" [" + s.channel + "]");

	switch (s.state) {
	case State::Idle:
		return "Idle - nothing checked yet this session.";
	case State::Waiting:
		return "Stream started, waiting before the first check..." + channel;
	case State::Checking:
		return "Checking the HLS manifest..." + channel;
	case State::Restarting:
		return "Restarting the stream (attempt " + std::to_string(s.attempt) + "/" +
		       std::to_string(s.maxAttempts) + ")..." + channel;
	case State::Ok:
		return "Transcoding active - " + std::to_string(s.videoVariants) + " video qualities." + channel;
	case State::NoTranscode:
		return "Source quality only - a restart was triggered." + channel;
	case State::Offline:
		return "Channel is not live on Twitch." + channel;
	case State::Error:
		return "Check failed: " + (s.detail.empty() ? std::string("network or API error") : s.detail) + channel;
	case State::GaveUp:
		return "Gave up after " + std::to_string(s.maxAttempts) + " restarts." + channel;
	}
	return "Idle.";
}

} // namespace tc
