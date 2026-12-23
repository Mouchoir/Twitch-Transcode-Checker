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

#include <obs-frontend-api.h>
#include <obs-module.h>

#include "channel.hpp"
#include "config.hpp"
#include "http.hpp"
#include "plugin-support.h"
#include "settings-dialog.hpp"
#include "status.hpp"
#include "twitch_checker.hpp"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <mutex>
#include <optional>
#include <string>
#include <thread>

OBS_DECLARE_MODULE()
OBS_MODULE_USE_DEFAULT_LOCALE("obs-transcode-checker", "en-US")

MODULE_EXPORT const char *obs_module_description(void)
{
	return "Keeps an eye on Twitch transcoding and restarts the stream until it is available";
}

namespace {

using namespace std::chrono_literals;

constexpr auto kPollInterval = 5s;
// Settle time between OBS reporting the output stopped and asking it to start
// again, so Twitch sees a clean session boundary.
constexpr auto kPostStopSettle = 2s;
// Delay before the first probe after our own restart. The real wait is governed
// by the much longer restart window; this just avoids a pointless first miss.
constexpr auto kPostRestartDelay = 10s;
// OBS never retries a failed initial connect, so after our own stop the plugin
// has to: the ingest can refuse a reconnect that comes this soon.
constexpr int kRestartConnectTries = 3;
constexpr auto kRestartConnectRetryDelay = 5s;

// ---------------------------------------------------------------------------
// Worker
//
// One thread lives for the whole module lifetime and pulls jobs from a single
// slot. OBS events only post or cancel jobs, so no frontend callback ever joins
// a thread or blocks on the network - that is what used to freeze the OBS UI.
// ---------------------------------------------------------------------------

struct Job {
	tc::ChannelHint hint;
	// Snapshot taken on the UI thread. The worker must never touch the OBS
	// profile config itself: a profile switch destroys that object on the UI
	// thread with no lock, so reading it off-thread is a use-after-free.
	tc::config::Settings cfg;
	// OBS honours the configured stream delay before reporting the output
	// stopped, so the stop wait has to account for it or it expires every time.
	int streamDelaySec = 0;
	bool afterRestart = false;
};

std::thread g_worker;
std::mutex g_jobMutex;
std::condition_variable g_jobCv;
std::optional<Job> g_pendingJob;
bool g_quit = false;

// Bumped to cancel whatever the worker is currently doing.
std::atomic<uint64_t> g_generation{0};

std::atomic<int> g_restartCount{0};

// obs_frontend_streaming_active() is a lagging indicator: it only turns true
// once the RTMP connect succeeds, and only turns false once teardown finishes.
// During a connect it reads "not streaming", and during a user-initiated stop it
// still reads "streaming" for the whole stream-delay flush. Tracking the four
// frontend events gives the real phase.
enum class Phase { Idle, Starting, Active, Stopping };
std::atomic<Phase> g_phase{Phase::Idle};
// Counts STREAMING_STARTING events. A refused connect goes Idle -> Starting ->
// Idle faster than any poll of g_phase, so the worker watches this instead.
std::atomic<uint32_t> g_startSeq{0};

// Set when the plugin itself asked the output to stop. The next
// STREAMING_STOPPING/STOPPED consumes it exactly once, so our own stop is never
// mistaken for the user pressing Stop - no matter how late it arrives.
std::atomic<bool> g_pendingSelfStop{false};

// True when the next STREAMING_STARTED is the result of our own restart, which
// gets a much longer window because Twitch takes a while to republish the
// manifest after a reconnect.
std::atomic<bool> g_expectRestart{false};

std::mutex g_stopMutex;
std::condition_variable g_stopCv;
bool g_streamStopped = false;

bool Cancelled(uint64_t gen)
{
	if (g_generation.load() != gen)
		return true;
	std::lock_guard<std::mutex> lock(g_jobMutex);
	return g_quit;
}

// Interruptible sleep: returns false as soon as this job is cancelled.
bool Nap(uint64_t gen, std::chrono::milliseconds total)
{
	const auto deadline = std::chrono::steady_clock::now() + total;
	while (std::chrono::steady_clock::now() < deadline) {
		if (Cancelled(gen))
			return false;
		auto remaining = deadline - std::chrono::steady_clock::now();
		std::this_thread::sleep_for(std::min<std::chrono::steady_clock::duration>(remaining, 200ms));
	}
	return !Cancelled(gen);
}

// Reads the configured stream delay. Must run on the UI thread: it walks
// main->outputHandler, which the UI thread can replace at any time.
int ReadStreamDelaySec()
{
	int delaySec = 0;
	if (obs_output_t *out = obs_frontend_get_streaming_output()) {
		delaySec = static_cast<int>(obs_output_get_delay(out));
		obs_output_release(out);
	}
	return delaySec;
}

// Waits for OBS to report the output actually stopped, instead of guessing with
// a fixed sleep. Returns false when cancelled or timed out.
bool WaitForStreamStopped(uint64_t gen, std::chrono::seconds timeout)
{
	const auto deadline = std::chrono::steady_clock::now() + timeout;
	std::unique_lock<std::mutex> lock(g_stopMutex);
	while (!g_streamStopped) {
		if (Cancelled(gen))
			return false;
		if (std::chrono::steady_clock::now() >= deadline)
			return false;
		g_stopCv.wait_for(lock, 200ms);
	}
	return true;
}

// Waits until OBS acknowledges a start request with STREAMING_STARTING. Returns
// false when cancelled or when nothing happened before the deadline.
bool WaitForStreamStarting(uint64_t gen, uint32_t seqBefore, std::chrono::seconds timeout)
{
	const auto deadline = std::chrono::steady_clock::now() + timeout;
	while (g_startSeq.load() == seqBefore) {
		if (Cancelled(gen))
			return false;
		if (std::chrono::steady_clock::now() >= deadline)
			return false;
		std::this_thread::sleep_for(100ms);
	}
	return true;
}

// Replaces {n} and {max} in a message template. std::to_string only ever yields
// digits, so no substitution can reintroduce a placeholder and loop forever.
std::string FormatRetryMsg(const std::string &tmpl, int n, int max)
{
	std::string out = tmpl;
	for (size_t pos = out.find("{n}"); pos != std::string::npos; pos = out.find("{n}", pos))
		out.replace(pos, 3, std::to_string(n));
	for (size_t pos = out.find("{max}"); pos != std::string::npos; pos = out.find("{max}", pos))
		out.replace(pos, 5, std::to_string(max));
	return out;
}

void SendChat(tc::TwitchChecker &checker, const tc::config::Settings &cfg, const std::string &senderId,
	      const std::string &broadcasterId, const std::string &message, const char *what)
{
	auto res = checker.SendChatMessage(broadcasterId, senderId, cfg.token, message);
	if (res.sent)
		obs_log(LOG_INFO, "Sent the %s chat message", what);
	else
		obs_log(LOG_WARNING, "Could not send the %s chat message: %s", what, res.error.c_str());
}

// Polls the HLS manifest until it gives a conclusive answer or the window runs
// out. An inconclusive result is NOT "offline" - conflating the two is what made
// the previous version give up after a single restart.
tc::TranscodeResult PollTranscode(uint64_t gen, tc::TwitchChecker &checker, const std::string &channel,
				  std::chrono::seconds window)
{
	const auto deadline = std::chrono::steady_clock::now() + window;
	tc::TranscodeResult last;
	int attempt = 0;

	for (;;) {
		if (Cancelled(gen))
			return last;

		++attempt;
		last = checker.CheckChannelLive(channel);

		if (last.conclusive())
			return last;

		if (std::chrono::steady_clock::now() >= deadline) {
			obs_log(LOG_WARNING, "No conclusive answer after %d attempt(s) over %llds (%s)", attempt,
				static_cast<long long>(window.count()), last.detail.c_str());
			return last;
		}

		obs_log(LOG_INFO, "Manifest not ready yet (%s), retrying in %llds...", last.detail.c_str(),
			static_cast<long long>(kPollInterval.count()));

		if (!Nap(gen, kPollInterval))
			return last;
	}
}

void RunCheck(const Job &job, uint64_t gen)
{
	const tc::config::Settings &cfg = job.cfg;

	tc::Status status;
	status.maxAttempts = cfg.maxRetry;
	status.attempt = g_restartCount.load();
	status.state = tc::State::Waiting;
	tc::StatusSet(status);

	const auto initialDelay = job.afterRestart ? kPostRestartDelay : std::chrono::seconds(cfg.initialDelaySec);
	if (!Nap(gen, initialDelay))
		return;

	std::string channel;
	std::string broadcasterId;
	if (!tc::ResolveChannel(job.hint, channel, broadcasterId) || channel.empty()) {
		obs_log(LOG_ERROR, "Could not determine the Twitch channel; skipping the transcode check");
		tc::StatusSetState(tc::State::Error, "could not determine the Twitch channel");
		return;
	}

	if (Cancelled(gen))
		return;

	status.channel = channel;
	status.state = tc::State::Checking;
	tc::StatusSet(status);

	obs_log(LOG_INFO, "Checking transcoding for channel: %s", channel.c_str());

	tc::TwitchChecker checker;

	// The dialog only stores the sender id once its background validation has
	// finished, so someone who pastes a token and immediately presses OK would
	// otherwise have chat silently disabled forever. Resolve it here instead.
	std::string senderId = cfg.senderId;
	if (!cfg.token.empty() && senderId.empty()) {
		tc::TokenInfo info = checker.ValidateToken(cfg.token);
		if (info.valid && info.hasChatScope) {
			senderId = info.userId;
			obs_log(LOG_INFO, "Resolved the chat sender id from the saved token");
		} else if (!info.valid) {
			obs_log(LOG_WARNING, "The saved chat token is not valid: %s", info.error.c_str());
		} else {
			obs_log(LOG_WARNING, "The saved chat token is missing the user:write:chat scope");
		}
	}

	const bool hasChat = !cfg.token.empty() && !senderId.empty() && !broadcasterId.empty();
	if (!hasChat && (cfg.firstMsgEnabled || cfg.retryMsgEnabled || cfg.successMsgEnabled)) {
		obs_log(LOG_WARNING, "Chat messages are enabled but cannot be sent: %s",
			broadcasterId.empty() ? "the stream key does not expose the broadcaster id"
					      : "no usable token is configured");
	}
	const auto window = std::chrono::seconds(job.afterRestart ? cfg.restartWindowSec : cfg.checkWindowSec);
	tc::TranscodeResult res = PollTranscode(gen, checker, channel, window);

	if (Cancelled(gen))
		return;

	status.videoVariants = res.videoVariants;

	if (res.status == tc::TranscodeStatus::Ok) {
		obs_log(LOG_INFO, "Transcoding is active (%d video qualities)", res.videoVariants);
		status.state = tc::State::Ok;
		tc::StatusSet(status);

		if (hasChat && cfg.successMsgEnabled)
			SendChat(checker, cfg, senderId, broadcasterId, cfg.successMsgText, "success");

		g_restartCount = 0;
		return;
	}

	if (res.status == tc::TranscodeStatus::Offline) {
		obs_log(LOG_WARNING, "Twitch reports the channel as offline (%s)", res.detail.c_str());
		status.state = tc::State::Offline;
		tc::StatusSet(status);
		return;
	}

	if (res.status == tc::TranscodeStatus::Error) {
		obs_log(LOG_ERROR, "Could not determine the transcoding state: %s", res.detail.c_str());
		status.state = tc::State::Error;
		status.detail = res.detail;
		tc::StatusSet(status);
		// Deliberately not resetting g_restartCount: an unknown verdict is no
		// evidence that the retry budget should start over.
		return;
	}

	// ---- Source only: restart ----
	obs_log(LOG_INFO, "Source quality only - no transcoding");

	const int current = g_restartCount.load();
	if (current >= cfg.maxRetry) {
		obs_log(LOG_WARNING, "Restart budget exhausted (%d/%d), giving up for this session", current,
			cfg.maxRetry);
		status.state = tc::State::GaveUp;
		tc::StatusSet(status);
		g_restartCount = 0;
		return;
	}

	// Never start a broadcast the user did not ask for. Phase::Stopping matters
	// as much as Idle here: a user Stop is signalled by STREAMING_STOPPING long
	// before obs_frontend_streaming_active() goes false, and for a delayed
	// output that window is the whole configured delay.
	if (g_phase.load() != Phase::Active) {
		obs_log(LOG_INFO, "Stream is no longer live (phase changed), not restarting");
		g_restartCount = 0;
		return;
	}

	const int attemptNum = current + 1;
	status.attempt = attemptNum;
	status.state = tc::State::NoTranscode;
	tc::StatusSet(status);

	if (hasChat && current == 0 && cfg.firstMsgEnabled)
		SendChat(checker, cfg, senderId, broadcasterId, cfg.firstMsgText, "first-retry");

	if (hasChat && cfg.retryMsgEnabled)
		SendChat(checker, cfg, senderId, broadcasterId, FormatRetryMsg(cfg.retryMsgText, attemptNum, cfg.maxRetry),
			 "retry");

	if (Cancelled(gen))
		return;

	obs_log(LOG_INFO, "Restarting the stream (attempt %d/%d)...", attemptNum, cfg.maxRetry);
	g_restartCount = attemptNum;
	status.state = tc::State::Restarting;
	tc::StatusSet(status);

	{
		std::lock_guard<std::mutex> lock(g_stopMutex);
		g_streamStopped = false;
	}
	// Claim the next STREAMING_STOPPED as ours. It stays claimed until that
	// event actually arrives, however late - a configured stream delay can push
	// teardown minutes out, and mistaking that stop for a user stop would cancel
	// the restart and leave the broadcast down.
	g_pendingSelfStop = true;

	obs_frontend_streaming_stop();

	// We asked OBS to stop, and that request cannot be withdrawn. Giving up on
	// the wait would leave the user off air with nothing to bring them back, so
	// wait generously - the stop is guaranteed to arrive, and the wait is
	// cancellable if the module shuts down or the job is superseded.
	const auto stopBudget = std::chrono::seconds(tc::config::kDefaultStopTimeoutSec + job.streamDelaySec +
						     tc::config::kStopGraceSec);
	if (!WaitForStreamStopped(gen, stopBudget)) {
		if (Cancelled(gen))
			return;

		obs_log(LOG_ERROR,
			"The output never reported a stop after %llds. The stream is down and the plugin cannot "
			"restart it; please start streaming again manually.",
			static_cast<long long>(stopBudget.count()));
		g_restartCount = current;
		status.state = tc::State::Error;
		status.detail = "the output did not stop, restart manually";
		tc::StatusSet(status);
		return;
	}

	if (!Nap(gen, kPostStopSettle))
		return;

	// A manual Start during the settle window leaves the phase at Starting for
	// the whole connect, which obs_frontend_streaming_active() cannot see. Two
	// concurrent starts would race two RTMP connect threads to the ingest.
	if (g_phase.load() != Phase::Idle) {
		obs_log(LOG_INFO, "A stream session is already starting or running, not issuing a second start");
		return;
	}

	g_expectRestart = true;
	for (int tryNum = 1;; ++tryNum) {
		obs_log(LOG_INFO, "Starting the stream again (try %d/%d)", tryNum, kRestartConnectTries);
		const uint32_t seqBefore = g_startSeq.load();
		obs_frontend_streaming_start();

		// obs_frontend_streaming_start() is queued and fire-and-forget: OBS drops
		// it silently when the Settings window or the auto-config wizard is open.
		// Confirm it took.
		if (!WaitForStreamStarting(gen, seqBefore, std::chrono::seconds(tc::config::kStartConfirmSec))) {
			if (Cancelled(gen))
				return;

			// Nothing is coming: stop pretending a post-restart check is pending,
			// or the next unrelated session would be checked with the wrong window.
			g_expectRestart = false;
			g_restartCount = current;
			obs_log(LOG_ERROR,
				"OBS did not act on the restart request (the Settings window or auto-config wizard "
				"may be open). The stream is down; please start streaming again manually.");
			status.state = tc::State::Error;
			status.detail = "OBS refused the restart, start manually";
			tc::StatusSet(status);
			return;
		}

		// Wait for the connect to be decided. Success fires STREAMING_STARTED,
		// which takes over from here; a failure only fires STREAMING_STOPPED.
		while (g_phase.load() == Phase::Starting) {
			if (!Nap(gen, 100ms))
				return;
		}
		if (Cancelled(gen) || g_phase.load() != Phase::Idle)
			return;

		if (tryNum >= kRestartConnectTries)
			break;

		obs_log(LOG_WARNING, "Could not reconnect after the restart, trying again in %llds",
			static_cast<long long>(std::chrono::seconds(kRestartConnectRetryDelay).count()));
		if (!Nap(gen, kRestartConnectRetryDelay))
			return;
		if (g_phase.load() != Phase::Idle) {
			obs_log(LOG_INFO, "A stream session is already starting or running, not issuing a second start");
			return;
		}
	}

	// Same clean-up as above: the next manual start must be a fresh session.
	g_expectRestart = false;
	g_restartCount = current;
	obs_log(LOG_ERROR,
		"Could not reconnect after %d tries. The stream is down; please start streaming again manually.",
		kRestartConnectTries);
	status.state = tc::State::Error;
	status.detail = "could not reconnect after the restart, start manually";
	tc::StatusSet(status);
}

void WorkerLoop()
{
	for (;;) {
		Job job;
		uint64_t gen;
		{
			std::unique_lock<std::mutex> lock(g_jobMutex);
			g_jobCv.wait(lock, [] { return g_quit || g_pendingJob.has_value(); });
			if (g_quit)
				return;
			job = std::move(*g_pendingJob);
			g_pendingJob.reset();
			gen = g_generation.load();
		}

		try {
			RunCheck(job, gen);
		} catch (const std::exception &e) {
			// Never let an exception escape into std::thread: that would
			// call std::terminate and take OBS down with it.
			obs_log(LOG_ERROR, "Transcode check aborted: %s", e.what());
			tc::StatusSetState(tc::State::Error, e.what());
		} catch (...) {
			obs_log(LOG_ERROR, "Transcode check aborted with an unknown exception");
			tc::StatusSetState(tc::State::Error, "unknown error");
		}
	}
}

// The generation is bumped under g_jobMutex, the same lock the worker holds
// while it reads the generation for the job it just took. Bumping it outside
// would let a job adopt the very generation meant to cancel it.
void PostJob(Job job)
{
	{
		std::lock_guard<std::mutex> lock(g_jobMutex);
		g_generation.fetch_add(1);
		g_pendingJob = std::move(job);
	}
	g_jobCv.notify_all();
	g_stopCv.notify_all();
}

void CancelJob()
{
	{
		std::lock_guard<std::mutex> lock(g_jobMutex);
		g_generation.fetch_add(1);
		g_pendingJob.reset();
	}
	g_jobCv.notify_all();
	g_stopCv.notify_all();
}

void OnStreamingStarted()
{
	const bool afterRestart = g_expectRestart.exchange(false);

	if (!tc::config::IsEnabled()) {
		obs_log(LOG_INFO, "Plugin disabled in settings, skipping the check");
		return;
	}

	// A session the plugin did not restart is a fresh start by the user: drop
	// every leftover from a previous cycle, including a retry budget that an
	// abandoned or refused restart could otherwise leak into this session.
	if (!afterRestart) {
		g_pendingSelfStop = false;
		g_restartCount = 0;
	}

	Job job;
	job.hint = tc::GatherChannelHint();
	// Read everything that lives on the UI thread here and hand the worker a
	// copy, so the worker never touches OBS state that can be swapped under it.
	job.cfg = tc::config::Load();
	job.streamDelaySec = ReadStreamDelaySec();
	job.afterRestart = afterRestart;

	obs_log(LOG_INFO, "Streaming started (service: %s, key: %s, linked account: %s)",
		job.hint.serviceId.empty() ? "unknown" : job.hint.serviceId.c_str(), job.hint.hasKey ? "yes" : "no",
		job.hint.profileName.empty() ? "(none)" : job.hint.profileName.c_str());

	if (!tc::IsTwitchTarget(job.hint)) {
		obs_log(LOG_INFO, "This stream does not target Twitch, nothing to check");
		return;
	}

	PostJob(std::move(job));
}

// Called for a stop the plugin did not ask for: the user is done, so cancel any
// pending check and give the next session a fresh retry budget.
void HandleUserStop()
{
	obs_log(LOG_INFO, "Streaming stopped by the user, cancelling any pending check");
	g_expectRestart = false;
	g_restartCount = 0;
	CancelJob();
	tc::StatusSetState(tc::State::Idle, "");
}

// Fires as soon as the user presses Stop, long before the output is actually
// down. Acting here is what keeps the plugin from "hijacking" a stop in progress
// and putting the broadcast back on air.
void OnStreamingStopping()
{
	g_phase = Phase::Stopping;

	// Do not consume g_pendingSelfStop here: STREAMING_STOPPED consumes it, and
	// consuming it twice would misattribute the stop that follows.
	if (g_pendingSelfStop.load())
		return;

	HandleUserStop();
}

void OnStreamingStopped()
{
	g_phase = Phase::Idle;

	{
		std::lock_guard<std::mutex> lock(g_stopMutex);
		g_streamStopped = true;
	}
	g_stopCv.notify_all();

	// Consume our own stop exactly once, however late it arrives.
	if (g_pendingSelfStop.exchange(false))
		return;

	// Already handled at STOPPING; nothing left to do for a user stop.
}

void ShutdownWorker()
{
	{
		std::lock_guard<std::mutex> lock(g_jobMutex);
		if (g_quit)
			return;
		g_quit = true;
		g_generation.fetch_add(1);
		g_pendingJob.reset();
	}
	g_jobCv.notify_all();
	g_stopCv.notify_all();

	// Cancels in-flight HTTP so the worker unblocks immediately instead of
	// keeping the DLL alive for the length of a socket timeout.
	tc::Shutdown();

	// Wait for the settings dialog's background requests too: they run plugin
	// code, so the DLL must not be unloaded while one is still unwinding.
	if (!tc::DrainAsync(5000))
		obs_log(LOG_WARNING, "Background requests did not finish in time");

	if (g_worker.joinable())
		g_worker.join();
}

void OnFrontendEvent(enum obs_frontend_event event, void *)
{
	switch (event) {
	case OBS_FRONTEND_EVENT_STREAMING_STARTING:
		g_phase = Phase::Starting;
		g_startSeq.fetch_add(1);
		break;
	case OBS_FRONTEND_EVENT_STREAMING_STARTED:
		g_phase = Phase::Active;
		OnStreamingStarted();
		break;
	case OBS_FRONTEND_EVENT_STREAMING_STOPPING:
		OnStreamingStopping();
		break;
	case OBS_FRONTEND_EVENT_STREAMING_STOPPED:
		OnStreamingStopped();
		break;
	case OBS_FRONTEND_EVENT_PROFILE_CHANGED:
		// OBS swaps in a brand new config object here, dropping every default
		// this module registered. Without this the plugin silently reads
		// Enabled=false and turns itself off.
		tc::config::InitDefaults();
		obs_log(LOG_INFO, "Profile changed, settings defaults re-applied");
		break;
	case OBS_FRONTEND_EVENT_EXIT:
		// Fires while the frontend is still alive, which is the right moment
		// to stop everything.
		TranscodeSettingsDialog::CloseSingleton();
		ShutdownWorker();
		break;
	default:
		break;
	}
}

void OnToolsMenuClicked(void *)
{
	TranscodeSettingsDialog::ShowSingleton(static_cast<QWidget *>(obs_frontend_get_main_window()));
}

} // namespace

bool obs_module_load(void)
{
	tc::config::InitDefaults();

	g_worker = std::thread(WorkerLoop);

	obs_frontend_add_event_callback(OnFrontendEvent, nullptr);
	obs_frontend_add_tools_menu_item(obs_module_text("TranscodeChecker.MenuItem"), OnToolsMenuClicked, nullptr);

	obs_log(LOG_INFO, "Plugin loaded (version %s)", PLUGIN_VERSION);
	return true;
}

void obs_module_unload(void)
{
	// Unregister first so no event can arrive while we tear down.
	obs_frontend_remove_event_callback(OnFrontendEvent, nullptr);

	ShutdownWorker();

	obs_log(LOG_INFO, "Plugin unloaded");
}
