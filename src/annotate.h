#pragma once

#include <QString>

// Reads kanji from a local MeCab engine — IPA dictionary, no network — and
// returns the line with {漢字|かんじ} readings the rest of the app already
// understands. The engine is optional: when it is missing, the app says so
// rather than pretending to know the readings.
class Annotator {
public:
    Annotator();

    bool available() const { return !m_bin.isEmpty(); }
    QString engine() const { return m_bin; }

    // Empty when the engine is missing or the line could not be read.
    QString annotate(const QString &line) const;

    // Pure, for tests: MeCab's -Ochasen output to the app's ruby notation.
    static QString rubyFromChasen(const QString &output);
    static QString toHiragana(const QString &katakana);

private:
    QString m_bin;
    QString m_dic;
    QString m_rc;
    QString m_lib;
};
