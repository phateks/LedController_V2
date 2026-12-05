#include "app.h"
#include <LittleFS.h>
#include <Preferences.h>

namespace app {

static const char* CFG_FILE = "/config.json";
static const char* CFG_TMP = "/config.tmp";
static bool fs_ = false;

// The config lives in /config.json on LittleFS (partition "spiffs"). A board updated over the air
// from ESPHome (esp-idf) keeps ESPHome's partition table, which has no "spiffs" partition: there
// the config goes into NVS instead (namespace "lccfg", blob "cfg"). OTA never changes partitions.
bool storageBegin() {
  fs_ = LittleFS.begin(true);
  Serial.printf("[cfg] storage: %s\n", fs_ ? "LittleFS /config.json" : "NVS (no spiffs partition)");
  return fs_;
}
const char* storageName() { return fs_ ? "LittleFS" : "NVS"; }

bool loadConfig(Config& c) {
  JsonDocument doc;
  DeserializationError e;
  if (fs_) {
    File f = LittleFS.open(CFG_FILE, "r");
    if (!f) return false;
    e = deserializeJson(doc, f);
    f.close();
  } else {
    Preferences p;
    if (!p.begin("lccfg", true)) return false;
    size_t n = p.getBytesLength("cfg");
    std::string buf(n, '\0');
    if (n) p.getBytes("cfg", &buf[0], n);
    p.end();
    if (!n) return false;
    e = deserializeJson(doc, buf);
  }
  if (e) {
    Serial.printf("[cfg] parse error: %s\n", e.c_str());
    return false;
  }
  std::string err;
  Config def;
  if (!configFromJson(doc.as<JsonVariantConst>(), def, c, err)) {
    Serial.printf("[cfg] invalid: %s\n", err.c_str());
    return false;
  }
  return true;
}

bool saveConfig(const Config& c) {
  JsonDocument doc;
  configToJson(c, doc.to<JsonObject>(), false);
  if (!fs_) {
    std::string s;
    serializeJson(doc, s);
    Preferences p;
    if (!p.begin("lccfg", false)) return false;
    size_t n = p.putBytes("cfg", s.data(), s.size());
    p.end();
    return n == s.size();
  }
  File f = LittleFS.open(CFG_TMP, "w");
  if (!f) return false;
  size_t n = serializeJson(doc, f);
  f.close();
  if (n == 0) return false;
  LittleFS.remove(CFG_FILE);
  return LittleFS.rename(CFG_TMP, CFG_FILE);
}

void factoryReset() {
  if (fs_) LittleFS.remove(CFG_FILE);
  Preferences p;
  p.begin("lccfg", false);
  p.clear();
  p.end();
  p.begin("lc", false);
  p.clear();
  p.end();
}

// States are stored as one JSON string: {"id":[on,level*1000(,r,g,b,w)],...}
void saveStates() {
  JsonDocument doc;
  {
    Lock l;
    for (int i = 0; i < engine.count(); ++i) {
      const DevCfg& c = engine.cfg(i);
      if (!c.restore) continue;
      JsonArray a = doc[c.id].to<JsonArray>();
      a.add(engine.state(i).on ? 1 : 0);
      a.add((int)(engine.state(i).level * 1000));
      if (c.type == DT_RGB) {
        const Color& k = engine.state(i).color;
        a.add(k.r); a.add(k.g); a.add(k.b); a.add(k.w);
      }
    }
  }
  String s;
  serializeJson(doc, s);
  Preferences p;
  p.begin("lc", false);
  if (p.getString("st", "") != s) p.putString("st", s);
  p.end();
}

void restoreStates() {
  Preferences p;
  p.begin("lc", true);
  String s = p.getString("st", "{}");
  p.end();
  JsonDocument doc;
  if (deserializeJson(doc, s)) return;
  Lock l;
  for (int i = 0; i < engine.count(); ++i) {
    const DevCfg& c = engine.cfg(i);
    if (!c.restore || (c.type == DT_SWITCH && c.mode == SW_FOLLOW)) continue;
    JsonArrayConst a = doc[c.id].as<JsonArrayConst>();
    if (a.isNull()) continue;
    DevState st;
    st.on = a[0].as<int>() != 0;
    st.level = a[1].as<int>() / 1000.0f;
    if (a.size() >= 6) {
      st.color.r = a[2].as<int>(); st.color.g = a[3].as<int>();
      st.color.b = a[4].as<int>(); st.color.w = a[5].as<int>();
    }
    engine.setState(i, st);
  }
}

void setSetupFlag() {
  Preferences p;
  p.begin("lc", false);
  p.putBool("setup", true);
  p.end();
}

bool forceSetupFlag(bool clear) {
  Preferences p;
  p.begin("lc", false);
  bool v = p.getBool("setup", false);
  if (clear && v) p.remove("setup");
  p.end();
  return v;
}

}  // namespace app
