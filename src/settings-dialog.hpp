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

#include <QDialog>
#include <QString>

#include <atomic>
#include <cstdint>
#include <memory>

class QCheckBox;
class QGroupBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QSpinBox;
class QTimer;
class QWidget;

class TranscodeSettingsDialog : public QDialog {
	Q_OBJECT

public:
	explicit TranscodeSettingsDialog(QWidget *parent = nullptr);
	~TranscodeSettingsDialog() override;

	// Only ever one dialog: raises the existing one instead of stacking copies.
	static void ShowSingleton(QWidget *parent);
	static void CloseSingleton();

private slots:
	void onOk();
	void onTokenTextChanged();
	void onValidateTimeout();
	void onCheckNow();
	void onTestChat();
	void refreshStatus();

private:
	void buildUi();
	void startTokenValidation();
	void applyMasterEnabled(bool enabled);
	void updateChatAvailability();
	void setTokenStatus(const QString &text, bool ok);

	// Guards async completions: the background thread only touches the dialog
	// through a queued call that first checks this flag on the GUI thread.
	std::shared_ptr<std::atomic<bool>> m_alive;
	uint64_t m_validateSeq = 0;
	bool m_busy = false;
	// Result of a manual action, shown instead of the live status until the
	// user triggers another one. Without this the 1 s refresh timer would wipe
	// it within a second.
	QString m_manualResult;
	// Ticks of the 1 s refresh timer a manual result stays on screen.
	int m_manualResultTicks = 0;
	void setManualResult(const QString &text);
	void setBusy(bool busy);

	QCheckBox *m_chkEnabled = nullptr;
	QWidget *m_contentWidget = nullptr;
	QSpinBox *m_spinRetry = nullptr;
	QSpinBox *m_spinInitialDelay = nullptr;
	QSpinBox *m_spinCheckWindow = nullptr;
	QSpinBox *m_spinRestartWindow = nullptr;
	QLineEdit *m_tokenEdit = nullptr;
	QLabel *m_tokenStatus = nullptr;
	QLabel *m_statusLine = nullptr;
	QTimer *m_validateTimer = nullptr;
	QTimer *m_statusTimer = nullptr;
	QGroupBox *m_chatGroup = nullptr;
	QPushButton *m_btnCheckNow = nullptr;
	QPushButton *m_btnTestChat = nullptr;
	QCheckBox *m_chkFirst = nullptr;
	QLineEdit *m_txtFirst = nullptr;
	QCheckBox *m_chkRetry = nullptr;
	QLineEdit *m_txtRetry = nullptr;
	QCheckBox *m_chkSuccess = nullptr;
	QLineEdit *m_txtSuccess = nullptr;

	QString m_senderId;
	QString m_senderLogin;
	// The exact token string m_senderId was validated against. Saving a sender
	// id that belongs to a different token would post chat as the wrong account.
	QString m_validatedToken;
	bool m_tokenValid = false;
};
