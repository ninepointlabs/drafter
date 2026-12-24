#pragma once

#include <QString>
#include <QStringList>
#include <QVariantMap>

struct ParsedDocument {
    bool hasFrontMatter = false;
    QVariantMap meta;
    QStringList extraLines;
    QString body;
};

namespace FrontMatter {

// Known folderblog post/page front matter fields in display order.
QStringList knownKeys();

// Parses leading YAML front matter delimited by `---` lines.
// Unknown keys are preserved in extraLines so round-trips never drop user data.
ParsedDocument parse(const QString &raw);

// Serializes meta + extraLines + body back into plain Markdown.
// Empty fields are omitted, and if no fields remain the front matter block is omitted.
QString compose(const QVariantMap &meta, const QStringList &extraLines, const QString &body);

// Derives a safe filename slug from a title or filename.
QString slugify(const QString &text);

// Converts comma-separated tags or a QStringList into a normalized QStringList.
QStringList parseTags(const QString &text);

} // namespace FrontMatter
