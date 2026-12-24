#pragma once

#include <QObject>
#include <QString>
#include <QVariantList>

struct GitResult {
    bool ok = false;
    QString output;
    QString error;
};

class GitRepo : public QObject {
    Q_OBJECT
public:
    explicit GitRepo(QObject *parent = nullptr);

    void setRoot(const QString &path);
    QString root() const { return m_root; }

    // Ensures root exists and is an initialized git repository with local author identity.
    bool ensureInitialized(QString *error = nullptr);

    // Commits a single relative file path if it has changes. Returns true if committed or already clean.
    bool commitFile(const QString &relativePath, const QString &message, QString *error = nullptr);

    // Returns commit history entries for a relative file path: { hash, shortHash, date, message }.
    QVariantList history(const QString &relativePath, int limit = 50) const;

    // Reads a file's contents at the given commit hash.
    GitResult showFileAtCommit(const QString &relativePath, const QString &commitHash) const;

    // Returns unified diff between the given commit and the current working tree copy of the file.
    GitResult diffWithWorkingTree(const QString &relativePath, const QString &commitHash) const;

    // Returns the commit hash of HEAD (empty if no commits yet).
    QString headCommit() const;

private:
    GitResult run(const QStringList &args) const;

    QString m_root;
};
