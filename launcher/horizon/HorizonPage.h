// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <QWidget>
#include "HorizonLaunchSpec.h"
#include "ui/pages/BasePage.h"

class NewInstanceDialog;
class HorizonInstance;
class QLineEdit;
class QLabel;
class QCheckBox;
class HorizonPage : public QWidget, public BasePage {
    Q_OBJECT
   public:
    explicit HorizonPage(NewInstanceDialog* dialog, QWidget* parent = nullptr);
    explicit HorizonPage(HorizonInstance* instance, QWidget* parent = nullptr);
    QString id() const override { return "horizon"; }
    QString displayName() const override { return tr("Horizon (Rust Edition)"); }
    QIcon icon() const override { return QIcon::fromTheme("minecraft"); }
    void openedImpl() override { refresh(); }
    bool apply() override;

   private:
    void createUi(const HorizonLaunchSpec& spec);
    HorizonLaunchSpec currentSpec() const;
    void refresh();
    NewInstanceDialog* m_dialog = nullptr;
    HorizonInstance* m_instance = nullptr;
    QLineEdit* m_build;
    QLineEdit *m_files = nullptr, *m_server = nullptr;
    QCheckBox* m_collection = nullptr;
    QLineEdit* m_player;
    QLineEdit* m_arguments;
    QLabel* m_status;
};
