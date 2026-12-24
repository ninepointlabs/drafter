#pragma once

#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QObject>
#include <QPointer>
#include <QProcess>
#include <QString>
#include <QStringList>

class AiEngine : public QObject {
    Q_OBJECT
public:
    explicit AiEngine(QObject *parent = nullptr);
    ~AiEngine() override;

    struct CliSpec {
        QString id;
        QString executable;
        QStringList args; // "{prompt}" is replaced with the prompt text; if absent, prompt is sent on stdin.
        bool promptOnStdin = false;
    };

    // Discovers available providers in priority order: installed CLIs first, then custom CLIs, then API key providers.
    QStringList availableProviders() const;

    // Built-in known CLI specs (plus any custom_clis from ~/.config/drafter/config.json).
    static QList<CliSpec> knownCliSpecs();

    bool isBusy() const { return m_busy; }

    // Sends documentText + instruction to the selected provider and streams chunks via chunkReceived().
    // Valid provider ids: "claude", "agy", "gemini-api", "anthropic-api".
    void run(const QString &provider, const QString &documentText, const QString &instruction);

    void cancel();

    // API key config stored in ~/.config/drafter/config.json (env vars take precedence).
    static QString geminiApiKey();
    static QString anthropicApiKey();
    static QString configPath();
    static bool saveApiKeys(const QString &geminiKey, const QString &anthropicKey, QString *error = nullptr);

signals:
    void busyChanged(bool busy);
    void chunkReceived(const QString &chunk);
    void finished(const QString &fullText, bool ok, const QString &error);

private:
    void runCli(const QString &program, const QStringList &args, const QString &prompt, bool promptOnStdin = true);
    void runGeminiApi(const QString &key, const QString &prompt);
    void runAnthropicApi(const QString &key, const QString &prompt);
    void finish(bool ok, const QString &error);
    void setBusy(bool busy);
    static QString buildPrompt(const QString &documentText, const QString &instruction);
    static QString readConfigKey(const QString &key);

    QNetworkAccessManager m_net;
    QPointer<QProcess> m_process;
    QPointer<QNetworkReply> m_reply;
    QString m_accumulated;
    QByteArray m_sseBuffer;
    bool m_busy = false;
    bool m_cancelled = false;
};
