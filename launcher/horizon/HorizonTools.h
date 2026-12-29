// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <QJsonObject>
#include <QJsonArray>
#include <QFile>
#include <QObject>
#include <QProcess>

class HorizonInstance;
class HorizonTools : public QObject {
    Q_OBJECT
   public:
    explicit HorizonTools(HorizonInstance* instance, QObject* parent = nullptr);
    ~HorizonTools() override;
    bool start(const QString& action, QJsonObject arguments = {});
    bool busy() const { return !m_requestPath.isEmpty(); }
    QString logPath() const { return m_log.fileName(); }
    void cancel();
    static QString activateBuild(HorizonInstance*, const QJsonObject& result);
    static QJsonArray orderedResourcePacks(const QJsonArray& packs, const QJsonArray& order);
    static QJsonArray enabledResourceOrder(const QJsonArray& packs);
    static QString matchingProvenance(const QString& build, const QString& provenance);
   signals:
    void completed(const QString& action, const QJsonObject& result);
    void failed(const QString& message);
    void progress(const QString& text);
    void busyChanged(bool busy);
   private:
    void finish(int exitCode, QProcess::ExitStatus status);
    void cleanup();
    HorizonInstance* m_instance;
    QProcess m_process;
    QByteArray m_output;
    QFile m_log;
    QString m_action, m_requestPath;
    bool m_cancelled = false;
};
