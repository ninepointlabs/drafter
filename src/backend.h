#pragma once

#include <QObject>
#include <QString>
#include <QStringList>
#include <QVariantList>
#include <QVariantMap>

#include "aiengine.h"
#include "folderblog.h"
#include "gitrepo.h"

class Backend : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString workspacePath READ workspacePath NOTIFY workspaceChanged)
    Q_PROPERTY(QStringList documents READ documents NOTIFY documentsChanged)
    Q_PROPERTY(QString currentFile READ currentFile NOTIFY currentFileChanged)
    Q_PROPERTY(QString editorBody READ editorBody WRITE setEditorBody NOTIFY editorBodyChanged)
    Q_PROPERTY(QVariantMap meta READ meta NOTIFY metaChanged)
    Q_PROPERTY(bool dirty READ dirty NOTIFY dirtyChanged)
    Q_PROPERTY(QVariantList versions READ versions NOTIFY versionsChanged)
    Q_PROPERTY(QString selectedVersionHash READ selectedVersionHash NOTIFY versionPreviewChanged)
    Q_PROPERTY(QString versionDiff READ versionDiff NOTIFY versionPreviewChanged)
    Q_PROPERTY(QStringList aiProviders READ aiProviders NOTIFY aiProvidersChanged)
    Q_PROPERTY(QString aiProvider READ aiProvider WRITE setAiProvider NOTIFY aiProviderChanged)
    Q_PROPERTY(bool aiBusy READ aiBusy NOTIFY aiStateChanged)
    Q_PROPERTY(bool aiPendingReview READ aiPendingReview NOTIFY aiStateChanged)
    Q_PROPERTY(QString aiStreamPreview READ aiStreamPreview NOTIFY aiStateChanged)
    Q_PROPERTY(QString aiError READ aiError NOTIFY aiStateChanged)
    Q_PROPERTY(QStringList blogs READ blogs NOTIFY blogsChanged)
    Q_PROPERTY(QString targetBlog READ targetBlog WRITE setTargetBlog NOTIFY publishTargetChanged)
    Q_PROPERTY(QString targetKind READ targetKind WRITE setTargetKind NOTIFY publishTargetChanged)
    Q_PROPERTY(QString targetSlug READ targetSlug WRITE setTargetSlug NOTIFY publishTargetChanged)
    Q_PROPERTY(QString statusMessage READ statusMessage NOTIFY statusChanged)
    Q_PROPERTY(bool statusIsError READ statusIsError NOTIFY statusChanged)
    Q_PROPERTY(QString geminiKeyConfigured READ geminiKeyConfigured NOTIFY aiProvidersChanged)
    Q_PROPERTY(QString anthropicKeyConfigured READ anthropicKeyConfigured NOTIFY aiProvidersChanged)

public:
    explicit Backend(const QString &workspacePath = QString(), const QString &blogsRoot = QString(),
                     QObject *parent = nullptr);

    QString workspacePath() const { return m_workspace; }
    QStringList documents() const { return m_documents; }
    QString currentFile() const { return m_currentFile; }
    QString editorBody() const { return m_body; }
    QVariantMap meta() const { return m_meta; }
    bool dirty() const { return m_dirty; }
    QVariantList versions() const { return m_versions; }
    QString selectedVersionHash() const { return m_selectedVersionHash; }
    QString versionDiff() const { return m_versionDiff; }
    QStringList aiProviders() const { return m_aiProviders; }
    QString aiProvider() const { return m_aiProvider; }
    bool aiBusy() const { return m_ai.isBusy(); }
    bool aiPendingReview() const { return m_aiPendingReview; }
    QString aiStreamPreview() const { return m_aiStreamBuffer; }
    QString aiError() const { return m_aiError; }
    QStringList blogs() const { return m_blogs; }
    QString targetBlog() const { return m_targetBlog; }
    QString targetKind() const { return m_targetKind; }
    QString targetSlug() const { return m_targetSlug; }
    QString statusMessage() const { return m_statusMessage; }
    bool statusIsError() const { return m_statusIsError; }
    QString geminiKeyConfigured() const;
    QString anthropicKeyConfigured() const;

    void setEditorBody(const QString &body);
    void setAiProvider(const QString &provider);
    void setTargetBlog(const QString &blog);
    void setTargetKind(const QString &kind);
    void setTargetSlug(const QString &slug);

    Q_INVOKABLE void refreshDocuments();
    Q_INVOKABLE bool createDocument(const QString &name);
    Q_INVOKABLE bool openDocument(const QString &relativePath);
    Q_INVOKABLE bool saveDocument(const QString &commitMessage = QString());
    Q_INVOKABLE void setMetaField(const QString &key, const QVariant &value);
    Q_INVOKABLE void previewVersion(const QString &commitHash);
    Q_INVOKABLE bool restoreVersion(const QString &commitHash);
    Q_INVOKABLE void runAi(const QString &instruction);
    Q_INVOKABLE void cancelAi();
    Q_INVOKABLE void keepAiEdit();
    Q_INVOKABLE void revertAiEdit();
    Q_INVOKABLE void saveApiKeys(const QString &geminiKey, const QString &anthropicKey);
    Q_INVOKABLE void refreshBlogs();
    Q_INVOKABLE bool publish(bool asDraft);
    Q_INVOKABLE void clearStatus();

signals:
    void workspaceChanged();
    void documentsChanged();
    void currentFileChanged();
    void editorBodyChanged();
    void metaChanged();
    void dirtyChanged();
    void versionsChanged();
    void versionPreviewChanged();
    void aiProvidersChanged();
    void aiProviderChanged();
    void aiStateChanged();
    void blogsChanged();
    void publishTargetChanged();
    void statusChanged();

private:
    QString composedRaw() const;
    void updateDirty();
    void refreshVersions();
    void setStatus(const QString &msg, bool isError = false);
    QString linksFilePath() const;
    void loadLinks();
    void saveLinks() const;
    void applyLinkForCurrent();
    void recordLinkForCurrent();
    bool writeAtomic(const QString &path, const QString &contents, QString *error = nullptr) const;

    QString m_workspace;
    GitRepo m_git;
    FolderBlog m_folderBlog;
    AiEngine m_ai;

    QStringList m_documents;
    QString m_currentFile;
    QVariantMap m_meta;
    QStringList m_extraLines;
    QString m_body;
    QString m_savedRaw;
    bool m_dirty = false;

    QVariantList m_versions;
    QString m_selectedVersionHash;
    QString m_versionDiff;

    QStringList m_aiProviders;
    QString m_aiProvider;
    QString m_aiTargetFile;
    QString m_aiPreBody;
    QString m_aiStreamBuffer;
    QString m_aiLastInstruction;
    QString m_aiError;
    bool m_aiPendingReview = false;

    QStringList m_blogs;
    QString m_targetBlog;
    QString m_targetKind = "posts";
    QString m_targetSlug;
    QVariantMap m_links;

    QString m_statusMessage;
    bool m_statusIsError = false;
};
