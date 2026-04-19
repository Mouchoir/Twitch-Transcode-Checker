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
#include <obs-frontend-api.h>
#include <obs-module.h>
#include <util/config-file.h>
#include <string>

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

// ---- Defaults ----
#define TC_DEFAULT_MAX_RETRY 3
#define TC_DEFAULT_FIRST_MSG "Hello! I'm trying to get the transcoder, so I will be restarting the stream until I get it!"
#define TC_DEFAULT_RETRY_MSG "Restarting stream... (attempt {n}/{max})"
#define TC_DEFAULT_SUCCESS_MSG "Transcoding acquired! Enjoy the stream in multiple qualities."

// ---- Config helpers ----
static inline config_t* tc_config() {
    return obs_frontend_get_profile_config();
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
}

inline void transcode_save_all(int maxRetry, const std::string &token,
                               bool firstEn, const std::string &firstTxt,
                               bool retryEn, const std::string &retryTxt,
                               bool successEn, const std::string &successTxt) {
    config_t *c = tc_config();
    if (!c) return;
    config_set_int(c, TC_SECTION, TC_MAX_RETRY, maxRetry);
    config_set_string(c, TC_SECTION, TC_OAUTH_TOKEN, token.c_str());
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

        // ---- General ----
        QGroupBox *generalBox = new QGroupBox("General", this);
        QVBoxLayout *genLayout = new QVBoxLayout(generalBox);

        QHBoxLayout *retryRow = new QHBoxLayout();
        retryRow->addWidget(new QLabel("Max auto-restart attempts:", this));
        m_spinRetry = new QSpinBox(this);
        m_spinRetry->setMinimum(0);
        m_spinRetry->setMaximum(20);
        m_spinRetry->setValue(transcode_get_max_retry());
        retryRow->addWidget(m_spinRetry);
        genLayout->addLayout(retryRow);

        mainLayout->addWidget(generalBox);

        // ---- OAuth Token ----
        QGroupBox *authBox = new QGroupBox("Twitch Chat Authentication", this);
        QVBoxLayout *authLayout = new QVBoxLayout(authBox);
        authLayout->addWidget(new QLabel(
            "An OAuth token is required to send chat messages.\n"
            "Click the button below to authorize, then paste the token.",
            this));

        QHBoxLayout *tokenRow = new QHBoxLayout();
        m_tokenEdit = new QLineEdit(this);
        m_tokenEdit->setPlaceholderText("oauth:xxxxxxxxxxxxxxxx");
        m_tokenEdit->setEchoMode(QLineEdit::Password);
        std::string savedToken = transcode_get_oauth_token();
        if (!savedToken.empty()) m_tokenEdit->setText(QString::fromStdString(savedToken));
        tokenRow->addWidget(m_tokenEdit);

        QPushButton *getTokenBtn = new QPushButton("Get Token", this);
        tokenRow->addWidget(getTokenBtn);
        authLayout->addLayout(tokenRow);

        connect(getTokenBtn, &QPushButton::clicked, this, [this]() {
            QDesktopServices::openUrl(QUrl(
                "https://id.twitch.tv/oauth2/authorize"
                "?response_type=token"
                "&client_id=kimne78kx3ncx6brgo4mv6wki5h1ko"
                "&redirect_uri=https://twitchtokengenerator.com"
                "&scope=user:write:chat+chat:edit+chat:read"
            ));
        });

        mainLayout->addWidget(authBox);

        // ---- Chat Messages ----
        QGroupBox *chatBox = new QGroupBox("Chat Messages", this);
        QVBoxLayout *chatLayout = new QVBoxLayout(chatBox);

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

        mainLayout->addWidget(chatBox);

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
    }

private slots:
    void onOk() {
        transcode_save_all(
            m_spinRetry->value(),
            m_tokenEdit->text().toStdString(),
            m_chkFirst->isChecked(), m_txtFirst->text().toStdString(),
            m_chkRetry->isChecked(), m_txtRetry->text().toStdString(),
            m_chkSuccess->isChecked(), m_txtSuccess->text().toStdString()
        );
        accept();
    }

private:
    QSpinBox *m_spinRetry;
    QLineEdit *m_tokenEdit;
    QCheckBox *m_chkFirst;
    QLineEdit *m_txtFirst;
    QCheckBox *m_chkRetry;
    QLineEdit *m_txtRetry;
    QCheckBox *m_chkSuccess;
    QLineEdit *m_txtSuccess;
};
