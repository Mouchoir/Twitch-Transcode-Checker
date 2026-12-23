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
#include <utility>
#include <vector>

namespace tc {

// A header as a (name, value) pair. Values are validated before being sent:
// a value containing CR or LF is rejected, which makes header injection through
// the user-pasted OAuth token impossible.
using Header = std::pair<std::string, std::string>;
using Headers = std::vector<Header>;

struct HttpResponse {
	// True when the request completed at the transport level. False means DNS,
	// connect, TLS or timeout failure - `status` is then meaningless.
	bool transportOk = false;
	// The HTTP status code. Always queried, never assumed.
	unsigned long status = 0;
	std::string body;
	// Human-readable transport error, empty when transportOk is true.
	std::string error;

	bool ok() const { return transportOk && status >= 200 && status < 300; }
};

// Performs a synchronous HTTPS request. Never blocks longer than roughly
// 30 seconds thanks to the timeouts installed on the shared session.
HttpResponse Request(const std::wstring &host, const std::wstring &path, bool isPost,
		     const std::string &postData, const Headers &headers);

// Aborts every in-flight request and releases the shared session. Called during
// teardown so worker threads unblock immediately instead of keeping the DLL
// alive. Requests issued afterwards fail cleanly.
void Shutdown();

// RAII marker for a background task that executes plugin code. Teardown drains
// these before the module can be unloaded, so no detached thread is left
// running inside an unmapped DLL image.
class AsyncScope {
public:
	AsyncScope();
	~AsyncScope();
	AsyncScope(const AsyncScope &) = delete;
	AsyncScope &operator=(const AsyncScope &) = delete;
};

// True once Shutdown() has been called. Background tasks check this before
// posting anything back to the Qt event loop.
bool IsShuttingDown();

// Waits for every AsyncScope to finish. Returns false if the timeout expired
// with work still outstanding.
bool DrainAsync(unsigned timeoutMs);

// Converts UTF-8 to UTF-16 properly, instead of the sign-extending
// std::wstring(s.begin(), s.end()) idiom.
std::wstring Widen(const std::string &utf8);

// Percent-encodes everything outside the RFC 3986 unreserved set.
std::string UrlEncode(const std::string &value);

} // namespace tc
