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

#include "settings-dialog.hpp"

#include "channel.hpp"
#include "config.hpp"
#include "http.hpp"
#include "plugin-support.h"
#include "status.hpp"
#include "twitch_checker.hpp"

#include <QApplication>
#include <QCheckBox>
#include <QDesktopServices>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPointer>
#include <QPushButton>
#include <QSpinBox>
#include <QTimer>
#include <QUrl>
#include <QVBoxLayout>

#include <obs-frontend-api.h>
#include <obs-module.h>

#include <thread>
#include <utility>

namespace {

QPointer<TranscodeSettingsDialog> g_instance;

QString Tr(const char *key)
{
	return QString::fromUtf8(obs_module_text(key));
}

// Runs `work` on a detached thread and delivers `done` back on the GUI thread,
// but only while `alive` is still set. Both the flag check and `done` run on the
// GUI thread, so there is no race with the dialog being destroyed.
template<typename Result, typename Work, typename Done>
void RunAsync(std::shared_ptr<std::atomic<bool>> alive, Work work, Done done)
{
	// The scope is entered HERE, on the calling thread, not inside the new
	// thread: otherwise DrainAsync could observe a zero count and return before
	// the thread had even started running.
	auto scope = std::make_shared<tc::AsyncScope>();

	std::thread([alive = std::move(alive), work = std::move(work), done = std::move(done),
		     scope = std::move(scope)]() mutable {
		Result result;
		try {
			result = work();
		} catch (const std::exception &e) {
			// An escaping exception would call std::terminate and take OBS
			// down, exactly as the worker thread guards against.
			obs_log(LOG_ERROR, "Background request failed: %s", e.what());
			return;
		} catch (...) {
			obs_log(LOG_ERROR, "Background request failed with an unknown exception");
			return;
		}

		// Do not hand a callback to the Qt event loop during teardown: the
		// lambda's code lives in this DLL and would be invoked after unload.
		if (tc::IsShuttingDown())
			return;

		QMetaObject::invokeMethod(
			qApp,
			[alive = std::move(alive), done = std::move(done), result = std::move(result)]() mutable {
				if (!alive->load())
					return;
				done(std::move(result));
			},
			Qt::QueuedConnection);
	}).detach();
}

struct CheckOutcome {
	bool resolved = false;
	QString channel;
	tc::TranscodeResult result;
};

struct ChatOutcome {
	bool sent = false;
	bool noBroadcaster = false;
	QString error;
};

} // namespace

void TranscodeSettingsDialog::ShowSingleton(QWidget *parent)
{
	if (g_instance) {
		g_instance->show();
		g_instance->raise();
		g_instance->activateWindow();
		return;
	}

	auto *dialog = new TranscodeSettingsDialog(parent);
	dialog->setAttribute(Qt::WA_DeleteOnClose);
	g_instance = dialog;
	dialog->show();
}

void TranscodeSettingsDialog::CloseSingleton()
{
	if (g_instance)
		g_instance->close();
}

TranscodeSettingsDialog::TranscodeSettingsDialog(QWidget *parent)
	: QDialog(parent),
	  m_alive(std::make_shared<std::atomic<bool>>(true))
{
	buildUi();
}

TranscodeSettingsDialog::~TranscodeSettingsDialog()
{
	// Any in-flight background request will find this false and drop its result
	// instead of touching a destroyed dialog.
	m_alive->store(false);
	if (g_instance == this)
		g_instance.clear();
}

void TranscodeSettingsDialog::buildUi()
{
	setWindowTitle(Tr("TranscodeChecker.Title"));
	setMinimumWidth(560);
	setWindowFlags(windowFlags() & ~Qt::WindowContextHelpButtonHint);

	auto cfg = tc::config::Load();

	auto *mainLayout = new QVBoxLayout(this);

	m_chkEnabled = new QCheckBox(Tr("TranscodeChecker.Enable"), this);
	m_chkEnabled->setChecked(cfg.enabled);
	m_chkEnabled->setStyleSheet("font-weight: bold; margin-bottom: 5px;");
	mainLayout->addWidget(m_chkEnabled);

	m_contentWidget = new QWidget(this);
	auto *contentLayout = new QVBoxLayout(m_contentWidget);
	contentLayout->setContentsMargins(0, 0, 0, 0);
	mainLayout->addWidget(m_contentWidget);

	// ---- General ----
	// Parent every child to the group box so that disabling m_contentWidget
	// really greys out the whole tree.
	auto *generalBox = new QGroupBox(Tr("TranscodeChecker.General"), m_contentWidget);
	auto *genLayout = new QVBoxLayout(generalBox);

	auto addSpinRow = [&](const QString &label, int value, int lo, int hi, const QString &suffix) {
		auto *row = new QHBoxLayout();
		row->addWidget(new QLabel(label, generalBox));
		auto *spin = new QSpinBox(generalBox);
		spin->setRange(lo, hi);
		spin->setValue(value);
		if (!suffix.isEmpty())
			spin->setSuffix(suffix);
		row->addStretch();
		row->addWidget(spin);
		genLayout->addLayout(row);
		return spin;
	};

	m_spinRetry = addSpinRow(Tr("TranscodeChecker.MaxRetry"), cfg.maxRetry, 0, tc::config::kMaxRetryLimit,
				 QString());
	m_spinRetry->setToolTip(Tr("TranscodeChecker.MaxRetry.Tip"));

	m_spinInitialDelay = addSpinRow(Tr("TranscodeChecker.InitialDelay"), cfg.initialDelaySec,
					tc::config::kMinInitialDelaySec, tc::config::kMaxInitialDelaySec, " s");
	m_spinInitialDelay->setToolTip(Tr("TranscodeChecker.InitialDelay.Tip"));

	m_spinCheckWindow = addSpinRow(Tr("TranscodeChecker.CheckWindow"), cfg.checkWindowSec,
				       tc::config::kMinCheckWindowSec, tc::config::kMaxCheckWindowSec, " s");
	m_spinCheckWindow->setToolTip(Tr("TranscodeChecker.CheckWindow.Tip"));

	m_spinRestartWindow = addSpinRow(Tr("TranscodeChecker.RestartWindow"), cfg.restartWindowSec,
					 tc::config::kMinRestartWindowSec, tc::config::kMaxRestartWindowSec, " s");
	m_spinRestartWindow->setToolTip(Tr("TranscodeChecker.RestartWindow.Tip"));

	contentLayout->addWidget(generalBox);

	// ---- Authentication ----
	auto *authBox = new QGroupBox(Tr("TranscodeChecker.Auth"), m_contentWidget);
	auto *authLayout = new QVBoxLayout(authBox);
	auto *authHelp = new QLabel(Tr("TranscodeChecker.Auth.Help"), authBox);
	authHelp->setWordWrap(true);
	authLayout->addWidget(authHelp);

	auto *tokenRow = new QHBoxLayout();
	m_tokenEdit = new QLineEdit(authBox);
	m_tokenEdit->setPlaceholderText(Tr("TranscodeChecker.Auth.Placeholder"));
	m_tokenEdit->setEchoMode(QLineEdit::Password);
	m_tokenEdit->setText(QString::fromStdString(cfg.token));
	tokenRow->addWidget(m_tokenEdit);

	auto *getTokenBtn = new QPushButton(Tr("TranscodeChecker.Auth.Generate"), authBox);
	tokenRow->addWidget(getTokenBtn);
	authLayout->addLayout(tokenRow);

	m_tokenStatus = new QLabel(authBox);
	authLayout->addWidget(m_tokenStatus);

	connect(getTokenBtn, &QPushButton::clicked, this,
		[] { QDesktopServices::openUrl(QUrl("https://twitchtokengenerator.com/quick/ZBdksX1xgK")); });

	contentLayout->addWidget(authBox);

	// Seed the sender identity from the saved config so that clicking OK
	// without waiting for revalidation cannot wipe it.
	m_senderId = QString::fromStdString(cfg.senderId);
	m_senderLogin = QString::fromStdString(cfg.senderLogin);
	m_validatedToken = QString::fromStdString(cfg.token);
	m_tokenValid = !m_senderId.isEmpty();
	if (m_tokenValid)
		setTokenStatus(Tr("TranscodeChecker.Auth.Saved").arg(m_senderLogin), true);

	// ---- Chat messages ----
	m_chatGroup = new QGroupBox(Tr("TranscodeChecker.Chat"), m_contentWidget);
	auto *chatLayout = new QVBoxLayout(m_chatGroup);

	auto addMsgRow = [&](const QString &label, bool enabled, const std::string &text, QCheckBox **outCheck,
			     QLineEdit **outEdit) {
		auto *check = new QCheckBox(label, m_chatGroup);
		check->setChecked(enabled);
		chatLayout->addWidget(check);
		auto *edit = new QLineEdit(m_chatGroup);
		edit->setText(QString::fromStdString(text));
		edit->setMaxLength(static_cast<int>(tc::kMaxChatMessageLength));
		edit->setEnabled(enabled);
		chatLayout->addWidget(edit);
		connect(check, &QCheckBox::toggled, edit, &QLineEdit::setEnabled);
		chatLayout->addSpacing(5);
		*outCheck = check;
		*outEdit = edit;
	};

	addMsgRow(Tr("TranscodeChecker.Chat.First"), cfg.firstMsgEnabled, cfg.firstMsgText, &m_chkFirst, &m_txtFirst);
	addMsgRow(Tr("TranscodeChecker.Chat.Retry"), cfg.retryMsgEnabled, cfg.retryMsgText, &m_chkRetry, &m_txtRetry);
	m_txtRetry->setToolTip(Tr("TranscodeChecker.Chat.Retry.Tip"));
	addMsgRow(Tr("TranscodeChecker.Chat.Success"), cfg.successMsgEnabled, cfg.successMsgText, &m_chkSuccess,
		  &m_txtSuccess);

	m_btnTestChat = new QPushButton(Tr("TranscodeChecker.Chat.Test"), m_chatGroup);
	chatLayout->addWidget(m_btnTestChat);
	connect(m_btnTestChat, &QPushButton::clicked, this, &TranscodeSettingsDialog::onTestChat);

	contentLayout->addWidget(m_chatGroup);

	// ---- Live status ----
	auto *statusBox = new QGroupBox(Tr("TranscodeChecker.Status"), m_contentWidget);
	auto *statusLayout = new QVBoxLayout(statusBox);
	m_statusLine = new QLabel(statusBox);
	m_statusLine->setWordWrap(true);
	statusLayout->addWidget(m_statusLine);

	m_btnCheckNow = new QPushButton(Tr("TranscodeChecker.Status.CheckNow"), statusBox);
	m_btnCheckNow->setToolTip(Tr("TranscodeChecker.Status.CheckNow.Tip"));
	statusLayout->addWidget(m_btnCheckNow);
	connect(m_btnCheckNow, &QPushButton::clicked, this, &TranscodeSettingsDialog::onCheckNow);

	contentLayout->addWidget(statusBox);

	// ---- Buttons ----
	auto *btnRow = new QHBoxLayout();
	btnRow->addStretch();
	auto *okBtn = new QPushButton(Tr("TranscodeChecker.OK"), this);
	auto *cancelBtn = new QPushButton(Tr("TranscodeChecker.Cancel"), this);
	okBtn->setDefault(true);
	btnRow->addWidget(okBtn);
	btnRow->addWidget(cancelBtn);
	mainLayout->addLayout(btnRow);

	connect(okBtn, &QPushButton::clicked, this, &TranscodeSettingsDialog::onOk);
	connect(cancelBtn, &QPushButton::clicked, this, &QDialog::reject);

	auto *footer = new QLabel(
		QStringLiteral("Made with <span style=\"color:#e25555;\">&hearts;</span> by "
			       "<a href=\"https://www.twitch.tv/emptyprofile\" "
			       "style=\"color: #9146ff; text-decoration: none;\">EmptyProfile</a>"),
		this);
	footer->setOpenExternalLinks(true);
	footer->setAlignment(Qt::AlignCenter);
	mainLayout->addSpacing(10);
	mainLayout->addWidget(footer);

	// ---- Wiring ----
	m_validateTimer = new QTimer(this);
	m_validateTimer->setSingleShot(true);
	connect(m_validateTimer, &QTimer::timeout, this, &TranscodeSettingsDialog::onValidateTimeout);

	connect(m_tokenEdit, &QLineEdit::textChanged, this, &TranscodeSettingsDialog::onTokenTextChanged);
	connect(m_chkEnabled, &QCheckBox::toggled, this, &TranscodeSettingsDialog::applyMasterEnabled);

	m_statusTimer = new QTimer(this);
	connect(m_statusTimer, &QTimer::timeout, this, &TranscodeSettingsDialog::refreshStatus);
	m_statusTimer->start(1000);

	applyMasterEnabled(m_chkEnabled->isChecked());
	updateChatAvailability();
	refreshStatus();

	// Validate once on open, asynchronously - the old version did this
	// synchronously in the constructor and froze OBS before the window showed.
	if (!m_tokenEdit->text().trimmed().isEmpty())
		startTokenValidation();
}

void TranscodeSettingsDialog::applyMasterEnabled(bool enabled)
{
	m_contentWidget->setEnabled(enabled);
}

void TranscodeSettingsDialog::updateChatAvailability()
{
	const bool hasToken = !m_tokenEdit->text().trimmed().isEmpty();
	m_chatGroup->setEnabled(hasToken);
	if (m_btnTestChat)
		m_btnTestChat->setEnabled(hasToken && m_tokenValid && !m_busy);
}

void TranscodeSettingsDialog::setTokenStatus(const QString &text, bool ok)
{
	m_tokenStatus->setStyleSheet(ok ? "color: #2ecc71; font-weight: bold;" : "color: #e74c3c; font-weight: bold;");
	m_tokenStatus->setText(text);
}

void TranscodeSettingsDialog::onTokenTextChanged()
{
	// The identity on screen belongs to the previous token until the new one is
	// validated. Drop it straight away so "Test chat" cannot post as the old
	// account and OK cannot persist a mismatched sender id.
	if (m_tokenEdit->text().trimmed() != m_validatedToken) {
		m_tokenValid = false;
		m_senderId.clear();
		m_senderLogin.clear();
	}

	updateChatAvailability();
	if (m_tokenEdit->text().trimmed().isEmpty()) {
		m_tokenStatus->clear();
		m_senderId.clear();
		m_senderLogin.clear();
		m_validatedToken.clear();
		m_tokenValid = false;
		m_validateTimer->stop();
		// Invalidate any in-flight validation so its result cannot re-apply a
		// stale identity to an empty field.
		++m_validateSeq;
		return;
	}
	// Debounce: only validate once typing pauses.
	m_validateTimer->start(800);
}

void TranscodeSettingsDialog::onValidateTimeout()
{
	startTokenValidation();
}

void TranscodeSettingsDialog::startTokenValidation()
{
	const std::string token = m_tokenEdit->text().trimmed().toStdString();
	if (token.empty())
		return;

	const uint64_t seq = ++m_validateSeq;
	const QString validating = QString::fromStdString(token);
	setTokenStatus(Tr("TranscodeChecker.Auth.Checking"), true);

	RunAsync<tc::TokenInfo>(
		m_alive,
		[token] {
			tc::TwitchChecker checker;
			return checker.ValidateToken(token);
		},
		[this, seq, validating](tc::TokenInfo info) {
			// A newer validation was started meanwhile; drop this result.
			if (seq != m_validateSeq)
				return;

			m_validatedToken = validating;

			if (!info.valid) {
				m_tokenValid = false;
				m_senderId.clear();
				m_senderLogin.clear();
				setTokenStatus(info.error.empty() ? Tr("TranscodeChecker.Auth.Invalid")
								  : QString::fromStdString(info.error),
					       false);
			} else if (!info.hasChatScope) {
				m_tokenValid = false;
				m_senderId = QString::fromStdString(info.userId);
				m_senderLogin = QString::fromStdString(info.login);
				setTokenStatus(Tr("TranscodeChecker.Auth.MissingScope"), false);
			} else {
				m_tokenValid = true;
				m_senderId = QString::fromStdString(info.userId);
				m_senderLogin = QString::fromStdString(info.login);
				setTokenStatus(Tr("TranscodeChecker.Auth.Valid").arg(m_senderLogin), true);
			}
			updateChatAvailability();
		});
}

void TranscodeSettingsDialog::refreshStatus()
{
	// A manual result stays readable for a while instead of being wiped by the
	// next tick, then the live status resumes.
	if (!m_manualResult.isEmpty()) {
		if (m_busy || --m_manualResultTicks > 0)
			return;
		m_manualResult.clear();
	}
	m_statusLine->setText(QString::fromStdString(tc::StatusSummary()));
}

void TranscodeSettingsDialog::setManualResult(const QString &text)
{
	m_manualResult = text;
	m_manualResultTicks = 15;
	m_statusLine->setText(text);
}

void TranscodeSettingsDialog::setBusy(bool busy)
{
	m_busy = busy;
	// Both buttons share one background slot, so neither may start while the
	// other is running.
	if (m_btnCheckNow)
		m_btnCheckNow->setEnabled(!busy);
	updateChatAvailability();
}

void TranscodeSettingsDialog::onCheckNow()
{
	if (m_busy)
		return;

	setBusy(true);
	setManualResult(Tr("TranscodeChecker.Status.Checking"));

	// Reading the service settings must happen on the GUI thread; the network
	// part runs in the background.
	tc::ChannelHint hint = tc::GatherChannelHint();

	RunAsync<CheckOutcome>(
		m_alive,
		[hint] {
			CheckOutcome out;
			std::string login;
			std::string broadcasterId;
			if (!tc::ResolveChannel(hint, login, broadcasterId) || login.empty())
				return out;
			out.resolved = true;
			out.channel = QString::fromStdString(login);

			tc::TwitchChecker checker;
			out.result = checker.CheckChannelLive(login);
			return out;
		},
		[this](CheckOutcome out) {
			setBusy(false);

			if (!out.resolved) {
				setManualResult(Tr("TranscodeChecker.Status.NoChannel"));
				return;
			}

			QString msg;
			switch (out.result.status) {
			case tc::TranscodeStatus::Ok:
				msg = Tr("TranscodeChecker.Status.Ok")
					      .arg(out.channel)
					      .arg(out.result.videoVariants);
				break;
			case tc::TranscodeStatus::NoTranscode:
				msg = Tr("TranscodeChecker.Status.SourceOnly").arg(out.channel);
				break;
			case tc::TranscodeStatus::Offline:
				msg = Tr("TranscodeChecker.Status.Offline").arg(out.channel);
				break;
			case tc::TranscodeStatus::Error:
				msg = Tr("TranscodeChecker.Status.Failed")
					      .arg(QString::fromStdString(out.result.detail));
				break;
			}
			setManualResult(msg);
		});
}

void TranscodeSettingsDialog::onTestChat()
{
	if (m_busy || m_senderId.isEmpty())
		return;

	setBusy(true);
	setManualResult(Tr("TranscodeChecker.Status.Checking"));

	const std::string token = m_tokenEdit->text().trimmed().toStdString();
	const std::string senderId = m_senderId.toStdString();
	tc::ChannelHint hint = tc::GatherChannelHint();

	RunAsync<ChatOutcome>(
		m_alive,
		[hint, token, senderId] {
			ChatOutcome out;
			std::string login;
			std::string broadcasterId;
			tc::ResolveChannel(hint, login, broadcasterId);

			// Deliberately no fallback to the token owner's own channel: that
			// would succeed while the real run - which needs the broadcaster id
			// from the stream key - silently sends nothing. Better to surface
			// the actual configuration problem here.
			if (broadcasterId.empty()) {
				out.noBroadcaster = true;
				return out;
			}

			tc::TwitchChecker checker;
			auto res = checker.SendChatMessage(broadcasterId, senderId, token,
							   "Twitch Transcode Checker: test message");
			out.sent = res.sent;
			out.error = QString::fromStdString(res.error);
			return out;
		},
		[this](ChatOutcome out) {
			setBusy(false);
			if (out.sent)
				setManualResult(Tr("TranscodeChecker.Chat.TestOk"));
			else if (out.noBroadcaster)
				setManualResult(Tr("TranscodeChecker.Chat.NoBroadcaster"));
			else
				setManualResult(Tr("TranscodeChecker.Chat.TestFailed").arg(out.error));
		});
}

void TranscodeSettingsDialog::onOk()
{
	tc::config::Settings s;
	s.enabled = m_chkEnabled->isChecked();
	s.maxRetry = m_spinRetry->value();
	s.initialDelaySec = m_spinInitialDelay->value();
	s.checkWindowSec = m_spinCheckWindow->value();
	s.restartWindowSec = m_spinRestartWindow->value();
	const QString token = m_tokenEdit->text().trimmed();
	s.token = token.toStdString();

	// Only persist the sender identity when it was validated against exactly
	// this token. Otherwise chat would be posted as whatever account the
	// previous token belonged to, or as a stale id the user can no longer see.
	if (!token.isEmpty() && token == m_validatedToken) {
		s.senderId = m_senderId.toStdString();
		s.senderLogin = m_senderLogin.toStdString();
	} else if (!token.isEmpty()) {
		obs_log(LOG_WARNING, "Token saved before validation finished; chat stays off until it is validated");
	}
	s.firstMsgEnabled = m_chkFirst->isChecked();
	s.firstMsgText = m_txtFirst->text().toStdString();
	s.retryMsgEnabled = m_chkRetry->isChecked();
	s.retryMsgText = m_txtRetry->text().toStdString();
	s.successMsgEnabled = m_chkSuccess->isChecked();
	s.successMsgText = m_txtSuccess->text().toStdString();

	tc::config::Save(s);
	obs_log(LOG_INFO, "Settings saved (enabled=%d, maxRetry=%d)", s.enabled ? 1 : 0, s.maxRetry);
	accept();
}
