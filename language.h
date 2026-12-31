#pragma once
#include <QtCore>

class Text {
  Q_DECLARE_TR_FUNCTIONS(Text)
};

class Language {
  QTranslator app, base;

public:
  void apply(const QString &code) {
    QCoreApplication::removeTranslator(&app);
    QCoreApplication::removeTranslator(&base);
    bool en = code == "en";
    QLocale::setDefault(QLocale(en ? "en_US" : "ru_RU"));
    if (en) {
      if (app.load(":/i18n/northvr_en.qm"))
        QCoreApplication::installTranslator(&app);
    } else if (base.load("qtbase_ru",
                         QLibraryInfo::path(QLibraryInfo::TranslationsPath))) {
      QCoreApplication::installTranslator(&base);
    }
  }
};
