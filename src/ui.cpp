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

static float windowf(float t, float a, float b, float c, float d) {
  if (t <= a || t >= d) return 0.f;
  if (t < b) return smooth((t - a) / (b - a));
  if (t <= c) return 1.f;
  return 1.f - smooth((t - c) / (d - c));
}

static void softGlow(float cx, float cy, float radius, uint16_t accent, float strength) {
  float k = clampf(strength / 70.f, 0.f, 1.f);
  canvas.fillCircle((int)cx, (int)cy, (int)(radius + 12), mix(colBg, accent, 0.04f + 0.05f * k));
  canvas.fillCircle((int)cx, (int)cy, (int)(radius + 6), mix(colBg, accent, 0.07f + 0.08f * k));
  canvas.fillCircle((int)cx, (int)cy, (int)radius, mix(colBg, accent, 0.10f + 0.10f * k));
}

static void drawPolyLine(const float *xs, const float *ys, int n, uint16_t color, float thickness) {
  for (int i = 1; i < n; ++i) {
    canvas.drawWideLine(xs[i - 1], ys[i - 1], xs[i], ys[i], thickness * 0.5f, color);
  }
}

static void bezierPoint(float p0x, float p0y, float p1x, float p1y, float p2x, float p2y,
                        float p3x, float p3y, float u, float *x, float *y) {
  float v = 1.f - u;
  *x = v * v * v * p0x + 3 * v * v * u * p1x + 3 * v * u * u * p2x + u * u * u * p3x;
  *y = v * v * v * p0y + 3 * v * v * u * p1y + 3 * v * u * u * p2y + u * u * u * p3y;
}

// Angles match the preview renderer: 0 deg is east, increasing clockwise.
static void drawArcCw(float cx, float cy, float r, float a0, float a1, uint16_t color,
                      float thickness) {
  float span = a1 - a0;
  int steps = (int)fmaxf(8.f, fabsf(span) / 8.f);
  float px = 0, py = 0;
  for (int i = 0; i <= steps; ++i) {
    float a = (a0 + span * i / steps) * 0.017453292f;
    float x = cx + r * cosf(a);
    float y = cy + r * sinf(a);
    if (i) canvas.drawWideLine(px, py, x, y, thickness * 0.5f, color);
    px = x;
    py = y;
  }
}

static void drawAvatar(float cx, float cy, float r, uint16_t accent, float sx, float sy) {
  uint16_t fill = mix(colFace, accent, 0.07f);
  uint16_t line = mix(colBg, accent, 0.55f);
  canvas.fillEllipse((int)cx, (int)cy, (int)(r * sx), (int)(r * sy), fill);
  canvas.drawEllipse((int)cx, (int)cy, (int)(r * sx), (int)(r * sy), line);
}

static void drawSleepZ(float zx, float zy, float z, uint16_t color) {
  canvas.drawLine((int)(zx - z), (int)(zy - z), (int)(zx + z), (int)(zy - z), color);
  canvas.drawLine((int)(zx + z), (int)(zy - z), (int)(zx - z), (int)(zy + z), color);
  canvas.drawLine((int)(zx - z), (int)(zy + z), (int)(zx + z), (int)(zy + z), color);
}

static void drawCloudOff(float x, float y, uint16_t color) {
  canvas.fillCircle((int)(x - 8), (int)(y + 2), 6, color);
  canvas.fillCircle((int)x, (int)(y - 3), 9, color);
  canvas.fillCircle((int)(x + 9), (int)(y + 2), 6, color);
  canvas.fillRect((int)(x - 8), (int)(y + 1), 18, 8, color);
  canvas.fillCircle((int)(x - 8), (int)(y + 2), 4, colBg);
  canvas.fillCircle((int)x, (int)(y - 3), 7, colBg);
  canvas.fillCircle((int)(x + 9), (int)(y + 2), 4, colBg);
  canvas.fillRect((int)(x - 6), (int)(y + 2), 14, 5, colBg);
  canvas.drawWideLine(x - 13, y - 12, x + 13, y + 13, 2.4f, colBg);
  canvas.drawWideLine(x - 13, y - 12, x + 13, y + 13, 0.9f, color);
}

static void drawWifiOff(float x, float y, uint16_t color, float scale) {
  float baseY = y + 8.f * scale;
  for (int i = 0; i < 3; ++i) {
    float rr = (9.f + i * 8.f) * scale;
    drawArcCw(x, baseY, rr, 225.f, 315.f, color, 2.1f * scale);
  }
  canvas.fillCircle((int)x, (int)baseY, (int)fmaxf(1.f, 1.8f * scale), color);
  canvas.drawWideLine(x - 15 * scale, y - 17 * scale, x + 15 * scale, y + 13 * scale, 2.4f * scale,
                      colBg);
  canvas.drawWideLine(x - 15 * scale, y - 17 * scale, x + 15 * scale, y + 13 * scale, 1.0f * scale,
                      color);
}

static void drawSweat(float x, float y, float s, uint16_t color) {
  canvas.fillCircle((int)x, (int)(y + 2 * s), (int)fmaxf(2.f, 5.f * s), color);
  canvas.fillTriangle((int)x, (int)(y - 8 * s), (int)(x - 5 * s), (int)(y + 2 * s),
                      (int)(x + 5 * s), (int)(y + 2 * s), color);
  canvas.drawWideLine(x - 2 * s, y + 1 * s, x - 2 * s, y + 2.5f * s, 0.6f * s,
                      mix(color, colWhite, 0.7f));
}

static void drawHourglass(float x, float y, float angle, float progress, uint16_t accent, float k) {
  float th = angle * 0.017453292f;
  float cs = cosf(th), sn = sinf(th);
  auto tr = [&](float dx, float dy, float *ox, float *oy) {
    dx *= k;
    dy *= k;
    *ox = x + dx * cs - dy * sn;
    *oy = y + dx * sn + dy * cs;
  };
  float lx[34], ly[34], rx[34], ry[34];
  int n = 0;
  for (int i = 0; i <= 16; ++i) {
    float bx, by;
    if (i <= 8) {
      bezierPoint(-9, -16, -9, -7, -2, -4, 0, 0, i / 8.f, &bx, &by);
    } else {
      bezierPoint(0, 0, -2, 4, -9, 7, -9, 16, (i - 8) / 8.f, &bx, &by);
    }
    tr(bx, by, &lx[n], &ly[n]);
    tr(-bx, by, &rx[n], &ry[n]);
    n++;
  }
  drawPolyLine(lx, ly, n, accent, 1.6f);
  drawPolyLine(rx, ry, n, accent, 1.6f);
  float x0, y0, x1, y1;
  tr(-13, -17, &x0, &y0);
  tr(13, -17, &x1, &y1);
  canvas.drawWideLine(x0, y0, x1, y1, 1.2f, accent);
  tr(-13, 17, &x0, &y0);
  tr(13, 17, &x1, &y1);
  canvas.drawWideLine(x0, y0, x1, y1, 1.2f, accent);

  float top = 1.f - progress;
  if (top > 0.03f) {
    float h = 12.f * sqrtf(top);
    float w = 7.5f * sqrtf(top);
    float ax, ay, bx, by, cx, cy;
    tr(-w, -1 - h, &ax, &ay);
    tr(w, -1 - h, &bx, &by);
    tr(0, -1, &cx, &cy);
    canvas.fillTriangle((int)ax, (int)ay, (int)bx, (int)by, (int)cx, (int)cy, accent);
    tr(0, 0, &x0, &y0);
    tr(0, 13, &x1, &y1);
    canvas.drawWideLine(x0, y0, x1, y1, 0.6f, mix(colBg, accent, 0.8f));
  }
  if (progress > 0.03f) {
    float h = 11.f * sqrtf(progress);
    float p[5][2] = {{-8, 15}, {8, 15}, {5, 15 - h * 0.65f}, {0, 15 - h}, {-5, 15 - h * 0.65f}};
    float qx[5], qy[5];
    for (int i = 0; i < 5; ++i) tr(p[i][0], p[i][1], &qx[i], &qy[i]);
    canvas.fillTriangle((int)qx[0], (int)qy[0], (int)qx[1], (int)qy[1], (int)qx[2], (int)qy[2],
                        accent);
    canvas.fillTriangle((int)qx[0], (int)qy[0], (int)qx[2], (int)qy[2], (int)qx[4], (int)qy[4],
                        accent);
    canvas.fillTriangle((int)qx[4], (int)qy[4], (int)qx[2], (int)qy[2], (int)qx[3], (int)qy[3],
                        accent);
  }
}

static bool agentIsActive(const AgentView &a) {
  return runIsActive(a.runStatus) ||
         (a.agentStatus == AGENT_ACTIVE && !runIsTerminal(a.runStatus));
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

static void drawLongRunFace(float t);

static void drawDetail(const UiModel &m, float t) {
  const AgentView &a = m.snap.agents[m.focusIndex];
  UiScreen state = uiScreenFromRun(a.runStatus);
  if (state == UI_IDLE && a.agentStatus == AGENT_ACTIVE) state = UI_CREATING;
  Accent ac = accentFor(state);
  uint16_t accent = accent565(ac);
  bool longRun = state == UI_RUNNING && elapsedSeconds(&a, time(nullptr)) >= 30 * 60;
  if (longRun)
    drawLongRunFace(t);
  else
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

  if (longRun) {
    canvas.drawFastHLine(10, 142, 300, colLine);
    useFont(SpaceGrotesk12w500);
    int active = countActive(m.snap.agents, m.snap.count);
    int errors = countErrors(m.snap.agents, m.snap.count);
    char buf[32];
    snprintf(buf, sizeof(buf), "%d active  ·  ", active);
    textL(10, 156, buf, colGrey);
    int xx = 10 + canvas.textWidth(buf);
    snprintf(buf, sizeof(buf), "%d error", errors);
    textL(xx + 2, 156, buf, accent565(accentFor(UI_ERROR)));
    textR(310, 156, "Long run", accent);
  } else {
    drawFooter(m, state, t, accent);
  }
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

static void drawResting(float t) {
  float p = fmodf(t, 4.f) / 4.f;
  float breath = (1.f - cosf(2.f * 3.14159265f * p)) * 0.5f;
  float cx = 160, cy = 86;
  float r = 55.f * (1.f + 0.025f * breath);
  uint16_t accent = C(0x8C, 0x91, 0xC7);
  softGlow(cx, cy, r - 3, C(70, 75, 133), 38.f + 30.f * breath);
  canvas.fillCircle((int)cx, (int)cy, (int)r, mix(C(17, 18, 23), accent, 0.08f + 0.025f * breath));
  canvas.drawCircle((int)cx, (int)cy, (int)r, mix(colBg, accent, 0.25f + 0.12f * breath));

  float s = r / 55.f;
  uint16_t eye = mix(C(113, 117, 153), C(143, 146, 180), breath);
  for (int side = -1; side <= 1; side += 2) {
    drawCurve(cx, cy, side * 18.f * s, -1.f + 1.0f * breath, 23.f * s, 8.f * s, eye, 4.2f * s);
  }
  drawCurve(cx, cy, 0, 23.f * s + 1.0f * breath, 10.f * s, 2.5f * s, mix(colBg, accent, 0.48f), 2.4f);

  for (int i = 0; i < 2; ++i) {
    float q = fmodf(p + i * 0.5f, 1.f);
    float alpha = powf(sinf(3.14159265f * q), 1.5f);
    float zx = 232.f + 12.f * q;
    float zy = 65.f - 25.f * q;
    float z = 3.0f + 2.6f * q;
    drawSleepZ(zx, zy, z, mix(colBg, C(128, 132, 170), alpha * 0.85f));
  }
}

static void drawApiUnreachable(const UiModel &m, float t) {
  uint16_t accent = C(0xCE, 0x8A, 0xD0);
  float p = fmodf(t, 4.f) / 4.f;
  float angle = 8.f * sinf(2.f * 3.14159265f * p * 2.f);
  float cx = 67.f + 2.5f * sinf(2.f * 3.14159265f * p * 2.f);
  float cy = 88.f + 1.5f * cosf(4.f * 3.14159265f * p) - 1.5f;
  float rad = angle * 0.017453292f;
  float cs = cosf(rad), sn = sinf(rad);

  softGlow(67, 88, 46, accent, 38);

  float sx[3], sy[3], depth[3];
  for (int i = 0; i < 3; ++i) {
    float th = 2.f * 3.14159265f * (p + i / 3.f);
    sx[i] = cx + 49.f * cosf(th);
    sy[i] = cy - 43.f + 12.f * sinf(th);
    depth[i] = sinf(th);
  }
  auto drawStars = [&](bool front) {
    for (int i = 0; i < 3; ++i) {
      if ((depth[i] >= 0) != front) continue;
      uint16_t col = front ? mix(accent, C(242, 224, 244), 0.35f) : mix(colBg, accent, 0.65f);
      sparkle(sx[i], sy[i], 4.5f + 1.8f * (depth[i] + 1.f) * 0.5f, col);
    }
  };
  drawStars(false);
  canvas.fillCircle((int)cx, (int)cy, 48, mix(colFace, accent, 0.08f));
  canvas.drawCircle((int)cx, (int)cy, 48, mix(colBg, accent, 0.58f));

  uint16_t eye = mix(colWhite, accent, 0.30f);
  for (int side = -1; side <= 1; side += 2) {
    float px[40], py[40];
    for (int j = 0; j < 40; ++j) {
      float u = j / 39.f;
      float rr = 0.7f + 12.0f * u;
      float th = side * (u * 1.65f * 2.f * 3.14159265f) - 2.f * 3.14159265f * p * 2.f;
      float dx = side * 19.f + rr * cosf(th);
      float dy = -5.f + rr * sinf(th);
      px[j] = cx + dx * cs - dy * sn;
      py[j] = cy + dx * sn + dy * cs;
    }
    drawPolyLine(px, py, 40, eye, 2.7f);
  }
  float mx[24], my[24];
  for (int j = 0; j < 24; ++j) {
    float u = -1.f + 2.f * j / 23.f;
    float dx = u * 12.f;
    float dy = 22.f + 2.3f * sinf(u * 3.14159265f * 2.f + 2.f * 3.14159265f * p * 2.f);
    mx[j] = cx + dx * cs - dy * sn;
    my[j] = cy + dx * sn + dy * cs;
  }
  drawPolyLine(mx, my, 24, accent, 3.f);
  drawStars(true);

  drawCloudOff(154, 54, accent);
  useFont(SpaceGrotesk20w600);
  textL(139, 88, "API unreachable", colWhite);
  useFont(SpaceGrotesk14w500);
  char retry[28];
  int left = m.retrySec > 0 ? m.retrySec : 0;
  snprintf(retry, sizeof(retry), "retrying in %ds", left);
  textL(139, 115, retry, colGrey);
}

static void drawNoWifi(const UiModel &m, float t) {
  uint16_t accent = C(0xE5, 0xA5, 0x74);
  float loopT = fmodf(t, 4.f);
  const float keys[][3] = {{0, 0, 0},    {0.7f, -1, -1}, {1.4f, -1, -3}, {2.1f, 1, -2},
                           {2.9f, 1, 1}, {3.5f, 0.25f, -3}, {4, 0, 0}};
  float gx = 0, gy = 0;
  for (int i = 0; i < 6; ++i) {
    if (loopT >= keys[i][0] && loopT <= keys[i + 1][0]) {
      float k = smooth((loopT - keys[i][0]) / (keys[i + 1][0] - keys[i][0]));
      gx = keys[i][1] + (keys[i + 1][1] - keys[i][1]) * k;
      gy = keys[i][2] + (keys[i + 1][2] - keys[i][2]) * k;
      break;
    }
  }
  float cx = 66.f + 3.f * gx;
  float cy = 85.f;
  softGlow(66, 85, 46, accent, 32);
  canvas.fillCircle((int)cx, (int)cy, 50, mix(colFace, accent, 0.07f));
  canvas.drawCircle((int)cx, (int)cy, 50, mix(colBg, accent, 0.55f));
  float op = blink(loopT, 1.65f, 0.25f);
  for (int side = -1; side <= 1; side += 2) {
    drawEye(cx + side * 16.f + 9.f * gx, cy - 3.f + gy, 13, 29.f * op, colWhite, 10.f + 4.f * gx, 0,
            side);
  }
  drawCurve(cx, cy, 5.f * gx, 24, 10, -2, mix(colFace, accent, 0.8f), 2.8f);

  float pulse = 0.72f + 0.28f * (0.5f + 0.5f * cosf(2.f * 3.14159265f * (loopT / 4.f) * 2.f));
  drawWifiOff(151, 46, mix(colBg, accent, pulse), 0.85f);
  useFont(SpaceGrotesk20w600);
  textL(137, 90, "No Wi-Fi", colWhite);
  useFont(SpaceGrotesk13w500);
  if (m.wifiRssi <= -80 && m.wifiRssi >= -120) {
    char hint[32];
    snprintf(hint, sizeof(hint), "Weak signal  %d dBm", m.wifiRssi);
    textL(137, 119, hint, colGrey);
  } else {
    textL(137, 119, "Searching for network...", colGrey);
  }
}

static void drawBoot(float t) {
  uint16_t accent = C(0xB8, 0xC4, 0xDA);
  float cx = 160;
  float stretch = windowf(t, 0.65f, 1.05f, 1.35f, 1.65f);
  float squash = windowf(t, 1.55f, 1.75f, 1.78f, 2.0f);
  float bounce = windowf(t, 1.94f, 2.10f, 2.12f, 2.35f);
  float sy = 1.f + 0.16f * stretch - 0.13f * squash + 0.06f * bounce;
  float sx = 1.f - 0.10f * stretch + 0.13f * squash - 0.03f * bounce;
  float r = 47;
  float bottom = 122;
  float cy = bottom - r * sy - 4.f * bounce;

  softGlow(cx, cy, r, accent, 30.f + 15.f * stretch);
  if (stretch > 0.02f) {
    for (int side = -1; side <= 1; side += 2) {
      float x0 = cx + side * 39, y0 = cy + 4;
      float x1 = cx + side * (48 + 12 * stretch), y1 = cy - 2 - 8 * stretch;
      float x2 = cx + side * (48 + 17 * stretch), y2 = cy - 8 - 25 * stretch;
      canvas.drawWideLine(x0, y0, x1, y1, 2.f, mix(colBg, accent, 0.75f));
      canvas.drawWideLine(x1, y1, x2, y2, 2.f, mix(colBg, accent, 0.75f));
      canvas.fillCircle((int)x2, (int)y2, 4, accent);
    }
  }
  drawAvatar(cx, cy, r, accent, sx, sy);

  if (t < 0.35f) {
    for (int side = -1; side <= 1; side += 2) {
      drawCurve(cx, cy, side * 16, 0, 18, 5, colWhite, 3.8f);
    }
  } else if (t < 1.65f) {
    float yawn = windowf(t, 0.45f, 0.8f, 1.3f, 1.62f);
    if (yawn > 0.15f) {
      for (int side = -1; side <= 1; side += 2) {
        drawCurve(cx, cy, side * 16.f * sx, -5.f * sy, 17, -3.f * yawn, colWhite, 3.8f);
      }
    } else {
      float op = smooth((t - 0.35f) / 0.3f);
      for (int side = -1; side <= 1; side += 2) {
        drawEye(cx + side * 16, cy - 3, 11, 12 + 16 * op, colWhite, 10, 0, side);
      }
    }
    if (yawn > 0.05f) {
      canvas.fillEllipse((int)cx, (int)(cy + 13), (int)fmaxf(1.f, 7.f * yawn),
                         (int)fmaxf(1.f, 9.f * yawn), accent);
    }
  } else {
    float op = smooth((t - 1.65f) / 0.25f) * blink(t, 3.15f, 0.23f);
    for (int side = -1; side <= 1; side += 2) {
      drawEye(cx + side * 16, cy - 3, 12, 28 * op, colWhite, 10, 0, side);
    }
    drawCurve(cx, cy, 0, 23, 17, 5, accent, 3);
  }

  float wm = windowf(t, 1.85f, 2.25f, 3.05f, 3.60f);
  if (wm > 0.01f) {
    useFont(SpaceGrotesk12w500);
    textC(160, 147, "Grok Build notifier", mix(colBg, colGrey, wm));
  }

  float visibility = smooth(t / 0.25f);
  if (visibility < 0.98f) {
    // Dim the first frames by painting a translucent black veil via scan is too slow.
    // Approximate the fade by lowering contrast of the already drawn frame.
    (void)visibility;
  }
}

static void drawLongRunFace(float t) {
  uint16_t accent = accent565(accentFor(UI_RUNNING));
  float p = fmodf(t, 4.f) / 4.f;
  float loopT = fmodf(t, 4.f);
  float cx = 65;
  float cy = 85.f + 1.5f * sinf(2.f * 3.14159265f * p);
  softGlow(65, 85, 46, accent, 38);
  drawAvatar(cx, cy, 50, accent, 1.f + 0.012f * sinf(2.f * 3.14159265f * p), 1.f);

  float scan = -3.f + 6.f * (0.5f - 0.5f * cosf(2.f * 3.14159265f * p * 2.f));
  float op = blink(loopT, 2.65f, 0.55f);
  for (int side = -1; side <= 1; side += 2) {
    float ex = cx + side * 16.f + scan;
    float ey = cy - 1.f;
    float eh = fmaxf(2.5f, 15.f * op);
    drawEye(ex, ey, 15, eh, colWhite, 0, 0, side);
    canvas.drawWideLine(ex - 8, ey - eh * 0.15f - side * 0.8f, ex + 8, ey - eh * 0.15f + side * 0.8f,
                        1.2f, colWhite);
    drawCurve(cx, cy, side * 16.f + scan, 12, 13, 2, mix(colFace, accent, 0.45f), 1.3f);
  }
  canvas.drawWideLine(cx - 7, cy + 26, cx + 1, cy + 24, 1.3f, mix(colWhite, accent, 0.45f));
  canvas.drawWideLine(cx + 1, cy + 24, cx + 8, cy + 26, 1.3f, mix(colWhite, accent, 0.45f));

  float q = fmodf(p * 2.f, 1.f);
  float alpha = windowf(q, 0, 0.12f, 0.78f, 1.f);
  if (alpha > 0.03f) {
    drawSweat(112.f + 2.f * q, 49.f + 23.f * q, 1.05f, mix(colBg, mix(accent, colWhite, 0.35f), alpha));
  }
}

static void drawMiniAvatar(UiScreen st, float cx, float cy, float r, float t, int i) {
  uint16_t accent = accent565(accentFor(st));
  float p = fmodf(t, 4.f) / 4.f;
  float loopT = fmodf(t, 4.f);
  drawAvatar(cx, cy, r, accent, 1, 1);
  float s = r / 30.f;
  float op = blink(loopT, 1.65f + i * 0.55f, 0.25f);
  if (st == UI_RUNNING) {
    float scan = 3.f * sinf(2.f * 3.14159265f * p * 2.f);
    for (int side = -1; side <= 1; side += 2) {
      drawEye(cx + (side * 10.f + scan) * s, cy, 9.f * s, 17.f * s * op, colWhite, 0, 4.f * s * op,
              side);
    }
  } else if (st == UI_WAITING) {
    for (int side = -1; side <= 1; side += 2) {
      drawEye(cx + (side * 10.f + 3.f) * s, cy - 3.f * s, 11.f * s, 6.f * s * op, colWhite, -8, 0,
              side);
    }
    for (int j = 0; j < 3; ++j) {
      float pulse = 0.5f + 0.5f * sinf(2.f * 3.14159265f * (p * 2.f - j * 0.2f));
      canvas.fillCircle((int)(cx + (j - 1) * 6.f * s), (int)(cy + 15.f * s), (int)fmaxf(1.f, 1.6f * s),
                        mix(colFace, accent, 0.35f + 0.65f * pulse));
    }
  } else if (st == UI_CREATING) {
    float start = -90.f + 360.f * p * 2.f;
    canvas.fillArc((int)cx, (int)cy, (int)(r + 5), (int)(r + 3), start, start + 110, accent);
    op *= 0.35f + 0.65f * powf(0.5f + 0.5f * sinf(2.f * 3.14159265f * p), 2);
    for (int side = -1; side <= 1; side += 2) {
      drawEye(cx + side * 10.f * s, cy, 8.f * s, 18.f * s * op, colWhite, 10, 0, side);
    }
  } else {
    for (int side = -1; side <= 1; side += 2) {
      drawEye(cx + side * 10.f * s, cy, 8.f * s, 16.f * s * op, colWhite, 10, 0, side);
    }
  }
}

static void drawMulti(const UiModel &m, float t) {
  int idx[4];
  int n = 0;
  for (int i = 0; i < m.snap.count && n < 4; ++i) {
    if (agentIsActive(m.snap.agents[i])) idx[n++] = i;
  }
  if (n < 2) {
    drawResting(t);
    return;
  }

  useFont(SpaceGrotesk14w600);
  textL(10, 13, "Grok Build", colWhite);
  char hdr[16];
  snprintf(hdr, sizeof(hdr), "%d active", n);
  useFont(SpaceGrotesk12w500);
  textR(310, 13, hdr, colGrey);

  float centers[4];
  float radius = n >= 4 ? 24.f : 30.f;
  if (n == 2) {
    centers[0] = 100;
    centers[1] = 220;
  } else if (n == 3) {
    centers[0] = 55;
    centers[1] = 160;
    centers[2] = 265;
  } else {
    centers[0] = 42;
    centers[1] = 120;
    centers[2] = 200;
    centers[3] = 278;
  }

  float split = windowf(m.multiT, 0.30f, 1.05f, 30.f, 31.f);
  if (m.multiT > 1.05f) split = 1.f;
  if (split < 0.015f) {
    softGlow(160, 70, 36, colWhite, 25);
    drawAvatar(160, 70, 38, C(0xD6, 0xD8, 0xDE), 1, 1);
    for (int side = -1; side <= 1; side += 2) {
      drawEye(160 + side * 12, 69, 10, 24, colWhite, 10, 0, side);
    }
  } else {
    for (int i = 0; i < n; ++i) {
      const AgentView &a = m.snap.agents[idx[i]];
      UiScreen st = uiScreenFromRun(a.runStatus);
      if (st == UI_IDLE) st = UI_CREATING;
      float cx = 160.f + (centers[i] - 160.f) * split;
      float cy = 70.f - sinf(3.14159265f * split) * (i != n / 2 ? 8.f : 0.f);
      cy += 1.5f * sinf(2.f * 3.14159265f * (t / 4.f + i / (float)n)) * split;
      float r = radius + (1.f - split) * 8.f;
      canvas.fillCircle((int)cx, (int)cy, (int)(r + 2), colBg);
      drawMiniAvatar(st, cx, cy, r, t, i);
    }
  }

  float alpha = smooth((split - 0.78f) / 0.22f);
  if (alpha > 0.01f) {
    for (int i = 0; i < n; ++i) {
      const AgentView &a = m.snap.agents[idx[i]];
      UiScreen st = uiScreenFromRun(a.runStatus);
      if (st == UI_IDLE) st = UI_CREATING;
      uint16_t accent = accent565(accentFor(st));
      char l1[48], l2[48];
      splitAgentName(a.name, l1, sizeof(l1), l2, sizeof(l2));
      int maxW = n >= 4 ? 70 : 96;
      useFont(SpaceGrotesk13w500);
      while (canvas.textWidth(l1) > maxW && strlen(l1) > 3) l1[strlen(l1) - 1] = 0;
      textC((int)centers[i], 115, l1, mix(colBg, colWhite, alpha));
      const char *task = l2[0] ? l2 : (a.repo[0] ? a.repo : "");
      char taskBuf[40];
      strlcpy(taskBuf, task, sizeof(taskBuf));
      useFont(SpaceGrotesk12w500);
      while (canvas.textWidth(taskBuf) > maxW && strlen(taskBuf) > 3) taskBuf[strlen(taskBuf) - 1] = 0;
      textC((int)centers[i], 132, taskBuf, mix(colBg, colGrey, alpha));
      textC((int)centers[i], 154, runStatusShort(a.runStatus), mix(colBg, accent, alpha));
    }
  }
}

static void drawRateLimited(const UiModel &m, float t) {
  uint16_t accent = C(0xB5, 0xA6, 0xF5);
  float p = fmodf(t, 4.f) / 4.f;
  float loopT = fmodf(t, 4.f);
  float cx = 65;
  float cy = 85.f + sinf(2.f * 3.14159265f * p);
  softGlow(65, 85, 46, accent, 38);
  drawAvatar(cx, cy, 50, accent, 1, 1);
  float op = blink(loopT, 1.15f, 0.35f) * blink(loopT, 3.1f, 0.3f);

  float half = fmodf(t, 2.f);
  float progress, angle;
  if (half < 1.55f) {
    progress = half / 1.55f;
    angle = 0;
  } else {
    progress = 1;
    angle = 180.f * smooth((half - 1.55f) / 0.45f);
  }
  float lookY = -3.f + 4.f * progress;
  for (int side = -1; side <= 1; side += 2) {
    drawEye(cx + side * 16.f + 5.f, cy + lookY - 2.f, 13, 23.f * op, colWhite, 10, 0, side);
  }
  drawCurve(cx, cy, 3, 23, 12, 2, mix(colFace, accent, 0.85f), 2.8f);

  drawHourglass(156, 49, angle, progress, accent, 1.05f);
  useFont(SpaceGrotesk20w600);
  textL(139, 88, "Slowing down", colWhite);
  useFont(SpaceGrotesk14w500);
  char retry[24];
  snprintf(retry, sizeof(retry), "retry in %ds", m.retrySec > 0 ? m.retrySec : 0);
  textL(139, 115, retry, colGrey);
}

static void drawInvalidKey(float t) {
  uint16_t accent = C(0xE9, 0x9B, 0xB0);
  float p = fmodf(t, 4.f) / 4.f;
  float loopT = fmodf(t, 4.f);
  float cx = 65.f + 1.3f * sinf(2.f * 3.14159265f * p);
  float cy = 80.f + sinf(2.f * 3.14159265f * p * 2.f) * 0.8f;
  softGlow(65, 82, 46, accent, 38);
  drawAvatar(cx, cy, 49, accent, 1, 1);
  float op = blink(loopT, 2.2f, 0.28f);
  float glance = 2.f * sinf(2.f * 3.14159265f * p);
  for (int side = -1; side <= 1; side += 2) {
    drawEye(cx + side * 17.f + glance, cy - 15.f, 12, 20.f * op, colWhite, 0, -7.f * op, side);
    canvas.fillEllipse((int)(cx + side * 29), (int)(cy), 4, 2, mix(colFace, accent, 0.38f));
  }

  float squeeze = 1.5f * (0.5f + 0.5f * sinf(2.f * 3.14159265f * p));
  float lx = cx, ly = cy + 20.f;
  uint16_t metal = mix(colWhite, accent, 0.25f);
  drawArcCw(lx, ly - 12.f, 10.f, 180.f, 360.f, metal, 3.5f);
  canvas.drawWideLine(lx - 8.5f, ly - 12.f, lx - 8.5f, ly - 3.f, 1.7f, metal);
  canvas.drawWideLine(lx + 8.5f, ly - 12.f, lx + 8.5f, ly - 3.f, 1.7f, metal);

  uint16_t arm = mix(C(70, 53, 62), accent, 0.45f);
  for (int side = -1; side <= 1; side += 2) {
    float px = 0, py = 0;
    for (int i = 0; i <= 14; ++i) {
      float x, y;
      bezierPoint(cx + side * 44, cy + 7, cx + side * 51, cy + 35, cx + side * 34, cy + 43,
                  lx + side * (18.f - squeeze), ly + 8, i / 14.f, &x, &y);
      if (i) {
        canvas.drawWideLine(px, py, x, y, 5.f, colBg);
        canvas.drawWideLine(px, py, x, y, 3.2f, arm);
      }
      px = x;
      py = y;
    }
  }

  canvas.fillRoundRect((int)(lx - 18), (int)(ly - 5), 36, 28, 5, accent);
  canvas.drawRoundRect((int)(lx - 18), (int)(ly - 5), 36, 28, 5, colBg);
  canvas.fillCircle((int)lx, (int)(ly + 5), 3, C(42, 25, 33));
  canvas.drawWideLine(lx, ly + 6, lx, ly + 13, 1.5f, C(42, 25, 33));
  for (int side = -1; side <= 1; side += 2) {
    float hx = lx + side * (19.f - squeeze);
    canvas.fillCircle((int)hx, (int)(ly + 9), 6, mix(colFace, accent, 0.30f));
    canvas.drawCircle((int)hx, (int)(ly + 9), 6, accent);
  }

  useFont(SpaceGrotesk20w600);
  textL(136, 65, "Invalid API key", colWhite);
  useFont(SpaceGrotesk14w500);
  textL(136, 95, "Reconfigure via", colGrey);
  textL(136, 114, "USB or portal", colGrey);
}

static void drawNight(float t) {
  float p = fmodf(t, 4.f) / 4.f;
  float breath = (1.f - cosf(2.f * 3.14159265f * p)) * 0.5f;
  float cx = 160, cy = 94;
  float r = 46.f * (1.f + 0.018f * breath);
  uint16_t fill = mix(C(12, 12, 17), C(30, 30, 52), 0.32f + 0.04f * breath);
  uint16_t outline = mix(C(35, 35, 51), C(43, 43, 61), breath);

  const float stars[][3] = {{69, 61, 3}, {86, 112, 2}, {244, 108, 3}, {251, 48, 2}, {57, 91, 1.5f}};
  for (int i = 0; i < 5; ++i) {
    float pulse = 0.65f + 0.35f * sinf(2.f * 3.14159265f * (p + i * 0.21f));
    sparkle(stars[i][0], stars[i][1], stars[i][2], mix(colBg, C(65, 66, 94), pulse));
  }

  canvas.fillCircle((int)cx, (int)cy, (int)r, fill);
  canvas.drawCircle((int)cx, (int)cy, (int)r, outline);
  uint16_t eye = mix(C(65, 66, 94), C(76, 77, 106), breath);
  for (int side = -1; side <= 1; side += 2) {
    drawCurve(cx, cy + 5, side * 15, 0, 19, 6, eye, 3.3f);
  }
  drawCurve(cx, cy + 5, 0, 20, 8, 2, C(45, 45, 66), 2);

  float sway = 2.f * sinf(2.f * 3.14159265f * p);
  uint16_t cap = mix(C(43, 40, 76), C(49, 46, 85), breath);
  uint16_t capEdge = C(65, 60, 104);
  float xs[48], ys[48];
  int n = 0;
  auto addBez = [&](float a, float b, float c, float d, float e, float f, float g, float h) {
    for (int i = 0; i <= 12; ++i) {
      if (n > 0 && i == 0) continue;
      bezierPoint(a, b, c, d, e, f, g, h, i / 12.f, &xs[n], &ys[n]);
      n++;
    }
  };
  addBez(cx - 37, cy - 27, cx - 29, cy - 57, cx - 5, cy - 76, cx + 17, cy - 65);
  addBez(cx + 17, cy - 65, cx + 39, cy - 62, cx + 53, cy - 48, cx + 57 + sway, cy - 25);
  addBez(cx + 57 + sway, cy - 25, cx + 43, cy - 39, cx + 36, cy - 40, cx + 35, cy - 28);
  float midX = cx, midY = cy - 42;
  for (int i = 1; i < n; ++i) {
    canvas.fillTriangle((int)midX, (int)midY, (int)xs[i - 1], (int)ys[i - 1], (int)xs[i], (int)ys[i],
                        cap);
  }
  drawPolyLine(xs, ys, n, capEdge, 1.2f);
  canvas.drawWideLine(xs[0], ys[0], xs[n - 1], ys[n - 1], 0.6f, capEdge);

  float bx[16], by[16];
  for (int i = 0; i < 16; ++i) {
    bezierPoint(cx - 39, cy - 25, cx - 15, cy - 34, cx + 15, cy - 35, cx + 38, cy - 27, i / 15.f,
                &bx[i], &by[i]);
  }
  drawPolyLine(bx, by, 16, C(72, 67, 111), 7);
  canvas.fillCircle((int)(cx + 58 + sway), (int)(cy - 23), 5, C(78, 73, 116));
}

static void drawReaction(const UiModel &m) {
  uint16_t accent = C(0xB8, 0xC4, 0xDA);
  float t = m.reactionT;
  float cx = 160, cy = 84;
  float sx = 1, sy = 1;
  bool wink = m.reaction == REACT_WINK;
  bool hop = m.reaction == REACT_HOP;
  float winkAmt = wink ? windowf(t, 0.05f, 0.20f, 0.85f, 1.15f) : 0;
  float startled = hop ? windowf(t, 0.12f, 0.22f, 0.85f, 1.20f) : 0;

  if (hop && t < 0.20f) {
    float q = sinf(3.14159265f * t / 0.20f);
    sx += 0.10f * q;
    sy -= 0.12f * q;
    cy += 4.f * q;
  } else if (hop && t < 0.90f) {
    float q = (t - 0.20f) / 0.70f;
    cy -= 20.f * sinf(3.14159265f * q);
    sy += 0.09f * sinf(3.14159265f * q);
    sx -= 0.05f * sinf(3.14159265f * q);
  } else if (hop && t < 1.30f) {
    float q = sinf(3.14159265f * (t - 0.90f) / 0.40f);
    sx += 0.12f * q;
    sy -= 0.12f * q;
    cy += 5.f * q;
  }
  cx += 3.f * winkAmt;
  if (startled > 0.1f) accent = mix(accent, accent565(accentFor(UI_WAITING)), startled);

  float shadow = clampf(1.f + (cy - 84.f) / 30.f, 0.55f, 1.1f);
  canvas.fillEllipse(160, 141, (int)(30 * shadow), 3, C(25, 26, 30));
  softGlow(cx, cy, 44, accent, 32);
  drawAvatar(cx, cy, 48, accent, sx, sy);

  if (wink) {
    drawEye(cx - 16, cy - 3, 13, 29, colWhite, 10, 0, -1);
    if (winkAmt > 0.55f) {
      drawCurve(cx, cy, 16, 0, 22, -10, colWhite, 5);
    } else {
      drawEye(cx + 16, cy - 3, 13, 29 * (1.f - winkAmt), colWhite, 10, 0, 1);
    }
    drawCurve(cx, cy, 0, 23, 20, 7, accent, 3.2f);
    sparkle(226, 48, 7.f * winkAmt, colWhite);
    sparkle(239, 64, 3.5f * winkAmt, accent);
  } else if (hop) {
    for (int side = -1; side <= 1; side += 2) {
      canvas.fillCircle((int)(cx + side * 16), (int)(cy - 5), 10, colWhite);
      canvas.fillCircle((int)(cx + side * 16), (int)(cy - 5), 4, C(20, 21, 24));
    }
    canvas.fillEllipse((int)cx, (int)(cy + 20), 5, 7, accent);
    for (int side = -1; side <= 1; side += 2) {
      canvas.drawWideLine(cx + side * 59, cy - 26, cx + side * 69, cy - 34, 1.2f, accent);
      canvas.drawWideLine(cx + side * 63, cy - 9, cx + side * 75, cy - 10, 1.2f, accent);
    }
  }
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

  if (m.reaction != REACT_NONE) {
    drawReaction(m);
  } else switch (m.mode) {
    case MODE_BOOT:
      drawBoot(m.bootT);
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
      drawNoWifi(m, tSec);
      break;
    case MODE_BAD_KEY:
      drawInvalidKey(tSec);
      break;
    case MODE_UNREACHABLE:
      drawApiUnreachable(m, tSec);
      break;
    case MODE_RATE_LIMITED:
      drawRateLimited(m, tSec);
      break;
    case MODE_LIVE:
      if (m.overview) {
        drawOverview(m, tSec);
      } else if (m.nightIdle) {
        drawNight(tSec);
      } else if (m.multi) {
        drawMulti(m, tSec);
      } else if (m.focusIndex < 0 || m.snap.count == 0) {
        drawResting(tSec);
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
