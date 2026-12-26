#include "backend.h"

#include "frontmatter.h"

#include <QDate>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>

Backend::Backend(const QString &workspacePath, const QString &blogsRoot, QObject *parent)
    : QObject(parent),
      m_workspace(workspacePath.isEmpty() ? QDir::homePath() + "/Writing" : workspacePath) {
    m_git.setRoot(m_workspace);
    if (!blogsRoot.isEmpty())
        m_folderBlog.setBlogsRoot(blogsRoot);

    QString err;
    m_git.ensureInitialized(&err);
    loadLinks();

    m_aiProviders = m_ai.availableProviders();
    m_aiProvider = m_aiProviders.isEmpty() ? QStringLiteral("claude") : m_aiProviders.first();

    connect(&m_ai, &AiEngine::busyChanged, this, [this](bool) { emit aiStateChanged(); });
    connect(&m_ai, &AiEngine::chunkReceived, this, [this](const QString &chunk) {
        if (m_currentFile != m_aiTargetFile)
            return;
        m_aiStreamBuffer += chunk;
        // Stream directly into the active editor buffer so edits appear live in-window.
        m_body = m_aiStreamBuffer;
        emit editorBodyChanged();
        updateDirty();
        emit aiStateChanged();
    });
    connect(&m_ai, &AiEngine::finished, this, [this](const QString &fullText, bool ok, const QString &error) {
        if (m_currentFile != m_aiTargetFile) {
            m_aiTargetFile.clear();
            emit aiStateChanged();
            return;
        }
        m_aiTargetFile.clear();
        if (ok) {
            m_body = fullText;
            m_aiPendingReview = true;
            m_aiError.clear();
            emit editorBodyChanged();
            updateDirty();
            setStatus(tr("AI edit ready — Keep to commit or Revert."));
        } else {
            m_body = m_aiPreBody;
            m_aiPendingReview = false;
            m_aiError = error;
            emit editorBodyChanged();
            updateDirty();
            setStatus(error, true);
        }
        emit aiStateChanged();
    });

    connect(&m_folderBlog, &FolderBlog::checkFinished, this, [this](bool ok, const QString &output) {
        if (ok) {
            setStatus(output.isEmpty() ? tr("Published and passed folderblog check.") : output);
        } else {
            setStatus(tr("Published, but folderblog check reported: %1").arg(output), true);
        }
    });

    refreshDocuments();
    refreshBlogs();
    if (!m_documents.isEmpty())
        openDocument(m_documents.first());
}

QString Backend::geminiKeyConfigured() const {
    return AiEngine::geminiApiKey().isEmpty() ? QString() : QStringLiteral("configured");
}

QString Backend::anthropicKeyConfigured() const {
    return AiEngine::anthropicApiKey().isEmpty() ? QString() : QStringLiteral("configured");
}

QString Backend::composedRaw() const {
    return FrontMatter::compose(m_meta, m_extraLines, m_body);
}

void Backend::updateDirty() {
    const bool nowDirty = (composedRaw() != m_savedRaw);
    if (m_dirty == nowDirty)
        return;
    m_dirty = nowDirty;
    emit dirtyChanged();
}

void Backend::setStatus(const QString &msg, bool isError) {
    m_statusMessage = msg;
    m_statusIsError = isError;
    emit statusChanged();
}

void Backend::clearStatus() {
    setStatus(QString(), false);
}

void Backend::setEditorBody(const QString &body) {
    if (m_body == body)
        return;
    m_body = body;
    emit editorBodyChanged();
    updateDirty();
}

void Backend::setMetaField(const QString &key, const QVariant &value) {
    if (m_meta.value(key) == value)
        return;
    m_meta.insert(key, value);
    emit metaChanged();
    updateDirty();
}

void Backend::setAiProvider(const QString &provider) {
    if (m_aiProvider == provider)
        return;
    m_aiProvider = provider;
    emit aiProviderChanged();
}

void Backend::setTargetBlog(const QString &blog) {
    if (m_targetBlog == blog)
        return;
    m_targetBlog = blog;
    recordLinkForCurrent();
    emit publishTargetChanged();
}

void Backend::setTargetKind(const QString &kind) {
    const QString safe = (kind == "pages") ? QStringLiteral("pages") : QStringLiteral("posts");
    if (m_targetKind == safe)
        return;
    m_targetKind = safe;
    recordLinkForCurrent();
    emit publishTargetChanged();
}

void Backend::setTargetSlug(const QString &slug) {
    if (m_targetSlug == slug)
        return;
    m_targetSlug = slug;
    recordLinkForCurrent();
    emit publishTargetChanged();
}

void Backend::refreshDocuments() {
    QDir dir(m_workspace);
    QStringList files;
    if (dir.exists()) {
        for (const QFileInfo &info : dir.entryInfoList({"*.md"}, QDir::Files, QDir::Name)) {
            files << info.fileName();
        }
    }
    if (m_documents != files) {
        m_documents = files;
        emit documentsChanged();
    }
}

bool Backend::writeAtomic(const QString &path, const QString &contents, QString *error) const {
    const QString dir = QFileInfo(path).absolutePath();
    if (!QDir().mkpath(dir)) {
        if (error)
            *error = tr("Could not create folder %1.").arg(dir);
        return false;
    }
    QSaveFile file(path);
    file.setDirectWriteFallback(false);
    if (!file.open(QIODevice::WriteOnly)) {
        if (error)
            *error = tr("Could not open %1 for writing.").arg(path);
        return false;
    }
    const QByteArray bytes = contents.toUtf8();
    if (file.write(bytes) != bytes.size() || !file.commit()) {
        if (error)
            *error = tr("Could not save %1.").arg(path);
        return false;
    }
    return true;
}

bool Backend::createDocument(const QString &name) {
    QString trimmed = name.trimmed();
    if (trimmed.isEmpty())
        return false;
    const QString slug = FrontMatter::slugify(trimmed);
    QString fileName = slug + ".md";
    int suffix = 2;
    while (QFile::exists(m_workspace + "/" + fileName)) {
        fileName = slug + "-" + QString::number(suffix++) + ".md";
    }

    QVariantMap meta;
    meta.insert("title", trimmed);
    meta.insert("date", QDate::currentDate().toString(Qt::ISODate));
    const QString raw = FrontMatter::compose(meta, {}, "# " + trimmed + "\n\n");

    QString err;
    if (!writeAtomic(m_workspace + "/" + fileName, raw, &err)) {
        setStatus(err, true);
        return false;
    }
    m_git.commitFile(fileName, "Create " + fileName);
    refreshDocuments();
    openDocument(fileName);
    setStatus(tr("Created %1.").arg(fileName));
    return true;
}

bool Backend::openDocument(const QString &relativePath) {
    if (relativePath.isEmpty() || relativePath.contains('/') || relativePath.contains('\\') || relativePath.contains(".."))
        return false;
    if (m_ai.isBusy()) {
        m_aiTargetFile.clear();
        m_ai.cancel();
    }
    const QString fullPath = m_workspace + "/" + relativePath;
    QFile file(fullPath);
    if (!file.open(QIODevice::ReadOnly)) {
        setStatus(tr("Could not open %1.").arg(relativePath), true);
        return false;
    }
    const QString raw = QString::fromUtf8(file.readAll());
    const ParsedDocument parsed = FrontMatter::parse(raw);

    m_currentFile = relativePath;
    m_meta = parsed.meta;
    m_extraLines = parsed.extraLines;
    m_body = parsed.body;
    m_savedRaw = composedRaw();
    m_aiPendingReview = false;
    m_aiError.clear();
    m_aiStreamBuffer.clear();
    m_selectedVersionHash.clear();
    m_versionDiff.clear();

    emit currentFileChanged();
    emit metaChanged();
    emit editorBodyChanged();
    emit aiStateChanged();
    emit versionPreviewChanged();
    updateDirty();
    applyLinkForCurrent();
    refreshVersions();
    return true;
}

bool Backend::saveDocument(const QString &commitMessage) {
    if (m_currentFile.isEmpty())
        return false;
    const QString raw = composedRaw();
    QString err;
    if (!writeAtomic(m_workspace + "/" + m_currentFile, raw, &err)) {
        setStatus(err, true);
        return false;
    }
    m_savedRaw = raw;
    updateDirty();

    const QString msg = commitMessage.trimmed().isEmpty() ? ("Save " + m_currentFile) : commitMessage.trimmed();
    if (!m_git.commitFile(m_currentFile, msg, &err)) {
        setStatus(tr("Saved file, git commit failed: %1").arg(err), true);
        return true;
    }
    refreshVersions();
    if (!m_selectedVersionHash.isEmpty())
        previewVersion(m_selectedVersionHash);
    setStatus(tr("Saved %1.").arg(m_currentFile));
    return true;
}

void Backend::refreshVersions() {
    m_versions = m_git.history(m_currentFile);
    emit versionsChanged();
}

void Backend::previewVersion(const QString &commitHash) {
    if (m_currentFile.isEmpty() || commitHash.isEmpty()) {
        m_selectedVersionHash.clear();
        m_versionDiff.clear();
        emit versionPreviewChanged();
        return;
    }
    m_selectedVersionHash = commitHash;
    const GitResult diff = m_git.diffWithWorkingTree(m_currentFile, commitHash);
    m_versionDiff = diff.ok ? diff.output : diff.error;
    emit versionPreviewChanged();
}

bool Backend::restoreVersion(const QString &commitHash) {
    if (m_currentFile.isEmpty() || commitHash.isEmpty())
        return false;
    const GitResult show = m_git.showFileAtCommit(m_currentFile, commitHash);
    if (!show.ok) {
        setStatus(tr("Could not read version %1.").arg(commitHash.left(7)), true);
        return false;
    }
    const ParsedDocument parsed = FrontMatter::parse(show.output);
    m_meta = parsed.meta;
    m_extraLines = parsed.extraLines;
    m_body = parsed.body;
    m_aiPendingReview = false;
    emit metaChanged();
    emit editorBodyChanged();
    emit aiStateChanged();
    updateDirty();
    return saveDocument("Restore " + m_currentFile + " to " + commitHash.left(7));
}

void Backend::runAi(const QString &instruction) {
    if (m_currentFile.isEmpty()) {
        setStatus(tr("Open or create a document first."), true);
        return;
    }
    const QString trimmed = instruction.trimmed();
    if (trimmed.isEmpty()) {
        setStatus(tr("Enter an instruction for the AI."), true);
        return;
    }
    if (m_ai.isBusy())
        return;

    // Snapshot current state in git before letting the AI stream changes in place.
    saveDocument("Pre-AI snapshot: " + trimmed.left(48));
    m_aiTargetFile = m_currentFile;
    m_aiPreBody = m_body;
    m_aiStreamBuffer.clear();
    m_aiLastInstruction = trimmed;
    m_aiPendingReview = false;
    m_aiError.clear();
    emit aiStateChanged();
    setStatus(tr("Streaming edit from %1…").arg(m_aiProvider));
    m_ai.run(m_aiProvider, m_body, trimmed);
}

void Backend::cancelAi() {
    if (m_ai.isBusy())
        m_ai.cancel();
}

void Backend::keepAiEdit() {
    if (!m_aiPendingReview)
        return;
    m_aiPendingReview = false;
    emit aiStateChanged();
    const QString label = m_aiLastInstruction.isEmpty() ? QStringLiteral("AI edit") : m_aiLastInstruction.left(60);
    saveDocument("AI (" + m_aiProvider + "): " + label);
}

void Backend::revertAiEdit() {
    if (!m_aiPendingReview)
        return;
    m_body = m_aiPreBody;
    m_aiPendingReview = false;
    m_aiStreamBuffer.clear();
    emit editorBodyChanged();
    emit aiStateChanged();
    updateDirty();
    setStatus(tr("Reverted AI edit."));
}

void Backend::saveApiKeys(const QString &geminiKey, const QString &anthropicKey) {
    QString err;
    if (!AiEngine::saveApiKeys(geminiKey, anthropicKey, &err)) {
        setStatus(err, true);
        return;
    }
    m_aiProviders = m_ai.availableProviders();
    if (!m_aiProviders.contains(m_aiProvider) && !m_aiProviders.isEmpty())
        m_aiProvider = m_aiProviders.first();
    emit aiProvidersChanged();
    emit aiProviderChanged();
    setStatus(tr("Saved API keys."));
}

void Backend::refreshBlogs() {
    const QStringList found = m_folderBlog.listBlogs();
    if (m_blogs != found) {
        m_blogs = found;
        emit blogsChanged();
    }
    if (m_targetBlog.isEmpty() && !m_blogs.isEmpty()) {
        m_targetBlog = m_blogs.first();
        emit publishTargetChanged();
    }
}

bool Backend::publish(bool asDraft) {
    if (m_currentFile.isEmpty()) {
        setStatus(tr("Open or create a document first."), true);
        return false;
    }
    if (m_targetBlog.isEmpty()) {
        setStatus(tr("Choose a blog in ~/Blogs first."), true);
        return false;
    }

    saveDocument();

    QVariantMap pubMeta = m_meta;
    if (asDraft)
        pubMeta.insert("draft", true);
    else
        pubMeta.remove("draft");

    const QString slug = m_targetSlug.trimmed().isEmpty() ? FrontMatter::slugify(m_currentFile) : m_targetSlug.trimmed();
    const QString content = FrontMatter::compose(pubMeta, m_extraLines, m_body);

    QString writtenPath;
    QString err;
    if (!m_folderBlog.publishFile(m_targetBlog, m_targetKind, slug, content, &writtenPath, &err)) {
        setStatus(err, true);
        return false;
    }
    recordLinkForCurrent();
    setStatus(asDraft ? tr("Published draft to %1.").arg(writtenPath) : tr("Published to %1 — checking…").arg(writtenPath));
    m_folderBlog.checkBlog(m_targetBlog);
    return true;
}

QString Backend::linksFilePath() const {
    return m_workspace + "/.drafter-links.json";
}

void Backend::loadLinks() {
    QFile f(linksFilePath());
    if (!f.open(QIODevice::ReadOnly))
        return;
    m_links = QJsonDocument::fromJson(f.readAll()).object().toVariantMap();
}

void Backend::saveLinks() const {
    QString err;
    writeAtomic(linksFilePath(), QString::fromUtf8(QJsonDocument::fromVariant(m_links).toJson(QJsonDocument::Indented)), &err);
}

void Backend::applyLinkForCurrent() {
    const QVariantMap entry = m_links.value(m_currentFile).toMap();
    m_targetBlog = entry.value("blog").toString();
    if (m_targetBlog.isEmpty() && !m_blogs.isEmpty())
        m_targetBlog = m_blogs.first();
    const QString rawKind = entry.value("kind", "posts").toString();
    m_targetKind = (rawKind == "pages") ? QStringLiteral("pages") : QStringLiteral("posts");
    const QString defaultSlug = m_meta.value("slug").toString().isEmpty()
        ? FrontMatter::slugify(m_currentFile)
        : m_meta.value("slug").toString();
    m_targetSlug = entry.value("slug", defaultSlug).toString();
    emit publishTargetChanged();
}

void Backend::recordLinkForCurrent() {
    if (m_currentFile.isEmpty())
        return;
    QVariantMap entry;
    entry.insert("blog", m_targetBlog);
    entry.insert("kind", m_targetKind);
    entry.insert("slug", m_targetSlug);
    m_links.insert(m_currentFile, entry);
    saveLinks();
}
