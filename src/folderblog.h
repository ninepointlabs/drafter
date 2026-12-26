#pragma once

#include <QObject>
#include <QPointer>
#include <QProcess>
#include <QString>
#include <QStringList>

class FolderBlog : public QObject {
    Q_OBJECT
public:
    explicit FolderBlog(QObject *parent = nullptr);
    ~FolderBlog() override;

    void setBlogsRoot(const QString &path);
    QString blogsRoot() const { return m_blogsRoot; }

    // Lists blog directory names under blogsRoot (those containing blog.toml or posts/).
    QStringList listBlogs() const;

    // Atomically writes rawMarkdown to <blogsRoot>/<blog>/<kind>/<slug>.md.
    // kind should be "posts" or "pages".
    bool publishFile(const QString &blog, const QString &kind, const QString &slug, const QString &rawMarkdown,
                     QString *writtenPath = nullptr, QString *error = nullptr) const;

    // Runs `folderblog check` asynchronously inside the target blog directory.
    void checkBlog(const QString &blog);

signals:
    void checkFinished(bool ok, const QString &output);

private:
    QString m_blogsRoot;
    QPointer<QProcess> m_checkProcess;
};
