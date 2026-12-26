#include "aiengine.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkRequest>
#include <QSaveFile>
#include <QStandardPaths>

AiEngine::AiEngine(QObject *parent) : QObject(parent) {}

AiEngine::~AiEngine() {
    m_cancelled = true;
    if (m_process) {
        m_process->disconnect();
        if (m_process->state() != QProcess::NotRunning) {
            m_process->kill();
            m_process->waitForFinished(1000);
        }
        m_process.clear();
    }
    if (m_reply) {
        m_reply->disconnect();
        m_reply->abort();
        m_reply.clear();
    }
}

QString AiEngine::configPath() {
    const QString env = qEnvironmentVariable("DRAFTER_CONFIG_PATH").trimmed();
    return env.isEmpty() ? QDir::homePath() + "/.config/drafter/config.json" : env;
}

QString AiEngine::readConfigKey(const QString &key) {
    QFile f(configPath());
    if (!f.open(QIODevice::ReadOnly))
        return QString();
    const QJsonObject obj = QJsonDocument::fromJson(f.readAll()).object();
    return obj.value(key).toString().trimmed();
}

QString AiEngine::geminiApiKey() {
    const QString env = qEnvironmentVariable("GEMINI_API_KEY").trimmed();
    return env.isEmpty() ? readConfigKey("gemini_api_key") : env;
}

QString AiEngine::anthropicApiKey() {
    const QString env = qEnvironmentVariable("ANTHROPIC_API_KEY").trimmed();
    return env.isEmpty() ? readConfigKey("anthropic_api_key") : env;
}

bool AiEngine::saveApiKeys(const QString &geminiKey, const QString &anthropicKey, QString *error) {
    const QString path = configPath();
    const QString dir = QFileInfo(path).absolutePath();
    if (!QDir().mkpath(dir)) {
        if (error)
            *error = tr("Could not create config folder %1.").arg(dir);
        return false;
    }
    QJsonObject obj;
    QFile existing(path);
    if (existing.open(QIODevice::ReadOnly))
        obj = QJsonDocument::fromJson(existing.readAll()).object();
    if (!geminiKey.trimmed().isEmpty())
        obj.insert("gemini_api_key", geminiKey.trimmed());
    if (!anthropicKey.trimmed().isEmpty())
        obj.insert("anthropic_api_key", anthropicKey.trimmed());

    QSaveFile file(path);
    file.setDirectWriteFallback(false);
    if (!file.open(QIODevice::WriteOnly)) {
        if (error)
            *error = tr("Could not write %1.").arg(path);
        return false;
    }
    file.write(QJsonDocument(obj).toJson(QJsonDocument::Indented));
    if (!file.commit()) {
        if (error)
            *error = tr("Could not save %1.").arg(path);
        return false;
    }
    QFile::setPermissions(path, QFile::ReadOwner | QFile::WriteOwner);
    return true;
}

QList<AiEngine::CliSpec> AiEngine::knownCliSpecs() {
    QList<CliSpec> specs{
        {"claude", "claude", {"-p", "--output-format", "text"}, true},
        {"agy", "agy", {"--output-format", "text", "-p={prompt}"}, false},
        {"muse", "muse", {"exec", "{prompt}"}, false},
        {"grok", "grok", {"--output-format", "plain", "-p", "{prompt}"}, false},
        {"gemini", "gemini", {"-p", "{prompt}"}, false},
        {"codex", "codex", {"exec", "{prompt}"}, false},
        {"opencode", "opencode", {"run", "{prompt}"}, false},
        {"llm", "llm", {}, true},
    };

    QFile f(configPath());
    if (f.open(QIODevice::ReadOnly)) {
        const QJsonObject obj = QJsonDocument::fromJson(f.readAll()).object();
        const QJsonArray custom = obj.value("custom_clis").toArray();
        for (const QJsonValue &val : custom) {
            const QJsonObject entry = val.toObject();
            const QString id = entry.value("id").toString().trimmed();
            const QString exe = entry.value("executable").toString().trimmed();
            if (id.isEmpty() || exe.isEmpty())
                continue;
            QStringList args;
            for (const QJsonValue &a : entry.value("args").toArray())
                args << a.toString();
            const bool stdinMode = entry.value("stdin").toBool(!args.contains("{prompt}") && args.filter("{prompt}").isEmpty());
            specs.append({id, exe, args, stdinMode});
        }
    }
    return specs;
}

QStringList AiEngine::availableProviders() const {
    QStringList list;
    for (const CliSpec &spec : knownCliSpecs()) {
        if (!QStandardPaths::findExecutable(spec.executable).isEmpty() && !list.contains(spec.id))
            list << spec.id;
    }
    if (!geminiApiKey().isEmpty() && !list.contains("gemini-api"))
        list << "gemini-api";
    if (!anthropicApiKey().isEmpty() && !list.contains("anthropic-api"))
        list << "anthropic-api";
    if (list.isEmpty())
        list << "claude" << "agy";
    return list;
}

QString AiEngine::buildPrompt(const QString &documentText, const QString &instruction) {
    return QStringLiteral(
               "You are editing a Markdown draft directly inside a writing app. "
               "Return ONLY the revised Markdown body text with no commentary, no preamble, "
               "and no outer code fences wrapping the whole document.\n\n"
               "USER INSTRUCTION:\n%1\n\n"
               "CURRENT DOCUMENT:\n%2")
        .arg(instruction.trimmed(), documentText);
}

void AiEngine::setBusy(bool busy) {
    if (m_busy == busy)
        return;
    m_busy = busy;
    emit busyChanged(busy);
}

void AiEngine::run(const QString &provider, const QString &documentText, const QString &instruction) {
    if (m_process) {
        m_process->disconnect();
        if (m_process->state() != QProcess::NotRunning) {
            m_process->kill();
            m_process->waitForFinished(1000);
        }
        m_process->deleteLater();
        m_process.clear();
    }
    if (m_reply) {
        m_reply->disconnect();
        m_reply->abort();
        m_reply->deleteLater();
        m_reply.clear();
    }
    setBusy(false);

    m_accumulated.clear();
    m_sseBuffer.clear();
    m_cancelled = false;
    const QString prompt = buildPrompt(documentText, instruction);

    if (provider == "gemini-api") {
        const QString key = geminiApiKey();
        if (key.isEmpty()) {
            emit finished(QString(), false, tr("GEMINI_API_KEY is not configured."));
            return;
        }
        runGeminiApi(key, prompt);
        return;
    }
    if (provider == "anthropic-api") {
        const QString key = anthropicApiKey();
        if (key.isEmpty()) {
            emit finished(QString(), false, tr("ANTHROPIC_API_KEY is not configured."));
            return;
        }
        runAnthropicApi(key, prompt);
        return;
    }

    for (const CliSpec &spec : knownCliSpecs()) {
        if (spec.id != provider)
            continue;
        const QString exe = QStandardPaths::findExecutable(spec.executable);
        if (exe.isEmpty()) {
            emit finished(QString(), false, tr("%1 CLI was not found in PATH.").arg(spec.executable));
            return;
        }
        QStringList expandedArgs;
        expandedArgs.reserve(spec.args.size());
        for (QString arg : spec.args) {
            arg.replace("{prompt}", prompt);
            expandedArgs << arg;
        }
        runCli(exe, expandedArgs, prompt, spec.promptOnStdin);
        return;
    }

    emit finished(QString(), false, tr("Unknown AI provider: %1").arg(provider));
}

void AiEngine::runCli(const QString &program, const QStringList &args, const QString &prompt, bool promptOnStdin) {
    auto *proc = new QProcess(this);
    m_process = proc;
    setBusy(true);

    connect(proc, &QProcess::readyReadStandardOutput, this, [this, proc] {
        if (m_process != proc)
            return;
        const QString chunk = QString::fromUtf8(proc->readAllStandardOutput());
        if (!chunk.isEmpty()) {
            m_accumulated += chunk;
            emit chunkReceived(chunk);
        }
    });

    connect(proc, &QProcess::errorOccurred, this, [this, proc](QProcess::ProcessError errCode) {
        if (m_process != proc || m_cancelled || errCode != QProcess::FailedToStart)
            return;
        const QString err = proc->errorString();
        m_process.clear();
        proc->deleteLater();
        finish(false, err);
    });

    connect(proc, qOverload<int, QProcess::ExitStatus>(&QProcess::finished), this,
            [this, proc](int exitCode, QProcess::ExitStatus status) {
                if (m_process != proc)
                    return;
                const QString tail = QString::fromUtf8(proc->readAllStandardOutput());
                if (!tail.isEmpty()) {
                    m_accumulated += tail;
                    emit chunkReceived(tail);
                }
                const QString stderrText = QString::fromUtf8(proc->readAllStandardError()).trimmed();
                m_process.clear();
                proc->deleteLater();
                if (m_cancelled) {
                    finish(false, tr("Cancelled."));
                    return;
                }
                if (status == QProcess::NormalExit && exitCode == 0) {
                    finish(true, QString());
                } else {
                    finish(false, stderrText.isEmpty() ? tr("AI command exited with code %1.").arg(exitCode) : stderrText);
                }
            });

    proc->start(program, args);
    if (promptOnStdin)
        proc->write(prompt.toUtf8());
    proc->closeWriteChannel();
}

void AiEngine::runGeminiApi(const QString &key, const QString &prompt) {
    const QUrl url(QStringLiteral(
                       "https://generativelanguage.googleapis.com/v1beta/models/gemini-2.5-flash:streamGenerateContent?alt=sse&key=%1")
                       .arg(QUrl::toPercentEncoding(key)));
    QNetworkRequest req(url);
    req.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");

    const QJsonObject payload{
        {"contents", QJsonArray{QJsonObject{{"parts", QJsonArray{QJsonObject{{"text", prompt}}}}}}}};

    auto *reply = m_net.post(req, QJsonDocument(payload).toJson(QJsonDocument::Compact));
    m_reply = reply;
    setBusy(true);

    connect(reply, &QNetworkReply::readyRead, this, [this, reply] {
        if (m_reply != reply)
            return;
        m_sseBuffer += reply->readAll();
        while (true) {
            const qsizetype nl = m_sseBuffer.indexOf('\n');
            if (nl < 0)
                break;
            QByteArray line = m_sseBuffer.left(nl).trimmed();
            m_sseBuffer.remove(0, nl + 1);
            if (!line.startsWith("data:"))
                continue;
            const QByteArray jsonBytes = line.mid(5).trimmed();
            if (jsonBytes.isEmpty() || jsonBytes == "[DONE]")
                continue;
            const QJsonObject obj = QJsonDocument::fromJson(jsonBytes).object();
            const QJsonArray candidates = obj.value("candidates").toArray();
            if (candidates.isEmpty())
                continue;
            const QJsonArray parts = candidates.first().toObject().value("content").toObject().value("parts").toArray();
            for (const QJsonValue &part : parts) {
                const QString text = part.toObject().value("text").toString();
                if (!text.isEmpty()) {
                    m_accumulated += text;
                    emit chunkReceived(text);
                }
            }
        }
    });

    connect(reply, &QNetworkReply::finished, this, [this, reply] {
        if (m_reply != reply)
            return;
        const bool ok = (reply->error() == QNetworkReply::NoError);
        const QString err = ok ? QString() : reply->errorString();
        m_reply.clear();
        reply->deleteLater();
        finish(!m_cancelled && ok, m_cancelled ? tr("Cancelled.") : err);
    });
}

void AiEngine::runAnthropicApi(const QString &key, const QString &prompt) {
    QNetworkRequest req(QUrl("https://api.anthropic.com/v1/messages"));
    req.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");
    req.setRawHeader("x-api-key", key.toUtf8());
    req.setRawHeader("anthropic-version", "2023-06-01");

    const QJsonObject payload{
        {"model", "claude-sonnet-4-20250514"},
        {"max_tokens", 4096},
        {"stream", true},
        {"messages", QJsonArray{QJsonObject{{"role", "user"}, {"content", prompt}}}}};

    auto *reply = m_net.post(req, QJsonDocument(payload).toJson(QJsonDocument::Compact));
    m_reply = reply;
    setBusy(true);

    connect(reply, &QNetworkReply::readyRead, this, [this, reply] {
        if (m_reply != reply)
            return;
        m_sseBuffer += reply->readAll();
        while (true) {
            const qsizetype nl = m_sseBuffer.indexOf('\n');
            if (nl < 0)
                break;
            QByteArray line = m_sseBuffer.left(nl).trimmed();
            m_sseBuffer.remove(0, nl + 1);
            if (!line.startsWith("data:"))
                continue;
            const QByteArray jsonBytes = line.mid(5).trimmed();
            if (jsonBytes.isEmpty())
                continue;
            const QJsonObject obj = QJsonDocument::fromJson(jsonBytes).object();
            if (obj.value("type").toString() == "content_block_delta") {
                const QString text = obj.value("delta").toObject().value("text").toString();
                if (!text.isEmpty()) {
                    m_accumulated += text;
                    emit chunkReceived(text);
                }
            }
        }
    });

    connect(reply, &QNetworkReply::finished, this, [this, reply] {
        if (m_reply != reply)
            return;
        const bool ok = (reply->error() == QNetworkReply::NoError);
        const QString err = ok ? QString() : reply->errorString();
        m_reply.clear();
        reply->deleteLater();
        finish(!m_cancelled && ok, m_cancelled ? tr("Cancelled.") : err);
    });
}

void AiEngine::cancel() {
    m_cancelled = true;
    if (m_process) {
        m_process->kill();
    }
    if (m_reply) {
        m_reply->abort();
    }
}

void AiEngine::finish(bool ok, const QString &error) {
    setBusy(false);
    emit finished(m_accumulated, ok, error);
}
