#pragma once

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

namespace rcx {

inline void appendArc(std::string& out, double x1, double y1, double rx, double ry, double angle, bool large, bool sweep, double x2, double y2) {
  auto add = [&out](double x, double y) {
    char buffer[64];
    std::snprintf(buffer, sizeof buffer, " %g %g", x, y);
    out += buffer;
  };
  if (x1 == x2 && y1 == y2) return;
  rx = std::fabs(rx);
  ry = std::fabs(ry);
  if (rx == 0 || ry == 0) {
    out += " L";
    add(x2, y2);
    return;
  }
  const double pi = 3.14159265358979323846;
  double phi = angle * pi / 180, c = std::cos(phi), s = std::sin(phi);
  double dx = (x1 - x2) / 2, dy = (y1 - y2) / 2;
  double px = c * dx + s * dy, py = -s * dx + c * dy;
  double scale = px * px / (rx * rx) + py * py / (ry * ry);
  if (scale > 1) {
    rx *= std::sqrt(scale);
    ry *= std::sqrt(scale);
  }
  double num = rx * rx * ry * ry - rx * rx * py * py - ry * ry * px * px;
  double den = rx * rx * py * py + ry * ry * px * px;
  double k = std::sqrt(std::max(0.0, num / den)) * (large == sweep ? -1 : 1);
  double qx = k * rx * py / ry, qy = -k * ry * px / rx;
  double cx = c * qx - s * qy + (x1 + x2) / 2, cy = s * qx + c * qy + (y1 + y2) / 2;
  double start = std::atan2((py - qy) / ry, (px - qx) / rx);
  double delta = std::atan2((-py - qy) / ry, (-px - qx) / rx) - start;
  if (sweep && delta < 0) delta += 2 * pi;
  if (!sweep && delta > 0) delta -= 2 * pi;
  int parts = std::max(1, static_cast<int>(std::ceil(std::fabs(delta) / (pi / 2) - 1e-9)));
  double step = delta / parts, handle = 4.0 / 3 * std::tan(step / 4);
  auto point = [&](double u, double v) { add(cx + c * rx * u - s * ry * v, cy + s * rx * u + c * ry * v); };
  for (int i = 0; i < parts; i++) {
    double a = start + i * step, b = a + step;
    out += " C";
    point(std::cos(a) - handle * std::sin(a), std::sin(a) + handle * std::cos(a));
    point(std::cos(b) + handle * std::sin(b), std::sin(b) - handle * std::cos(b));
    point(std::cos(b), std::sin(b));
  }
}

inline std::string normalizePathClip(const std::string& value) {
  size_t quote = value.find_first_of("\"'");
  if (quote == std::string::npos) return value;
  size_t end = value.find(value[quote], quote + 1);
  if (end == std::string::npos) return value;
  std::string out = value.substr(0, quote).find("evenodd") == std::string::npos ? "path(nonzero" : "path(evenodd";
  std::string data = value.substr(quote + 1, end - quote - 1);

  const char* p = data.c_str();
  auto skip = [&p] {
    while (*p == ',' || std::isspace(static_cast<unsigned char>(*p))) p++;
  };
  auto number = [&](double& n) {
    skip();
    char* next = nullptr;
    n = std::strtod(p, &next);
    if (next == p || !std::isfinite(n)) return false;
    p = next;
    return true;
  };
  auto flag = [&](bool& f) {
    skip();
    if (*p != '0' && *p != '1') return false;
    f = *p++ == '1';
    return true;
  };
  auto emit = [&out](char name, std::initializer_list<double> values) {
    out += ' ';
    out += name;
    for (double n : values) {
      char buffer[32];
      std::snprintf(buffer, sizeof buffer, " %g", n);
      out += buffer;
    }
  };

  double x = 0, y = 0, startX = 0, startY = 0, cubicX = 0, cubicY = 0, quadX = 0, quadY = 0;
  char command = 0, previous = 0;
  while (true) {
    skip();
    if (!*p) break;
    if (std::isalpha(static_cast<unsigned char>(*p))) command = *p++;
    else if (command == 'M') command = 'L';
    else if (command == 'm') command = 'l';
    else if (!command || command == 'z' || command == 'Z') break;
    char kind = static_cast<char>(std::toupper(static_cast<unsigned char>(command)));
    if (!previous && kind != 'M') break;
    double ox = std::islower(static_cast<unsigned char>(command)) ? x : 0;
    double oy = std::islower(static_cast<unsigned char>(command)) ? y : 0;
    double a, b, c, d, e, f;
    if (kind == 'Z') {
      out += " Z";
      x = startX;
      y = startY;
    } else if (kind == 'M' || kind == 'L') {
      if (!number(a) || !number(b)) break;
      x = ox + a;
      y = oy + b;
      if (kind == 'M') {
        startX = x;
        startY = y;
      }
      emit(kind, {x, y});
    } else if (kind == 'H' || kind == 'V') {
      if (!number(a)) break;
      if (kind == 'H') x = ox + a;
      else y = oy + a;
      emit('L', {x, y});
    } else if (kind == 'C' || kind == 'S') {
      double firstX = previous == 'C' || previous == 'S' ? 2 * x - cubicX : x;
      double firstY = previous == 'C' || previous == 'S' ? 2 * y - cubicY : y;
      if (kind == 'C') {
        if (!number(a) || !number(b)) break;
        firstX = ox + a;
        firstY = oy + b;
      }
      if (!number(c) || !number(d) || !number(e) || !number(f)) break;
      cubicX = ox + c;
      cubicY = oy + d;
      x = ox + e;
      y = oy + f;
      emit('C', {firstX, firstY, cubicX, cubicY, x, y});
    } else if (kind == 'Q' || kind == 'T') {
      double controlX = previous == 'Q' || previous == 'T' ? 2 * x - quadX : x;
      double controlY = previous == 'Q' || previous == 'T' ? 2 * y - quadY : y;
      if (kind == 'Q') {
        if (!number(a) || !number(b)) break;
        controlX = ox + a;
        controlY = oy + b;
      }
      if (!number(e) || !number(f)) break;
      double toX = ox + e, toY = oy + f;
      emit('C', {x + 2 * (controlX - x) / 3, y + 2 * (controlY - y) / 3, toX + 2 * (controlX - toX) / 3, toY + 2 * (controlY - toY) / 3, toX, toY});
      quadX = controlX;
      quadY = controlY;
      x = toX;
      y = toY;
    } else if (kind == 'A') {
      bool large, sweep;
      if (!number(a) || !number(b) || !number(c) || !flag(large) || !flag(sweep) || !number(e) || !number(f)) break;
      appendArc(out, x, y, a, b, c, large, sweep, ox + e, oy + f);
      x = ox + e;
      y = oy + f;
    } else {
      break;
    }
    previous = kind;
  }
  return out + ")";
}

}
