#include "ui.h"

#include <math.h>
#include <string.h>
#include <time.h>

#include "display_lgfx.hpp"
#include "fonts/fonts.h"
#include "pins.h"

static LGFX lcd;
static LGFX_Sprite canvas(&lcd);
static bool gFontsOk = false;

static uint16_t C(uint8_t r, uint8_t g, uint8_t b) { return lcd.color565(r, g, b); }

static const uint16_t BG = 0;  // set in begin after color565 works... use functions
static uint16_t colBg, colWhite, colGrey, colDim, colLine, colFace;

struct Accent {
  uint8_t r, g, b;
};

static Accent accentFor(UiScreen s) {
  switch (s) {
    case UI_CREATING: return {0x6E, 0xA8, 0xFF};
    case UI_RUNNING: return {0x45, 0xD9, 0xE8};
    case UI_WAITING: return {0xF3, 0xC7, 0x5B};
    case UI_FINISHED: return {0x78, 0xE6, 0xA5};
    case UI_ERROR: return {0xFF, 0x5C, 0x62};
    case UI_CANCELLED:
    case UI_EXPIRED: return {0x92, 0x94, 0x9C};
    default: return {0xA9, 0xBE, 0xD6};
  }
}

static uint16_t mix(uint16_t a, uint16_t b, float t) {
  if (t < 0) t = 0;
  if (t > 1) t = 1;
  uint8_t ar = (a >> 11) << 3, ag = ((a >> 5) & 0x3F) << 2, ab = (a & 0x1F) << 3;
  uint8_t br = (b >> 11) << 3, bg = ((b >> 5) & 0x3F) << 2, bb = (b & 0x1F) << 3;
  return C((uint8_t)(ar + (br - ar) * t), (uint8_t)(ag + (bg - ag) * t),
           (uint8_t)(ab + (bb - ab) * t));
}

static uint16_t accent565(Accent a) { return C(a.r, a.g, a.b); }

static float clampf(float x, float a, float b) {
  return x < a ? a : (x > b ? b : x);
}
static float smooth(float x) {
  x = clampf(x, 0, 1);
  return x * x * (3 - 2 * x);
}
static float blink(float t, float start, float length) {
  if (t >= start && t <= start + length) {
    float p = (t - start) / length;
    return 1.f - powf(fmaxf(0.f, sinf(3.14159265f * p)), 0.8f);
  }
  return 1.f;
}

static void useFont(const uint8_t *f) {
  if (gFontsOk) canvas.loadFont(f);
}

static void textL(int x, int y, const char *s, uint16_t col) {
  canvas.setTextDatum(lgfx::middle_left);
  canvas.setTextColor(col);
  canvas.drawString(s, x, y);
}
static void textR(int x, int y, const char *s, uint16_t col) {
  canvas.setTextDatum(lgfx::middle_right);
  canvas.setTextColor(col);
  canvas.drawString(s, x, y);
}
static void textC(int x, int y, const char *s, uint16_t col) {
  canvas.setTextDatum(lgfx::middle_center);
  canvas.setTextColor(col);
  canvas.drawString(s, x, y);
}

static void drawEye(float cx, float cy, float w, float h, uint16_t color, float tiltDeg,
                    float cutTop, int side) {
  if (h < 2.2f) h = 2.2f;
  if (w < 2.f) w = 2.f;
  float rad = tiltDeg * 0.017453292f;
  float cs = cosf(rad), sn = sinf(rad);
  // Approximate a tilted rounded eye with a thick rotated capsule.
  float hw = w * 0.5f, hh = h * 0.5f;
  // Draw as a filled rotated round-rect via scan of the bounding box.
  int minx = (int)floorf(cx - hw - hh - 2);
  int maxx = (int)ceilf(cx + hw + hh + 2);
  int miny = (int)floorf(cy - hw - hh - 2);
  int maxy = (int)ceilf(cy + hw + hh + 2);
  float radius = fminf(w, h) * 0.46f;
  for (int y = miny; y <= maxy; ++y) {
    for (int x = minx; x <= maxx; ++x) {
      float dx = x + 0.5f - cx;
      float dy = y + 0.5f - cy;
      float lx = dx * cs + dy * sn;
      float ly = -dx * sn + dy * cs;
      float ax = fabsf(lx) - (hw - radius);
      float ay = fabsf(ly) - (hh - radius);
      float ox = ax > 0 ? ax : 0;
      float oy = ay > 0 ? ay : 0;
      float sdf = (ax > 0 && ay > 0) ? sqrtf(ox * ox + oy * oy) - radius
                                    : fmaxf(ax, ay) - radius;
      if (sdf > 0.6f) continue;
      if (cutTop != 0) {
        float inner = (float)(-side);
        float rel = (hw > 0.1f) ? (lx / hw) : 0;
        float level;
        if (cutTop > 0) {
          level = -hh + cutTop * (0.5f + 0.5f * rel * inner);
        } else {
          level = -hh + (-cutTop) * (0.5f - 0.5f * rel * inner);
        }
        if (ly < level) continue;
      }
      uint8_t a = sdf < -0.4f ? 255 : (uint8_t)((0.6f - sdf) / 1.0f * 255);
      if (a > 250)
        canvas.drawPixel(x, y, color);
      else
        canvas.drawPixel(x, y, mix(canvas.readPixel(x, y), color, a / 255.f));
    }
  }
}

static void drawCurve(float cx, float cy, float dx, float dy, float w, float depth,
                      uint16_t color, float thickness) {
  float px = 0, py = 0;
  for (int i = 0; i < 25; ++i) {
    float u = -1.f + 2.f * i / 24.f;
    float x = cx + dx + u * w / 2.f;
    float y = cy + dy + depth * (1.f - u * u);
    if (i) canvas.drawWideLine(px, py, x, y, thickness * 0.5f, color);
    px = x;
    py = y;
  }
}

static void sparkle(float x, float y, float r, uint16_t color) {
  if (r < 0.6f) return;
  float px[8], py[8];
  for (int i = 0; i < 8; ++i) {
    float a = -1.5707963f + i * 0.78539816f;
    float rr = (i % 2 == 0) ? r : r * 0.30f;
    px[i] = x + rr * cosf(a);
    py[i] = y + rr * sinf(a);
  }
  for (int i = 0; i < 8; ++i) {
    int j = (i + 1) % 8;
    canvas.fillTriangle((int)x, (int)y, (int)px[i], (int)py[i], (int)px[j], (int)py[j],
                        color);
  }
}

static void drawFace(UiScreen state, float t) {
  Accent ac = accentFor(state);
  uint16_t accent = accent565(ac);
  float p = fmodf(t, 4.f) / 4.f;
  float loopT = fmodf(t, 4.f);
  float cx = 66, cy = 83;
  float dx = 0, dy = 0;
  const float radius = 50;

  if (state == UI_IDLE) {
    dy = 1.2f * sinf(2 * 3.14159265f * p);
  } else if (state == UI_RUNNING) {
    dy = 0.7f * sinf(4 * 3.14159265f * p);
  } else if (state == UI_WAITING) {
    dx = 1.5f * sinf(2 * 3.14159265f * p);
    dy = -1.0f + sinf(2 * 3.14159265f * p);
  } else if (state == UI_FINISHED) {
    if (loopT < 1.8f) {
      dy = -fabsf(sinf(3.14159265f * loopT / 0.9f)) * 7.f *
           powf(sinf(3.14159265f * fminf(loopT / 1.8f, 1.f)), 0.35f);
    } else {
      dy = 0.8f * sinf(2 * 3.14159265f * (loopT - 1.8f) / 2.2f);
    }
  } else if (state == UI_ERROR) {
    if (loopT > 0.15f && loopT < 0.75f) {
      float q = (loopT - 0.15f) / 0.6f;
      dx = sinf(q * 3.14159265f * 6) * 3.f * (1.f - q);
    }
    dy = 1.0f + 0.7f * sinf(2 * 3.14159265f * p);
  } else if (state == UI_CANCELLED || state == UI_EXPIRED) {
    dy = 2.f + 1.5f * sinf(2 * 3.14159265f * p);
  }

  float x = cx + dx, y = cy + dy;

  // Soft halo
  uint16_t halo = mix(colBg, accent, state == UI_CANCELLED || state == UI_EXPIRED ? 0.08f : 0.18f);
  canvas.fillCircle((int)cx, (int)cy, 58, mix(colBg, accent, 0.05f));
  canvas.fillCircle((int)cx, (int)cy, 52, halo);

  uint16_t faceFill = mix(colFace, accent, 0.07f);
  uint16_t faceLine = mix(colBg, accent, 0.55f);
  canvas.fillCircle((int)x, (int)y, (int)radius, faceFill);
  canvas.drawCircle((int)x, (int)y, (int)radius, faceLine);
  canvas.drawCircle((int)x, (int)y, (int)radius - 1, faceLine);

  if (state == UI_IDLE) {
    float op = blink(loopT, 1.25f, 0.65f) * blink(loopT, 3.25f, 0.45f);
    float glance = 0;
    if (loopT > 2.1f && loopT < 3.2f) glance = 4.f * sinf(3.14159265f * (loopT - 2.1f) / 1.1f);
    for (int side = -1; side <= 1; side += 2) {
      drawEye(x + side * 16 + glance, y - 1, 14, 32 * op, colWhite, 10, 0, side);
    }
  } else if (state == UI_CREATING) {
    float start = -90.f + 360.f * p * 2.f;
    canvas.drawCircle((int)x, (int)y, 55, mix(colBg, accent, 0.18f));
    canvas.fillArc((int)x, (int)y, 56, 53, start, start + 100, accent);
    canvas.fillArc((int)x, (int)y, 56, 53, start + 180, start + 225, mix(colBg, accent, 0.55f));
    float op;
    if (loopT < 1.15f)
      op = 0.08f + 0.92f * smooth((loopT - 0.15f) / 1.0f);
    else if (loopT < 3.55f)
      op = blink(loopT, 2.45f, 0.25f);
    else
      op = 1.f - 0.92f * smooth((loopT - 3.55f) / 0.4f);
    float look = 2.5f * sinf(2 * 3.14159265f * p);
    for (int side = -1; side <= 1; side += 2) {
      drawEye(x + side * 16 + look, y - 1, 14, 34 * op, colWhite, 10, 0, side);
    }
  } else if (state == UI_RUNNING) {
    float phase = (loopT < 3.2f) ? fmodf(loopT, 1.6f) / 1.6f : (loopT - 3.2f) / 0.8f;
    float scan, row;
    if (loopT < 3.2f) {
      scan = (phase < 0.78f) ? -5 + 10 * smooth(phase / 0.78f)
                             : 5 - 10 * smooth((phase - 0.78f) / 0.22f);
      row = (loopT < 1.6f) ? -2 : 1;
    } else {
      scan = -5;
      row = 1 - 3 * smooth(phase);
    }
    float op = blink(loopT, 3.35f, 0.24f);
    for (int side = -1; side <= 1; side += 2) {
      drawEye(x + side * 16 + scan, y + row, 16, 23 * op, colWhite, 0, 7 * op, side);
    }
  } else if (state == UI_WAITING) {
    float glance = 3 + 2 * sinf(2 * 3.14159265f * p);
    float op = blink(loopT, 2.7f, 0.28f);
    drawEye(x - 15 + glance, y - 5, 20, 12 * op, colWhite, -8, 0, -1);
    drawEye(x + 17 + glance, y - 7, 20, 9 * op, colWhite, -8, 0, 1);
    drawCurve(x, y, 3, 18, 13, 0, mix(colFace, colWhite, 0.65f), 3);
    canvas.fillCircle(88, 48, 2, mix(colBg, accent, 0.6f));
    canvas.fillRoundRect(91, 27, 33, 18, 9, C(30, 28, 22));
    canvas.drawRoundRect(91, 27, 33, 18, 9, mix(colBg, accent, 0.7f));
    for (int i = 0; i < 3; ++i) {
      float pulse = fmaxf(0.f, sinf(2 * 3.14159265f * (loopT * 1.0f - i * 0.16f)));
      pulse *= pulse;
      canvas.fillCircle(100 + i * 8, (int)(36 - 1.5f * pulse), 2,
                        mix(mix(colBg, accent, 0.3f), accent, pulse));
    }
  } else if (state == UI_FINISHED) {
    uint16_t eyeC = mix(colWhite, accent, 0.25f);
    for (int side = -1; side <= 1; side += 2) {
      drawCurve(x, y, side * 16, 3, 22, -12, eyeC, 6);
    }
    drawCurve(x, y, 0, 17, 22, 9, accent, 4);
    float env = (loopT < 2.2f) ? sinf(3.14159265f * clampf(loopT / 2.2f, 0, 1)) : 0;
    const float parts[][4] = {{-52, -35, 5.5, 0}, {49, -39, 7, .3}, {-55, 9, 3.5, .6},
                              {55, -4, 4.5, .2}, {-43, 40, 3.5, .8}, {51, 32, 5, .5},
                              {0, -57, 3, .4},   {25, -54, 3, .7}};
    for (auto &pt : parts) {
      float tw = .65f + .35f * powf(sinf(2 * 3.14159265f * (loopT * 1.5f + pt[3])), 2);
      float spread = 1 + .08f * smooth(loopT / 2.2f);
      sparkle(cx + pt[0] * spread, cy + pt[1] * spread, pt[2] * env * tw, accent);
    }
    if (loopT >= 2.0f) {
      float k = smooth((loopT - 2.0f) / .25f) * (1 - smooth((loopT - 3.6f) / .35f));
      if (k > .05f) {
        canvas.fillCircle(106, 43, 10, mix(colBg, accent, k));
        canvas.drawWideLine(101, 43, 105, 47, 1.1f, mix(colBg, C(10, 30, 18), k));
        canvas.drawWideLine(105, 47, 112, 39, 1.1f, mix(colBg, C(10, 30, 18), k));
      }
    }
  } else if (state == UI_ERROR) {
    float op = blink(loopT, 2.3f, .3f);
    uint16_t eyeC = mix(colWhite, accent, 0.35f);
    for (int side = -1; side <= 1; side += 2) {
      drawEye(x + side * 16, y - 2, 15, 27 * op, eyeC, 0, -13 * op, side);
    }
    drawCurve(x, y, 0, 24, 22, -7, accent, 3.5f);
    float pulse = .75f + .25f * cosf(2 * 3.14159265f * p * 2);
    canvas.fillCircle(106, 42, 11, colBg);
    canvas.fillCircle(106, 42, 10, mix(colBg, accent, pulse));
    canvas.drawWideLine(106, 37.5, 106, 43, 1.2f, colBg);
    canvas.fillCircle(106, 47, 1, colBg);
  } else if (state == UI_CANCELLED || state == UI_EXPIRED) {
    uint16_t col = C(145, 147, 154);
    for (int side = -1; side <= 1; side += 2) {
      drawCurve(x, y, side * 16, 0, 21, 7, col, 4.5f);
    }
    canvas.drawWideLine(x - 7, y + 20, x + 7, y + 20, 1.5f, C(113, 115, 122));
    for (int i = 0; i < 2; ++i) {
      float q = fmodf(p + i * .5f, 1.f);
      float alpha = sinf(3.14159265f * q);
      float zx = 103 + q * 10 + i * 2;
      float zy = 44 - q * 12;
      float zs = 4 + 2 * q;
      uint16_t zc = mix(colBg, accent, alpha);
      canvas.drawLine(zx - zs, zy - zs, zx + zs, zy - zs, zc);
      canvas.drawLine(zx + zs, zy - zs, zx - zs, zy + zs, zc);
      canvas.drawLine(zx - zs, zy + zs, zx + zs, zy + zs, zc);
    }
  }
}

static void drawFooter(const UiModel &m, UiScreen state, float t, uint16_t accent) {
  canvas.drawFastHLine(10, 142, 300, colLine);
  useFont(SpaceGrotesk12w500);
  if (state == UI_IDLE) {
    char left[24];
    snprintf(left, sizeof(left), "%d active", countActive(m.snap.agents, m.snap.count));
    textL(10, 156, left, colGrey);
    textR(310, 156, m.dateLine[0] ? m.dateLine : "", colGrey);
    return;
  }
  int active = countActive(m.snap.agents, m.snap.count);
  int errors = countErrors(m.snap.agents, m.snap.count);
  char buf[32];
  snprintf(buf, sizeof(buf), "%d active  ·  ", active);
  textL(10, 156, buf, colGrey);
  int xx = 10 + canvas.textWidth(buf);
  snprintf(buf, sizeof(buf), "%d error", errors);
  textL(xx + 2, 156, buf, accent565(accentFor(UI_ERROR)));

  if (state == UI_RUNNING) {
    for (int i = 0; i < 5; ++i) {
      float hh = 4 + 9 * (.5f + .5f * sinf(2 * 3.14159265f * (t * 1.5f + i * .21f)));
      int bx = 280 + i * 6;
      canvas.drawWideLine(bx, 156 - hh / 2, bx, 156 + hh / 2, 1.5f, accent);
    }
  } else if (state == UI_CREATING) {
    for (int i = 0; i < 3; ++i) {
      float pulse = .5f + .5f * sinf(2 * 3.14159265f * (t - .16f * i));
      canvas.fillCircle(288 + i * 9, 156, 2, mix(colLine, accent, pulse));
    }
  } else if (state == UI_WAITING) {
    textR(310, 156, "Background work", accent);
  } else if (state == UI_FINISHED) {
    textR(310, 156, "Completed", accent);
  } else if (state == UI_ERROR) {
    textR(310, 156, "Needs attention", accent);
  } else if (state == UI_CANCELLED || state == UI_EXPIRED) {
    textR(310, 156, "Stopped", accent);
  }
}

static void drawIdle(const UiModel &m, float t) {
  drawFace(UI_IDLE, t);
  Accent ac = accentFor(UI_IDLE);
  uint16_t accent = accent565(ac);
  canvas.fillCircle(13, 13, 3, accent);
  useFont(SpaceGrotesk12w600);
  textL(22, 13, "IDLE", accent);
  useFont(SpaceGrotesk12w500);
  textR(310, 13, "Grok Build", colGrey);
  useFont(SpaceGrotesk20w600);
  textL(137, 45, "Ready", colWhite);
  useFont(SpaceGrotesk14w500);
  textL(137, 70, "No active agents", colGrey);
  useFont(SpaceGrotesk28w500);
  textL(137, 101, m.clockHm[0] ? m.clockHm : "--:--", colWhite);
  useFont(SpaceGrotesk12w500);
  textL(137, 125, "All caught up", colGrey);
  drawFooter(m, UI_IDLE, t, accent);
}

static void drawDetail(const UiModel &m, float t) {
  const AgentView &a = m.snap.agents[m.focusIndex];
  UiScreen state = uiScreenFromRun(a.runStatus);
  if (state == UI_IDLE && a.agentStatus == AGENT_ACTIVE) state = UI_CREATING;
  Accent ac = accentFor(state);
  uint16_t accent = accent565(ac);
  drawFace(state, t);

  canvas.fillCircle(13, 13, 3, accent);
  useFont(SpaceGrotesk12w600);
  textL(22, 13, runStatusLabel(a.runStatus == RUN_UNKNOWN ? RUN_CREATING : a.runStatus), accent);

  int total = m.snap.count > 0 ? m.snap.count : 1;
  int page = m.focusIndex + 1;
  char pages[16];
  snprintf(pages, sizeof(pages), "%u/%u", (unsigned)page, (unsigned)total);
  useFont(SpaceGrotesk12w500);
  textR(310, 13, pages, colGrey);

  char l1[48], l2[48];
  splitAgentName(a.name, l1, sizeof(l1), l2, sizeof(l2));
  useFont(SpaceGrotesk18w600);
  textL(137, 43, l1, colWhite);
  if (l2[0]) textL(137, 65, l2, colWhite);

  useFont(SpaceGrotesk13w500);
  textL(137, 91, a.repo[0] ? a.repo : "repository", colGrey);

  int secs = elapsedSeconds(&a, time(nullptr));
  char elapsed[16];
  formatElapsed(secs, elapsed, sizeof(elapsed));
  const char *suffix = "elapsed";
  if (a.runStatus == RUN_FINISHED || a.runStatus == RUN_CANCELLED || a.runStatus == RUN_EXPIRED)
    suffix = "total";
  else if (a.runStatus == RUN_ERROR)
    suffix = "stopped";

  canvas.drawCircle(142, 119, 5, colGrey);
  canvas.drawLine(142, 116, 142, 119, colGrey);
  canvas.drawLine(142, 119, 145, 121, colGrey);
  char tbuf[32];
  snprintf(tbuf, sizeof(tbuf), "%s  %s", elapsed, suffix);
  textL(152, 119, tbuf, mix(colWhite, colGrey, 0.25f));

  drawFooter(m, state, t, accent);
}

static void drawOverview(const UiModel &m, float t) {
  useFont(SpaceGrotesk14w600);
  textL(10, 13, "Grok Build", colWhite);
  int active = countActive(m.snap.agents, m.snap.count);
  int errors = countErrors(m.snap.agents, m.snap.count);
  char hdr[32];
  snprintf(hdr, sizeof(hdr), "%d active · %d error", active, errors);
  useFont(SpaceGrotesk12w500);
  textR(310, 13, hdr, colGrey);

  int n = m.snap.count;
  int sel = m.overviewSel;
  if (sel < 0) sel = 0;
  int start = 0;
  if (sel >= 4) start = sel - 3;
  int rows = n - start;
  if (rows > 4) rows = 4;
  if (n == 0) {
    useFont(SpaceGrotesk14w500);
    textC(160, 80, "No agents yet", colGrey);
  }
  for (int r = 0; r < rows; ++r) {
    int i = start + r;
    const AgentView &a = m.snap.agents[i];
    UiScreen st = uiScreenFromRun(a.runStatus);
    uint16_t accent = accent565(accentFor(st == UI_IDLE ? UI_IDLE : st));
    int y0 = 27 + r * 29;
    int cy = y0 + 12;
    if (i == sel) {
      canvas.fillRoundRect(6, y0, 308, 26, 5, C(27, 29, 32));
      canvas.drawRoundRect(6, y0, 308, 26, 5, C(65, 67, 72));
    } else {
      canvas.fillRoundRect(6, y0, 308, 26, 5, C(15, 16, 18));
    }
    float pulse = (a.runStatus != RUN_ERROR)
                      ? .65f + .35f * powf(cosf(2 * 3.14159265f * t / 2), 2)
                      : 1.f;
    canvas.fillCircle(18, cy, 3, mix(colBg, accent, pulse));
    useFont(SpaceGrotesk13w500);
    char name[40];
    strlcpy(name, a.name, sizeof(name));
    // clip long names
    while (canvas.textWidth(name) > 160 && strlen(name) > 3) name[strlen(name) - 1] = 0;
    textL(28, cy, name, colWhite);
    useFont(SpaceGrotesk12w500);
    textL(202, cy, runStatusShort(a.runStatus), accent);
    char el[12];
    formatElapsed(elapsedSeconds(&a, time(nullptr)), el, sizeof(el));
    textR(307, cy, el, colGrey);
  }
  useFont(SpaceGrotesk12w500);
  textL(10, 157, "A  Next", colGrey);
  textR(310, 157, "B  Open", colGrey);
}

static void drawMessage(const char *title, const char *line2, const char *line3, Accent ac) {
  uint16_t accent = accent565(ac);
  canvas.fillCircle(13, 13, 3, accent);
  useFont(SpaceGrotesk12w600);
  textL(22, 13, title, accent);
  useFont(SpaceGrotesk12w500);
  textR(310, 13, "Grok Build", colGrey);
  useFont(SpaceGrotesk20w600);
  textC(160, 70, line2, colWhite);
  useFont(SpaceGrotesk13w500);
  if (line3) textC(160, 100, line3, colGrey);
}

void uiBegin() {
  pinMode(PIN_POWER_ON, OUTPUT);
  digitalWrite(PIN_POWER_ON, HIGH);
  delay(10);
  lcd.init();
  lcd.setRotation(LCD_ROTATION);
  lcd.setBrightness(180);
  lcd.fillScreen(TFT_BLACK);

  colBg = C(8, 9, 10);
  colWhite = C(244, 244, 241);
  colGrey = C(166, 168, 174);
  colDim = C(112, 115, 122);
  colLine = C(39, 41, 45);
  colFace = C(24, 25, 28);

  canvas.setPsram(true);
  canvas.setColorDepth(16);
  if (!canvas.createSprite(LCD_W, LCD_H)) {
    canvas.setPsram(false);
    canvas.createSprite(LCD_W, LCD_H);
  }
  canvas.setTextWrap(false);
  gFontsOk = canvas.loadFont(SpaceGrotesk12w500);
}

void uiSetBrightness(uint8_t v) { lcd.setBrightness(v); }

void uiRender(const UiModel &m, float tSec) {
  canvas.fillSprite(colBg);

  switch (m.mode) {
    case MODE_BOOT:
      drawMessage("BOOT", "Starting", "Grok Build notifier", accentFor(UI_IDLE));
      break;
    case MODE_PORTAL:
      drawMessage("SETUP", m.portalAp, m.portalHint[0] ? m.portalHint : "Join AP or use USB serial",
                  accentFor(UI_CREATING));
      useFont(SpaceGrotesk12w500);
      textC(160, 128, "192.168.4.1   or   serial 115200", colGrey);
      break;
    case MODE_CONNECTING:
      drawMessage("WIFI", m.statusLine[0] ? m.statusLine : "Connecting",
                  m.statusDetail[0] ? m.statusDetail : "Joining saved network",
                  accentFor(UI_CREATING));
      break;
    case MODE_NO_WIFI:
      drawMessage("NO WI-FI", m.statusLine[0] ? m.statusLine : "No Wi-Fi",
                  m.statusDetail[0] ? m.statusDetail : "Retrying, then setup portal",
                  accentFor(UI_ERROR));
      break;
    case MODE_BAD_KEY:
      drawMessage("API KEY", m.statusLine[0] ? m.statusLine : "Invalid key",
                  m.statusDetail[0] ? m.statusDetail : "Hold A+B or serial set-key",
                  accentFor(UI_ERROR));
      break;
    case MODE_UNREACHABLE:
      drawMessage("OFFLINE", "API unreachable",
                  m.statusDetail[0] ? m.statusDetail : "Retrying shortly", accentFor(UI_WAITING));
      break;
    case MODE_LIVE:
      if (m.overview) {
        drawOverview(m, tSec);
      } else if (m.focusIndex < 0 || m.snap.count == 0) {
        drawIdle(m, tSec);
      } else {
        drawDetail(m, tSec);
      }
      break;
  }

  if (m.resetCountdown > 0) {
    canvas.fillRoundRect(40, 58, 240, 54, 8, C(18, 19, 22));
    canvas.drawRoundRect(40, 58, 240, 54, 8, C(255, 92, 98));
    useFont(SpaceGrotesk14w600);
    textC(160, 74, "Reset config", colWhite);
    useFont(SpaceGrotesk13w500);
    char cd[24];
    snprintf(cd, sizeof(cd), "Keep holding  %d", m.resetCountdown);
    textC(160, 96, cd, C(255, 92, 98));
  }

  canvas.pushSprite(0, 0);
}
