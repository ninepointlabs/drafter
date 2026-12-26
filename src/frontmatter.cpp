#include "frontmatter.h"

#include <QRegularExpression>

namespace FrontMatter {

QStringList knownKeys() {
    return {"title", "date", "updated", "tags", "summary", "image", "slug", "url", "layout", "weight", "draft"};
}

static QString unquote(const QString &value) {
    QString trimmed = value.trimmed();
    if (trimmed.size() >= 2 && ((trimmed.startsWith('"') && trimmed.endsWith('"')) || (trimmed.startsWith('\'') && trimmed.endsWith('\'')))) {
        const QChar quote = trimmed.front();
        trimmed = trimmed.mid(1, trimmed.size() - 2);
        if (quote == '"') {
            QString out;
            out.reserve(trimmed.size());
            for (qsizetype i = 0; i < trimmed.size(); ++i) {
                if (trimmed[i] == '\\' && i + 1 < trimmed.size()) {
                    const QChar next = trimmed[++i];
                    if (next == '"' || next == '\\')
                        out += next;
                    else {
                        out += '\\';
                        out += next;
                    }
                } else {
                    out += trimmed[i];
                }
            }
            return out;
        }
        trimmed.replace("''", "'");
    }
    return trimmed;
}

static QString quoteIfNeeded(const QString &value) {
    if (value.isEmpty())
        return QString();
    const bool needsQuote = value.contains(':') || value.contains('#') || value.contains('[') || value.contains(']')
        || value.contains('"') || value.contains('\'') || value.startsWith(' ') || value.endsWith(' ')
        || value.contains('\n');
    if (!needsQuote)
        return value;
    QString escaped = value;
    escaped.replace('\\', "\\\\");
    escaped.replace('"', "\\\"");
    escaped.replace('\n', " ");
    return "\"" + escaped + "\"";
}

QStringList parseTags(const QString &text) {
    QString inner = text.trimmed();
    if (inner.startsWith('[') && inner.endsWith(']'))
        inner = inner.mid(1, inner.size() - 2);
    QStringList tags;
    for (const QString &part : inner.split(',', Qt::SkipEmptyParts)) {
        const QString tag = unquote(part);
        if (!tag.isEmpty())
            tags << tag;
    }
    return tags;
}

ParsedDocument parse(const QString &raw) {
    ParsedDocument result;
    if (!raw.startsWith("---\n") && !raw.startsWith("---\r\n")) {
        result.body = raw;
        return result;
    }

    const qsizetype firstNl = raw.indexOf('\n');
    if (firstNl < 0) {
        result.body = raw;
        return result;
    }

    qsizetype pos = firstNl + 1;
    qsizetype closingStart = -1;
    qsizetype closingEnd = -1;
    while (pos <= raw.size()) {
        const qsizetype nextNl = raw.indexOf('\n', pos);
        const qsizetype lineEnd = nextNl >= 0 ? nextNl : raw.size();
        QString line = raw.mid(pos, lineEnd - pos);
        if (line.endsWith('\r'))
            line.chop(1);
        if (line == "---" || line == "...") {
            closingStart = pos;
            closingEnd = nextNl >= 0 ? nextNl + 1 : raw.size();
            break;
        }
        if (nextNl < 0)
            break;
        pos = nextNl + 1;
    }

    if (closingStart < 0) {
        result.body = raw;
        return result;
    }

    result.hasFrontMatter = true;
    QString header = raw.mid(firstNl + 1, closingStart - (firstNl + 1));
    if (header.endsWith('\n'))
        header.chop(1);
    if (header.endsWith('\r'))
        header.chop(1);
    const QStringList known = knownKeys();

    const QStringList headerLines = header.isEmpty() ? QStringList{} : header.split('\n');
    bool collectingTags = false;
    QStringList blockTags;

    auto flushBlockTags = [&] {
        if (collectingTags) {
            if (!blockTags.isEmpty())
                result.meta.insert("tags", blockTags.join(", "));
            blockTags.clear();
            collectingTags = false;
        }
    };

    for (QString line : headerLines) {
        if (line.endsWith('\r'))
            line.chop(1);
        const QString trimmed = line.trimmed();
        if (collectingTags) {
            if (trimmed.startsWith("- ")) {
                const QString tag = unquote(trimmed.mid(2));
                if (!tag.isEmpty())
                    blockTags << tag;
                continue;
            }
            flushBlockTags();
        }
        if (trimmed.isEmpty() || trimmed.startsWith('#')) {
            result.extraLines << line;
            continue;
        }
        const qsizetype colon = line.indexOf(':');
        if (colon <= 0) {
            result.extraLines << line;
            continue;
        }
        const QString key = line.left(colon).trimmed();
        const QString val = line.mid(colon + 1).trimmed();
        if (!known.contains(key)) {
            result.extraLines << line;
            continue;
        }
        if (key == "draft") {
            result.meta.insert(key, val.compare("true", Qt::CaseInsensitive) == 0);
        } else if (key == "tags") {
            if (val.isEmpty()) {
                collectingTags = true;
            } else {
                result.meta.insert(key, parseTags(val).join(", "));
            }
        } else {
            result.meta.insert(key, unquote(val));
        }
    }
    flushBlockTags();

    result.body = raw.mid(closingEnd);
    return result;
}

QString compose(const QVariantMap &meta, const QStringList &extraLines, const QString &body) {
    QStringList lines;
    for (const QString &key : knownKeys()) {
        if (!meta.contains(key))
            continue;
        if (key == "draft") {
            if (meta.value(key).toBool())
                lines << "draft: true";
            continue;
        }
        const QString value = meta.value(key).toString().trimmed();
        if (value.isEmpty())
            continue;
        if (key == "tags") {
            const QStringList tags = parseTags(value);
            if (!tags.isEmpty())
                lines << "tags: [" + tags.join(", ") + "]";
        } else {
            lines << key + ": " + quoteIfNeeded(value);
        }
    }

    // Preserve any non-empty custom lines; keep comments only when there is front matter.
    bool hasRealExtra = false;
    for (const QString &line : extraLines) {
        const QString t = line.trimmed();
        if (!t.isEmpty() && !t.startsWith('#')) {
            hasRealExtra = true;
            break;
        }
    }
    if (hasRealExtra || !lines.isEmpty()) {
        for (const QString &line : extraLines) {
            if (!line.trimmed().isEmpty() || hasRealExtra)
                lines << line;
        }
    }

    if (lines.isEmpty())
        return body;

    return "---\n" + lines.join('\n') + "\n---\n" + body;
}

QString slugify(const QString &text) {
    QString s = text.trimmed().toLower();
    if (s.endsWith(".md"))
        s.chop(3);
    s.replace(QRegularExpression("[^a-z0-9]+"), "-");
    while (s.startsWith('-'))
        s.remove(0, 1);
    while (s.endsWith('-'))
        s.chop(1);
    return s.isEmpty() ? QStringLiteral("untitled") : s;
}

} // namespace FrontMatter
