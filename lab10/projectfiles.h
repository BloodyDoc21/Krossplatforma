#pragma once
#include <QStringList>

class ProjectFiles
{
public:
    static QString storePath();
    static bool save(const QString &path, const QStringList &items, QString &error);
    static bool load(const QString &path, QStringList &items, QString &error);
};
