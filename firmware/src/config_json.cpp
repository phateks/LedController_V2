#include "config.h"

uint8_t g_lang = LANG_EN;
#include <algorithm>
#include <set>
#include <stdio.h>
#include <stdlib.h>
#include <ctype.h>

static std::string str(JsonVariantConst v, const std::string& def = "") {
  const char* s = v.as<const char*>();
  return s ? std::string(s) : def;
}

static bool validId(const std::string& id) {
  if (id.empty() || id.size() > 32) return false;
  for (char c : id)
    if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_')) return false;
  return true;
}

template <typename T>
static T clampv(T v, T lo, T hi) { return v < lo ? lo : (v > hi ? hi : v); }

static bool parseInputs(JsonVariantConst arr, std::vector<uint8_t>& out, const std::string& dev,
                        std::string& err) {
  out.clear();
  if (arr.isNull()) return true;
  if (!arr.is<JsonArrayConst>()) { err = dev + T(": lista de intrări e invalidă", ": invalid input list"); return false; }
  for (JsonVariantConst v : arr.as<JsonArrayConst>()) {
    std::string s = str(v);
    uint8_t x = parseInput(s.c_str());
    if (x == IN_NONE) { err = dev + T(": intrare necunoscută '", ": unknown input '") + s + "'"; return false; }
    for (uint8_t e : out)
      if (e == x) { err = dev + T(": intrarea ", ": input ") + s + T(" apare de două ori", " is listed twice"); return false; }
    if (out.size() >= N_IN) { err = dev + T(": prea multe intrări", ": too many inputs"); return false; }
    out.push_back(x);
  }
  return true;
}

std::vector<DevCfg> defaultDevices(uint8_t sel) {
  std::vector<DevCfg> v;
  if (sel & SEL_MOS) {
    DevCfg d;
    d.id = "led_clasic";
    d.name = T("LED clasic", "Classic LED");
    d.type = DT_DIMMER;
    d.out = OUT_MOS;
    d.inA = {0};
    d.inB = {1};
    v.push_back(d);
  }
  if (sel & SEL_PIX) {
    DevCfg d;
    d.id = "led_digital";
    d.name = T("LED digital", "Digital LED");
    d.type = DT_RGB;
    d.out = OUT_PIX;
    d.inA = {0};
    d.inB = {1};
    d.maxPct = 80;  // digital strips draw a lot at full white: start with a safety margin
    v.push_back(d);
  }
  return v;
}

static const char* CHIPS[] = {"ws2812", "ws2811", "ws2811_400", "sk6812"};
const char* chipName(Chip c) { return c <= CHIP_SK6812 ? CHIPS[c] : "ws2812"; }
bool parseChip(const std::string& s, Chip& c) {
  for (uint8_t i = 0; i <= CHIP_SK6812; ++i)
    if (s == CHIPS[i]) { c = (Chip)i; return true; }
  return false;
}

static bool validOrder(const std::string& o, bool rgbw) {
  if (o.size() != (rgbw ? 4u : 3u)) return false;
  bool seen[4] = {};
  for (char ch : o) {
    int k = ch == 'R' ? 0 : ch == 'G' ? 1 : ch == 'B' ? 2 : ch == 'W' ? 3 : -1;
    if (k < 0 || (k == 3 && !rgbw) || seen[k]) return false;
    seen[k] = true;
  }
  return true;
}

bool configFromJson(JsonVariantConst j, const Config& old, Config& c, std::string& err) {
  c = old;

  // ---- network (WiFi only on this board)
  JsonVariantConst n = j["net"];
  if (!n.isNull()) {
    if (!n["ssid"].isNull()) c.net.ssid = str(n["ssid"]);
    if (n["pass"].is<const char*>()) c.net.pass = str(n["pass"]);
    if (!n["dhcp"].isNull()) c.net.dhcp = n["dhcp"].as<bool>();
    if (!n["ip"].isNull()) c.net.ip = str(n["ip"]);
    if (!n["gw"].isNull()) c.net.gw = str(n["gw"]);
    if (!n["mask"].isNull()) c.net.mask = str(n["mask"]);
    if (!n["dns"].isNull()) c.net.dns = str(n["dns"]);
    // empty SSID is allowed: the board simply stays in setup (AP) mode
    if (!c.net.dhcp && (c.net.ip.empty() || c.net.gw.empty() || c.net.mask.empty())) {
      err = T("Pentru IP fix completează IP, gateway și mască", "For a static IP fill in IP, gateway and netmask");
      return false;
    }
  }

  // ---- mqtt
  JsonVariantConst m = j["mqtt"];
  if (!m.isNull()) {
    if (!m["enabled"].isNull()) c.mqtt.enabled = m["enabled"].as<bool>();
    if (!m["host"].isNull()) c.mqtt.host = str(m["host"]);
    if (!m["port"].isNull()) c.mqtt.port = clampv<int>(m["port"].as<int>(), 1, 65535);
    if (!m["user"].isNull()) c.mqtt.user = str(m["user"]);
    if (m["pass"].is<const char*>()) c.mqtt.pass = str(m["pass"]);
    if (!m["base"].isNull()) c.mqtt.base = str(m["base"]);
    if (!m["disc"].isNull()) c.mqtt.disc = str(m["disc"]);
    if (c.mqtt.enabled && c.mqtt.host.empty()) { err = T("Lipsește adresa broker-ului MQTT", "The MQTT broker address is missing"); return false; }
    if (c.mqtt.base.empty()) c.mqtt.base = "ledcontroller";
    if (c.mqtt.disc.empty()) c.mqtt.disc = "homeassistant";
  }

  // ---- system
  JsonVariantConst s = j["sys"];
  if (!s.isNull()) {
    if (!s["name"].isNull()) c.sys.name = str(s["name"]);
    if (!s["host"].isNull()) c.sys.host = str(s["host"]);
    if (s["admin"].is<const char*>()) c.sys.admin = str(s["admin"]);
    if (!s["lang"].isNull()) c.sys.lang = str(s["lang"]) == "ro" ? LANG_RO : LANG_EN;
    if (!s["pwmFreq"].isNull()) c.sys.pwmFreq = clampv<int>(s["pwmFreq"].as<int>(), 100, 20000);
    if (!s["led"].isNull()) c.sys.statusLed = s["led"].as<bool>();
    if (!s["txLed"].isNull()) c.sys.txLed = s["txLed"].as<bool>();

    if (c.sys.host.empty()) c.sys.host = "ledcontroller";
  }

  // ---- outputs: which ones are used + digital strip settings
  JsonVariantConst ou = j["outputs"];
  if (!ou.isNull()) {
    if (!ou["use"].isNull()) {
      std::string u = str(ou["use"]);
      if (u == "mos") c.out.sel = SEL_MOS;
      else if (u == "pix") c.out.sel = SEL_PIX;
      else if (u == "both") c.out.sel = SEL_BOTH;
      else { err = T("Selecție ieșiri necunoscută '", "Unknown output selection '") + u + "'"; return false; }
    }
    if (!ou["leds"].isNull()) c.out.leds = clampv<int>(ou["leds"].as<int>(), 1, MAX_LEDS);
    if (!ou["chip"].isNull()) {
      std::string ch = str(ou["chip"]);
      if (!parseChip(ch, c.out.chip)) { err = T("Tip cip necunoscut '", "Unknown chip type '") + ch + "'"; return false; }
    }
    if (!ou["type"].isNull()) {
      std::string t = str(ou["type"]);
      if (t == "rgb") c.out.type = STRIP_RGB;
      else if (t == "cct") c.out.type = STRIP_CCT;
      else { err = T("Tip LED-uri necunoscut '", "Unknown LED type '") + t + "'"; return false; }
    }
    if (!ou["warmK"].isNull()) c.out.warmK = clampv<int>(ou["warmK"].as<int>(), 1500, 4500);
    if (!ou["coldK"].isNull()) c.out.coldK = clampv<int>(ou["coldK"].as<int>(), 4000, 10000);
    if (c.out.coldK <= c.out.warmK) { err = T("Temperatura LED-ului rece trebuie să fie mai mare decât a celui cald", "The cold LED temperature must be higher than the warm one"); return false; }
    if (!ou["order"].isNull()) c.out.order = str(ou["order"]);
    for (char& ch : c.out.order) ch = (char)toupper((unsigned char)ch);
  }
  if (!ou.isNull() && c.out.type == STRIP_CCT) {
    if (chipRgbw(c.out.chip)) { err = T("SK6812 e RGBW: pentru alb cald + rece alege WS2811 / WS2812", "SK6812 is RGBW: for warm + cold white choose WS2811 / WS2812"); return false; }
    std::string o = c.out.order;
    std::sort(o.begin(), o.end());
    if (o != "CWX") { err = T("Ordine canale invalidă '", "Invalid channel order '") + c.out.order + T("' (ex. WCX: cald, rece, liber)", "' (e.g. WCX: warm, cold, unused)"); return false; }
  } else if (!ou.isNull()) {
    bool rgbw = chipRgbw(c.out.chip);
    if (rgbw && c.out.order.size() == 3) c.out.order += "W";        // switched RGB -> RGBW chip
    if (!rgbw && c.out.order.size() == 4 && c.out.order.find('W') != std::string::npos)
      c.out.order.erase(c.out.order.find('W'), 1);
    if (!validOrder(c.out.order, rgbw)) {
      err = std::string(T("Ordine culori invalidă '", "Invalid colour order '")) + c.out.order + T("' (ex. ", "' (e.g. ") + (rgbw ? "GRBW" : "GRB") + ")";
      return false;
    }
  }

  // ---- devices (one per channel at most)
  JsonVariantConst ds = j["devices"];
  if (!ds.isNull()) {
    c.devs.clear();
    std::set<std::string> ids;
    bool used[N_OUT] = {};
    for (JsonVariantConst d : ds.as<JsonArrayConst>()) {
      DevCfg dc;
      dc.id = str(d["id"]);
      dc.name = str(d["name"], dc.id);
      if (!validId(dc.id)) { err = T("ID invalid '", "Invalid ID '") + dc.id + T("' (doar a-z, 0-9, _)", "' (only a-z, 0-9, _)"); return false; }
      if (!ids.insert(dc.id).second) { err = T("ID duplicat: ", "Duplicate ID: ") + dc.id; return false; }
      std::string o = str(d["out"]);
      dc.out = parseOutput(o.c_str());
      if (dc.out == OUT_NONE) { err = dc.id + T(": ieșire necunoscută '", ": unknown output '") + o + "'"; return false; }
      // The digital strip can carry several lights (segments); the MOSFET output only one
      if (used[dc.out] && dc.out != OUT_PIX) { err = T("Ieșirea ", "Output ") + o + T(" e folosită de două dispozitive", " is used by two devices"); return false; }
      used[dc.out] = true;
      if (!outputEnabled(dc.out, c.out.sel)) {
        err = dc.id + T(": ieșirea ", ": output ") + o + T(" e dezactivată (vezi „Ieșiri folosite”)", " is disabled (see \"Outputs in use\")");
        return false;
      }

      std::string type = str(d["type"], dc.out == OUT_PIX ? "rgb" : "dimmer");
      if (type == "switch") dc.type = DT_SWITCH;
      else if (type == "dimmer") dc.type = DT_DIMMER;
      else if (type == "rgb") dc.type = DT_RGB;
      else { err = dc.id + T(": tip necunoscut '", ": unknown type '") + type + "'"; return false; }
      if ((dc.type == DT_RGB) != (dc.out == OUT_PIX)) {
        err = dc.id + (dc.out == OUT_PIX ? T(": ieșirea digitală (PIX) merge doar ca bandă RGB", ": the digital output (PIX) only works as a strip")
                                         : T(": tipul RGB merge doar pe ieșirea digitală (PIX)", ": the strip type only works on the digital output (PIX)"));
        return false;
      }

      if (!parseInputs(d["in"], dc.inA, dc.id, err)) return false;
      if (!parseInputs(d["in2"], dc.inB, dc.id, err)) return false;
      if (dc.type == DT_SWITCH && !dc.inB.empty()) { err = dc.id + T(": comutatorul nu are butoane 'jos'", ": a switch has no 'down' buttons"); return false; }
      for (uint8_t a : dc.inA)
        for (uint8_t b : dc.inB)
          if (a == b) { err = dc.id + T(": aceeași intrare e și sus și jos", ": the same input is both up and down"); return false; }

      std::string mode = str(d["mode"], "push");
      if (mode == "push") dc.mode = SW_PUSH;
      else if (mode == "latch") dc.mode = SW_LATCH;
      else if (mode == "follow") dc.mode = SW_FOLLOW;
      else { err = dc.id + T(": mod necunoscut '", ": unknown mode '") + mode + "'"; return false; }
      dc.haLight = str(d["ha"], "light") != "switch";
      dc.stepPct = clampv<int>(d["step"] | 5, 1, 50);
      dc.tickMs = clampv<int>(d["tick"] | 100, 20, 2000);
      dc.longMs = clampv<int>(d["long"] | 400, 150, 3000);
      dc.minPct = clampv<int>(d["min"] | 0, 0, 99);
      dc.maxPct = clampv<int>(d["max"] | 100, 1, 100);
      if (dc.maxPct <= dc.minPct) { err = dc.id + T(": max trebuie să fie mai mare decât min", ": max must be greater than min"); return false; }
      dc.gamma = clampv<float>(d["gamma"] | 2.0f, 0.3f, 4.0f);
      dc.fadeMs = clampv<int>(d["fade"] | 1000, 0, 10000);
      if (dc.type == DT_RGB) {
        std::string sq = str(d["seq"], "none");
        if (sq == "none") dc.seq = SEQ_NONE;
        else if (sq == "start") dc.seq = SEQ_START;
        else if (sq == "end") dc.seq = SEQ_END;
        else if (sq == "center") dc.seq = SEQ_CENTER;
        else if (sq == "edges") dc.seq = SEQ_EDGES;
        else { err = dc.id + T(": efect secvențial necunoscut '", ": unknown sequential effect '") + sq + "'"; return false; }
        dc.seqMs = clampv<int>(d["seqMs"] | 700, 50, 10000);
        JsonArrayConst px = d["px"].as<JsonArrayConst>();
        if (!px.isNull()) {
          int a = px[0] | 0, b = px[1] | 0;
          if (px.size() != 2 || a < 1 || b < a || b > MAX_LEDS) {
            err = dc.id + T(": interval de pixeli invalid", ": invalid pixel range");
            return false;
          }
          dc.pxFrom = (uint16_t)a;
          dc.pxTo = (uint16_t)b;
        }
      }
      if (dc.type == DT_RGB) dc.minPct = 0;  // pixels have their own resolution, no offset needed
      dc.restore = d["restore"] | true;
      c.devs.push_back(dc);
    }
  }
  // The digital strip's LED type belongs to the output: copy it into the device(s) on PIX
  for (DevCfg& d : c.devs)
    if (d.type == DT_RGB) {
      d.cct = c.out.type == STRIP_CCT;
      d.mirCold = (uint16_t)(1000000UL / c.out.coldK);
      d.mirWarm = (uint16_t)(1000000UL / c.out.warmK);
    }
  if (c.devs.size() > MAX_DEVS) {
    err = T("Prea multe lumini (maxim ", "Too many lights (at most ") + std::to_string(MAX_DEVS) + ")";
    return false;
  }
  // Digital strip segments: inside the strip, no overlap; a light on the whole strip must be alone
  {
    std::vector<const DevCfg*> seg;
    for (const DevCfg& d : c.devs)
      if (d.out == OUT_PIX) seg.push_back(&d);
    for (size_t i = 0; i < seg.size(); ++i) {
      const DevCfg& d = *seg[i];
      if (seg.size() > 1 && !d.pxFrom) {
        err = d.name + T(": cu mai multe lumini pe banda digitală, fiecare are nevoie de un interval de pixeli",
                         ": with several lights on the digital strip each one needs a pixel range");
        return false;
      }
      if (d.pxTo > c.out.leds) {
        err = d.name + T(": pixelii ", ": pixels ") + std::to_string(d.pxFrom) + "–" + std::to_string(d.pxTo) +
              T(" depășesc banda (", " go past the strip (") + std::to_string(c.out.leds) + T(" pixeli)", " pixels)");
        return false;
      }
      for (size_t k = 0; k < i; ++k) {
        const DevCfg& e = *seg[k];
        if (d.pxFrom <= e.pxTo && e.pxFrom <= d.pxTo) {
          err = d.name + T(" se suprapune cu ", " overlaps ") + e.name;
          return false;
        }
      }
    }
  }
  // A device left on an output that was just switched off (outputs changed without the device list)
  char nb[8];
  for (const DevCfg& d : c.devs)
    if (!outputEnabled(d.out, c.out.sel)) {
      err = d.name + T(": ieșirea ", ": output ") + outputName(d.out, nb, sizeof nb) + T(" e dezactivată (vezi „Ieșiri folosite”)", " is disabled (see \"Outputs in use\")");
      return false;
    }
  return true;
}

static void putSecret(JsonObject o, const char* key, const std::string& v, bool redact) {
  if (redact) {
    o[key] = "";
    o[std::string(key) + "Set"] = !v.empty();
  } else {
    o[key] = v;
  }
}

void configToJson(const Config& c, JsonObject j, bool redact) {
  JsonObject n = j["net"].to<JsonObject>();
  n["ssid"] = c.net.ssid;
  putSecret(n, "pass", c.net.pass, redact);
  n["dhcp"] = c.net.dhcp;
  n["ip"] = c.net.ip;
  n["gw"] = c.net.gw;
  n["mask"] = c.net.mask;
  n["dns"] = c.net.dns;

  JsonObject m = j["mqtt"].to<JsonObject>();
  m["enabled"] = c.mqtt.enabled;
  m["host"] = c.mqtt.host;
  m["port"] = c.mqtt.port;
  m["user"] = c.mqtt.user;
  putSecret(m, "pass", c.mqtt.pass, redact);
  m["base"] = c.mqtt.base;
  m["disc"] = c.mqtt.disc;

  JsonObject s = j["sys"].to<JsonObject>();
  s["name"] = c.sys.name;
  s["host"] = c.sys.host;
  putSecret(s, "admin", c.sys.admin, redact);
  s["lang"] = c.sys.lang == LANG_RO ? "ro" : "en";
  s["pwmFreq"] = c.sys.pwmFreq;
  s["led"] = c.sys.statusLed;
  s["txLed"] = c.sys.txLed;

  JsonObject ou = j["outputs"].to<JsonObject>();
  ou["use"] = c.out.sel == SEL_MOS ? "mos" : c.out.sel == SEL_PIX ? "pix" : "both";
  ou["leds"] = c.out.leds;
  ou["chip"] = chipName(c.out.chip);
  ou["order"] = c.out.order;
  ou["type"] = c.out.type == STRIP_CCT ? "cct" : "rgb";
  ou["warmK"] = c.out.warmK;
  ou["coldK"] = c.out.coldK;

  char buf[8];
  JsonArray ds = j["devices"].to<JsonArray>();
  for (const DevCfg& d : c.devs) {
    JsonObject o = ds.add<JsonObject>();
    o["id"] = d.id;
    o["name"] = d.name;
    o["type"] = d.type == DT_DIMMER ? "dimmer" : d.type == DT_RGB ? "rgb" : "switch";
    o["out"] = outputName(d.out, buf, sizeof buf);
    JsonArray a = o["in"].to<JsonArray>();
    for (uint8_t x : d.inA) a.add(inputName(x, buf, sizeof buf));
    if (dimmable(d.type)) {
      JsonArray b = o["in2"].to<JsonArray>();
      for (uint8_t x : d.inB) b.add(inputName(x, buf, sizeof buf));
      o["step"] = d.stepPct;
      o["tick"] = d.tickMs;
      o["long"] = d.longMs;
      o["min"] = d.minPct;
      o["max"] = d.maxPct;
      o["gamma"] = d.gamma;
      o["fade"] = d.fadeMs;
      if (d.type == DT_RGB) {
        static const char* SQ[] = {"none", "start", "end", "center", "edges"};
        o["seq"] = SQ[d.seq <= SEQ_EDGES ? d.seq : 0];
        o["seqMs"] = d.seqMs;
        if (d.pxFrom) {
          JsonArray px = o["px"].to<JsonArray>();
          px.add(d.pxFrom);
          px.add(d.pxTo);
        }
      }
    } else {
      o["mode"] = d.mode == SW_LATCH ? "latch" : d.mode == SW_FOLLOW ? "follow" : "push";
      o["ha"] = d.haLight ? "light" : "switch";
    }
    o["restore"] = d.restore;
  }
}
