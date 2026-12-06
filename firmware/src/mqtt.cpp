#include "mqtt.h"
#include <WiFi.h>
#include <PubSubClient.h>
#include <Preferences.h>
#include "app.h"
#include "hal.h"
#include "net.h"

namespace mqtt {

static WiFiClient tcp_;   // Arduino-ESP32 3.x: works over WiFi and Ethernet
static PubSubClient cli_(tcp_);
static MqttCfg mc_;
static std::string sig_;          // connection settings signature
static uint32_t seenGen_ = 0xFFFFFFFF;
static uint32_t lastTry_ = 0;
static bool needDiscovery_ = true;
static const char* state_ = "off";  // code, translated by the web UI

static std::string availT() { return mc_.base + "/status"; }
static std::string stateT(const std::string& id) { return mc_.base + "/" + id + "/state"; }
static std::string setT(const std::string& id) { return mc_.base + "/" + id + "/set"; }

static bool pub(const std::string& topic, const String& payload, bool retain) {
  return cli_.publish(topic.c_str(), (const uint8_t*)payload.c_str(), payload.length(), retain);
}

// Sequential effect names shown in Home Assistant (index = SeqMode)
// Sequential effect names shown in Home Assistant, in the UI language (index = SeqMode).
// Commands are accepted in both languages, so automations keep working after a language change.
static const char* const SEQ_RO[] = {"Fără efect", "Secvențial de la început", "Secvențial de la capăt",
                                     "Secvențial din mijloc", "Secvențial de la margini"};
static const char* const SEQ_EN[] = {"No effect", "Sequential from start", "Sequential from end",
                                     "Sequential from the middle", "Sequential from the ends"};
static const char* seqName(uint8_t i) { return g_lang == LANG_RO ? SEQ_RO[i] : SEQ_EN[i]; }
static int seqFromName(const char* n) {
  if (!n) return -1;
  for (int i = 0; i <= SEQ_EDGES; ++i)
    if (!strcmp(n, SEQ_RO[i]) || !strcmp(n, SEQ_EN[i])) return i;
  return -1;
}

// --------------------------------------------------------------- discovery
static void addDeviceBlock(JsonObject o, const Config& c) {
  JsonObject d = o["dev"].to<JsonObject>();
  d["ids"].to<JsonArray>().add(app::uid());
  d["name"] = c.sys.name;
  d["mf"] = "DIY-Vlad";
  d["mdl"] = "LED Controller V2 (ESP32-C3)";
  d["sw"] = FW_VERSION;
  String ip = net::ip();
  if (ip.length()) d["cu"] = String("http://") + ip + "/";
  o["avty_t"] = availT();
}

static void publishDiscovery() {
  Config c;
  {
    app::Lock l;
    c = app::cfg;
  }
  std::string uid = app::uid();
  std::string newList;
  char buf[8];
  bool rgbw = outRgbw(c.out);

  auto emit = [&](const char* comp, const std::string& id, JsonDocument& doc) {
    std::string topic = mc_.disc + "/" + comp + "/" + uid + "/" + id + "/config";
    String s;
    serializeJson(doc, s);
    pub(topic, s, true);
    newList += std::string(comp) + "/" + id + ",";
  };

  for (const DevCfg& d : c.devs) {
    JsonDocument doc;
    doc["name"] = d.name;
    doc["uniq_id"] = uid + "_" + d.id;
    doc["stat_t"] = stateT(d.id);
    doc["cmd_t"] = setT(d.id);
    addDeviceBlock(doc.as<JsonObject>(), c);
    JsonObject ex = doc.as<JsonObject>();
    ex["json_attr_t"] = mc_.base + "/" + d.id + "/attr";
    if (dimmable(d.type) || d.haLight) {
      doc["schema"] = "json";
      const char* cm = d.type == DT_RGB ? (d.cct ? "color_temp" : rgbw ? "rgbw" : "rgb")
                       : d.type == DT_DIMMER ? "brightness" : "onoff";
      doc["sup_clrm"].to<JsonArray>().add(cm);
      if (d.type == DT_RGB && d.cct) {
        doc["min_mirs"] = d.mirCold;
        doc["max_mirs"] = d.mirWarm;
      }
      if (dimmable(d.type)) doc["bri_scl"] = 255;
      if (d.type == DT_RGB) {
        doc["effect"] = true;  // no abbreviation exists for this key ("fx" is ignored by HA)
        JsonArray fl = doc["fx_list"].to<JsonArray>();
        for (uint8_t k = 0; k <= SEQ_EDGES; ++k) fl.add(seqName(k));
      }
      emit("light", d.id, doc);
    } else {
      doc["pl_on"] = "ON";
      doc["pl_off"] = "OFF";
      emit("switch", d.id, doc);
    }
    // static attributes: which hardware channel this is wired to
    JsonDocument at;
    at["output"] = outputName(d.out, buf, sizeof buf);
    JsonArray ins = at["inputs"].to<JsonArray>();
    for (uint8_t x : d.inA) ins.add(inputName(x, buf, sizeof buf));
    for (uint8_t x : d.inB) ins.add(inputName(x, buf, sizeof buf));
    String as;
    serializeJson(at, as);
    pub(mc_.base + "/" + d.id + "/attr", as, true);
  }
  // Diagnostic entities: always present, so the device shows up in HA even with no devices configured
  {
    std::string diagT = mc_.base + "/diag";
    struct D { const char* id; const char* name; const char* tpl; const char* unit; const char* cls; const char* icon; };
    const D diags[] = {
        {"ip", "IP", "{{ value_json.ip }}", nullptr, nullptr, "mdi:ip-network"},
        {"uptime", "Uptime", "{{ value_json.up }}", "s", "duration", nullptr},
        {"rssi", T("Semnal WiFi", "WiFi signal"), "{{ value_json.rssi }}", "dBm", "signal_strength", nullptr},
        {"outputs", T("Ieșiri folosite", "Outputs in use"), "{{ value_json.outputs }}", nullptr, nullptr, "mdi:led-strip-variant"},
    };
    for (const D& g : diags) {
      JsonDocument doc;
      doc["name"] = g.name;
      doc["uniq_id"] = uid + "_diag_" + g.id;
      doc["stat_t"] = diagT;
      doc["val_tpl"] = g.tpl;
      doc["ent_cat"] = "diagnostic";
      if (g.unit) doc["unit_of_meas"] = g.unit;
      if (g.cls) doc["dev_cla"] = g.cls;
      if (g.icon) doc["ic"] = g.icon;
      addDeviceBlock(doc.as<JsonObject>(), c);
      emit("sensor", std::string("diag_") + g.id, doc);
    }
    JsonDocument b;
    b["name"] = T("Repornire", "Restart");
    b["uniq_id"] = uid + "_restart";
    b["cmd_t"] = mc_.base + "/cmd";
    b["pl_prs"] = "restart";
    b["dev_cla"] = "restart";
    b["ent_cat"] = "config";
    addDeviceBlock(b.as<JsonObject>(), c);
    emit("button", "restart", b);
  }

  // Remove entities published earlier that no longer exist
  Preferences p;
  p.begin("ld", false);
  String old = p.getString("disc", "");
  p.putString("disc", newList.c_str());
  p.end();
  std::string o(old.c_str());
  size_t pos = 0;
  while (pos < o.size()) {
    size_t e = o.find(',', pos);
    if (e == std::string::npos) e = o.size();
    std::string item = o.substr(pos, e - pos);
    pos = e + 1;
    if (item.empty() || newList.find(item + ",") != std::string::npos) continue;
    size_t sl = item.find('/');
    std::string topic = mc_.disc + "/" + item.substr(0, sl) + "/" + uid + "/" + item.substr(sl + 1) + "/config";
    cli_.publish(topic.c_str(), (const uint8_t*)"", 0, true);
  }
  Serial.printf("[mqtt] discovery: %u devices\n", (unsigned)c.devs.size());
}

// --------------------------------------------------------------- state
void publishDevice(int i) {
  if (!cli_.connected()) return;
  std::string id;
  bool dim, light, on, rgb, rgbw, cct;
  float lv;
  Color col;
  uint16_t mired;
  uint8_t seq = SEQ_NONE;
  {
    app::Lock l;
    if (i < 0 || i >= app::engine.count()) return;
    const DevCfg& c = app::engine.cfg(i);
    id = c.id;
    dim = dimmable(c.type);
    rgb = c.type == DT_RGB;
    rgbw = outRgbw(app::cfg.out);
    cct = c.cct;
    mired = app::engine.state(i).mired;
    seq = c.seq <= SEQ_EDGES ? c.seq : SEQ_NONE;
    light = dim || c.haLight;
    on = app::engine.state(i).on;
    lv = app::engine.state(i).level;
    col = app::engine.state(i).color;
  }
  if (light) {
    JsonDocument doc;
    doc["state"] = on ? "ON" : "OFF";
    doc["color_mode"] = rgb ? (cct ? "color_temp" : rgbw ? "rgbw" : "rgb") : dim ? "brightness" : "onoff";
    if (dim) doc["brightness"] = (int)(lv * 255.0f + 0.5f);
    if (rgb) doc["effect"] = seqName(seq);
    if (rgb && cct) {
      doc["color_temp"] = mired;
    } else if (rgb) {
      JsonObject k = doc["color"].to<JsonObject>();
      k["r"] = col.r;
      k["g"] = col.g;
      k["b"] = col.b;
      if (rgbw) k["w"] = col.w;
    }
    String s;
    serializeJson(doc, s);
    pub(stateT(id), s, true);
  } else {
    pub(stateT(id), on ? "ON" : "OFF", true);
  }
}

static uint32_t lastDiag_ = 0;
static void publishDiag() {
  JsonDocument doc;
  doc["ip"] = net::ip();
  doc["up"] = millis() / 1000;
  doc["rssi"] = net::rssi();
  uint8_t sel;
  {
    app::Lock l;
    sel = app::cfg.out.sel;
  }
  doc["outputs"] = sel == SEL_MOS ? "MOSFET" : sel == SEL_PIX ? T("digitală", "digital") : T("ambele", "both");
  doc["heap"] = ESP.getFreeHeap();
  String s;
  serializeJson(doc, s);
  pub(mc_.base + "/diag", s, true);
}

static void publishAll() {
  int n;
  {
    app::Lock l;
    n = app::engine.count();
  }
  for (int i = 0; i < n; ++i) publishDevice(i);
  publishDiag();
}

// --------------------------------------------------------------- commands
static void onMessage(char* topic, uint8_t* payload, unsigned int len) {
  std::string tp(topic);
  std::string msg((const char*)payload, len);
  if (tp == mc_.disc + "/status") {
    if (msg == "online") { needDiscovery_ = true; }
    return;
  }
  if (tp == mc_.base + "/cmd") {
    if (msg == "restart") app::requestReboot();
    return;
  }
  std::string pre = mc_.base + "/";
  if (tp.compare(0, pre.size(), pre) != 0 || tp.size() < pre.size() + 5 ||
      tp.compare(tp.size() - 4, 4, "/set") != 0)
    return;
  std::string id = tp.substr(pre.size(), tp.size() - pre.size() - 4);

  int dev;
  bool dim, rgb, cct;
  {
    app::Lock l;
    dev = app::engine.find(id);
    if (dev < 0) return;
    dim = dimmable(app::engine.cfg(dev).type);
    cct = app::engine.cfg(dev).cct;
    rgb = app::engine.cfg(dev).type == DT_RGB && !cct;
  }
  Cmd c{};
  c.kind = Cmd::DEV;
  c.dev = dev;
  c.on = -1;
  c.level = -1;
  if (!msg.empty() && msg[0] == '{') {
    JsonDocument doc;
    if (deserializeJson(doc, msg)) return;
    const char* st = doc["state"];
    if (st) c.on = strcmp(st, "ON") == 0 ? 1 : 0;
    if (dim && !doc["brightness"].isNull()) c.level = doc["brightness"].as<int>() / 255.0f;
    JsonObjectConst k = doc["color"];
    if (rgb && !k.isNull()) {
      app::Lock l;
      c.color = app::engine.state(dev).color;  // fields not sent are kept
      c.hasColor = true;
    }
    if (c.hasColor) {
      if (!k["r"].isNull()) c.color.r = constrain(k["r"].as<int>(), 0, 255);
      if (!k["g"].isNull()) c.color.g = constrain(k["g"].as<int>(), 0, 255);
      if (!k["b"].isNull()) c.color.b = constrain(k["b"].as<int>(), 0, 255);
      if (!k["w"].isNull()) c.color.w = constrain(k["w"].as<int>(), 0, 255);
    }
    int fx = seqFromName(doc["effect"].as<const char*>());
    if ((rgb || cct) && fx >= 0) {
      c.hasSeq = true;
      c.seq = (uint8_t)fx;
    }
    if (cct && !doc["color_temp"].isNull()) {
      c.hasMired = true;
      c.mired = constrain(doc["color_temp"].as<int>(), 50, 1000);
    }
    if (c.on == 0) { c.level = -1; c.hasColor = false; c.hasMired = false; }
  } else if (msg == "ON") c.on = 1;
  else if (msg == "OFF") c.on = 0;
  else if (msg == "TOGGLE") {
    app::Lock l;
    c.on = app::engine.state(dev).on ? 0 : 1;
  } else return;
  app::sendCmd(c);
}

// --------------------------------------------------------------- connection
void begin() {
  cli_.setBufferSize(2048);
  cli_.setKeepAlive(30);
  cli_.setSocketTimeout(3);
  cli_.setCallback(onMessage);
}

bool connected() { return cli_.connected(); }
const char* stateText() { return state_; }

void loop(uint32_t now) {
  if (seenGen_ != app::cfgGen) {
    seenGen_ = app::cfgGen;
    MqttCfg n;
    {
      app::Lock l;
      n = app::cfg.mqtt;
    }
    std::string sig = std::to_string(n.enabled) + n.host + ":" + std::to_string(n.port) + n.user + n.pass +
                      n.base + n.disc;
    if (sig != sig_) {
      if (cli_.connected()) {
        pub(availT(), "offline", true);
        cli_.disconnect();
      }
      sig_ = sig;
      mc_ = n;
      lastTry_ = 0;
    }
    needDiscovery_ = true;
  }

  if (!mc_.enabled) { state_ = "disabled"; return; }
  if (!net::connected()) { state_ = "no network"; return; }

  if (!cli_.connected()) {
    state_ = "disconnected";
    if (lastTry_ && now - lastTry_ < 5000) return;
    lastTry_ = now;
    cli_.setServer(mc_.host.c_str(), mc_.port);
    std::string cid = app::uid();
    const char* user = mc_.user.empty() ? nullptr : mc_.user.c_str();
    const char* pass = mc_.pass.empty() ? nullptr : mc_.pass.c_str();
    std::string at = availT();
    if (!cli_.connect(cid.c_str(), user, pass, at.c_str(), 1, true, "offline")) {
      Serial.printf("[mqtt] connect to %s failed, rc=%d\n", mc_.host.c_str(), cli_.state());
      return;
    }
    Serial.printf("[mqtt] connected to %s\n", mc_.host.c_str());
    pub(at, "online", true);
    cli_.subscribe((mc_.base + "/+/set").c_str());
    cli_.subscribe((mc_.disc + "/status").c_str());
    cli_.subscribe((mc_.base + "/cmd").c_str());
    needDiscovery_ = true;
  }
  state_ = "connected";
  if (needDiscovery_) {
    needDiscovery_ = false;
    publishDiscovery();
    publishAll();
    lastDiag_ = now;
  }
  if (now - lastDiag_ > 60000) {
    lastDiag_ = now;
    publishDiag();
  }
  cli_.loop();
}

}  // namespace mqtt
