#pragma once

#include <QDialog>
#include <QSpinBox>
#include <QLabel>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QDesktopServices>
#include <QUrl>
#include <QGroupBox>
#include <QCheckBox>
#include <QLineEdit>
#include <QPushButton>
#include <QTimer>
#include <obs-frontend-api.h>
#include <obs-module.h>
#include <util/config-file.h>
#include <string>
#include "twitch_checker.hpp"

// ---- Config keys ----
#define TC_SECTION "TranscodeChecker"
#define TC_MAX_RETRY "MaxRetry"
#define TC_OAUTH_TOKEN "OAuthToken"
#define TC_FIRST_MSG_ENABLED "FirstMsgEnabled"
#define TC_FIRST_MSG_TEXT "FirstMsgText"
#define TC_RETRY_MSG_ENABLED "RetryMsgEnabled"
#define TC_RETRY_MSG_TEXT "RetryMsgText"
#define TC_SUCCESS_MSG_ENABLED "SuccessMsgEnabled"
#define TC_SUCCESS_MSG_TEXT "SuccessMsgText"
#define TC_SENDER_ID "SenderID"
#define TC_SENDER_LOGIN "SenderLogin"
#define TC_ENABLED "Enabled"

// ---- Defaults ----
#define TC_DEFAULT_MAX_RETRY 3
#define TC_DEFAULT_FIRST_MSG "Hello! I'm trying to get the transcoder, so I will be restarting the stream until I get it!"
#define TC_DEFAULT_RETRY_MSG "Restarting stream... (attempt {n}/{max})"
#define TC_DEFAULT_SUCCESS_MSG "Transcoding acquired! Enjoy the stream in multiple qualities."

// ---- Config helpers ----
static inline config_t* tc_config() {
    return obs_frontend_get_profile_config();
}

inline bool transcode_is_enabled() {
    config_t *c = tc_config();
    return c ? config_get_bool(c, TC_SECTION, TC_ENABLED) : true;
}

inline int transcode_get_max_retry() {
    config_t *c = tc_config();
    return c ? (int)config_get_int(c, TC_SECTION, TC_MAX_RETRY) : TC_DEFAULT_MAX_RETRY;
}

inline void transcode_set_max_retry(int v) {
    config_t *c = tc_config();
    if (c) { config_set_int(c, TC_SECTION, TC_MAX_RETRY, v); config_save(c); }
}

inline std::string transcode_get_oauth_token() {
    config_t *c = tc_config();
    if (c) { const char *v = config_get_string(c, TC_SECTION, TC_OAUTH_TOKEN); if (v) return v; }
    return "";
}

inline std::string transcode_get_sender_id() {
    config_t *c = tc_config();
    if (c) { const char *v = config_get_string(c, TC_SECTION, TC_SENDER_ID); if (v) return v; }
    return "";
}

inline std::string transcode_get_sender_login() {
    config_t *c = tc_config();
    if (c) { const char *v = config_get_string(c, TC_SECTION, TC_SENDER_LOGIN); if (v) return v; }
    return "";
}

inline void transcode_set_oauth_token(const std::string &v) {
    config_t *c = tc_config();
    if (c) { config_set_string(c, TC_SECTION, TC_OAUTH_TOKEN, v.c_str()); config_save(c); }
}

inline bool transcode_get_first_msg_enabled() {
    config_t *c = tc_config();
    return c ? config_get_bool(c, TC_SECTION, TC_FIRST_MSG_ENABLED) : true;
}
inline std::string transcode_get_first_msg_text() {
    config_t *c = tc_config();
    if (c) { const char *v = config_get_string(c, TC_SECTION, TC_FIRST_MSG_TEXT); if (v && strlen(v) > 0) return v; }
    return TC_DEFAULT_FIRST_MSG;
}

inline bool transcode_get_retry_msg_enabled() {
    config_t *c = tc_config();
    return c ? config_get_bool(c, TC_SECTION, TC_RETRY_MSG_ENABLED) : false;
}
inline std::string transcode_get_retry_msg_text() {
    config_t *c = tc_config();
    if (c) { const char *v = config_get_string(c, TC_SECTION, TC_RETRY_MSG_TEXT); if (v && strlen(v) > 0) return v; }
    return TC_DEFAULT_RETRY_MSG;
}

inline bool transcode_get_success_msg_enabled() {
    config_t *c = tc_config();
    return c ? config_get_bool(c, TC_SECTION, TC_SUCCESS_MSG_ENABLED) : false;
}
inline std::string transcode_get_success_msg_text() {
    config_t *c = tc_config();
    if (c) { const char *v = config_get_string(c, TC_SECTION, TC_SUCCESS_MSG_TEXT); if (v && strlen(v) > 0) return v; }
    return TC_DEFAULT_SUCCESS_MSG;
}

inline void transcode_init_config() {
    config_t *c = tc_config();
    if (!c) return;
    config_set_default_int(c, TC_SECTION, TC_MAX_RETRY, TC_DEFAULT_MAX_RETRY);
    config_set_default_bool(c, TC_SECTION, TC_FIRST_MSG_ENABLED, true);
    config_set_default_string(c, TC_SECTION, TC_FIRST_MSG_TEXT, TC_DEFAULT_FIRST_MSG);
    config_set_default_bool(c, TC_SECTION, TC_RETRY_MSG_ENABLED, false);
    config_set_default_string(c, TC_SECTION, TC_RETRY_MSG_TEXT, TC_DEFAULT_RETRY_MSG);
    config_set_default_bool(c, TC_SECTION, TC_SUCCESS_MSG_ENABLED, false);
    config_set_default_string(c, TC_SECTION, TC_SUCCESS_MSG_TEXT, TC_DEFAULT_SUCCESS_MSG);
    config_set_default_string(c, TC_SECTION, TC_OAUTH_TOKEN, "");
    config_set_default_string(c, TC_SECTION, TC_SENDER_ID, "");
    config_set_default_string(c, TC_SECTION, TC_SENDER_LOGIN, "");
    config_set_default_bool(c, TC_SECTION, TC_ENABLED, true);
}

inline void transcode_save_all(bool enabled, int maxRetry, const std::string &token, const std::string &senderId, const std::string &senderLogin,
                               bool firstEn, const std::string &firstTxt,
                               bool retryEn, const std::string &retryTxt,
                               bool successEn, const std::string &successTxt) {
    config_t *c = tc_config();
    if (!c) return;
    config_set_bool(c, TC_SECTION, TC_ENABLED, enabled);
    config_set_int(c, TC_SECTION, TC_MAX_RETRY, maxRetry);
    config_set_string(c, TC_SECTION, TC_OAUTH_TOKEN, token.c_str());
    config_set_string(c, TC_SECTION, TC_SENDER_ID, senderId.c_str());
    config_set_string(c, TC_SECTION, TC_SENDER_LOGIN, senderLogin.c_str());
    config_set_bool(c, TC_SECTION, TC_FIRST_MSG_ENABLED, firstEn);
    config_set_string(c, TC_SECTION, TC_FIRST_MSG_TEXT, firstTxt.c_str());
    config_set_bool(c, TC_SECTION, TC_RETRY_MSG_ENABLED, retryEn);
    config_set_string(c, TC_SECTION, TC_RETRY_MSG_TEXT, retryTxt.c_str());
    config_set_bool(c, TC_SECTION, TC_SUCCESS_MSG_ENABLED, successEn);
    config_set_string(c, TC_SECTION, TC_SUCCESS_MSG_TEXT, successTxt.c_str());
    config_save(c);
}

// ---- Qt Dialog ----
class TranscodeSettingsDialog : public QDialog {
    Q_OBJECT

public:
    TranscodeSettingsDialog(QWidget *parent = nullptr) : QDialog(parent) {
        setWindowTitle("Twitch Transcode Checker - Settings");
        setMinimumWidth(520);
        setWindowFlags(windowFlags() & ~Qt::WindowContextHelpButtonHint);

        QVBoxLayout *mainLayout = new QVBoxLayout(this);

        // ---- Master Enable Switch ----
        m_chkEnabled = new QCheckBox("Enable plugin", this);
        m_chkEnabled->setChecked(transcode_is_enabled());
        m_chkEnabled->setStyleSheet("font-weight: bold; margin-bottom: 5px;");
        mainLayout->addWidget(m_chkEnabled);

        // Container for all other settings (to easily gray out everything)
        // We use a QWidget instead of a layout directly to handle child enabling
        m_contentWidget = new QWidget(this);
        QVBoxLayout *contentLayout = new QVBoxLayout(m_contentWidget);
        contentLayout->setContentsMargins(0, 0, 0, 0);
        mainLayout->addWidget(m_contentWidget);

        // ---- General ----
        QGroupBox *generalBox = new QGroupBox("General", m_contentWidget);
        QVBoxLayout *genLayout = new QVBoxLayout(generalBox);

        QHBoxLayout *retryRow = new QHBoxLayout();
        retryRow->addWidget(new QLabel("Max auto-restart attempts:", this));
        m_spinRetry = new QSpinBox(this);
        m_spinRetry->setMinimum(0);
        m_spinRetry->setMaximum(20);
        m_spinRetry->setValue(transcode_get_max_retry());
        retryRow->addWidget(m_spinRetry);
        genLayout->addLayout(retryRow);

        contentLayout->addWidget(generalBox);

        // ---- OAuth Token ----
        QGroupBox *authBox = new QGroupBox("Twitch Chat Authentication", m_contentWidget);
        QVBoxLayout *authLayout = new QVBoxLayout(authBox);
        authLayout->addWidget(new QLabel(
            "An OAuth token is required to send chat messages.\n"
            "Copy the 'ACCESS TOKEN' provided on the website and paste it below.",
            this));

        QHBoxLayout *tokenRow = new QHBoxLayout();
        m_tokenEdit = new QLineEdit(this);
        m_tokenEdit->setPlaceholderText("Paste ACCESS TOKEN here...");
        m_tokenEdit->setEchoMode(QLineEdit::Password);
        std::string savedToken = transcode_get_oauth_token();
        if (!savedToken.empty()) m_tokenEdit->setText(QString::fromStdString(savedToken));
        tokenRow->addWidget(m_tokenEdit);

        QPushButton *getTokenBtn = new QPushButton("Generate", this);
        tokenRow->addWidget(getTokenBtn);
        authLayout->addLayout(tokenRow);

        m_statusLabel = new QLabel(this);
        authLayout->addWidget(m_statusLabel);

        connect(getTokenBtn, &QPushButton::clicked, this, [this]() {
            QDesktopServices::openUrl(QUrl("https://twitchtokengenerator.com/quick/ZBdksX1xgK"));
        });

        contentLayout->addWidget(authBox);

        // ---- Chat Messages ----
        m_chatGroup = new QGroupBox("Chat Messages", m_contentWidget);
        QVBoxLayout *chatLayout = new QVBoxLayout(m_chatGroup);

        // First retry message
        m_chkFirst = new QCheckBox("Send message on first retry:", this);
        m_chkFirst->setChecked(transcode_get_first_msg_enabled());
        chatLayout->addWidget(m_chkFirst);
        m_txtFirst = new QLineEdit(this);
        m_txtFirst->setText(QString::fromStdString(transcode_get_first_msg_text()));
        chatLayout->addWidget(m_txtFirst);
        connect(m_chkFirst, &QCheckBox::toggled, m_txtFirst, &QLineEdit::setEnabled);
        m_txtFirst->setEnabled(m_chkFirst->isChecked());

        chatLayout->addSpacing(5);

        // Each retry message
        m_chkRetry = new QCheckBox("Send message on each retry:", this);
        m_chkRetry->setChecked(transcode_get_retry_msg_enabled());
        chatLayout->addWidget(m_chkRetry);
        m_txtRetry = new QLineEdit(this);
        m_txtRetry->setText(QString::fromStdString(transcode_get_retry_msg_text()));
        m_txtRetry->setToolTip("{n} = current attempt, {max} = max retries");
        chatLayout->addWidget(m_txtRetry);
        connect(m_chkRetry, &QCheckBox::toggled, m_txtRetry, &QLineEdit::setEnabled);
        m_txtRetry->setEnabled(m_chkRetry->isChecked());

        chatLayout->addSpacing(5);

        // Success message
        m_chkSuccess = new QCheckBox("Send message on success:", this);
        m_chkSuccess->setChecked(transcode_get_success_msg_enabled());
        chatLayout->addWidget(m_chkSuccess);
        m_txtSuccess = new QLineEdit(this);
        m_txtSuccess->setText(QString::fromStdString(transcode_get_success_msg_text()));
        chatLayout->addWidget(m_txtSuccess);
        connect(m_chkSuccess, &QCheckBox::toggled, m_txtSuccess, &QLineEdit::setEnabled);
        m_txtSuccess->setEnabled(m_chkSuccess->isChecked());

        contentLayout->addWidget(m_chatGroup);

        // Logic to gray out all settings if the plugin is disabled
        auto updateMasterEnabled = [this](bool enabled) {
            m_contentWidget->setEnabled(enabled);
        };
        connect(m_chkEnabled, &QCheckBox::toggled, this, updateMasterEnabled);
        updateMasterEnabled(m_chkEnabled->isChecked());

        // Logic to gray out chat box if token is missing
        auto updateChatStatus = [this](const QString &text) {
            m_chatGroup->setEnabled(!text.trimmed().isEmpty());
            m_validateTimer->start(1000); // Trigger validation after 1s of inactivity
        };
        m_validateTimer = new QTimer(this);
        m_validateTimer->setSingleShot(true);
        connect(m_validateTimer, &QTimer::timeout, this, &TranscodeSettingsDialog::checkTokenValidity);

        connect(m_tokenEdit, &QLineEdit::textChanged, this, updateChatStatus);
        updateChatStatus(m_tokenEdit->text());
        checkTokenValidity(); // Initial check

        // ---- Buttons ----
        QHBoxLayout *btnRow = new QHBoxLayout();
        btnRow->addStretch();
        QPushButton *okBtn = new QPushButton("OK", this);
        QPushButton *cancelBtn = new QPushButton("Cancel", this);
        btnRow->addWidget(okBtn);
        btnRow->addWidget(cancelBtn);
        mainLayout->addLayout(btnRow);

        connect(okBtn, &QPushButton::clicked, this, &TranscodeSettingsDialog::onOk);
        connect(cancelBtn, &QPushButton::clicked, this, &QDialog::reject);

        // ---- Footer ----
        mainLayout->addSpacing(10);
        QLabel *footer = new QLabel("Made with ♥ by <a href=\"https://www.twitch.tv/emptyprofile\" style=\"color: #9146ff; text-decoration: none;\">EmptyProfile</a>", this);
        footer->setOpenExternalLinks(true);
        footer->setAlignment(Qt::AlignCenter);
        mainLayout->addWidget(footer);
    }

private slots:
    void onOk() {
        transcode_save_all(
            m_chkEnabled->isChecked(),
            m_spinRetry->value(),
            m_tokenEdit->text().toStdString(),
            m_senderId.toStdString(),
            m_senderLogin.toStdString(),
            m_chkFirst->isChecked(), m_txtFirst->text().toStdString(),
            m_chkRetry->isChecked(), m_txtRetry->text().toStdString(),
            m_chkSuccess->isChecked(), m_txtSuccess->text().toStdString()
        );
        accept();
    }

    void checkTokenValidity() {
        std::string token = m_tokenEdit->text().toStdString();
        if (token.empty()) {
            m_statusLabel->setText("");
            m_senderId = "";
            m_senderLogin = "";
            return;
        }

        TwitchChecker checker;
        std::vector<std::string> scopes;
        long expires = 0;
        std::string userId, login, error;

        if (checker.ValidateToken(token, scopes, expires, userId, login, error)) {
            m_senderId = QString::fromStdString(userId);
            m_senderLogin = QString::fromStdString(login);

            // Check if required scope is present
            bool hasScope = false;
            for (const auto& s : scopes) {
                if (s == "user:write:chat") {
                    hasScope = true;
                    break;
                }
            }

            if (hasScope) {
                m_statusLabel->setStyleSheet("color: #2ecc71; font-weight: bold;");
                m_statusLabel->setText(QString("Valid token (%1)").arg(m_senderLogin));
            } else {
                m_statusLabel->setStyleSheet("color: #e74c3c; font-weight: bold;");
                m_statusLabel->setText("Invalid token (Missing 'user:write:chat' scope)");
            }
        } else {
            m_statusLabel->setStyleSheet("color: #e74c3c; font-weight: bold;");
            m_statusLabel->setText("Invalid or expired token");
            m_senderId = "";
            m_senderLogin = "";
        }
    }

private:
    QCheckBox *m_chkEnabled;
    QWidget *m_contentWidget;
    QSpinBox *m_spinRetry;
    QLineEdit *m_tokenEdit;
    QLabel *m_statusLabel;
    QTimer *m_validateTimer;
    QGroupBox *m_chatGroup;
    QCheckBox *m_chkFirst;
    QLineEdit *m_txtFirst;
    QCheckBox *m_chkRetry;
    QLineEdit *m_txtRetry;
    QCheckBox *m_chkSuccess;
    QLineEdit *m_txtSuccess;

    QString m_senderId = "";
    QString m_senderLogin = "";
};
