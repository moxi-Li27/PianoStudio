#pragma once

#include <QFont>
#include <QFontDatabase>
#include <QString>
#include <algorithm>
#include <cmath>

namespace piano::qtui {

class MusicFont {
public:
    static void init() {
        int id = QFontDatabase::addApplicationFont(QStringLiteral(":/fonts/Bravura.otf"));
        if (id >= 0) {
            auto fams = QFontDatabase::applicationFontFamilies(id);
            if (!fams.isEmpty()) {
                familyName_() = fams.first();
                loaded_() = true;
            }
        }
    }

    static bool isLoaded() { return loaded_(); }

    // SMuFL standard: 1 em = 4 staff spaces = 8 * stepH
    static QFont fontForStaff(float stepH) {
        QFont f(familyName_());
        f.setPixelSize(std::max(14, static_cast<int>(std::round(stepH * 8.0f))));
        f.setHintingPreference(QFont::PreferNoHinting);
        return f;
    }

    // Verified SMuFL (Bravura) Unicode codepoints
    static QString gClef()        { return QString(QChar(0xE050)); }
    static QString fClef()        { return QString(QChar(0xE062)); }
    static QString accFlat()      { return QString(QChar(0xE260)); }
    static QString accNatural()   { return QString(QChar(0xE261)); }
    static QString accSharp()     { return QString(QChar(0xE262)); }
    static QString restWhole()    { return QString(QChar(0xE4E3)); }
    static QString restHalf()     { return QString(QChar(0xE4E4)); }
    static QString restQuarter()  { return QString(QChar(0xE4E5)); }
    static QString restEighth()   { return QString(QChar(0xE4E6)); }
    static QString rest16th()     { return QString(QChar(0xE4E7)); }
    static QString flag8thUp()    { return QString(QChar(0xE240)); }
    static QString flag8thDown()  { return QString(QChar(0xE241)); }
    static QString flag16thUp()   { return QString(QChar(0xE242)); }
    static QString flag16thDown() { return QString(QChar(0xE243)); }

    static QString timeSigNumber(int num) {
        QString out;
        QString digits = QString::number(std::max(0, num));
        for (QChar ch : digits) {
            int d = ch.unicode() - '0';
            if (d >= 0 && d <= 9) out.append(QChar(static_cast<ushort>(0xE080 + d)));
        }
        return out;
    }

private:
    static QString& familyName_() {
        static QString s = QStringLiteral("Bravura");
        return s;
    }
    static bool& loaded_() {
        static bool b = false;
        return b;
    }
};

} // namespace piano::qtui
