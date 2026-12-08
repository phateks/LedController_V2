#include "logic.h"
#include <math.h>

static inline uint32_t stamp(uint32_t now) { return now ? now : 1; }  // 0 means "released"

int Engine::find(const std::string& id) const {
  for (size_t i = 0; i < cfg_.size(); ++i)
    if (cfg_[i].id == id) return (int)i;
  return -1;
}

void Engine::configure(const std::vector<DevCfg>& devs) {
  std::vector<DevState> ns(devs.size());
  for (size_t i = 0; i < devs.size(); ++i) {
    int old = find(devs[i].id);
    if (old >= 0) ns[i] = st_[old];
  }
  cfg_ = devs;
  st_ = ns;
  rt_.assign(devs.size(), Rt());
  fx_.assign(devs.size(), Fx());
  for (size_t i = 0; i < devs.size(); ++i) {
    rt_[i].tA.assign(devs[i].inA.size(), 0);
    rt_[i].tB.assign(devs[i].inB.size(), 0);
  }
  for (int o = 0; o < N_OUT; ++o) outOwner_[o] = -1;
  devDuty_.assign(devs.size(), 0.0f);
  // The digital strip may carry several lights (segments): start from an empty strip
  if (outFn_) {
    PixOut r;
    r.slot = PixOut::RESET;
    outFn_(OUT_PIX, 0, Color(), r, ctx_);
  }
  for (size_t i = 0; i < cfg_.size(); ++i)
    if (cfg_[i].out < N_OUT) outOwner_[cfg_[i].out] = (int)i;
  // Unbound outputs go to 0
  for (int o = 0; o < N_OUT; ++o) {
    if (outOwner_[o] < 0) {
      duty_[o] = 0;
      if (outFn_) outFn_((uint8_t)o, 0, Color(), PixOut(), ctx_);
    }
  }
  // Follow-mode switches take the current input state
  if (init_)
    for (size_t i = 0; i < cfg_.size(); ++i)
      if (cfg_[i].type == DT_SWITCH && cfg_[i].mode == SW_FOLLOW) st_[i].on = anyOn(cfg_[i], prev_);
  for (size_t i = 0; i < cfg_.size(); ++i) apply((int)i);
}

static bool hasIn(const DevCfg& c, uint8_t x) {
  for (uint8_t v : c.inA) if (v == x) return true;
  for (uint8_t v : c.inB) if (v == x) return true;
  return false;
}

// Lights driven by button x (follow-mode switches excluded: they mirror the input)
int Engine::grpSize(uint8_t x) const {
  int n = 0;
  for (const DevCfg& c : cfg_)
    if (!(c.type == DT_SWITCH && c.mode == SW_FOLLOW) && hasIn(c, x)) ++n;
  return n;
}

bool Engine::grpAnyOn(uint8_t x) const {
  for (size_t d = 0; d < cfg_.size(); ++d) {
    const DevCfg& c = cfg_[d];
    if (!(c.type == DT_SWITCH && c.mode == SW_FOLLOW) && hasIn(c, x) && st_[d].on) return true;
  }
  return false;
}

bool Engine::anyOn(const DevCfg& c, const bool* in) const {
  for (uint8_t x : c.inA)
    if (x < N_IN && in[x]) return true;
  return false;
}

void Engine::onInputs(const bool* in, uint32_t now) {
  if (!init_) {
    for (int i = 0; i < N_IN; ++i) prev_[i] = in[i];
    init_ = true;
    for (size_t d = 0; d < cfg_.size(); ++d)
      if (cfg_[d].type == DT_SWITCH && cfg_[d].mode == SW_FOLLOW) {
        st_[d].on = anyOn(cfg_[d], in);
        apply((int)d);
      }
    return;
  }
  // A button shared by several lights acts on all of them together: remember, before any of them
  // reacts, whether any was on (short press -> all off if any was on, else all on) and reset the
  // shared long-press direction.
  for (int x = 0; x < N_IN; ++x) {
    if (in[x] == prev_[x]) continue;
    grpNow_[x] = grpAnyOn((uint8_t)x);
    if (in[x]) {
      grpOn_[x] = grpNow_[x];
      grpDir_[x] = 0;
    }
  }
  for (size_t d = 0; d < cfg_.size(); ++d) {
    const DevCfg& c = cfg_[d];
    if (c.type == DT_SWITCH && c.mode == SW_FOLLOW) {
      bool changed = false;
      for (uint8_t x : c.inA)
        if (x < N_IN && in[x] != prev_[x]) changed = true;
      if (changed) {
        bool v = anyOn(c, in);
        if (v != st_[d].on) { st_[d].on = v; apply((int)d); }
      }
      continue;
    }
    for (size_t k = 0; k < c.inA.size(); ++k) {
      uint8_t x = c.inA[k];
      if (x < N_IN && in[x] != prev_[x]) edge((int)d, 0, (int)k, in[x], now);
    }
    for (size_t k = 0; k < c.inB.size(); ++k) {
      uint8_t x = c.inB[k];
      if (x < N_IN && in[x] != prev_[x]) edge((int)d, 1, (int)k, in[x], now);
    }
  }
  for (int i = 0; i < N_IN; ++i) prev_[i] = in[i];
}

void Engine::edge(int d, int list, int idx, bool pressed, uint32_t now) {
  const DevCfg& c = cfg_[d];
  DevState& s = st_[d];
  Rt& r = rt_[d];
  const uint8_t x = list == 0 ? c.inA[idx] : c.inB[idx];
  const bool grp = x < N_IN && grpSize(x) > 1;

  if (c.type == DT_SWITCH) {
    switch (c.mode) {
      case SW_PUSH:
        if (pressed) { s.on = grp ? !grpOn_[x] : !s.on; apply(d); }
        break;
      case SW_LATCH:
        s.on = grp ? !grpNow_[x] : !s.on;
        apply(d);
        break;
      case SW_FOLLOW:
        break;  // handled in onInputs() from the full snapshot
    }
    return;
  }

  // Dimmer / RGB strip
  std::vector<uint32_t>& t = list == 0 ? r.tA : r.tB;
  if (pressed) {
    t[idx] = stamp(now);
    r.consumed = false;
  } else {
    bool wasHeld = t[idx] != 0;
    t[idx] = 0;
    if (r.ramping && r.rampList == list && r.rampIdx == idx) {
      r.ramping = false;
    } else if (wasHeld && !r.consumed) {
      // short press: toggle (a shared button: all off if any was on, else all on)
      s.on = grp ? !grpOn_[x] : !s.on;
      if (s.on && s.level < 0.01f) s.level = 1.0f;
      apply(d);
    }
  }
}

void Engine::startRamp(int d, int list, int idx, uint32_t now) {
  const DevCfg& c = cfg_[d];
  DevState& s = st_[d];
  Rt& r = rt_[d];
  r.consumed = true;
  int8_t dir;
  const uint8_t x = list == 0 ? c.inA[idx] : c.inB[idx];
  const bool grp = x < N_IN && grpSize(x) > 1;
  if (list == 1) dir = -1;
  else if (!c.inB.empty()) dir = +1;
  else if (grp && grpDir_[x]) dir = grpDir_[x];  // shared single button: the first light decided
  else {
    // single-button dimmer
    if (!s.on) dir = +1;
    else if (s.level >= 0.999f) dir = -1;
    else if (s.level <= c.stepPct / 100.0f + 0.001f) dir = +1;
    else dir = (int8_t)-r.lastDir;
    if (grp) grpDir_[x] = dir;
  }
  if (!s.on) {
    if (dir < 0) return;  // "down" while off: nothing to do
    s.on = true;
    s.level = c.stepPct / 100.0f;
    apply(d);
  }
  r.lastDir = dir;
  r.rampDir = dir;
  r.ramping = true;
  r.rampList = list;
  r.rampIdx = idx;
  r.lastStep = now;
}

void Engine::tick(uint32_t now) {
  // Fades: move what is on the output towards the state, at 100 % per fadeMs.
  // Sequential effect: grow / shrink the lit part of the strip over seqMs.
  uint32_t dt = lastTick_ ? now - lastTick_ : 0;
  if (dt > 200) dt = 200;
  lastTick_ = now;
  for (size_t d = 0; d < cfg_.size(); ++d) {
    const DevCfg& c = cfg_[d];
    if (!dimmable(c.type) || !dt) continue;
    const DevState& s = st_[d];
    Fx& f = fx_[d];
    bool moved = false;
    float tgt = s.on ? s.level : 0.0f;
    if (seqOn(c)) {
      float rt = f.shown ? 1.0f : 0.0f;
      if (f.rev != rt) {
        float kr = (float)dt / c.seqMs;
        f.rev = f.rev < rt ? fminf(rt, f.rev + kr) : fmaxf(rt, f.rev - kr);
        if (!f.shown && f.rev <= 0) f.lv = 0;  // fully wiped off: now really dark
        moved = true;
      }
      if (!f.shown) tgt = f.lv;  // hold the brightness while the strip empties
    }
    if (c.fadeMs) {
      float k = (float)dt / c.fadeMs;
      if (f.lv != tgt) {
        f.lv = f.lv < tgt ? fminf(tgt, f.lv + k) : fmaxf(tgt, f.lv - k);
        moved = true;
      }
      if (c.type == DT_RGB) {
        const float t[4] = {(float)s.color.r, (float)s.color.g, (float)s.color.b, (float)s.color.w};
        for (int i = 0; i < 4; ++i)
          if (f.c[i] != t[i]) {
            f.c[i] = f.c[i] < t[i] ? fminf(t[i], f.c[i] + 255 * k) : fmaxf(t[i], f.c[i] - 255 * k);
            moved = true;
          }
      }
    }
    if (moved) output((int)d);
  }

  for (size_t d = 0; d < cfg_.size(); ++d) {
    const DevCfg& c = cfg_[d];
    if (!dimmable(c.type)) continue;
    Rt& r = rt_[d];
    DevState& s = st_[d];
    if (!r.ramping && !r.consumed) {
      for (int list = 0; list < 2 && !r.ramping && !r.consumed; ++list) {
        std::vector<uint32_t>& t = list == 0 ? r.tA : r.tB;
        for (size_t k = 0; k < t.size(); ++k) {
          if (t[k] && (uint32_t)(now - t[k]) >= c.longMs) {
            startRamp((int)d, list, (int)k, now);
            break;
          }
        }
      }
    }
    if (r.ramping && s.on && (uint32_t)(now - r.lastStep) >= c.tickMs) {
      r.lastStep = now;
      float step = c.stepPct / 100.0f;
      float nl = s.level + r.rampDir * step;
      if (nl > 1.0f) nl = 1.0f;
      if (nl < step) nl = step;  // dimming down never switches off
      if (fabsf(nl - s.level) > 0.0001f) {
        s.level = nl;
        apply((int)d);
      }
    }
  }
}

Color cctColor(const DevCfg& c, uint16_t mired) {
  float lo = c.mirCold, hi = c.mirWarm > c.mirCold ? c.mirWarm : c.mirCold + 1;
  float t = (mired - lo) / (hi - lo);  // 0 = cold .. 1 = warm
  if (t < 0) t = 0;
  if (t > 1) t = 1;
  float m = t > 1 - t ? t : 1 - t;
  Color k;
  k.r = (uint8_t)(255 * (1 - t) / m + 0.5f);  // cold
  k.g = 0;
  k.b = 0;
  k.w = (uint8_t)(255 * t / m + 0.5f);        // warm
  return k;
}

void Engine::command(int d, int on, float level, const Color* color, int mired) {
  if (d < 0 || d >= (int)cfg_.size()) return;
  DevState& s = st_[d];
  const DevCfg& c = cfg_[d];
  if (c.type == DT_RGB && !c.cct && color) {
    s.color = *color;
    if (on < 0 && level < 0) s.on = true;  // picking a colour switches the strip on
  }
  if (c.type == DT_RGB && c.cct && mired >= 0) {
    s.mired = (uint16_t)(mired < c.mirCold ? c.mirCold : mired > c.mirWarm ? c.mirWarm : mired);
    if (on < 0 && level < 0) s.on = true;  // picking a temperature switches the strip on
  }
  if (level >= 0) {
    if (level > 1) level = 1;
    if (level <= 0.0001f) {
      s.on = false;
    } else {
      s.level = level;
      if (on < 0) s.on = true;
    }
  }
  if (on == 0) s.on = false;
  if (on == 1) {
    s.on = true;
    if (s.level < 0.01f) s.level = 1.0f;
  }
  rt_[d].ramping = false;
  apply(d);
}

void Engine::setSeq(int d, uint8_t mode) {
  if (d < 0 || d >= (int)cfg_.size() || cfg_[d].type != DT_RGB || mode > SEQ_EDGES) return;
  cfg_[d].seq = mode;
  Fx& f = fx_[d];
  // The strip keeps what it shows now: full when on, empty when off
  f.shown = st_[d].on;
  f.rev = st_[d].on ? 1.0f : 0.0f;
  if (!st_[d].on && seqOn(cfg_[d])) f.lv = 0;
  output(d);
  if (chFn_) chFn_(d, ctx_);
}

void Engine::setState(int d, const DevState& s) {
  if (d < 0 || d >= (int)cfg_.size()) return;
  st_[d] = s;
  if (st_[d].level <= 0 || st_[d].level > 1) st_[d].level = 1.0f;
  apply(d);
}

void Engine::apply(int d, bool notify) {
  const DevCfg& c = cfg_[d];
  if (c.cct) st_[d].color = cctColor(c, st_[d].mired);  // CCT: channels always follow the temperature
  const DevState& s = st_[d];
  Fx& f = fx_[d];
  const bool seq = seqOn(c);
  // Sequential effect: switching on fills the strip at full brightness, switching off empties it
  // (tick() does the animation). Brightness changes while on fade as usual.
  if (seq && f.init && s.on != f.shown) {
    f.shown = s.on;
    if (s.on) {
      if (f.rev <= 0) {  // starting from dark: colour and brightness straight away
        f.lv = s.level;
        f.c[0] = s.color.r; f.c[1] = s.color.g; f.c[2] = s.color.b; f.c[3] = s.color.w;
      }
      output(d);
    }
    if (notify && chFn_) chFn_(d, ctx_);
    return;
  }
  // Switches, fade = 0 and the very first apply after configure() jump straight to the state.
  // Otherwise tick() fades the output; the state (HA, web) changes at once.
  if (c.type == DT_SWITCH || !c.fadeMs || !f.init) {
    if (!seq || s.on || !f.init) f.lv = s.on ? (c.type == DT_SWITCH ? 1.0f : s.level) : 0.0f;
    f.c[0] = s.color.r; f.c[1] = s.color.g; f.c[2] = s.color.b; f.c[3] = s.color.w;
    if (!f.init) {
      f.shown = s.on;
      f.rev = (!seq || s.on) ? 1.0f : 0.0f;
    }
    f.init = true;
    output(d);
  }
  if (notify && chFn_) chFn_(d, ctx_);
}

void Engine::output(int d) {
  const DevCfg& c = cfg_[d];
  const Fx& f = fx_[d];
  float duty = 0;
  if (f.lv > 0.0005f) {
    if (c.type == DT_SWITCH) duty = 1.0f;
    else {
      float g = c.gamma > 0.1f ? c.gamma : 1.0f;
      duty = c.minPct / 100.0f + (c.maxPct - c.minPct) / 100.0f * powf(f.lv, g);
    }
  }
  if (c.out < N_OUT) {
    devDuty_[d] = duty;
    float mx = 0;  // the output indicator shows the brightest light on that output
    for (size_t i = 0; i < cfg_.size(); ++i)
      if (cfg_[i].out == c.out && devDuty_[i] > mx) mx = devDuty_[i];
    duty_[c.out] = mx;
    Color k;
    if (c.type == DT_RGB) {
      k.r = (uint8_t)(f.c[0] + 0.5f); k.g = (uint8_t)(f.c[1] + 0.5f);
      k.b = (uint8_t)(f.c[2] + 0.5f); k.w = (uint8_t)(f.c[3] + 0.5f);
    }
    PixOut p;
    p.from = c.pxFrom;
    p.to = c.pxTo;
    p.slot = (uint8_t)d;
    if (seqOn(c)) {
      p.reveal = f.rev;
      p.mode = c.seq;
    }
    if (outFn_) outFn_(c.out, duty, k, p, ctx_);
  }
}
