#pragma once
#include "language.h"
inline QByteArray keyring(QString id, QString action, QByteArray value = {}) {
  QProcess p;
  QStringList args{action};
  if (action == "store")
    args << "--label=NorthVR Microsoft";
  args << "application" << "NorthVR" << "client" << id;
  p.start("secret-tool", args);
  QString error =
      Text::tr("Не удалось выполнить операцию в системной связке ключей. "
               "Проверьте secret-tool и разблокируйте хранилище.");
  if (!p.waitForStarted())
    throw error;
  if (!value.isEmpty())
    p.write(value);
  p.closeWriteChannel();
  if (!p.waitForFinished(45000) || p.exitStatus() != QProcess::NormalExit)
    throw error;
  if (p.exitCode() && !(action != "store" && p.exitCode() == 1 &&
                        p.readAllStandardError().isEmpty()))
    throw error;
  return p.readAllStandardOutput().trimmed();
}
