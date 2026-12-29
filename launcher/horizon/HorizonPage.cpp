// SPDX-License-Identifier: GPL-3.0-only
#include "HorizonPage.h"
#include <QCheckBox>
#include <QDir>
#include <QFileDialog>
#include <QFormLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QProcess>
#include <QPushButton>
#include <QStandardPaths>
#include <QVBoxLayout>
#include "HorizonCreationTask.h"
#include "HorizonInstance.h"
#include "ui/dialogs/NewInstanceDialog.h"

HorizonPage::HorizonPage(NewInstanceDialog* dialog, QWidget* parent) : QWidget(parent), m_dialog(dialog)
{
    HorizonLaunchSpec spec;
    spec.buildDirectory = qEnvironmentVariable("HORIZON_INSTALL_DIR");
    spec.gameDirectory = QDir::tempPath();
    createUi(spec);
}

HorizonPage::HorizonPage(HorizonInstance* instance, QWidget* parent) : QWidget(parent), m_instance(instance)
{
    createUi(instance->launchSpec());
    connect(instance, &HorizonInstance::horizonBuildChanged, m_build, &QLineEdit::setText);
    connect(instance, &HorizonInstance::contentBusyChanged, this, [this](bool busy) { setEnabled(!busy); });
}

void HorizonPage::createUi(const HorizonLaunchSpec& spec)
{
    auto* layout = new QVBoxLayout(this);
    auto* description = new QLabel(tr("Play Minecraft through the native Horizon Rust engine with a local player name. No Microsoft "
                                      "account is required for local play."),
                                   this);
    description->setWordWrap(true);
    layout->addWidget(description);

    auto* form = new QFormLayout;
    form->setFieldGrowthPolicy(QFormLayout::ExpandingFieldsGrow);
    m_build = new QLineEdit(spec.buildDirectory, this);
    m_build->setAccessibleName(tr("Horizon build folder"));
    m_build->setPlaceholderText(m_dialog ? tr("Automatic download · Horizon 26.4.1") : tr("Choose a prepared Horizon release folder"));
    auto* browse = new QPushButton(tr("Browse…"), this);
    auto* path = new QHBoxLayout;
    path->addWidget(m_build, 1);
    path->addWidget(browse);
    form->addRow(tr("Horizon build:"), path);
    if (m_dialog) {
        auto addSource = [this, form](const QString& title, const QString& hint, bool directory) {
            auto* field = new QLineEdit(this);
            field->setPlaceholderText(hint);
            field->setAccessibleName(title);
            auto* choose = new QPushButton(tr("Browse…"), this);
            auto* row = new QHBoxLayout;
            row->addWidget(field);
            row->addWidget(choose);
            form->addRow(title, row);
            connect(choose, &QPushButton::clicked, this, [this, field, directory] {
                const auto value = directory ? QFileDialog::getExistingDirectory(this, tr("Minecraft folder or Prism instance"))
                                             : QFileDialog::getOpenFileName(this, tr("Minecraft 26.4.1 server JAR"), {}, tr("Java archives (*.jar)"));
                if (!value.isEmpty())
                    field->setText(value);
            });
            connect(field, &QLineEdit::textChanged, this, [this] { if (isOpened) refresh(); });
            auto update = [field, choose](const QString& path) {
                field->setEnabled(path.trimmed().isEmpty());
                choose->setEnabled(field->isEnabled());
            };
            connect(m_build, &QLineEdit::textChanged, this, update);
            update(m_build->text());
            return field;
        };
        m_files = addSource(tr("Minecraft files:"), tr("Default installation or choose a Prism instance"), true);
        m_server = addSource(tr("Server JAR:"), tr("Official installation only · optional for Prism"), false);
        m_collection = new QCheckBox(tr("Install Decoctum mods for Horizon 26.4.1"), this);
        m_collection->setChecked(true);
        connect(m_collection, &QCheckBox::toggled, this, [this] { if (isOpened) refresh(); });
        form->addRow(QString(), m_collection);
    }
    if (m_instance) {
        auto* previous = new QPushButton(tr("Restore previous build"), this);
        form->addRow(QString(), previous);
        connect(previous, &QPushButton::clicked, this, [this] {
            auto spec = m_instance->launchSpec();
            spec.buildDirectory = m_instance->settings()->get("HorizonPreviousBuild").toString();
            const auto error = spec.validate();
            if (!error.isEmpty()) {
                m_status->setText(tr("The previous build is unavailable: %1").arg(error));
                return;
            }
            if (m_instance->isRunning() || m_instance->isContentBusy()) {
                m_status->setText(tr("Close the game and finish the active operation before restoring a build."));
                return;
            }
            m_instance->selectBuild(spec.buildDirectory);
        });
    }
    m_player = new QLineEdit(spec.playerName, this);
    m_player->setAccessibleName(tr("Local player name"));
    m_player->setMaxLength(16);
    form->addRow(tr("Local player name:"), m_player);
    m_arguments = new QLineEdit(spec.extraArguments.join(' '), this);
    if (m_instance)
        m_arguments->setText(m_instance->settings()->get("HorizonArguments").toString());
    m_arguments->setAccessibleName(tr("Extra Horizon arguments"));
    m_arguments->setPlaceholderText(tr("Optional, for example --render-distance 6"));
    form->addRow(tr("Game arguments:"), m_arguments);
    layout->addLayout(form);

    m_status = new QLabel(this);
    m_status->setWordWrap(true);
    m_status->setTextInteractionFlags(Qt::TextSelectableByMouse);
    layout->addWidget(m_status);
    auto* scope = new QLabel(m_dialog ? tr("Leave the build folder blank to install Horizon automatically. First setup requires your own Minecraft 26.4.1 files and Java 25. You can also browse to an existing prepared build.")
                                    : tr("Use Mods and Resource Packs to manage this instance. Servers that require Microsoft authentication still require an authenticated account."), this);
    scope->setWordWrap(true);
    layout->addWidget(scope);
    layout->addStretch();
    connect(browse, &QPushButton::clicked, this, [this] {
        const auto folder = QFileDialog::getExistingDirectory(this, tr("Select a prepared Horizon build"), m_build->text());
        if (!folder.isEmpty())
            m_build->setText(folder);
    });
    for (auto* edit : { m_build, m_player, m_arguments })
        connect(edit, &QLineEdit::textChanged, this, [this] {
            if (isOpened)
                refresh();
        });
    setTabOrder(m_build, browse);
    setTabOrder(browse, m_player);
    setTabOrder(m_player, m_arguments);
}

HorizonLaunchSpec HorizonPage::currentSpec() const
{
    return { m_build->text().trimmed(), m_instance ? m_instance->gameRoot() : QDir::tempPath(), m_player->text().trimmed(),
             QProcess::splitCommand(m_arguments->text()) };
}

void HorizonPage::refresh()
{
    const auto spec = currentSpec();
    const bool automatic = m_dialog && spec.buildDirectory.isEmpty();
    const auto version = automatic ? QStringLiteral("26.4.1") : spec.minecraftVersion();
    const auto error = automatic ? spec.validateProfile() : spec.validate();
    m_status->setText(!error.isEmpty() ? error : automatic ? tr("Horizon 26.4.1 will be installed or reused. No Rust compiler is needed.")
                                                            : tr("Minecraft %1 · Resources checked before launch.").arg(version));
    if (m_dialog) {
        m_collection->setEnabled(automatic);
        m_dialog->setSuggestedPack(
            tr("Horizon %1").arg(version),
            error.isEmpty() ? new HorizonCreationTask(spec.buildDirectory, spec.playerName, m_arguments->text(),
                                                      m_files->text().trimmed(), m_server->text().trimmed(),
                                                      automatic && m_collection->isChecked()) : nullptr);
    }
}

bool HorizonPage::apply()
{
    if (!m_instance)
        return true;
    const auto spec = currentSpec();
    const auto error = spec.validate();
    if (!error.isEmpty()) {
        QMessageBox::warning(this, tr("Horizon settings"), error);
        return false;
    }
    SettingsObject::Lock lock(m_instance->settings());
    m_instance->selectBuild(spec.buildDirectory);
    m_instance->settings()->set("OfflinePlayerName", spec.playerName);
    m_instance->settings()->set("HorizonArguments", m_arguments->text());
    return true;
}
