#include "projectfiles.h"
#include <QDataStream>
#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSaveFile>
#include <QStandardPaths>
#include <QTextStream>

static constexpr quint32 magic = 0x464d4431;
static constexpr quint16 version = 1;

QString ProjectFiles::storePath()
{
    const auto path = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    return QDir(path).filePath("project.json");
}

// QSaveFile заменяет старый файл только после успешной записи.
bool ProjectFiles::save(const QString &path, const QStringList &items, QString &error)
{
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly)) {
        error = file.errorString();
        return false;
    }
    const auto ext = QFileInfo(path).suffix().toLower();
    bool success;
    if (ext == "fmd") {
        QDataStream out(&file);
        out.setVersion(QDataStream::Qt_6_0);
        out << magic << version << quint32(items.size());
        for (const auto &item : items)
            out << item;
        success = out.status() == QDataStream::Ok;
    } else if (ext == "txt") {
        QTextStream out(&file);
        out.setEncoding(QStringConverter::Utf8);
        out << "FILE-MANAGER\t1\n";
        for (int i = 0; i < items.size(); ++i)
            out << (i + 1) << '\t' << items.at(i) << '\n';
        out.flush();
        success = out.status() == QTextStream::Ok;
    } else {
        const auto data = QJsonDocument(QJsonArray::fromStringList(items)).toJson();
        success = file.write(data) == data.size();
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
    if (file.size() > 8 * 1024 * 1024) {
        error = "Файл проекта слишком большой.";
        return false;
    }
    QStringList loaded;
    const auto ext = QFileInfo(path).suffix().toLower();
    if (ext == "fmd") {
        QDataStream in(&file);
        in.setVersion(QDataStream::Qt_6_0);
        quint32 header = 0, count = 0;
        quint16 format = 0;
        in >> header >> format >> count;
        if (header != magic || format != version || count > 10000) {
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
        if (in.readLine() != "FILE-MANAGER\t1") {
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
            loaded.append(line.sliced(tab + 1));
        }
    } else {
        QJsonParseError parse;
        const auto doc = QJsonDocument::fromJson(file.readAll(), &parse);
        if (!doc.isArray()) {
            error = parse.error == QJsonParseError::NoError ? "Ожидается массив." : parse.errorString();
            return false;
        }
        for (const auto value : doc.array()) {
            if (!value.isString()) {
                error = "Ожидается список путей.";
                return false;
            }
            loaded.append(value.toString());
        }
    }
    items = loaded;
    return true;
}
