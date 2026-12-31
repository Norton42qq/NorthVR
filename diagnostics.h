#pragma once
#include "language.h"

inline QString crashHint(const QByteArray &tail) {
  if (tail.contains("binary discrep") && tail.contains("Checksum on disk"))
    return Text::tr(
        "Forge получил изменённый класс Minecraft. Проверьте версии модов.");
  if (tail.contains("The X11 connection broke") ||
      tail.contains("Could not open X display"))
    return Text::tr("Нет связи с X11. Проверьте XWayland и перезапустите "
                    "SteamVR, если играете в VR.");
  if (tail.contains("OutOfMemoryError: Java heap space"))
    return Text::tr(
        "Не хватает памяти Java. Увеличьте максимум в настройках сборки.");
  if (tail.contains("Could not reserve enough space") ||
      tail.contains("Native memory allocation (mmap) failed"))
    return Text::tr("Системе не хватает памяти. Закройте лишние программы или "
                    "уменьшите лимит Java.");
  if (tail.contains("UnsupportedClassVersionError"))
    return Text::tr("Версия Java несовместима с игрой или модом. Проверьте "
                    "настройки Java.");
  if (tail.contains("no lwjgl in java.library.path") ||
      tail.contains("no lwjgl64 in java.library.path"))
    return Text::tr(
        "Не удалось загрузить LWJGL для Linux. Повторите установку сборки.");
  if (tail.contains("Incompatible mods found") ||
      tail.contains("ModResolutionException"))
    return Text::tr("Обнаружены несовместимые моды. Проверьте папку mods.");
  if (tail.contains("Invalid or corrupt jarfile") ||
      tail.contains("ZipException") ||
      tail.contains("Invalid signature file digest"))
    return Text::tr(
        "Повреждён JAR или не совпадает подпись. Проверьте файлы сборки.");
  if (tail.contains("NoSuchMethodError") || tail.contains("NoSuchFieldError") ||
      tail.contains("Mixin apply failed") ||
      tail.contains("MixinTransformerError"))
    return Text::tr("Вероятен конфликт версий. Проверьте моды и загрузчик.");
  if (tail.contains("NoClassDefFoundError") ||
      tail.contains("Could not find or load main class") ||
      tail.contains("ClassNotFoundException"))
    return Text::tr("Не найден класс Java. Проверьте зависимости модов.");
  if (tail.contains("VRInitError") ||
      tail.contains("Unable to load library 'openvr_api'"))
    return Text::tr(
        "Ошибка запуска OpenVR. Проверьте шлем, среду VR и библиотеки.");
  if (tail.contains("glImportMemoryFdEXT(import failed)"))
    return Text::tr("Ошибка обмена видеопамятью. Проверьте, что Minecraft и "
                    "среда VR используют одну видеокарту.");
  if (tail.contains("OutOfMemoryError"))
    return Text::tr("Java исчерпала память. Проверьте лимиты и размер сборки.");
  return {};
}
inline QString gameFailure(const QString &dir, int code) {
  QFile log(dir + "/launcher.log");
  QString message = Text::tr("Игра завершилась с кодом %1.").arg(code);
  if (log.open(QIODevice::ReadOnly)) {
    log.seek(qMax<qint64>(0, log.size() - 262144));
    auto hint = crashHint(log.readAll());
    if (!hint.isEmpty())
      message += " " + hint;
  }
  return message + "\n" + log.fileName();
}
