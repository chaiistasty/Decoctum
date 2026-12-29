// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <QJsonArray>
#include <QWidget>
#include "ui/pages/BasePage.h"
class HorizonInstance;
class HorizonTools;
class QComboBox;
class QLabel;
class QLineEdit;
class QPlainTextEdit;
class QPushButton;
class QTableWidget;

class HorizonContentPage : public QWidget, public BasePage {
    Q_OBJECT
   public:
    HorizonContentPage(HorizonInstance*, bool packs, QWidget* parent = nullptr);
    QString id() const override { return m_packs ? "horizon-packs" : "horizon-mods"; }
    QString displayName() const override { return m_packs ? tr("Resource Packs") : tr("Mods"); }
    QIcon icon() const override;
    void openedImpl() override;
   private:
    void refresh();
    void populate();
    void updateActions();
    void request(const QString& action, const QJsonObject& arguments = {});
    void movePack(int offset);
    QJsonObject selected() const;
    HorizonInstance* m_instance;
    bool m_packs;
    bool m_populating = false;
    HorizonTools* m_tools;
    QComboBox* m_view;
    QComboBox* m_profile;
    QLineEdit* m_search;
    QTableWidget* m_table;
    QLabel* m_status;
    QLabel* m_details;
    QPlainTextEdit* m_log;
    QPushButton *m_install, *m_remove, *m_update, *m_build, *m_cancel, *m_refresh, *m_up, *m_down, *m_source, *m_settings;
    QJsonArray m_entries;
};
