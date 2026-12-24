#include "folderblog.h"

#include <QDir>
#include <QFileInfo>
#include <QProcess>
#include <QSaveFile>
#include <QStandardPaths>

FolderBlog::FolderBlog(QObject *parent) : QObject(parent), m_blogsRoot(QDir::homePath() + "/Blogs") {}

void FolderBlog::setBlogsRoot(const QString &path) {
    m_blogsRoot = path;
}

QStringList FolderBlog::listBlogs() const {
    QStringList blogs;
    const QDir root(m_blogsRoot);
    if (!root.exists())
        return blogs;
    for (const QFileInfo &info : root.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name)) {
        const QDir blogDir(info.filePath());
        if (blogDir.exists("blog.toml") || blogDir.exists("posts") || blogDir.exists("pages"))
            blogs << info.fileName();
    }
    return blogs;
}

bool FolderBlog::publishFile(const QString &blog, const QString &kind, const QString &slug,
                             const QString &rawMarkdown, QString *writtenPath, QString *error) const {
    if (blog.isEmpty()) {
        if (error)
            *error = tr("Choose a blog before publishing.");
        return false;
    }
    const QString safeKind = (kind == "pages") ? QStringLiteral("pages") : QStringLiteral("posts");
    QString cleanSlug = slug.trimmed();
    if (cleanSlug.endsWith(".md"))
        cleanSlug.chop(3);
    if (cleanSlug.isEmpty() || cleanSlug.contains('/') || cleanSlug.contains("..")) {
        if (error)
            *error = tr("Invalid slug: %1").arg(slug);
        return false;
    }

    const QString targetDir = m_blogsRoot + "/" + blog + "/" + safeKind;
    if (!QDir().mkpath(targetDir)) {
        if (error)
            *error = tr("Could not create %1.").arg(targetDir);
        return false;
    }
    const QString fullPath = targetDir + "/" + cleanSlug + ".md";
    QSaveFile file(fullPath);
    file.setDirectWriteFallback(false);
    if (!file.open(QIODevice::WriteOnly)) {
        if (error)
            *error = tr("Could not open %1 for writing.").arg(fullPath);
        return false;
    }
    const QByteArray bytes = rawMarkdown.toUtf8();
    if (file.write(bytes) != bytes.size() || !file.commit()) {
        if (error)
            *error = tr("Could not write %1.").arg(fullPath);
        return false;
    }
    if (writtenPath)
        *writtenPath = fullPath;
    return true;
}

void FolderBlog::checkBlog(const QString &blog) {
    const QString exe = QStandardPaths::findExecutable("folderblog");
    if (exe.isEmpty()) {
        emit checkFinished(true, tr("Published (folderblog CLI not found for check)."));
        return;
    }
    const QString blogDir = m_blogsRoot + "/" + blog;
    if (!QDir(blogDir).exists()) {
        emit checkFinished(false, tr("Blog folder %1 does not exist.").arg(blogDir));
        return;
    }
    auto *proc = new QProcess(this);
    proc->setWorkingDirectory(blogDir);
    connect(proc, qOverload<int, QProcess::ExitStatus>(&QProcess::finished), this,
            [this, proc](int exitCode, QProcess::ExitStatus status) {
                const QString out = QString::fromUtf8(proc->readAllStandardOutput()).trimmed();
                const QString err = QString::fromUtf8(proc->readAllStandardError()).trimmed();
                proc->deleteLater();
                const bool ok = (status == QProcess::NormalExit && exitCode == 0);
                emit checkFinished(ok, err.isEmpty() ? out : err);
            });
    connect(proc, &QProcess::errorOccurred, this, [this, proc](QProcess::ProcessError) {
        const QString err = proc->errorString();
        proc->deleteLater();
        emit checkFinished(false, err);
    });
    proc->start(exe, {"check"});
}
