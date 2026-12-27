// SPDX-License-Identifier: GPL-3.0-only
#include "ModInfo.h"

#include <QBuffer>
#include <QFile>
#include <QHash>
#include <QImageReader>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QtEndian>
#include <array>

namespace {

constexpr qint64 kMaxEntry = 16 * 1024 * 1024;  // nothing we want is bigger than this
constexpr int kIconSide = 128;

/// Raw DEFLATE decoder (RFC 1951). Returns an empty array for damaged data.
class Inflater {
   public:
    Inflater(const uchar* data, qsizetype size, qsizetype expected) : m_in(data), m_size(size), m_expected(expected) {}

    QByteArray run()
    {
        m_out.reserve(m_expected);
        bool last = false;
        while (!last && !m_error) {
            last = bits(1);
            switch (bits(2)) {
                case 0:
                    stored();
                    break;
                case 1:
                    fixedCodes();
                    break;
                case 2:
                    dynamicCodes();
                    break;
                default:
                    m_error = true;
            }
        }
        return m_error || m_out.size() != m_expected ? QByteArray() : m_out;
    }

   private:
    struct Huffman {
        std::array<quint16, 16> count{};
        std::array<quint16, 288> symbol{};
    };

    int bits(int need)
    {
        quint32 value = m_buffer;
        while (m_bits < need) {
            if (m_pos >= m_size) {
                m_error = true;
                return 0;
            }
            value |= quint32(m_in[m_pos++]) << m_bits;
            m_bits += 8;
        }
        m_buffer = value >> need;
        m_bits -= need;
        return int(value & ((1U << need) - 1));
    }

    static void build(Huffman& code, const quint8* lengths, int n)
    {
        code.count.fill(0);
        for (int i = 0; i < n; ++i) {
            ++code.count[lengths[i]];
        }
        std::array<quint16, 16> offsets{};
        for (int i = 1; i < 15; ++i) {
            offsets[i + 1] = quint16(offsets[i] + code.count[i]);
        }
        for (int i = 0; i < n; ++i) {
            if (lengths[i]) {
                code.symbol[offsets[lengths[i]]++] = quint16(i);
            }
        }
        code.count[0] = 0;
    }

    int decode(const Huffman& code)
    {
        int value = 0, first = 0, index = 0;
        for (int length = 1; length <= 15; ++length) {
            value |= bits(1);
            if (m_error) {
                return -1;
            }
            const int count = code.count[length];
            if (value - count < first) {
                return code.symbol[index + (value - first)];
            }
            index += count;
            first = (first + count) << 1;
            value <<= 1;
        }
        m_error = true;
        return -1;
    }

    void stored()
    {
        m_buffer = 0;
        m_bits = 0;
        if (m_pos + 4 > m_size) {
            m_error = true;
            return;
        }
        const int length = qFromLittleEndian<quint16>(m_in + m_pos);
        m_pos += 4;
        if (m_pos + length > m_size || m_out.size() + length > m_expected) {
            m_error = true;
            return;
        }
        m_out.append(reinterpret_cast<const char*>(m_in + m_pos), length);
        m_pos += length;
    }

    void codes(const Huffman& literals, const Huffman& distances)
    {
        static constexpr quint16 lengthBase[] = { 3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258 };
        static constexpr quint8 lengthExtra[] = { 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0 };
        static constexpr quint16 distanceBase[] = { 1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193, 257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577 };
        static constexpr quint8 distanceExtra[] = { 0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13 };
        while (!m_error) {
            int symbol = decode(literals);
            if (m_error || symbol == 256) {
                return;
            }
            if (symbol < 256) {
                if (m_out.size() >= m_expected) {
                    m_error = true;
                    return;
                }
                m_out.append(char(symbol));
                continue;
            }
            symbol -= 257;
            if (symbol >= 29) {
                m_error = true;
                return;
            }
            const int length = lengthBase[symbol] + bits(lengthExtra[symbol]);
            const int code = decode(distances);
            if (m_error || code >= 30) {
                m_error = true;
                return;
            }
            const int distance = distanceBase[code] + bits(distanceExtra[code]);
            if (m_error || distance > m_out.size() || m_out.size() + length > m_expected) {
                m_error = true;
                return;
            }
            for (int i = 0; i < length; ++i) {
                m_out.append(m_out.at(m_out.size() - distance));
            }
        }
    }

    void fixedCodes()
    {
        std::array<quint8, 288> lengths{};
        for (int i = 0; i < 288; ++i) {
            lengths[i] = i < 144 ? 8 : i < 256 ? 9 : i < 280 ? 7 : 8;
        }
        Huffman literals, distances;
        build(literals, lengths.data(), 288);
        lengths.fill(5);
        build(distances, lengths.data(), 30);
        codes(literals, distances);
    }

    void dynamicCodes()
    {
        static constexpr quint8 order[] = { 16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15 };
        const int literalCount = bits(5) + 257, distanceCount = bits(5) + 1, codeCount = bits(4) + 4;
        if (m_error || literalCount > 286 || distanceCount > 30) {
            m_error = true;
            return;
        }
        std::array<quint8, 320> lengths{};
        for (int i = 0; i < codeCount; ++i) {
            lengths[order[i]] = quint8(bits(3));
        }
        Huffman lengthCode;
        build(lengthCode, lengths.data(), 19);
        lengths.fill(0);
        for (int i = 0; i < literalCount + distanceCount;) {
            const int symbol = decode(lengthCode);
            if (m_error) {
                return;
            }
            if (symbol < 16) {
                lengths[i++] = quint8(symbol);
                continue;
            }
            if (symbol == 16 && i == 0) {
                m_error = true;
                return;
            }
            const quint8 value = symbol == 16 ? lengths[i - 1] : 0;
            int repeat = symbol == 16 ? 3 + bits(2) : symbol == 17 ? 3 + bits(3) : 11 + bits(7);
            if (m_error || i + repeat > literalCount + distanceCount) {
                m_error = true;
                return;
            }
            while (repeat--) {
                lengths[i++] = value;
            }
        }
        Huffman literals, distances;
        build(literals, lengths.data(), literalCount);
        build(distances, lengths.data() + literalCount, distanceCount);
        codes(literals, distances);
    }

    const uchar* m_in;
    qsizetype m_size;
    qsizetype m_expected;
    qsizetype m_pos = 0;
    quint32 m_buffer = 0;
    int m_bits = 0;
    bool m_error = false;
    QByteArray m_out;
};

/// The few parts of the zip format needed to pull single files out of a jar.
class Jar {
   public:
    explicit Jar(const QString& path) : m_file(path)
    {
        if (!m_file.open(QIODevice::ReadOnly)) {
            return;
        }
        const qint64 tailSize = qMin<qint64>(m_file.size(), 65557);
        m_file.seek(m_file.size() - tailSize);
        const QByteArray tail = m_file.read(tailSize);
        const qsizetype end = tail.lastIndexOf(QByteArray("PK\x05\x06", 4));
        if (end < 0 || end + 22 > tail.size()) {
            return;
        }
        const auto* record = reinterpret_cast<const uchar*>(tail.constData() + end);
        const quint32 size = qFromLittleEndian<quint32>(record + 12), offset = qFromLittleEndian<quint32>(record + 16);
        if (qint64(offset) + size > m_file.size() || size > 64 * 1024 * 1024) {
            return;
        }
        m_file.seek(offset);
        const QByteArray directory = m_file.read(size);
        const auto* data = reinterpret_cast<const uchar*>(directory.constData());
        for (qsizetype pos = 0; pos + 46 <= directory.size();) {
            if (qFromLittleEndian<quint32>(data + pos) != 0x02014b50) {
                break;
            }
            const int nameLength = qFromLittleEndian<quint16>(data + pos + 28);
            const int skip = nameLength + qFromLittleEndian<quint16>(data + pos + 30) + qFromLittleEndian<quint16>(data + pos + 32);
            if (pos + 46 + nameLength > directory.size()) {
                break;
            }
            m_entries.insert(QString::fromUtf8(directory.constData() + pos + 46, nameLength),
                             { qFromLittleEndian<quint16>(data + pos + 10), qFromLittleEndian<quint32>(data + pos + 20),
                               qFromLittleEndian<quint32>(data + pos + 24), qFromLittleEndian<quint32>(data + pos + 42) });
            pos += 46 + skip;
        }
    }

    bool contains(const QString& name) const { return m_entries.contains(name); }

    QByteArray read(const QString& name)
    {
        const auto entry = m_entries.constFind(name);
        if (entry == m_entries.constEnd() || entry->size > kMaxEntry || entry->packed > kMaxEntry) {
            return {};
        }
        m_file.seek(entry->offset);
        const QByteArray header = m_file.read(30);
        if (header.size() < 30 || !header.startsWith(QByteArray("PK\x03\x04", 4))) {
            return {};
        }
        const auto* data = reinterpret_cast<const uchar*>(header.constData());
        m_file.seek(qint64(entry->offset) + 30 + qFromLittleEndian<quint16>(data + 26) + qFromLittleEndian<quint16>(data + 28));
        const QByteArray packed = m_file.read(entry->packed);
        if (packed.size() != qsizetype(entry->packed)) {
            return {};
        }
        if (entry->method == 0) {
            return packed;
        }
        if (entry->method != 8) {
            return {};
        }
        return Inflater(reinterpret_cast<const uchar*>(packed.constData()), packed.size(), entry->size).run();
    }

   private:
    struct Entry {
        quint16 method;
        quint32 packed;
        quint32 size;
        quint32 offset;
    };
    QFile m_file;
    QHash<QString, Entry> m_entries;
};

QString tomlValue(const QString& toml, const char* key)
{
    const QRegularExpression line(QStringLiteral(R"re(^\s*%1\s*=\s*(?:"([^"\n]*)"|'([^'\n]*)'))re").arg(QLatin1String(key)),
                                  QRegularExpression::MultilineOption);
    const auto match = line.match(toml);
    return match.captured(1).isEmpty() ? match.captured(2) : match.captured(1);
}

/// "icon" is either a path or an object of size -> path; take the largest.
QString iconPath(const QJsonValue& value)
{
    if (value.isString()) {
        return value.toString();
    }
    const auto sizes = value.toObject();
    int best = -1;
    QString path;
    for (auto it = sizes.begin(); it != sizes.end(); ++it) {
        if (it.key().toInt() > best) {
            best = it.key().toInt();
            path = it.value().toString();
        }
    }
    return path;
}

QImage readIcon(Jar& jar, QString path)
{
    while (path.startsWith(QLatin1Char('/')) || path.startsWith(QLatin1String("./"))) {
        path.remove(0, path.startsWith(QLatin1Char('/')) ? 1 : 2);
    }
    if (path.isEmpty() || !jar.contains(path)) {
        return {};
    }
    QByteArray bytes = jar.read(path);
    QBuffer buffer(&bytes);
    buffer.open(QIODevice::ReadOnly);
    QImageReader reader(&buffer);
    const QSize size = reader.size();
    if (!size.isValid() || size.width() > 4096 || size.height() > 4096) {
        return {};
    }
    QImage image = reader.read();
    if (image.isNull()) {
        return {};
    }
    if (image.width() > kIconSide || image.height() > kIconSide) {
        image = image.scaled(kIconSide, kIconSide, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    }
    return image.convertToFormat(QImage::Format_ARGB32_Premultiplied);
}

}  // namespace

ModInfo readModInfo(const QString& jarPath)
{
    ModInfo info;
    Jar jar(jarPath);
    QStringList icons;

    // Jars built for several loaders have more than one of these; the first with a value wins.
    for (const auto* file : { "META-INF/neoforge.mods.toml", "META-INF/mods.toml" }) {
        if (!jar.contains(QLatin1String(file))) {
            continue;
        }
        const QString toml = QString::fromUtf8(jar.read(QLatin1String(file)));
        // what belongs to the first mod, without its dependencies
        const QString mod = toml.section(QStringLiteral("[[dependencies"), 0, 0);
        if (info.name.isEmpty()) {
            info.name = tomlValue(mod, "displayName");
        }
        if (info.version.isEmpty()) {
            info.version = tomlValue(mod.section(QStringLiteral("[[mods]]"), 1), "version");
        }
        icons << tomlValue(mod, "logoFile") << tomlValue(mod, "iconFile") << tomlValue(mod, "catalogueImageIcon");
    }
    if (info.version.startsWith(QLatin1String("${")) && jar.contains(QStringLiteral("META-INF/MANIFEST.MF"))) {
        static const QRegularExpression version(QStringLiteral(R"(^Implementation-Version:\s*(.+?)\s*$)"), QRegularExpression::MultilineOption);
        info.version = version.match(QString::fromUtf8(jar.read(QStringLiteral("META-INF/MANIFEST.MF")))).captured(1);
    }
    if (jar.contains(QStringLiteral("fabric.mod.json"))) {
        const auto json = QJsonDocument::fromJson(jar.read(QStringLiteral("fabric.mod.json"))).object();
        info.name = info.name.isEmpty() ? json["name"].toString() : info.name;
        info.version = info.version.isEmpty() ? json["version"].toString() : info.version;
        // usually square, unlike the banners many Forge mods use
        icons.prepend(iconPath(json["icon"]));
    }
    if (jar.contains(QStringLiteral("quilt.mod.json"))) {
        const auto loader = QJsonDocument::fromJson(jar.read(QStringLiteral("quilt.mod.json"))).object()["quilt_loader"].toObject();
        const auto metadata = loader["metadata"].toObject();
        info.name = info.name.isEmpty() ? metadata["name"].toString() : info.name;
        info.version = info.version.isEmpty() ? loader["version"].toString() : info.version;
        icons.prepend(iconPath(metadata["icon"]));
    }
    if (jar.contains(QStringLiteral("mcmod.info"))) {
        const auto document = QJsonDocument::fromJson(jar.read(QStringLiteral("mcmod.info")));
        const auto mod = (document.isArray() ? document.array() : document.object()["modList"].toArray()).at(0).toObject();
        info.name = info.name.isEmpty() ? mod["name"].toString() : info.name;
        info.version = info.version.isEmpty() ? mod["version"].toString() : info.version;
        icons << mod["logoFile"].toString();
    }
    if (info.version.contains(QLatin1String("${"))) {
        info.version.clear();
    }
    icons << QStringLiteral("icon.png") << QStringLiteral("logo.png") << QStringLiteral("pack.png");
    for (const auto& path : std::as_const(icons)) {
        info.icon = readIcon(jar, path);
        if (!info.icon.isNull()) {
            break;
        }
    }
    return info;
}
