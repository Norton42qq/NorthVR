#pragma once
#include "language.h"

namespace Folders {
inline const QStringList managers{"dolphin",    "nautilus", "thunar", "nemo",
                                  "pcmanfm-qt", "pcmanfm",  "caja"};
inline QString
program(QString choice,
        QString desktop = qEnvironmentVariable("XDG_CURRENT_DESKTOP")) {
  if (!choice.isEmpty()) {
    if (!managers.contains(choice))
      return {};
    return QStandardPaths::findExecutable(choice);
  }
  auto order = managers;
  desktop = desktop.toLower();
  if (desktop.contains("xfce"))
    order.prepend("thunar");
  if (desktop.contains("gnome"))
    order.prepend("nautilus");
  if (desktop.contains("cinnamon"))
    order.prepend("nemo");
  if (desktop.contains("mate"))
    order.prepend("caja");
  if (desktop.contains("lxqt"))
    order.prepend("pcmanfm-qt");
  order.removeDuplicates();
  for (const auto &name : order) {
    auto path = QStandardPaths::findExecutable(name);
    if (!path.isEmpty())
      return path;
  }
  return {};
}
inline QString launch(const QString &choice, const QString &directory) {
  const auto fileManager = program(choice);
  if (fileManager.isEmpty())
    return Text::tr("Файловый менеджер не найден. Выберите установленный "
                    "менеджер в настройках.");
  const auto path = QDir(directory).absolutePath();
  if (directory.isEmpty() || !QDir().mkpath(path))
    return Text::tr("Не удалось открыть папку %1").arg(path);
  QProcess manager;
  manager.setProgram(fileManager);
  manager.setArguments({path});
  manager.setWorkingDirectory(QDir::homePath());
  manager.setStandardInputFile(QProcess::nullDevice());
  manager.setStandardOutputFile(QProcess::nullDevice());
  manager.setStandardErrorFile(QProcess::nullDevice());
  if (!manager.startDetached())
    return Text::tr("Не удалось запустить %1. Проверьте настройки папок.")
        .arg(fileManager);
  return {};
}
}
