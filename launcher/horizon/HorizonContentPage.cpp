// SPDX-License-Identifier: GPL-3.0-only
#include "HorizonContentPage.h"
#include "HorizonInstance.h"
#include "HorizonTools.h"
#include "HorizonDistribution.h"
#include "HorizonPortable.h"
#include <QTimer>
#include <QComboBox>
#include <QDesktopServices>
#include <QDir>
#include <QFileDialog>
#include <QHeaderView>
#include <QJsonDocument>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSaveFile>
#include <QTableWidget>
#include <QToolButton>
#include <QUrl>
#include <QVBoxLayout>

HorizonContentPage::HorizonContentPage(HorizonInstance* instance, bool packs, QWidget* parent)
    : QWidget(parent), m_instance(instance), m_packs(packs), m_tools(new HorizonTools(instance, this))
{
    auto* layout = new QVBoxLayout(this);
    m_status = new QLabel(packs ? tr("Manage packs in this instance. Higher rows have lower priority; later packs override earlier packs.")
                               : tr("Native Horizon packages only. Rust mods require a rebuild; Java JAR mods use the Java instance pages."), this);
    m_status->setWordWrap(true);
    layout->addWidget(m_status);
    auto* filter = new QHBoxLayout;
    m_view = new QComboBox(this);
    m_view->addItem(tr("Installed"));
    if (!packs)
        m_view->addItem(tr("Find native mods"));
    m_search = new QLineEdit(this);
    m_search->setPlaceholderText(packs ? tr("Filter packs") : tr("Search native mods"));
    m_search->setAccessibleName(packs ? tr("Filter resource packs") : tr("Search native mods"));
    m_refresh = new QPushButton(tr("Refresh"), this);
    filter->addWidget(m_view);
    filter->addWidget(m_search, 1);
    filter->addWidget(m_refresh);
    layout->addLayout(filter);
    m_table = new QTableWidget(0, 4, this);
    m_table->setObjectName(packs ? "horizonPackTable" : "horizonModTable");
    m_table->setHorizontalHeaderLabels({tr("Enabled"), packs ? tr("Pack") : tr("Mod"), packs ? tr("Priority") : tr("Version"), tr("Kind")});
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setSelectionMode(QAbstractItemView::SingleSelection);
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_table->verticalHeader()->hide();
    m_table->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
    m_table->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    m_table->setAlternatingRowColors(true);
    layout->addWidget(m_table, 1);
    auto* actions = new QHBoxLayout;
    m_install = new QPushButton(tr("Install file…"), this);
    m_remove = new QPushButton(tr("Remove"), this);
    m_update = new QPushButton(tr("Update"), this);
    m_up = new QPushButton(tr("Lower priority"), this);
    m_down = new QPushButton(tr("Higher priority"), this);
    m_source = new QPushButton(tr("Source"), this);
    m_settings = new QPushButton(tr("Settings folder"), this);
    for (auto* button : {m_install, m_remove, m_update, m_up, m_down, m_source, m_settings})
        actions->addWidget(button);
    m_update->setVisible(!packs);
    m_up->setVisible(packs);
    m_down->setVisible(packs);
    m_settings->setVisible(!packs);
    layout->addLayout(actions);
    m_details = new QLabel(tr("Select an item to see its source, license and compatibility details."), this);
    m_details->setWordWrap(true);
    m_details->setTextFormat(Qt::PlainText);
    m_details->setTextInteractionFlags(Qt::TextSelectableByMouse);
    layout->addWidget(m_details);
    auto* buildRow = new QHBoxLayout;
    m_profile = new QComboBox(this);
    m_profile->addItem(tr("Performance build"), "performance");
    m_profile->addItem(tr("Development build"), "dev");
    m_profile->addItem(tr("Release build"), "release");
    m_build = new QPushButton(tr("Build with enabled mods"), this);
    m_cancel = new QPushButton(tr("Cancel"), this);
    m_cancel->setEnabled(false);
    auto* logToggle = new QToolButton(this);
    logToggle->setText(tr("Show log"));
    logToggle->setCheckable(true);
    auto* exportLog = new QPushButton(tr("Export log…"), this);
    buildRow->addWidget(m_profile);
    buildRow->addWidget(m_build);
    buildRow->addStretch();
    buildRow->addWidget(m_cancel);
    buildRow->addWidget(logToggle);
    buildRow->addWidget(exportLog);
    m_profile->setVisible(!packs);
    m_build->setVisible(!packs);
    layout->addLayout(buildRow);
    m_log = new QPlainTextEdit(this);
    m_log->setReadOnly(true);
    m_log->setMaximumBlockCount(2000);
    m_log->setAccessibleName(tr("Horizon tools log"));
    m_log->setMaximumHeight(150);
    m_log->hide();
    layout->addWidget(m_log);
    connect(logToggle, &QToolButton::toggled, m_log, &QWidget::setVisible);
    connect(m_search, &QLineEdit::textChanged, this, &HorizonContentPage::populate);
    connect(m_view, &QComboBox::currentIndexChanged, this, &HorizonContentPage::refresh);
    connect(m_refresh, &QPushButton::clicked, this, &HorizonContentPage::refresh);
    connect(m_table, &QTableWidget::itemSelectionChanged, this, &HorizonContentPage::updateActions);
    connect(m_table, &QTableWidget::itemChanged, this, [this](QTableWidgetItem* item) {
        if (!m_populating && item->column() == 0) {
            const auto entry = m_entries.at(item->data(Qt::UserRole).toInt()).toObject();
            request(m_packs ? "pack-toggle" : "mod-toggle", {{"id", entry.value("id")}, {"enabled", item->checkState() == Qt::Checked}});
        }
    });
    connect(m_install, &QPushButton::clicked, this, [this] {
        if (!m_packs && m_view->currentIndex() == 1) {
            request("mod-install", {{"id", selected().value("id")}});
            return;
        }
        const auto file = QFileDialog::getOpenFileName(this, m_packs ? tr("Install resource pack") : tr("Install Horizon mod"),
                                                      m_instance->gameRoot(), m_packs ? tr("Resource packs (*.zip)") : tr("Horizon mods (*.hmod *.hnmod)"));
        if (!file.isEmpty())
            request(m_packs ? "pack-install" : "mod-install", {{"path", file}});
    });
    connect(m_remove, &QPushButton::clicked, this, [this] { request(m_packs ? "pack-remove" : "mod-remove", {{"id", selected().value("id")}}); });
    connect(m_update, &QPushButton::clicked, this, [this] { request("mod-update", {{"id", selected().value("id")}}); });
    connect(m_up, &QPushButton::clicked, this, [this] { movePack(-1); });
    connect(m_down, &QPushButton::clicked, this, [this] { movePack(1); });
    connect(m_build, &QPushButton::clicked, this, [this] { request("build", {{"profile", m_profile->currentData().toString()}}); });
    connect(m_cancel, &QPushButton::clicked, m_tools, &HorizonTools::cancel);
    connect(m_source, &QPushButton::clicked, this, [this] {
        const auto entry = selected();
        const QUrl url(entry.value("page").toString());
        if (url.scheme() == "https" || url.scheme() == "http")
            QDesktopServices::openUrl(url);
    });
    connect(m_settings, &QPushButton::clicked, this, [this] {
        const auto folder = m_instance->launchSpec().minecraftVersion() == "26.4.1"
            ? m_instance->gameRoot() + "/horizon-mods/.horizon-mod-data" : m_instance->instanceConfigFolder();
        QDir().mkpath(folder);
        QDesktopServices::openUrl(QUrl::fromLocalFile(folder));
    });
    connect(exportLog, &QPushButton::clicked, this, [this] {
        const auto path = QFileDialog::getSaveFileName(this, tr("Export Horizon tools log"), m_instance->gameRoot() + "/horizon-build.log", tr("Log files (*.log)"));
        if (path.isEmpty())
            return;
        QSaveFile file(path);
        QFile original(m_tools->logPath());
        const auto bytes = original.open(QIODevice::ReadOnly) ? original.readAll() : m_log->toPlainText().toUtf8();
        if (!file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size() || !file.commit())
            m_status->setText(tr("Could not save the log. Choose a writable location."));
    });
    connect(m_tools, &HorizonTools::progress, this, [this](const QString& text) {
        m_log->moveCursor(QTextCursor::End);
        m_log->insertPlainText(text);
    });
    connect(m_tools, &HorizonTools::busyChanged, this, &HorizonContentPage::updateActions);
    connect(instance, &BaseInstance::runningStatusChanged, this, &HorizonContentPage::updateActions);
    connect(instance, &HorizonInstance::contentBusyChanged, this, &HorizonContentPage::updateActions);
    connect(m_tools, &HorizonTools::failed, this, [this](const QString& text) {
        m_status->setText(text);
        m_log->appendPlainText(text);
        populate();
        updateActions();
    });
    connect(m_tools, &HorizonTools::completed, this, [this](const QString& action, const QJsonObject& result) {
        if (action == "mods-list" || action == "catalog" || action == "packs-list") {
            m_entries = result.value(m_packs ? "packs" : "mods").toArray();
            if (m_packs)
                m_entries = HorizonTools::orderedResourcePacks(m_entries, result.value("order").toArray());
            m_status->setText(m_entries.isEmpty() ? (m_packs ? tr("No resource packs installed. Use Install file to add a ZIP.")
                                                            : tr("No mods installed. Install a file or browse the collection."))
                                                 : tr("%1 items · metadata does not certify in-game compatibility").arg(m_entries.size()));
            populate();
        } else if (action == "build") {
            const auto error = HorizonTools::activateBuild(m_instance, result);
            m_status->setText(error.isEmpty() ? tr("Build completed and selected. Launch the game to test its mods. The previous build is preserved.") : error);
            m_log->appendPlainText(m_status->text());
        } else {
            m_log->appendPlainText(tr("%1 completed.").arg(action));
            refresh();
        }
    });
    updateActions();
}

QIcon HorizonContentPage::icon() const { return QIcon::fromTheme(m_packs ? "resourcepacks" : "loadermods"); }
void HorizonContentPage::openedImpl() { refresh(); }
void HorizonContentPage::request(const QString& action, const QJsonObject& arguments)
{
    if (m_tools->busy())
        return;
    m_log->appendPlainText(tr("Starting %1…").arg(action));
    m_status->setText(action == "build" ? tr("Building enabled native mods. Compiler output is in Show log. Your current build stays selected until success.") : tr("Working…"));
    if (m_instance->launchSpec().minecraftVersion() == "26.4.1") {
        if (m_instance->isRunning() || m_instance->isContentBusy()) {
            m_status->setText(tr("Close the game and wait for other operations to finish."));
            return;
        }
        // Rebuilding a table during its own itemChanged signal deletes the active item.
        QJsonObject result;
        const auto error = HorizonPortable::manage(m_instance->gameRoot(), HorizonDistribution::bundledData(), action, arguments, result);
        QTimer::singleShot(0, this, [this, action, result, error] {
            if (error.isEmpty())
                emit m_tools->completed(action, result);
            else
                emit m_tools->failed(error);
        });
        return;
    }
    m_tools->start(action, arguments);
}
void HorizonContentPage::refresh()
{
    const bool portable = m_instance->launchSpec().minecraftVersion() == "26.4.1";
    m_profile->setVisible(!m_packs && !portable);
    m_build->setVisible(!m_packs && !portable);
    m_cancel->setVisible(!portable);
    if (!m_packs) {
        m_view->setItemText(1, portable ? tr("Decoctum collection") : tr("Find native mods"));
        m_update->setText(portable ? tr("Restore bundled version") : tr("Update"));
        m_search->setPlaceholderText(portable ? tr("Search Horizon mods") : tr("Search native mods"));
    }
    request(m_packs ? "packs-list" : m_view->currentIndex() == 1 ? "catalog" : "mods-list");
}
QJsonObject HorizonContentPage::selected() const
{
    const auto* item = m_table->item(m_table->currentRow(), 0);
    return item ? m_entries.at(item->data(Qt::UserRole).toInt()).toObject() : QJsonObject{};
}
void HorizonContentPage::populate()
{
    m_populating = true;
    m_table->setRowCount(0);
    for (qsizetype index = 0; index < m_entries.size(); ++index) {
        const auto entry = m_entries.at(index).toObject();
        if (!QJsonDocument(entry).toJson(QJsonDocument::Compact).contains(m_search->text().toUtf8()) &&
            !entry.value("title").toString().contains(m_search->text(), Qt::CaseInsensitive) &&
            !entry.value("id").toString().contains(m_search->text(), Qt::CaseInsensitive))
            continue;
        const auto row = m_table->rowCount();
        m_table->insertRow(row);
        auto* enabled = new QTableWidgetItem;
        enabled->setData(Qt::UserRole, index);
        enabled->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable);
        if (m_view->currentIndex() == 0) {
            enabled->setFlags(enabled->flags() | Qt::ItemIsUserCheckable);
            enabled->setCheckState(entry.value("enabled").toBool() ? Qt::Checked : Qt::Unchecked);
        }
        m_table->setItem(row, 0, enabled);
        m_table->setItem(row, 1, new QTableWidgetItem(entry.value("title").toString(entry.value("id").toString())));
        m_table->setItem(row, 2, new QTableWidgetItem(m_packs ? (entry.value("enabled").toBool() ? QString::number(index + 1) : tr("Off"))
                                                         : entry.value("version").toString()));
        m_table->setItem(row, 3, new QTableWidgetItem(entry.value("kind").toString()));
    }
    m_populating = false;
    updateActions();
}
void HorizonContentPage::updateActions()
{
    const auto entry = selected();
    const bool idle = !m_instance->isContentBusy() && !m_instance->isRunning();
    const bool installed = m_view->currentIndex() == 0;
    const bool hasSelection = !entry.isEmpty();
    m_view->setEnabled(idle);
    m_table->setEnabled(idle);
    m_refresh->setEnabled(idle);
    m_install->setText(installed ? tr("Install file…") : tr("Install selected"));
    m_install->setEnabled(idle && (installed || hasSelection));
    m_remove->setEnabled(idle && installed && hasSelection);
    m_update->setEnabled(idle && installed && hasSelection);
    const auto enabledCount = HorizonTools::enabledResourceOrder(m_entries).size();
    m_up->setEnabled(idle && hasSelection && entry.value("enabled").toBool() && m_table->currentRow() > 0 && m_search->text().isEmpty());
    m_down->setEnabled(idle && hasSelection && entry.value("enabled").toBool() && m_table->currentRow() + 1 < enabledCount && m_search->text().isEmpty());
    m_build->setEnabled(idle);
    m_profile->setEnabled(idle);
    m_cancel->setEnabled(m_tools->busy());
    const auto scheme = QUrl(entry.value("page").toString()).scheme();
    m_source->setEnabled(hasSelection && (scheme == "https" || scheme == "http"));
    m_settings->setEnabled(idle);
    if (hasSelection) {
        QStringList details;
        const auto compatibility = entry.value("compatibility").toObject();
        if (!compatibility.value("game").toString().isEmpty())
            details << tr("Compatibility: Minecraft %1. Rebuild and test after native mod changes.").arg(compatibility.value("game").toString());
        for (const auto& field : {QString("summary"), QString("description"), QString("license"), QString("source"), QString("dependencies"), QString("support")}) {
            const auto value = entry.value(field);
            if (!value.isUndefined() && !value.isNull())
                details << field + ": " + (value.isString() ? value.toString() : QString::fromUtf8(QJsonDocument(QJsonObject{{field, value}}).toJson(QJsonDocument::Compact)));
        }
        m_details->setText(details.isEmpty() ? tr("No additional metadata supplied. Test this package in a separate world before using it in a saved game.") : details.join('\n'));
    } else {
        m_details->setText(tr("Select an item to see its source, license and compatibility details."));
    }
    if (m_instance->isRunning())
        m_status->setText(tr("Close the game to change its mods or resource packs."));
}
void HorizonContentPage::movePack(int offset)
{
    auto order = HorizonTools::enabledResourceOrder(m_entries);
    const auto row = m_table->currentRow();
    if (row < 0 || row + offset < 0 || row + offset >= order.size())
        return;
    const auto moved = order.takeAt(row);
    order.insert(row + offset, moved);
    request("pack-order", {{"order", order}});
}
