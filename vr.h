#pragma once
#include "language.h"
namespace VR {
struct Options {
  bool enabled;
  QString xr, bridge;
  static Options load(QSettings &s) {
    return {s.value("vr/monado", false).toBool(),
            s.value("vr/runtime").toString(),
            s.value("vr/bridge").toString()};
  }
  QProcessEnvironment environment(bool vanilla) const {
    auto env = QProcessEnvironment::systemEnvironment();
    if (!enabled || vanilla)
      return env;
    QFile file(xr);
    if (!QDir::isAbsolutePath(xr) || !file.open(QIODevice::ReadOnly))
      throw Text::tr("Проверьте путь к JSON Monado в настройках VR.");
    auto runtime =
        QJsonDocument::fromJson(file.readAll()).object()["runtime"].toObject();
    auto lib = runtime["library_path"].toString();
    if (!(runtime["name"].toString() + lib)
             .contains("monado", Qt::CaseInsensitive) ||
        lib.isEmpty() ||
        (lib.contains('/') &&
         !QFileInfo(QFileInfo(xr).dir().absoluteFilePath(lib)).isFile()))
      throw Text::tr("Проверьте путь к JSON Monado в настройках VR.");
    auto client =
        QFileInfo(bridge + "/bin/linux64/vrclient.so").canonicalFilePath();
    if (!QDir::isAbsolutePath(bridge) || client.isEmpty() ||
        client.contains("/SteamVR/", Qt::CaseInsensitive))
      throw Text::tr(
          "Выберите папку xrizer или OpenComposite с bin/linux64/vrclient.so.");
    env.remove("VR_PATHREG_OVERRIDE");
    env.insert("XR_RUNTIME_JSON", xr);
    env.insert("VR_OVERRIDE", bridge);
    return env;
  }
};
}
