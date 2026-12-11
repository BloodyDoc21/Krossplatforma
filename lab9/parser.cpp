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
        [](const auto &a, const auto &b) { return a.second != b.second ? a.second > b.second : a.first < b.first; });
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
    QByteArray tail;
    QString word;
    QHash<QString, qint64> block;
    qint64 words = 0;
    const auto size = file.size();
    QElapsedTimer elapsed;
    QElapsedTimer progressClock;
    elapsed.start();
    progressClock.start();
    emit progress(0);
    // Декодер переносит незаконченный UTF-8 символ между блоками.
    while (!file.atEnd() && !QThread::currentThread()->isInterruptionRequested()) {
        const auto chunk = file.read(64 * 1024);
        if (file.error() != QFileDevice::NoError)
            break;
        tail = chunk.size() >= 4 ? chunk.right(4) : (tail + chunk).right(4);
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
        if (size > 0 && progressClock.elapsed() >= 60) {
            emit progress(int(100.0 * file.pos() / size));
            progressClock.restart();
        }
    }
    const bool cancelled = QThread::currentThread()->isInterruptionRequested();
    // Stateful Qt decoders can retain a partial character at EOF without
    // marking it as an error. Check the last UTF-8 character separately.
    qsizetype start = tail.size() - 1;
    while (start >= 0 && (static_cast<uchar>(tail.at(start)) & 0xC0) == 0x80)
        --start;
    const bool invalidUtf8 = decoder.hasError()
        || (!tail.isEmpty() && (start < 0 || !tail.mid(start).isValidUtf8()));
    if (!cancelled && file.error() == QFileDevice::NoError
        && !invalidUtf8 && !word.isEmpty()) {
        const QMutexLocker lock(&counts_->mutex);
        ++counts_->entries[word];
        ++words;
    }
    if (cancelled)
        emit result(tr("Отменено. Подсчитано слов: %1").arg(words));
    else if (file.error() != QFileDevice::NoError)
        emit result(file.errorString());
    else if (invalidUtf8)
        emit result(tr("Файл содержит некорректный UTF-8."));
    else {
        emit progress(100);
        qsizetype uniqueCount;
        {
            const QMutexLocker lock(&counts_->mutex);
            uniqueCount = counts_->entries.size();
        }
        emit result(tr("Слов: %1; уникальных: %2; время: %3 мс")
                        .arg(words).arg(uniqueCount).arg(elapsed.elapsed()));
    }
    emit done();
}
