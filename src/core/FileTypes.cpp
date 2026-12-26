#include "core/FileTypes.h"

#include "utils/FileTypeNames.h"

#include <QFileInfo>
#include <QMimeDatabase>
#include <QStringDecoder>
#include <QVariantMap>

#include <algorithm>
#include <array>

namespace qdonkey {

QVariantList FileTypes::choices()
{
    const auto entry = [](const char* key, const QString& text) {
        return QVariantMap{{QStringLiteral("key"), QString::fromLatin1(key)}, {QStringLiteral("text"), text}};
    };
    return {
        entry("", tr("All types")),
        entry("Video", tr("Video")),
        entry("Audio", tr("Audio")),
        entry("Image", tr("Image")),
        entry("Doc", tr("Document")),
        entry("Pro", tr("Program")),
        entry("Arc", tr("Archive")),
        entry("Iso", tr("CD-Image")),
        entry("EmuleCollection", tr("Collection")),
    };
}

bool FileTypes::matches(const QString& key, const QString& name, const QString& coreType)
{
    return eMule::fileTypeMatches(key, name, coreType);
}

QString FileTypes::viewer(const QString& fileName)
{
    const QString suffix = QFileInfo(fileName).suffix().toLower();
    const auto among = [&suffix](const auto& list) {
        return std::ranges::any_of(list, [&suffix](const char* e) { return suffix == QLatin1StringView(e); });
    };
    // text, whatever the MIME database makes of the name (a playlist counts as audio there)
    static constexpr std::array kText{
        "txt", "text", "nfo", "diz", "log", "md", "markdown", "rst", "ini", "cfg", "conf", "cue", "m3u", "m3u8", "pls",
        "sfv", "md5", "sha1", "sha256", "srt", "sub", "ass", "ssa", "vtt", "lrc", "csv", "tsv", "json", "xml", "yml",
        "yaml", "toml", "properties", "reg", "url", "html", "htm", "css", "js", "py", "sh", "bat", "cmd", "ps1", "sql",
        "c", "h", "cpp", "hpp", "java", "kt", "rs", "go", "php", "pl", "rb", "lua", "tex", "bib", "asc"};
    // text to the database, but markup nobody reads as it is
    static constexpr std::array kMarkup{"rtf", "ps", "eps"};
    if (among(kText))
        return QStringLiteral("text");
    if (among(kMarkup))
        return QStringLiteral("other");

    const QMimeType mime = QMimeDatabase().mimeTypeForFile(fileName, QMimeDatabase::MatchExtension);
    const QString name = mime.name();
    if (name.startsWith(u"video/"))
        return QStringLiteral("video");
    if (name.startsWith(u"audio/"))
        return QStringLiteral("audio");
    // an SVG is text too: shown as a picture
    if (name.startsWith(u"image/") || eMule::getFileTypeByName(fileName) == u"Image")
        return QStringLiteral("image");
    static const QStringList kPlainNames{QStringLiteral("readme"), QStringLiteral("license"), QStringLiteral("copying"),
                                         QStringLiteral("changelog")};
    if (mime.inherits(QStringLiteral("text/plain")) || kPlainNames.contains(fileName.toLower()))
        return QStringLiteral("text");
    return QStringLiteral("other");
}

QString FileTypes::decodeText(const QByteArray& bytes)
{
    if (const auto enc = QStringConverter::encodingForData(bytes); enc && *enc != QStringConverter::Utf8)
        return QStringDecoder(*enc).decode(bytes);
    // not at its end: a cut text may end within a character
    QStringDecoder utf8(QStringDecoder::Utf8);
    const QString text = utf8.decode(bytes);
    return utf8.hasError() ? QString::fromLatin1(bytes) : text;
}

} // namespace qdonkey
