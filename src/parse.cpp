// parse.cpp - read ASCII DXF text into segments, circles, and parse findings.
#include <cmath>
#include <cstdlib>
#include <initializer_list>
#include <utility>

#include "dxfaudit.h"

namespace dxa {
namespace {

constexpr double kDirTol = 1e-6;    // tolerance for unit extrusion vectors
constexpr double kBulgeTol = 1e-9;  // a smaller bulge is a straight line

using Pair = std::pair<int, std::string>;

struct Rec {
  std::string type;
  std::vector<Pair> g;
};

struct Vertex {
  Vec p;
  double bulge = 0;
};

std::string trim(const std::string& s) {
  const char* ws = " \t\r\n";
  size_t a = s.find_first_not_of(ws);
  if (a == std::string::npos) return "";
  return s.substr(a, s.find_last_not_of(ws) - a + 1);
}

bool to_int(const std::string& s, int& v) {
  if (s.empty()) return false;
  char* end = nullptr;
  long n = std::strtol(s.c_str(), &end, 10);
  if (*end != '\0') return false;
  v = static_cast<int>(n);
  return true;
}

double to_num(const std::string& s) { return std::strtod(s.c_str(), nullptr); }

std::string str(const Rec& r, int code) {
  for (const Pair& p : r.g)
    if (p.first == code) return p.second;
  return "";
}

double num(const Rec& r, int code, double def) {
  for (const Pair& p : r.g)
    if (p.first == code) return to_num(p.second);
  return def;
}

bool is_one_of(const std::string& s, std::initializer_list<const char*> list) {
  for (const char* x : list)
    if (s == x) return true;
  return false;
}

void add_finding(Drawing& d, const char* rule, bool error, int ent, const std::string& msg, Vec at) {
  Finding f;
  f.rule = rule;
  f.error = error;
  f.entity = ent;
  f.message = msg;
  f.x = at.x;
  f.y = at.y;
  d.findings.push_back(f);
}

// Turn polyline vertices into line and bulge-arc segments.
void add_poly(Drawing& d, const std::vector<Vertex>& v, bool closed, int ent, double tol) {
  size_t n = v.size();
  size_t count = closed ? n : (n > 0 ? n - 1 : 0);
  for (size_t i = 0; i < count; ++i) {
    Vec a = v[i].p, b = v[(i + 1) % n].p;
    double len = dist(a, b);
    if (len < tol) {
      add_finding(d, "GEO003", true, ent, "zero-length polyline segment (length " + fmt(len) + ")", a);
      continue;
    }
    if (std::fabs(v[i].bulge) < kBulgeTol) {
      Segment s;
      s.p0 = a;
      s.p1 = b;
      s.entity = ent;
      d.segments.push_back(s);
    } else {
      d.segments.push_back(make_bulge(a, b, v[i].bulge, ent));
    }
  }
}

Drawing fail(Drawing d) {
  d.ok = false;
  d.segments.clear();
  d.circles.clear();
  d.findings.clear();
  add_finding(d, "DXF001", true, 0, "not an ASCII DXF file", Vec{});
  return d;
}

}  // namespace

Drawing parse_dxf(const std::string& text, double tol) {
  Drawing d;

  // Split into trimmed lines; accept \r\n and \n.
  std::vector<std::string> lines;
  size_t start = 0;
  while (start <= text.size()) {
    size_t nl = text.find('\n', start);
    if (nl == std::string::npos) nl = text.size();
    lines.push_back(trim(text.substr(start, nl - start)));
    start = nl + 1;
  }
  while (!lines.empty() && lines.back().empty()) lines.pop_back();
  if (lines.empty() || lines.size() % 2 != 0) return fail(d);

  std::vector<Pair> pairs;
  for (size_t i = 0; i < lines.size(); i += 2) {
    int code = 0;
    if (!to_int(lines[i], code)) return fail(d);
    pairs.emplace_back(code, lines[i + 1]);
  }

  // Walk the sections. Keep $INSUNITS and the ENTITIES records.
  bool has_section = false;
  std::string section;
  std::vector<Rec> recs;
  for (size_t i = 0; i < pairs.size(); ++i) {
    int code = pairs[i].first;
    const std::string& v = pairs[i].second;
    if (code == 0 && v == "SECTION") {
      has_section = true;
      section.clear();
      if (i + 1 < pairs.size() && pairs[i + 1].first == 2) section = pairs[++i].second;
      continue;
    }
    if (code == 0 && v == "ENDSEC") {
      section.clear();
      continue;
    }
    if (section == "HEADER" && code == 9 && v == "$INSUNITS") {
      for (size_t j = i + 1; j < pairs.size() && pairs[j].first != 9 && pairs[j].first != 0; ++j)
        if (pairs[j].first == 70 && !to_int(pairs[j].second, d.units)) d.units = 0;
    } else if (section == "ENTITIES") {
      if (code == 0)
        recs.push_back(Rec{v, {}});
      else if (!recs.empty())
        recs.back().g.push_back(pairs[i]);
    }
  }
  if (!has_section) return fail(d);

  for (size_t k = 0; k < recs.size(); ++k) {
    const Rec& r = recs[k];
    if (r.type == "VERTEX" || r.type == "SEQEND") continue;  // read with their POLYLINE
    Entity e;
    e.type = r.type;
    e.handle = str(r, 5);
    e.layer = str(r, 8);
    d.entities.push_back(e);
    int ent = static_cast<int>(d.entities.size());
    Vec at{num(r, 10, 0), num(r, 20, 0)};

    if (is_one_of(r.type, {"SPLINE", "ELLIPSE"})) {
      add_finding(d, "GEO006", false, ent, r.type + " is not measured; cut length is too low", at);
      continue;
    }
    if (is_one_of(r.type, {"TEXT", "MTEXT", "DIMENSION", "INSERT", "HATCH", "POINT"})) {
      add_finding(d, "GEO007", false, ent, r.type + " is not part of the cut profile", at);
      continue;
    }
    if (!is_one_of(r.type, {"LINE", "ARC", "CIRCLE", "LWPOLYLINE", "POLYLINE"})) continue;

    double ex = num(r, 210, 0), ey = num(r, 220, 0), ez = num(r, 230, 1);
    bool flat = std::fabs(ex) < kDirTol && std::fabs(ey) < kDirTol;
    if (!flat || (std::fabs(ez - 1) >= kDirTol && std::fabs(ez + 1) >= kDirTol)) {
      add_finding(d, "GEO009", true, ent,
                  "extrusion (" + fmt(ex) + ", " + fmt(ey) + ", " + fmt(ez) +
                      ") is not (0,0,1) or (0,0,-1); entity skipped",
                  at);
      continue;
    }
    // Extrusion (0,0,-1) mirrors X in the OCS. LINE points are world coordinates.
    double m = (ez < 0 && r.type != "LINE") ? -1.0 : 1.0;

    if (r.type == "LINE") {
      Segment s;
      s.p0 = at;
      s.p1 = Vec{num(r, 11, 0), num(r, 21, 0)};
      s.entity = ent;
      if (s.length() < tol)
        add_finding(d, "GEO003", true, ent, "zero-length line (length " + fmt(s.length()) + ")", at);
      else
        d.segments.push_back(s);
    } else if (r.type == "ARC" || r.type == "CIRCLE") {
      Vec c{m * at.x, at.y};
      double rad = num(r, 40, 0);
      if (rad < tol) {
        add_finding(d, "GEO003", true, ent, r.type + " radius " + fmt(rad) + " is below tolerance", c);
        continue;
      }
      if (r.type == "CIRCLE") {
        Circle ci;
        ci.center = c;
        ci.radius = rad;
        ci.entity = ent;
        d.circles.push_back(ci);
        continue;
      }
      double sa = num(r, 50, 0), ea = num(r, 51, 0);
      if (m < 0) {
        double ns = 180.0 - ea;
        ea = 180.0 - sa;
        sa = ns;
      }
      Segment a = make_arc(c, rad, sa, ea, ent);
      if (a.length() < tol)
        add_finding(d, "GEO003", true, ent, "zero-length arc (length " + fmt(a.length()) + ")", a.p0);
      else
        d.segments.push_back(a);
    } else {
      int flags = 0;
      to_int(str(r, 70), flags);
      std::vector<Vertex> v;
      if (r.type == "LWPOLYLINE") {
        for (const Pair& p : r.g) {
          if (p.first == 10) {
            Vertex x;
            x.p.x = m * to_num(p.second);
            v.push_back(x);
          } else if (p.first == 20 && !v.empty()) {
            v.back().p.y = to_num(p.second);
          } else if (p.first == 42 && !v.empty()) {
            v.back().bulge = m * to_num(p.second);
          }
        }
      } else {
        for (size_t j = k + 1; j < recs.size() && recs[j].type == "VERTEX"; ++j) {
          Vertex x;
          x.p = Vec{m * num(recs[j], 10, 0), num(recs[j], 20, 0)};
          x.bulge = m * num(recs[j], 42, 0);
          v.push_back(x);
        }
      }
      add_poly(d, v, (flags & 1) != 0, ent, tol);
    }
  }
  return d;
}

}  // namespace dxa
