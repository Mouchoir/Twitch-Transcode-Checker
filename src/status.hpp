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

enum class State {
	Idle,
	Waiting,     // counting down before the first probe
	Checking,    // polling the HLS manifest
	Restarting,  // stop/start cycle in progress
	Ok,          // transcoding present
	NoTranscode, // source only, a restart was or will be issued
	Offline,     // Twitch says the channel is not live
	Error,       // network or API failure, verdict unknown
	GaveUp,      // retry budget exhausted
};

struct Status {
	State state = State::Idle;
	int attempt = 0;
	int maxAttempts = 0;
	int videoVariants = 0;
	std::string channel;
	std::string detail;
};

// Both are safe to call from any thread.
Status StatusGet();
void StatusSet(const Status &s);
void StatusSetState(State state, const std::string &detail);

// Short human-readable line for the settings dialog.
std::string StatusSummary();

} // namespace tc
