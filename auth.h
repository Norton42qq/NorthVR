#pragma once
#include "engine.h"
#include "keyring.h"
struct Account {
  S name, id, token, xuid;
  qint64 until = 0;
  bool saved = false;
  S skin;
  bool active() const {
    return !token.isEmpty() && until > QDateTime::currentSecsSinceEpoch() + 60;
  }
};
inline S skinURL(O profile) {
  for (QJsonValue v : profile["skins"].toArray()) {
    QUrl url(v["url"].toString());
    if (v["state"] == "ACTIVE" && url.host() == "textures.minecraft.net" &&
        url.userInfo().isEmpty() && url.port() == -1) {
      url.setScheme("https");
      return url.toString();
    }
  }
  return {};
}
inline S accountKey(const S &client, const S &id, const S &legacy) {
  return id.isEmpty() || id == legacy ? client : client + "/" + id;
}
Account login(Net &n, S client, std::function<void(S, S)> prompt,
              std::atomic_bool &cancel, bool restore, S expected, S legacy) {
  S base = "https://login.microsoftonline.com/consumers/oauth2/v2.0/";
  B app = "client_id=" + client.toLatin1();
  S access, refresh;
  S api = "https://api.minecraftservices.com/";
  auto verify = [&](S token) {
    if (token.isEmpty())
      throw Text::tr("Профиль Java Edition не подтверждён");
    auto replies =
        n.batch({api + "entitlements/mcstore", api + "minecraft/profile"}, {},
                token.toLatin1());
    for (const auto &r : replies)
      if (r.code == 401)
        n.raw(r);
    auto owned = parse(n.raw(replies[0])).object()["items"].toArray();
    bool licensed = false;
    for (QJsonValue v : owned)
      if (v["name"] == "game_minecraft" || v["name"] == "product_minecraft")
        licensed = true;
    if (!licensed)
      throw Text::tr("Не подтверждена лицензия Minecraft Java Edition");
    auto profile = parse(n.raw(replies[1])).object();
    if (str(profile, "id").isEmpty() || str(profile, "name").isEmpty() ||
        token.isEmpty() || cancel)
      throw Text::tr("Профиль Java Edition не подтверждён");

    return profile;
  };
  O cache;
  auto persist = [&] {
    cache["refresh"] = refresh;
    keyring(accountKey(client, restore ? expected : str(cache, "id"), legacy),
            "store", QJsonDocument(cache).toJson(QJsonDocument::Compact));
  };

  if (restore) {
    B raw = keyring(accountKey(client, expected, legacy), "lookup");
    cache = QJsonDocument::fromJson(raw).object();
    refresh =
        raw.startsWith('{') ? str(cache, "refresh") : QString::fromUtf8(raw);
    Account cached{str(cache, "name"),         str(cache, "id"),
                   str(cache, "token"),        str(cache, "xuid"),
                   cache["until"].toInteger(), true};
    if (raw.isEmpty())
      throw Text::tr("Сохранённый вход не найден. Войдите снова.");
    if (!expected.isEmpty() && cached.id != expected)
      throw Text::tr("Профиль изменился. Войдите снова.");
    if (cached.active() &&
        cached.until > QDateTime::currentSecsSinceEpoch() + 300) {
      try {
        O profile = verify(cached.token);
        if (str(profile, "id") != cached.id)
          throw Text::tr("Профиль изменился. Войдите снова.");
        cached.name = str(profile, "name");
        cached.skin = skinURL(profile);
        return cached;
      } catch (const S &) {
        if (n.httpStatus != 401 || cancel)
          throw;
      }
    }
    if (refresh.isEmpty())
      throw Text::tr("Сохранённый вход не найден. Войдите снова.");
    auto reply = n.get(base + "token",
                       app + "&grant_type=refresh_token&refresh_token=" +
                           QUrl::toPercentEncoding(refresh),
                       {}, true)
                     .object();
    access = str(reply, "access_token");
    if (!str(reply, "refresh_token").isEmpty())
      refresh = str(reply, "refresh_token");
    if (!access.isEmpty() && refresh != str(cache, "refresh")) {
      try {
        persist();
      } catch (const S &) {
      }
    }
  } else {
    auto code = n.get(base + "devicecode",
                      app + "&scope=XboxLive.signin%20offline_access", {}, true)
                    .object();
    if (str(code, "device_code").isEmpty() ||
        str(code, "user_code").isEmpty() ||
        QUrl(str(code, "verification_uri")).scheme() != "https" ||
        code["expires_in"].toInt() <= 0)
      throw Text::tr("Некорректный ответ сервера");
    prompt(str(code, "verification_uri"), str(code, "user_code"));
    QDeadlineTimer deadline(code["expires_in"].toInteger() * 1000);
    int interval = qMax(1, code["interval"].toInt(5));

    while (!deadline.hasExpired()) {
      for (int i = 0; i < interval * 10 && !deadline.hasExpired(); i++) {
        if (cancel)
          throw Text::tr("Вход отменён");
        QThread::msleep(100);
      }
      if (deadline.hasExpired())
        break;
      auto response =
          n.batch({base + "token"},
                  app +
                      "&grant_type=urn:ietf:params:oauth:grant-type:device_"
                      "code&device_code=" +
                      QUrl::toPercentEncoding(str(code, "device_code")),
                  {}, true, 1)
              .first();
      if (response.retryPoll)
        continue;
      auto reply = parse(n.raw(response)).object();
      if (reply["error"] == "slow_down")
        interval += 5;
      refresh = str(reply, "refresh_token");
      access = str(reply, "access_token");
      if (!access.isEmpty())
        break;
    }
  }
  if (access.isEmpty() || cancel)
    throw Text::tr("Код истёк или вход отменён");
  n.report(Text::tr("Проверка Xbox и лицензии Minecraft…"));
  auto post = [&](S url, O body) {
    return n.get(url, QJsonDocument(body).toJson()).object();
  };
  auto xbox = post("https://user.auth.xboxlive.com/user/authenticate",
                   {{"Properties", O{{"AuthMethod", "RPS"},
                                     {"SiteName", "user.auth.xboxlive.com"},
                                     {"RpsTicket", "d=" + access}}},
                    {"RelyingParty", "http://auth.xboxlive.com"},
                    {"TokenType", "JWT"}});
  const auto xsts = post("https://xsts.auth.xboxlive.com/xsts/authorize",
                         {{"Properties", O{{"SandboxId", "RETAIL"},
                                           {"UserTokens", A{xbox["Token"]}}}},
                          {"RelyingParty", "rp://api.minecraftservices.com/"},
                          {"TokenType", "JWT"}});
  const auto claims = xsts["DisplayClaims"]["xui"][0];

  auto mc = post(api + "authentication/login_with_xbox",
                 {{"identityToken", "XBL3.0 x=" + claims["uhs"].toString() +
                                        ";" + str(xsts, "Token")}});
  S token = str(mc, "access_token");
  auto profile = verify(token);
  if (!expected.isEmpty() && str(profile, "id") != expected)
    throw Text::tr("Профиль изменился. Войдите снова.");
  qint64 until = QDateTime::currentSecsSinceEpoch() + mc["expires_in"].toInt();
  cache = O{{"id", str(profile, "id")},
            {"name", str(profile, "name")},
            {"token", token},
            {"xuid", claims["xid"]},
            {"until", until}};
  bool saved = false;
  if (!refresh.isEmpty()) {
    try {
      persist();
      saved = true;
    } catch (const S &) {
    }
  }
  return {str(profile, "name"),
          str(profile, "id"),
          token,
          claims["xid"].toString(),
          until,
          saved,
          skinURL(profile)};
}
S offlineId(S name) {
  B b = H::hash(("OfflinePlayer:" + name).toUtf8(), H::Md5);
  b[6] = (b[6] & 15) | 48;
  b[8] = (b[8] & 63) | 128;
  return b.toHex();
}
