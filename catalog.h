#pragma once
struct Version {
  S id;
  O meta, mod;
  S kind = "vanilla", forge, opti, legacy;
  S instance, name, originalFolder;
  S dir() const {
    if (!originalFolder.isEmpty())
      return originalFolder;
    return instance.isEmpty() ? "games/" + id + "-" + kind
                              : "games/instances/" + instance;
  }
  bool vr() const { return !mod.isEmpty() || !legacy.isEmpty(); }
  S label() const {
    S name = kind == "fabric-only"  ? "Fabric"
             : kind == "forge-only" ? "Forge"
             : kind == "vanilla"    ? Text::tr("Обычная")
             : kind == "vivecraft"  ? "Vivecraft + Fabric"
             : kind == "forge"      ? "Vivecraft + Forge"
             : kind == "combo"      ? "Vivecraft + Forge + OptiFine"
             : kind == "old" ? Text::tr("Vivecraft + OptiFine (архив)")
                             : Text::tr("Vivecraft + Forge + OptiFine (архив)");
    if (!mod.empty() && mod["version_type"] != "release")
      name += " [" + str(mod, "version_type") + "]";
    return id + "    ·    " + name;
  }
};
B webText(Net &n, S url) { return n.raw(n.batch({url}).first()); }
QMap<S, QPair<S, S>> optiTable(S html) {
  QMap<S, QPair<S, S>> table;
  QRegularExpression row(
      R"(adloadx\?f=((?:preview_)?OptiFine_([0-9.]+)_HD_U_[A-Za-z0-9_]+\.jar)[^<]*(?:(?!</tr>)[\s\S])*?colForge['"]>Forge\s+([0-9]+\.[0-9.]+))");
  auto it = row.globalMatch(html);
  while (it.hasNext()) {
    auto m = it.next();
    auto id = m.captured(2);
    if (!table.contains(id) || (table[id].first.startsWith("preview") &&
                                !m.captured(1).startsWith("preview")))
      table[id] = {m.captured(1), m.captured(3)};
  }
  return table;
}
QList<Version> catalog(Net &n, bool force = false) {
  QStringList paths = {"versions.json", "vive.json", "forge.json",
                       "optifine.html"};
  QStringList urls = {
      "https://piston-meta.mojang.com/mc/game/version_manifest_v2.json",
      "https://api.modrinth.com/v2/project/vivecraft/version",
      "https://files.minecraftforge.net/net/minecraftforge/forge/"
      "promotions_slim.json",
      "https://optifine.net/downloads"};
  A versions, mods;
  O promos;
  QMap<S, QPair<S, S>> opt;
  auto load = [&](int i, const B &data) {
    if (i == 3) {
      auto table = optiTable(S::fromUtf8(data));
      if (table.empty())
        return false;
      opt = table;
      return true;
    }
    auto doc = QJsonDocument::fromJson(data);
    if (i == 2) {
      auto o = doc.object()["promos"].toObject();
      if (o.empty())
        return false;
      promos = o;
      return true;
    }
    auto a = i == 0 ? doc.object()["versions"].toArray() : doc.array();
    if (a.empty() || a.first()["id"].toString().isEmpty())
      return false;
    (i == 0 ? versions : mods) = a;
    return true;
  };
  QStringList pending;
  QList<int> indices;
  for (int i = 0; i < paths.size(); ++i) {
    bool available = load(i, read(paths[i]));
    auto age =
        QFileInfo(paths[i]).lastModified().secsTo(QDateTime::currentDateTime());
    if (!available || force || age < 0 || age >= 1800) {
      indices << i;
      pending << urls[i];
    }
  }
  auto replies = n.batch(pending, {}, {}, false, versions.empty() ? 2 : 1);
  for (int k = 0; k < indices.size(); ++k) {
    int i = indices[k];
    const auto &r = replies[k];
    if (r.error.isEmpty() && load(i, r.data)) {
      try {
        save(paths[i], r.data);
      } catch (const S &e) {
        n.report(e);
      }
    } else if (i == 0 && versions.empty())
      n.raw(r);
  }
  if (versions.empty())
    throw Text::tr("Некорректный ответ сервера");
  O legacy = parse(read(":/legacy.json")).object();
  QHash<S, QHash<S, O>> builds;
  for (QJsonValue mod : mods) {
    for (QJsonValue version : mod["game_versions"].toArray()) {
      auto &byLoader = builds[version.toString()];
      for (QJsonValue loader : mod["loaders"].toArray()) {
        auto &choice = byLoader[loader.toString()];
        if (choice.empty() || (choice.value("version_type") != "release" &&
                               mod["version_type"] == "release"))
          choice = mod.toObject();
      }
    }
  }
  QList<Version> result;
  for (QJsonValue x : versions) {
    auto m = x.toObject();
    S id = str(m, "id");
    auto number = QVersionNumber::fromString(id);
    bool release = m["type"] == "release" && number >= QVersionNumber(1, 7, 10);
    if (!release && !legacy.contains(id) && !builds.contains(id))
      continue;
    const auto byLoader = builds.value(id);
    auto fab = byLoader.value("fabric"), fg = byLoader.value("forge");
    result.append({id, m, {}});
    if (!fab.empty() || number >= QVersionNumber(1, 14))
      result.append({id, m, {}, "fabric-only"});
    auto forgeVersion = str(promos, id + "-latest");
    if (!forgeVersion.isEmpty() && number >= QVersionNumber(1, 12, 2))
      result.append({id, m, {}, "forge-only", forgeVersion});
    if (!fab.empty())
      result.append({id, m, fab, "vivecraft"});
    if (!fg.empty()) {
      S ver = str(promos, id + "-latest");
      if (!ver.isEmpty())
        result.append({id, m, fg, "forge", ver});
      if (opt.contains(id))
        result.append({id, m, fg, "combo", opt[id].second, opt[id].first});
    }
    if (legacy.contains(id)) {
      result.append({id, m, {}, "old", {}, {}, str(legacy, id)});
      if (id == "1.7.10" || id == "1.10.2" || id.startsWith("1.11") ||
          id.startsWith("1.12") || id.startsWith("1.16") ||
          id.startsWith("1.18.") || id == "1.19.2")
        result.append({id, m, {}, "oldforge", {}, {}, str(legacy, id)});
    }
  }
  return result;
}
