#pragma once

#include <QDialog>
#include <QSpinBox>
#include <QLabel>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QPushButton>
#include <obs-frontend-api.h>
#include <obs-module.h>
#include <util/config-file.h>

#define TRANSCODE_CONFIG_SECTION "TranscodeChecker"
#define TRANSCODE_CONFIG_MAX_RETRY "MaxRetry"
#define TRANSCODE_DEFAULT_MAX_RETRY 3

// Read max_retry from OBS profile config
inline int transcode_get_max_retry() {
    config_t *config = obs_frontend_get_profile_config();
    if (config) {
        return (int)config_get_int(config, TRANSCODE_CONFIG_SECTION, TRANSCODE_CONFIG_MAX_RETRY);
    }
    return TRANSCODE_DEFAULT_MAX_RETRY;
}

// Save max_retry to OBS profile config
inline void transcode_set_max_retry(int value) {
    config_t *config = obs_frontend_get_profile_config();
    if (config) {
        config_set_int(config, TRANSCODE_CONFIG_SECTION, TRANSCODE_CONFIG_MAX_RETRY, value);
        config_save(config);
    }
}

// Ensure default value exists in config
inline void transcode_init_config() {
    config_t *config = obs_frontend_get_profile_config();
    if (config) {
        config_set_default_int(config, TRANSCODE_CONFIG_SECTION, TRANSCODE_CONFIG_MAX_RETRY, TRANSCODE_DEFAULT_MAX_RETRY);
    }
}

class TranscodeSettingsDialog : public QDialog {
    Q_OBJECT

public:
    TranscodeSettingsDialog(QWidget *parent = nullptr) : QDialog(parent) {
        setWindowTitle("Twitch Transcode Checker");
        setMinimumWidth(350);
        setWindowFlags(windowFlags() & ~Qt::WindowContextHelpButtonHint);

        QVBoxLayout *mainLayout = new QVBoxLayout(this);

        // Description
        QLabel *descLabel = new QLabel(
            "This plugin automatically checks if your Twitch stream\n"
            "has transcoding enabled after going live.\n\n"
            "If not, it will restart the stream up to the configured\n"
            "number of retries below.",
            this
        );
        descLabel->setWordWrap(true);
        mainLayout->addWidget(descLabel);

        mainLayout->addSpacing(10);

        // Max retry row
        QHBoxLayout *retryRow = new QHBoxLayout();
        QLabel *retryLabel = new QLabel("Max auto-restart attempts:", this);
        m_spinBox = new QSpinBox(this);
        m_spinBox->setMinimum(0);
        m_spinBox->setMaximum(20);
        m_spinBox->setValue(transcode_get_max_retry());
        retryRow->addWidget(retryLabel);
        retryRow->addWidget(m_spinBox);
        mainLayout->addLayout(retryRow);

        mainLayout->addSpacing(10);

        // Buttons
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
        transcode_set_max_retry(m_spinBox->value());
        accept();
    }

private:
    QSpinBox *m_spinBox;
};
