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

#include "http.hpp"

#include <windows.h>
#include <winhttp.h>

#include <chrono>
#include <condition_variable>
#include <memory>
#include <mutex>
#include <set>

namespace tc {

namespace {

// Nothing here may block for more than a few seconds: some callers used to run
// on the OBS UI thread, and even on a worker thread an unbounded stall keeps the
// DLL pinned during shutdown.
constexpr DWORD kResolveTimeoutMs = 5000;
constexpr DWORD kConnectTimeoutMs = 5000;
constexpr DWORD kSendTimeoutMs = 10000;
constexpr DWORD kReceiveTimeoutMs = 10000;

std::mutex g_mutex;
std::condition_variable g_asyncCv;
bool g_shutdown = false;
int g_asyncCount = 0;

// The session is shared through a shared_ptr so an in-flight Request keeps it
// alive: Shutdown() only drops the global reference, and the handle is closed
// by whichever thread releases the last one. Closing it out from under a thread
// that is about to call WinHttpConnect would be a use-after-free.
struct Session {
	HINTERNET h = nullptr;
	explicit Session(HINTERNET handle) : h(handle) {}
	Session(const Session &) = delete;
	Session &operator=(const Session &) = delete;
	~Session()
	{
		if (h)
			WinHttpCloseHandle(h);
	}
};

std::shared_ptr<Session> g_session;

// Request handles currently in flight. Shutdown() closes them so blocked
// WinHttp* calls return immediately.
std::set<HINTERNET> g_activeRequests;

struct RequestHandle {
	HINTERNET h = nullptr;
	bool registered = false;

	explicit RequestHandle(HINTERNET handle) : h(handle) {}
	RequestHandle(const RequestHandle &) = delete;
	RequestHandle &operator=(const RequestHandle &) = delete;

	~RequestHandle()
	{
		if (!h)
			return;

		// Close unless Shutdown() already took ownership of this handle. A
		// handle that was never registered is still ours, so it must be closed
		// here - otherwise the early return on shutdown leaks it.
		bool close = true;
		{
			std::lock_guard<std::mutex> lock(g_mutex);
			if (registered)
				close = g_activeRequests.erase(h) > 0;
		}
		if (close)
			WinHttpCloseHandle(h);
	}
};

struct ConnectHandle {
	HINTERNET h = nullptr;

	explicit ConnectHandle(HINTERNET handle) : h(handle) {}
	ConnectHandle(const ConnectHandle &) = delete;
	ConnectHandle &operator=(const ConnectHandle &) = delete;

	~ConnectHandle()
	{
		if (h)
			WinHttpCloseHandle(h);
	}
};

std::string LastErrorText(const char *stage)
{
	DWORD code = GetLastError();
	char buf[128];
	snprintf(buf, sizeof(buf), "%s failed (win32 %lu)", stage, static_cast<unsigned long>(code));
	return buf;
}

// Returns the shared session, creating it on first use. The caller holds a
// reference for the whole request, so Shutdown() cannot pull it away mid-call.
std::shared_ptr<Session> AcquireSession()
{
	std::lock_guard<std::mutex> lock(g_mutex);
	if (g_shutdown)
		return nullptr;
	if (g_session)
		return g_session;

	// WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY is only valid from Windows 8.1 on;
	// on anything older WinHttpOpen fails and we fall back rather than losing
	// networking entirely.
	HINTERNET h = WinHttpOpen(L"obs-transcode-checker/2.0", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
				  WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
	if (!h) {
		h = WinHttpOpen(L"obs-transcode-checker/2.0", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, WINHTTP_NO_PROXY_NAME,
				WINHTTP_NO_PROXY_BYPASS, 0);
	}
	if (!h)
		return nullptr;

	WinHttpSetTimeouts(h, kResolveTimeoutMs, kConnectTimeoutMs, kSendTimeoutMs, kReceiveTimeoutMs);

	// Let WinHTTP negotiate and transparently inflate compressed responses.
	// Unsupported before Windows 8.1, where the call simply fails harmlessly.
	DWORD decompression = WINHTTP_DECOMPRESSION_FLAG_ALL;
	WinHttpSetOption(h, WINHTTP_OPTION_DECOMPRESSION, &decompression, sizeof(decompression));

	g_session = std::make_shared<Session>(h);
	return g_session;
}

bool HeaderValueIsSafe(const std::string &value)
{
	for (unsigned char c : value) {
		if (c == '\r' || c == '\n' || c == '\0')
			return false;
	}
	return true;
}

// Builds the CRLF-separated header block WinHTTP expects, rejecting any value
// that would let a caller inject extra headers.
bool BuildHeaderBlock(const Headers &headers, std::wstring &out)
{
	std::string block;
	for (const auto &h : headers) {
		if (!HeaderValueIsSafe(h.first) || !HeaderValueIsSafe(h.second))
			return false;
		block += h.first;
		block += ": ";
		block += h.second;
		block += "\r\n";
	}
	out = Widen(block);
	return true;
}

} // namespace

std::wstring Widen(const std::string &utf8)
{
	if (utf8.empty())
		return std::wstring();

	int needed = MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), nullptr, 0);
	if (needed <= 0)
		return std::wstring();

	std::wstring out(static_cast<size_t>(needed), L'\0');
	MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), out.data(), needed);
	return out;
}

std::string UrlEncode(const std::string &value)
{
	static const char *hex = "0123456789ABCDEF";
	std::string escaped;
	escaped.reserve(value.size());
	for (unsigned char c : value) {
		if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' ||
		    c == '_' || c == '.' || c == '~') {
			escaped += static_cast<char>(c);
		} else {
			escaped += '%';
			escaped += hex[c >> 4];
			escaped += hex[c & 0x0F];
		}
	}
	return escaped;
}

HttpResponse Request(const std::wstring &host, const std::wstring &path, bool isPost, const std::string &postData,
		     const Headers &headers)
{
	HttpResponse res;

	std::wstring headerBlock;
	if (!BuildHeaderBlock(headers, headerBlock)) {
		res.error = "refusing to send a header containing CR/LF";
		return res;
	}

	std::shared_ptr<Session> session = AcquireSession();
	if (!session) {
		res.error = "HTTP session unavailable";
		return res;
	}

	ConnectHandle connect(WinHttpConnect(session->h, host.c_str(), INTERNET_DEFAULT_HTTPS_PORT, 0));
	if (!connect.h) {
		res.error = LastErrorText("WinHttpConnect");
		return res;
	}

	RequestHandle request(WinHttpOpenRequest(connect.h, isPost ? L"POST" : L"GET", path.c_str(), nullptr,
						WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES,
						WINHTTP_FLAG_SECURE));
	if (!request.h) {
		res.error = LastErrorText("WinHttpOpenRequest");
		return res;
	}

	{
		std::lock_guard<std::mutex> lock(g_mutex);
		if (g_shutdown) {
			res.error = "shutting down";
			return res; // RequestHandle closes it: never registered, still ours
		}
		g_activeRequests.insert(request.h);
		request.registered = true;
	}

	LPCWSTR headerPtr = headerBlock.empty() ? WINHTTP_NO_ADDITIONAL_HEADERS : headerBlock.c_str();
	DWORD headerLen = headerBlock.empty() ? 0 : static_cast<DWORD>(-1);

	BOOL sent;
	if (isPost) {
		sent = WinHttpSendRequest(request.h, headerPtr, headerLen,
					  postData.empty() ? WINHTTP_NO_REQUEST_DATA
							   : const_cast<char *>(postData.data()),
					  static_cast<DWORD>(postData.size()), static_cast<DWORD>(postData.size()), 0);
	} else {
		sent = WinHttpSendRequest(request.h, headerPtr, headerLen, WINHTTP_NO_REQUEST_DATA, 0, 0, 0);
	}

	if (!sent) {
		res.error = LastErrorText("WinHttpSendRequest");
		return res;
	}

	if (!WinHttpReceiveResponse(request.h, nullptr)) {
		res.error = LastErrorText("WinHttpReceiveResponse");
		return res;
	}

	// The whole point of this layer: always know the status code, so callers
	// can tell "channel offline" (404) from "rate limited" (429) from success.
	DWORD statusCode = 0;
	DWORD statusSize = sizeof(statusCode);
	if (!WinHttpQueryHeaders(request.h, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
				 WINHTTP_HEADER_NAME_BY_INDEX, &statusCode, &statusSize, WINHTTP_NO_HEADER_INDEX)) {
		res.error = LastErrorText("WinHttpQueryHeaders");
		return res;
	}

	std::string body;
	std::string chunk;
	for (;;) {
		DWORD available = 0;
		if (!WinHttpQueryDataAvailable(request.h, &available)) {
			res.error = LastErrorText("WinHttpQueryDataAvailable");
			return res;
		}
		if (available == 0)
			break;

		chunk.resize(available);
		DWORD read = 0;
		if (!WinHttpReadData(request.h, chunk.data(), available, &read)) {
			// A partial body is not a body: report the failure instead of
			// silently handing back a truncated document.
			res.error = LastErrorText("WinHttpReadData");
			return res;
		}
		if (read == 0)
			break;
		body.append(chunk.data(), read);
	}

	res.transportOk = true;
	res.status = statusCode;
	res.body = std::move(body);
	return res;
}

void Shutdown()
{
	std::shared_ptr<Session> session;
	std::set<HINTERNET> active;

	{
		std::lock_guard<std::mutex> lock(g_mutex);
		g_shutdown = true;
		// Take ownership of every in-flight handle: emptying the registry tells
		// the RequestHandle destructors not to close them a second time.
		active.swap(g_activeRequests);
		// Drop the global reference. Any request still running holds its own,
		// so the session handle survives until that request is finished.
		session.swap(g_session);
	}

	// Closing an in-flight request handle makes the blocked WinHttp* call in the
	// worker thread fail immediately, so nothing keeps running into a freed DLL.
	for (HINTERNET h : active)
		WinHttpCloseHandle(h);

	// session goes out of scope here and closes the handle only if no request
	// still holds a reference.
}

AsyncScope::AsyncScope()
{
	std::lock_guard<std::mutex> lock(g_mutex);
	++g_asyncCount;
}

AsyncScope::~AsyncScope()
{
	{
		std::lock_guard<std::mutex> lock(g_mutex);
		--g_asyncCount;
	}
	g_asyncCv.notify_all();
}

bool IsShuttingDown()
{
	std::lock_guard<std::mutex> lock(g_mutex);
	return g_shutdown;
}

bool DrainAsync(unsigned timeoutMs)
{
	std::unique_lock<std::mutex> lock(g_mutex);
	return g_asyncCv.wait_for(lock, std::chrono::milliseconds(timeoutMs), [] { return g_asyncCount == 0; });
}

} // namespace tc
