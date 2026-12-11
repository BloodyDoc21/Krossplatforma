#include "projectfiles.h"
#include <QDataStream>
#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QStandardPaths>
#include <QTextStream>

static constexpr quint32 magic = 0x464d4431;
static constexpr quint16 version = 1;
static constexpr qsizetype maxItems = 10000;
static constexpr qint64 maxFileSize = 8 * 1024 * 1024;

QString ProjectFiles::storePath()
{
    const auto path = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    return QDir(path).filePath("project.json");
}

// QSaveFile заменяет старый файл только после успешной записи.
bool ProjectFiles::save(const QString &path, const QStringList &items, QString &error)
{
    if (items.size() > maxItems || items.contains(QString())) {
        error = "Недопустимый список путей.";
        return false;
    }
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly)) {
        error = file.errorString();
        return false;
    }
    const auto ext = QFileInfo(path).suffix().toLower();
    bool success;
    if (ext == "bin" || ext == "fmd") {
        QDataStream out(&file);
        out.setVersion(QDataStream::Qt_6_0);
        out << magic << version << quint32(items.size());
        for (const auto &item : items)
            out << item;
        success = out.status() == QDataStream::Ok;
    } else if (ext == "txt") {
        QTextStream out(&file);
        out.setEncoding(QStringConverter::Utf8);
        out << "FILE-MANAGER\t2\n";
        for (int i = 0; i < items.size(); ++i) {
            QString escaped = items.at(i);
            escaped.replace(u'\\', "\\\\").replace(u'\n', "\\n").replace(u'\r', "\\r");
            out << (i + 1) << '\t' << escaped << '\n';
        }
        out.flush();
        success = out.status() == QTextStream::Ok;
    } else {
        const auto data = QJsonDocument(QJsonObject{{"version", 1}, {"paths", QJsonArray::fromStringList(items)}}).toJson();
        success = file.write(data) == data.size();
    }
    if (file.pos() > maxFileSize) {
        error = "Файл проекта слишком большой.";
        return false;
    }
    if (!success || !file.commit()) {
        error = file.errorString();
        return false;
    }
    return true;
}

bool ProjectFiles::load(const QString &path, QStringList &items, QString &error)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        error = file.errorString();
        return false;
    }
    if (file.size() > maxFileSize) {
        error = "Файл проекта слишком большой.";
        return false;
    }
    QStringList loaded;
    const auto ext = QFileInfo(path).suffix().toLower();
    if (ext == "bin" || ext == "fmd") {
        QDataStream in(&file);
        in.setVersion(QDataStream::Qt_6_0);
        quint32 header = 0, count = 0;
        quint16 format = 0;
        in >> header >> format >> count;
        if (header != magic || format != version || count > maxItems) {
            error = "Некорректный заголовок FMD.";
            return false;
        }
        for (quint32 i = 0; i < count; ++i) {
            QString item;
            in >> item;
            loaded.append(item);
        }
        if (in.status() != QDataStream::Ok || !in.atEnd()) {
            error = "Файл FMD повреждён.";
            return false;
        }
    } else if (ext == "txt") {
        QTextStream in(&file);
        in.setEncoding(QStringConverter::Utf8);
        const auto header = in.readLine();
        const bool escaped = header == "FILE-MANAGER\t2";
        if (!escaped && header != "FILE-MANAGER\t1") {
            error = "Некорректный заголовок TXT.";
            return false;
        }
        while (!in.atEnd()) {
            const auto line = in.readLine();
            const auto tab = line.indexOf(u'\t');
            if (tab < 0 || tab + 1 == line.size()) {
                error = "Строка TXT не содержит пути.";
                return false;
            }
            const auto payload = line.sliced(tab + 1);
            if (!escaped) {
                loaded.append(payload);
                continue;
            }
            QString path;
            for (qsizetype i = 0; i < payload.size(); ++i) {
                const auto ch = payload.at(i);
                if (ch != u'\\') {
                    path.append(ch);
                    continue;
                }
                if (++i == payload.size()) {
                    error = "Повреждённое экранирование TXT.";
                    return false;
                }
                const auto token = payload.at(i);
                if (token == u'n') path.append(u'\n');
                else if (token == u'r') path.append(u'\r');
                else if (token == u'\\') path.append(u'\\');
                else {
                    error = "Повреждённое экранирование TXT.";
                    return false;
                }
            }
            loaded.append(path);
        }
    } else {
        QJsonParseError parse;
        const auto doc = QJsonDocument::fromJson(file.readAll(), &parse);
        QJsonArray paths;
        const auto object = doc.object();
        if (doc.isArray()) // Старые файлы без поля версии.
            paths = doc.array();
        else if (object.value("version").toDouble() == 1 && object.value("paths").isArray())
            paths = object.value("paths").toArray();
        else {
            error = parse.error != QJsonParseError::NoError ? parse.errorString() : "Неизвестный формат JSON.";
            return false;
        }
        for (const auto value : paths) {
            if (!value.isString()) {
                error = "Ожидается список путей.";
                return false;
            }
            loaded.append(value.toString());
        }
    }
    if (loaded.size() > maxItems || loaded.contains(QString())) {
        error = "Недопустимый список путей.";
        return false;
    }
    items = loaded;
    return true;
}
