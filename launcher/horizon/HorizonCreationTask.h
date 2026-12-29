// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <QProcess>
#include <QNetworkReply>
#include <QPointer>
#include <QTemporaryFile>
#include <QLockFile>
#include "InstanceTask.h"

class HorizonCreationTask : public InstanceTask {
    Q_OBJECT
   public:
    HorizonCreationTask(QString build, QString player, QString arguments, QString files = {}, QString server = {}, bool collection = false)
        : m_files(std::move(files)), m_server(std::move(server)), m_collection(collection),
          m_build(std::move(build)), m_player(std::move(player)), m_arguments(std::move(arguments))
    {}
    void executeTask() override;
    bool abort() override;

   private:
    void download();
    void unpack(bool bundled);
    void check();
    void saveInstance();
    QString m_files, m_server;
    bool m_collection, m_auto = false, m_prepared = false;
    QTemporaryFile m_archive;
    QPointer<QNetworkReply> m_reply;
    std::unique_ptr<QLockFile> m_lock;
    QString m_build, m_player, m_arguments;
    QProcess m_check;
};
