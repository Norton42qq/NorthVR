#pragma once
#include "engine.h"
#include "third_party/openxr/openxr_loader_negotiation.h"
#include <QtWidgets>

namespace Headset {
enum Result { Ready = 0, Absent = 10, Unavailable = 11, Timeout = 12 };
enum Choice { Retry, Skip, Cancel };

inline Result monado() {
  auto manifest = qEnvironmentVariable("XR_RUNTIME_JSON");
  auto runtime =
      QJsonDocument::fromJson(read(manifest)).object()["runtime"].toObject();
  auto path = str(runtime, "library_path");
  if (path.isEmpty())
    return Unavailable;
  if (path.contains('/'))
    path = QFileInfo(manifest).dir().absoluteFilePath(path);
  QLibrary lib(path);
  auto negotiate = reinterpret_cast<PFN_xrNegotiateLoaderRuntimeInterface>(
      lib.resolve("xrNegotiateLoaderRuntimeInterface"));
  if (!negotiate)
    return Unavailable;
  XrNegotiateLoaderInfo info{XR_LOADER_INTERFACE_STRUCT_LOADER_INFO,
                             XR_LOADER_INFO_STRUCT_VERSION,
                             sizeof(XrNegotiateLoaderInfo),
                             1,
                             XR_CURRENT_LOADER_RUNTIME_VERSION,
                             XR_MAKE_VERSION(1, 0, 0),
                             XR_CURRENT_API_VERSION};
  XrNegotiateRuntimeRequest runtimeApi{
      XR_LOADER_INTERFACE_STRUCT_RUNTIME_REQUEST,
      XR_RUNTIME_INFO_STRUCT_VERSION, sizeof(XrNegotiateRuntimeRequest)};
  if (XR_FAILED(negotiate(&info, &runtimeApi)) ||
      !runtimeApi.getInstanceProcAddr)
    return Unavailable;
  auto resolve = [&](XrInstance instance, const char *name) {
    PFN_xrVoidFunction function = nullptr;
    if (XR_FAILED(runtimeApi.getInstanceProcAddr(instance, name, &function)))
      return PFN_xrVoidFunction(nullptr);
    return function;
  };
  auto create = reinterpret_cast<PFN_xrCreateInstance>(
      resolve(XR_NULL_HANDLE, "xrCreateInstance"));
  if (!create)
    return Unavailable;
  XrInstanceCreateInfo ci{XR_TYPE_INSTANCE_CREATE_INFO};
  ci.applicationInfo = {"NorthVR", 1, "NorthVR", 1, XR_MAKE_VERSION(1, 0, 0)};
  XrInstance instance = XR_NULL_HANDLE;
  if (XR_FAILED(create(&ci, &instance)))
    return Unavailable;
  auto get =
      reinterpret_cast<PFN_xrGetSystem>(resolve(instance, "xrGetSystem"));
  auto destroy = reinterpret_cast<PFN_xrDestroyInstance>(
      resolve(instance, "xrDestroyInstance"));
  XrSystemGetInfo request{XR_TYPE_SYSTEM_GET_INFO, nullptr,
                          XR_FORM_FACTOR_HEAD_MOUNTED_DISPLAY};
  XrSystemId system = XR_NULL_SYSTEM_ID;
  auto result =
      get ? get(instance, &request, &system) : XR_ERROR_FUNCTION_UNSUPPORTED;
  if (destroy)
    destroy(instance);
  if (result == XR_ERROR_FORM_FACTOR_UNAVAILABLE)
    return Absent;
  return XR_SUCCEEDED(result) && system != XR_NULL_SYSTEM_ID ? Ready
                                                             : Unavailable;
}
inline Result openvr(const S &dir) {
  QTemporaryDir tmp;
  QStringList paths;
  for (S sub : {"linux64", "openvr/linux64", "natives"}) {
    auto file = dir + "/" + sub + "/libopenvr_api.so";
    if (QFileInfo(file).isFile())
      paths << file;
  }
  if (paths.isEmpty() && tmp.isValid()) {
    for (S jar : {"/mods/vivecraft.jar", "/vivecraft.jar"}) {
      if (!QFileInfo(dir + jar).isFile())
        continue;
      try {
        auto file = tmp.filePath("libopenvr_api.so");
        save(file,
             unpack(dir + jar, "linux/x64/org/lwjgl/openvr/libopenvr_api.so"));
        paths << file;
        break;
      } catch (const S &) {
      }
    }
  }
  paths << "libopenvr_api.so";
  for (auto path : paths) {
    QLibrary lib(path);
    auto present = reinterpret_cast<bool (*)()>(lib.resolve("VR_IsHmdPresent"));
    if (present)
      return present() ? Ready : Absent;
  }
  return Unavailable;
}
inline Result probe(const S &dir, bool useMonado,
                    const QProcessEnvironment &env,
                    const std::atomic_bool &canceled) {
  QProcess process;
  process.setProcessEnvironment(env);
  process.setWorkingDirectory(dir);
  process.setStandardOutputFile(QProcess::nullDevice());
  process.setStandardErrorFile(QProcess::nullDevice());
  process.start(QCoreApplication::applicationFilePath(),
                {"--check-headset", useMonado ? "monado" : "openvr"});
  if (!process.waitForStarted(2000))
    return Unavailable;
  QElapsedTimer timer;
  timer.start();
  while (process.state() != QProcess::NotRunning &&
         !process.waitForFinished(100)) {
    if (canceled || timer.elapsed() > 8000) {
      process.kill();
      process.waitForFinished(1000);
      return Timeout;
    }
  }
  if (process.exitStatus() != QProcess::NormalExit)
    return Unavailable;
  return process.exitCode() == Ready    ? Ready
         : process.exitCode() == Absent ? Absent
                                        : Unavailable;
}
inline Choice ask(QWidget *parent, Result result, bool useMonado, bool legacy) {
  auto hint =
      useMonado ? Text::tr("Проверьте питание шлема и запустите Monado.")
                : Text::tr("Проверьте подключение шлема и запустите SteamVR.");
  if (legacy)
    hint +=
        "\n" +
        Text::tr("Эта версия Vivecraft может завершиться с ошибкой без шлема.");
  QMessageBox box(QMessageBox::Warning, Text::tr("Проверка VR"),
                  result == Absent ? Text::tr("Шлем не обнаружен.")
                  : result == Timeout
                      ? Text::tr("Среда VR не ответила за 8 секунд.")
                      : Text::tr("Не удалось проверить доступность шлема."),
                  QMessageBox::Cancel, parent);
  box.setInformativeText(hint);
  auto retry =
      box.addButton(Text::tr("Повторить проверку"), QMessageBox::AcceptRole);
  auto skip =
      box.addButton(Text::tr("Запустить всё равно"), QMessageBox::ActionRole);
  box.setDefaultButton(retry);
  box.setEscapeButton(QMessageBox::Cancel);
  box.exec();
  return box.clickedButton() == retry  ? Retry
         : box.clickedButton() == skip ? Skip
                                       : Cancel;
}
}
