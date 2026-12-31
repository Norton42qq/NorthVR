#pragma once
#include "diagnostics.h"
#include <QtWidgets>

namespace Journal {
inline QString clean(QByteArray data) {
  auto lines = QString::fromUtf8(data).split('\n');
  static const QRegularExpression sensitive(
      R"(access[ _-]?token|refresh[ _-]?token|session[ _-]?id|authorization|bearer\s|--session|password|identitytoken|eyJ[a-zA-Z0-9_-]{20,}|[A-Za-z0-9_-]{90,})",
      QRegularExpression::CaseInsensitiveOption);
  for (auto &line : lines)
    if (sensitive.match(line).hasMatch())
      line = "[ ... ]";
  return lines.join('\n');
}
inline QString analysis(const QByteArray &data) {
  auto hint = crashHint(data);
  static const QRegularExpression cause(
      R"((?:Caused by: |Exception in thread |[\w.$]+(?:Exception|Error): |\[FATAL\])[^\r\n]*)");
  QString detail;
  auto lines = QString::fromUtf8(data).split('\n');
  for (auto it = lines.crbegin(); it != lines.crend(); ++it) {
    auto hit = cause.match(*it);
    if (!hit.hasMatch())
      continue;
    auto line = hit.captured().left(260);
    if (detail.isEmpty())
      detail = line;
    if (line.startsWith("Caused by: ")) {
      detail = line;
      break;
    }
  }
  if (hint.isEmpty() && detail.isEmpty())
    return Text::tr("В этом фрагменте причина сбоя не найдена.");
  if (hint.isEmpty())
    hint = Text::tr("Точная причина не определена. Проверьте последние ошибки "
                    "и строки Caused by.");
  return detail.isEmpty() ? hint : hint + "\n" + detail;
}
inline void open(QWidget *parent, QString dir) {
  QDialog dialog(parent);
  dialog.setWindowTitle(Text::tr("Журналы и диагностика"));
  dialog.resize(890, 575);
  auto layout = new QVBoxLayout(&dialog);
  auto row = new QHBoxLayout;
  layout->addLayout(row);
  auto source = new QComboBox;
  source->addItems(
      {"launcher.log", "logs/latest.log", "launcher-previous.log"});
  auto reports =
      QDir(dir + "/crash-reports")
          .entryList({"*.txt"}, QDir::Files | QDir::NoSymLinks, QDir::Time);
  for (auto file : reports.mid(0, 20))
    source->addItem("crash-reports/" + file);
  auto search = new QLineEdit;
  search->setPlaceholderText(Text::tr("Поиск по журналу"));
  search->setClearButtonEnabled(true);
  row->addWidget(source, 1);
  row->addWidget(search, 1);
  auto hint = new QLabel;
  hint->setTextFormat(Qt::PlainText);
  hint->setTextInteractionFlags(Qt::TextSelectableByMouse);
  hint->setWordWrap(true);
  layout->addWidget(hint);
  auto log = new QPlainTextEdit;
  log->setReadOnly(true);
  log->setLineWrapMode(QPlainTextEdit::NoWrap);
  log->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
  layout->addWidget(log);
  auto live = new QCheckBox(Text::tr("Следить за концом журнала"));
  live->setChecked(true);
  layout->addWidget(live);
  auto warning = new QLabel(Text::tr(
      "Последний 1 МиБ. Перед публикацией проверьте журнал на личные данные."));
  warning->setWordWrap(true);
  layout->addWidget(warning);
  QByteArray last;
  auto update = [&](bool force) {
    QFile file(dir + "/" + source->currentText());
    if (!file.open(QIODevice::ReadOnly)) {
      log->clear();
      hint->setText(Text::tr("Журнал пока недоступен."));
      last.clear();
      return;
    }
    auto offset = qMax<qint64>(0, file.size() - 1024 * 1024);
    file.seek(offset);
    if (offset)
      file.readLine(1024 * 1024);
    auto data = file.read(1024 * 1024);
    if (!force && data == last)
      return;
    last = data;
    auto text = clean(data);
    hint->setText(analysis(text.toUtf8()));
    if (!search->text().isEmpty())
      text = text.split('\n')
                 .filter(search->text(), Qt::CaseInsensitive)
                 .join('\n');
    log->setPlainText(text);
    if (live->isChecked())
      log->verticalScrollBar()->setValue(log->verticalScrollBar()->maximum());
  };
  QTimer ticker;
  QObject::connect(&ticker, &QTimer::timeout, &dialog, [&] {
    auto newest =
        QDir(dir + "/crash-reports")
            .entryList({"*.txt"}, QDir::Files | QDir::NoSymLinks, QDir::Time);
    if (!newest.isEmpty() &&
        source->findText("crash-reports/" + newest.first()) < 0)
      source->insertItem(3, "crash-reports/" + newest.first());
    if (live->isChecked())
      update(false);
  });
  QObject::connect(source, &QComboBox::currentIndexChanged, &dialog,
                   [&] { update(true); });
  QObject::connect(search, &QLineEdit::textChanged, &dialog,
                   [&] { update(true); });
  update(true);
  ticker.start(1000);
  dialog.exec();
}
}
