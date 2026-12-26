#include "gitrepo.h"

#include <QDir>
#include <QFileInfo>
#include <QProcess>

GitRepo::GitRepo(QObject *parent) : QObject(parent) {}

void GitRepo::setRoot(const QString &path) {
    m_root = path;
}

GitResult GitRepo::run(const QStringList &args) const {
    GitResult res;
    if (m_root.isEmpty()) {
        res.error = tr("Workspace path is not set.");
        return res;
    }
    QProcess proc;
    proc.setWorkingDirectory(m_root);
    proc.start("git", args);
    if (!proc.waitForStarted(3000)) {
        res.error = tr("Could not start git.");
        return res;
    }
    if (!proc.waitForFinished(10000)) {
        proc.kill();
        res.error = tr("git command timed out.");
        return res;
    }
    res.output = QString::fromUtf8(proc.readAllStandardOutput());
    res.error = QString::fromUtf8(proc.readAllStandardError()).trimmed();
    res.ok = (proc.exitStatus() == QProcess::NormalExit && proc.exitCode() == 0);
    return res;
}

bool GitRepo::ensureInitialized(QString *error) {
    if (m_root.isEmpty()) {
        if (error)
            *error = tr("Workspace path is not set.");
        return false;
    }
    if (!QDir().mkpath(m_root)) {
        if (error)
            *error = tr("Could not create workspace folder %1.").arg(m_root);
        return false;
    }
    if (!QDir(m_root + "/.git").exists()) {
        const GitResult init = run({"init"});
        if (!init.ok) {
            if (error)
                *error = init.error;
            return false;
        }
    }
    // Guarantee local commits succeed even on a machine without global git identity.
    const GitResult localName = run({"config", "--local", "user.name"});
    if (!localName.ok || localName.output.trimmed().isEmpty()) {
        const GitResult anyName = run({"config", "user.name"});
        if (!anyName.ok || anyName.output.trimmed().isEmpty())
            run({"config", "--local", "user.name", "Drafter"});
    }
    const GitResult localEmail = run({"config", "--local", "user.email"});
    if (!localEmail.ok || localEmail.output.trimmed().isEmpty()) {
        const GitResult anyEmail = run({"config", "user.email"});
        if (!anyEmail.ok || anyEmail.output.trimmed().isEmpty())
            run({"config", "--local", "user.email", "drafter@localhost"});
    }
    return true;
}

bool GitRepo::commitFile(const QString &relativePath, const QString &message, QString *error) {
    if (!ensureInitialized(error))
        return false;
    const GitResult add = run({"add", "--", relativePath});
    if (!add.ok) {
        if (error)
            *error = add.error;
        return false;
    }
    // If nothing is staged for this file, treat it as a clean no-op.
    const GitResult diff = run({"diff", "--cached", "--quiet", "--", relativePath});
    if (diff.ok)
        return true;

    const GitResult commit = run({"commit", "-m", message, "--", relativePath});
    if (!commit.ok) {
        if (error)
            *error = commit.error;
        return false;
    }
    return true;
}

QVariantList GitRepo::history(const QString &relativePath, int limit) const {
    QVariantList entries;
    if (m_root.isEmpty() || relativePath.isEmpty() || !QDir(m_root + "/.git").exists())
        return entries;

    const GitResult res = run({
        "log",
        "-n",
        QString::number(limit),
        "--format=%H%x1f%h%x1f%ar%x1f%s",
        "--",
        relativePath,
    });
    if (!res.ok)
        return entries;

    for (const QString &line : res.output.split('\n', Qt::SkipEmptyParts)) {
        const QStringList parts = line.split(QChar('\x1f'));
        if (parts.size() < 4)
            continue;
        QVariantMap item;
        item.insert("hash", parts[0]);
        item.insert("shortHash", parts[1]);
        item.insert("date", parts[2]);
        item.insert("message", parts[3]);
        entries << item;
    }
    return entries;
}

GitResult GitRepo::showFileAtCommit(const QString &relativePath, const QString &commitHash) const {
    return run({"show", commitHash + ":" + relativePath});
}

GitResult GitRepo::diffWithWorkingTree(const QString &relativePath, const QString &commitHash) const {
    return run({"diff", "--no-color", commitHash, "--", relativePath});
}

QString GitRepo::headCommit() const {
    const GitResult res = run({"rev-parse", "--verify", "HEAD"});
    return res.ok ? res.output.trimmed() : QString();
}
