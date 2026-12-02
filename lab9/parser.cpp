#include "parser.h"
#include <QElapsedTimer>
#include <QDebug>
#include <QFileInfo>
#include <algorithm>
#include <QFile>
#include <QStringConverter>
#include <QStringList>
#include <QThread>

QString Parser::snapshot(const QSharedPointer<WordCounts> &counts)
{
    QList<QPair<QString, qint64>> entries;
    {
        const QMutexLocker lock(&counts->mutex);
        for (auto it = counts->entries.cbegin(); it != counts->entries.cend(); ++it)
            entries.append({it.key(), it.value()});
    }
    const auto limit = qMin(10, int(entries.size()));
    std::partial_sort(entries.begin(), entries.begin() + limit, entries.end(),
        [](const auto &a, const auto &b) { return a.second > b.second; });
    QStringList lines;
    for (int i = 0; i < limit; ++i)
        lines.append(QString("%1: %2").arg(entries[i].first).arg(entries[i].second));
    return lines.join("  ·  ");
}

void Parser::parse(const QString &path)
{
    if (!QFileInfo(path).isFile()) {
        emit result(tr("Указанный путь не является файлом."));
        emit done();
        return;
    }
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        emit result(file.errorString());
        emit done();
        return;
    }
    qInfo() << "[WORKER] поток:" << QThread::currentThreadId();
    QStringDecoder decoder(QStringDecoder::Utf8);
    QString word;
    QHash<QString, qint64> block;
    qint64 words = 0;
    const auto size = file.size();
    QElapsedTimer clock;
    clock.start();
    emit progress(0);
    // Декодер переносит незаконченный UTF-8 символ между блоками.
    while (!file.atEnd() && !QThread::currentThread()->isInterruptionRequested()) {
        const auto chunk = file.read(64 * 1024);
        if (file.error() != QFileDevice::NoError)
            break;
        const QString decoded = decoder(chunk);
        for (const auto ch : decoded) {
            if (ch.isLetterOrNumber()) {
                word += ch.toLower();
            } else if (!word.isEmpty()) {
                ++block[word];
                ++words;
                word.clear();
            }
        }
        {
            const QMutexLocker lock(&counts_->mutex);
            for (auto it = block.cbegin(); it != block.cend(); ++it)
                counts_->entries[it.key()] += it.value();
        }
        block.clear();
        if (size > 0 && clock.elapsed() >= 60) {
            emit progress(int(100.0 * file.pos() / size));
            clock.restart();
        }
    }
    if (!word.isEmpty()) {
        const QMutexLocker lock(&counts_->mutex);
        ++counts_->entries[word];
        ++words;
    }
    if (QThread::currentThread()->isInterruptionRequested())
        emit result(tr("Отменено. Подсчитано слов: %1").arg(words));
    else if (file.error() != QFileDevice::NoError)
        emit result(file.errorString());
    else if (decoder.hasError())
        emit result(tr("Файл содержит некорректный UTF-8."));
    else {
        emit progress(100);
        emit result(tr("Слов: %1").arg(words));
    }
    emit done();
}
