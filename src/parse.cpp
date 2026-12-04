// parse.cpp - read ASCII DXF text into segments, circles, and parse findings.
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <initializer_list>
#include <map>
#include <utility>

#include "dxfaudit.h"

namespace dxa {
namespace {

constexpr double kDirTol = 1e-6;     // tolerance for unit extrusion vectors
constexpr double kBulgeTol = 1e-9;   // a smaller bulge is a straight line
constexpr int kMaxDepth = 8;         // deepest INSERT nesting that is expanded
constexpr long kMaxExpanded = 100000;  // most block entities expanded in one file

using Pair = std::pair<int, std::string>;

struct Rec {
  std::string type;
  std::vector<Pair> g;
};

struct Vertex {
  Vec p;
  double bulge = 0;
};

struct Block {
  Vec base;
  std::vector<Rec> recs;
};

// Affine map p' = (a x + b y + tx, c x + d y + ty). identity: no map at all.
struct Xform {
  double a = 1, b = 0, c = 0, d = 1, tx = 0, ty = 0;
  bool identity = true;
  Vec apply(Vec p) const { return Vec{a * p.x + b * p.y + tx, c * p.x + d * p.y + ty}; }
  Vec linear(Vec p) const { return Vec{a * p.x + b * p.y, c * p.x + d * p.y}; }
};

// The map "outer after inner".
Xform compose(const Xform& o, const Xform& i) {
  Xform x;
  x.a = o.a * i.a + o.b * i.c;
  x.b = o.a * i.b + o.b * i.d;
  x.c = o.c * i.a + o.d * i.c;
  x.d = o.c * i.b + o.d * i.d;
  Vec t = o.apply(Vec{i.tx, i.ty});
  x.tx = t.x;
  x.ty = t.y;
  x.identity = o.identity && i.identity;
  return x;
}

// True when the map keeps circles as circles (rotation, uniform scale, mirror).
bool similar(const Xform& x, double& scale, bool& mirror) {
  double s1 = x.a * x.a + x.c * x.c, s2 = x.b * x.b + x.d * x.d;
  double big = std::fmax(s1, s2);
  if (!(big > 0)) return false;
  if (std::fabs(s1 - s2) > 1e-9 * big || std::fabs(x.a * x.b + x.c * x.d) > 1e-9 * big) return false;
  scale = std::sqrt(s1);
  mirror = x.a * x.d - x.b * x.c < 0;
  return true;
}

std::string trim(const std::string& s) {
  const char* ws = " \t\r\n";
  size_t a = s.find_first_not_of(ws);
  if (a == std::string::npos) return "";
  return s.substr(a, s.find_last_not_of(ws) - a + 1);
}

std::string upper(std::string s) {
  for (char& c : s) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
  return s;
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

Drawing fail(Drawing d) {
  d.ok = false;
  d.segments.clear();
  d.circles.clear();
  d.findings.clear();
  add_finding(d, "DXF001", true, 0, "not an ASCII DXF file", Vec{});
  return d;
}

struct LeftOut {
  std::string key, name;
  int count;
};

// Turns entity records into geometry. Block entities go through the INSERT map.
class Reader {
 public:
  Reader(Drawing* d, const Options* opt, const std::map<std::string, Block>* blocks)
      : d_(d), opt_(opt), blocks_(blocks) {}

  void entity(const std::vector<Rec>& recs, size_t k, int ent, const Xform& x, const std::string& parent_layer,
              int depth);

  // LAY001: one warning for each left-out layer.
  void finish() {
    for (const LeftOut& l : left_)
      add_finding(*d_, "LAY001", false, 0,
                  "layer " + l.name + ": " + std::to_string(l.count) + " entity(s) left out", Vec{});
  }

 private:
  bool keep_layer(const std::string& layer);
  void note(const char* rule, bool error, int ent, const std::string& msg, const Xform& x, Vec local) {
    add_finding(*d_, rule, error, ent, msg, x.apply(local));
  }
  void emit(Segment s, const Xform& x, int ent);
  void poly(const std::vector<Vertex>& v, bool closed, int ent, const Xform& x);
  void ellipse(const Rec& r, int ent, const Xform& x, bool flip);
  void spline(const Rec& r, int ent, const Xform& x);
  void insert(const Rec& r, int ent, const Xform& x, const std::string& layer, int depth, bool mirror);

  Drawing* d_;
  const Options* opt_;
  const std::map<std::string, Block>* blocks_;
  std::vector<LeftOut> left_;
  long expanded_ = 0;
  bool stop_ = false;
};

// Layer names compare without case. --ignore-layers wins over --layers.
bool Reader::keep_layer(const std::string& layer) {
  std::string name = layer.empty() ? "0" : layer;
  std::string key = upper(name);
  bool listed = opt_->layers.empty();
  for (const std::string& l : opt_->layers)
    if (upper(l) == key) listed = true;
  bool ignored = false;
  for (const std::string& l : opt_->ignore_layers)
    if (upper(l) == key) ignored = true;
  if (listed && !ignored) return true;
  for (LeftOut& l : left_) {
    if (l.key == key) {
      ++l.count;
      return false;
    }
  }
  left_.push_back(LeftOut{key, name, 1});
  return false;
}

// Map a line or arc piece to world coordinates and keep it.
void Reader::emit(Segment s, const Xform& x, int ent) {
  if (!x.identity) {
    if (s.kind == Segment::Arc) {
      double scale = 1;
      bool mirror = false;
      if (!similar(x, scale, mirror)) {
        note("BLK002", true, ent, "non-uniform INSERT scale on an arc; arc skipped", x, s.center);
        return;
      }
      s.center = x.apply(s.center);
      s.radius *= scale;
      if (mirror) s.sweep = -s.sweep;
    }
    s.p0 = x.apply(s.p0);
    s.p1 = x.apply(s.p1);
    if (s.length() < opt_->tol) {
      add_finding(*d_, "GEO003", true, ent, "zero length after INSERT scale (length " + fmt(s.length()) + ")", s.p0);
      return;
    }
  }
  s.entity = ent;
  d_->segments.push_back(s);
}

// Turn polyline vertices into line and bulge-arc segments.
void Reader::poly(const std::vector<Vertex>& v, bool closed, int ent, const Xform& x) {
  size_t n = v.size();
  size_t count = closed ? n : (n > 0 ? n - 1 : 0);
  for (size_t i = 0; i < count; ++i) {
    Vec a = v[i].p, b = v[(i + 1) % n].p;
    double len = dist(a, b);
    if (len < opt_->tol) {
      note("GEO003", true, ent, "zero-length polyline segment (length " + fmt(len) + ")", x, a);
      continue;
    }
    if (std::fabs(v[i].bulge) < kBulgeTol) {
      Segment s;
      s.p0 = a;
      s.p1 = b;
      emit(s, x, ent);
    } else {
      emit(make_bulge(a, b, v[i].bulge, ent), x, ent);
    }
  }
}

// ELLIPSE: center and major axis are world points; the extrusion sign sets the minor axis side.
void Reader::ellipse(const Rec& r, int ent, const Xform& x, bool flip) {
  Vec c{num(r, 10, 0), num(r, 20, 0)};
  Vec mj{num(r, 11, 0), num(r, 21, 0)};
  double ratio = num(r, 40, 1), t0 = num(r, 41, 0), t1 = num(r, 42, 2.0 * kPi);
  if (!std::isfinite(mj.x) || !std::isfinite(mj.y) || !std::isfinite(t0) || !std::isfinite(t1) || !(ratio > 0)) {
    note("GEO006", false, ent, "bad ellipse data; ELLIPSE is not measured, cut length is too low", x, c);
    return;
  }
  double major = std::hypot(mj.x, mj.y);
  if (major < opt_->tol) {
    note("GEO003", true, ent, "ELLIPSE major axis " + fmt(major) + " is below tolerance", x, c);
    return;
  }
  Vec mn{-mj.y * ratio, mj.x * ratio};  // perp(major) * ratio
  if (flip) mn = Vec{-mn.x, -mn.y};
  // Sweep in (0, 2 pi]; a sweep below 1e-9 rad is a full turn.
  double sw = std::fmod(t1 - t0, 2.0 * kPi);
  if (sw < 0) sw += 2.0 * kPi;
  if (sw <= 1e-9) sw += 2.0 * kPi;
  Segment s = make_ellipse(x.apply(c), x.linear(mj), x.linear(mn), t0, sw, ent);
  if (s.length() < opt_->tol) {
    note("GEO003", true, ent, "zero-length ellipse (length " + fmt(s.length()) + ")", x, c);
    return;
  }
  d_->segments.push_back(s);
}

// SPLINE: 71 degree, 72 knot count, 73 control point count, 40 knots, 41 weights, 10/20 control points.
void Reader::spline(const Rec& r, int ent, const Xform& x) {
  int degree = 0, nk = -1, nc = -1;
  to_int(str(r, 71), degree);
  to_int(str(r, 72), nk);
  to_int(str(r, 73), nc);
  std::vector<double> knots, weights;
  std::vector<Vec> ctrl;
  bool fit = false;
  for (const Pair& p : r.g) {
    if (p.first == 40) {
      knots.push_back(to_num(p.second));
    } else if (p.first == 41) {
      weights.push_back(to_num(p.second));
    } else if (p.first == 10) {
      ctrl.push_back(Vec{to_num(p.second), 0});
    } else if (p.first == 20 && !ctrl.empty()) {
      ctrl.back().y = to_num(p.second);
    } else if (p.first == 11) {
      fit = true;
    }
  }
  Vec at{num(r, 10, num(r, 11, 0)), num(r, 20, num(r, 21, 0))};
  if (ctrl.empty() && fit) {
    note("GEO006", false, ent, "fit-point spline is not measured; cut length is too low", x, at);
    return;
  }
  for (Vec& p : ctrl) p = x.apply(p);  // a B-spline maps point by point under an affine map
  Segment s;
  if (nk != static_cast<int>(knots.size()) || nc != static_cast<int>(ctrl.size()) ||
      !make_spline(degree, knots, ctrl, weights, ent, s)) {
    note("GEO006", false, ent, "bad spline data; SPLINE is not measured, cut length is too low", x, at);
    return;
  }
  if (s.length() < opt_->tol) {
    add_finding(*d_, "GEO003", true, ent, "zero-length spline (length " + fmt(s.length()) + ")", s.p0);
    return;
  }
  d_->segments.push_back(s);
}

// INSERT maps a block point p to insert + R(rotation) * (S * (p - base)).
void Reader::insert(const Rec& r, int ent, const Xform& x, const std::string& layer, int depth, bool mirror) {
  if (stop_) return;
  std::string name = str(r, 2);
  Vec at{num(r, 10, 0), num(r, 20, 0)};
  Vec at_ocs{mirror ? -at.x : at.x, at.y};
  if (depth + 1 > kMaxDepth) {
    note("BLK001", true, ent,
         "block nesting is deeper than " + std::to_string(kMaxDepth) + " levels at block " + name + "; not expanded",
         x, at_ocs);
    return;
  }
  auto it = blocks_->find(upper(name));
  if (it == blocks_->end()) {
    note("BLK003", true, ent, "block " + name + " is not defined", x, at_ocs);
    return;
  }
  double sx = num(r, 41, 1), sy = num(r, 42, 1), rot = num(r, 50, 0) * kPi / 180.0;
  double cs = std::cos(rot), sn = std::sin(rot);
  Vec base = it->second.base;
  Xform l;
  l.a = cs * sx;
  l.b = -sn * sy;
  l.c = sn * sx;
  l.d = cs * sy;
  l.tx = at.x - (l.a * base.x + l.b * base.y);
  l.ty = at.y - (l.c * base.x + l.d * base.y);
  l.identity = false;
  if (mirror) {  // extrusion (0,0,-1): the insert point and the block are in the OCS
    Xform m;
    m.a = -1;
    m.identity = false;
    l = compose(m, l);
  }
  Xform full = compose(x, l);
  const std::vector<Rec>& recs = it->second.recs;
  for (size_t k = 0; k < recs.size(); ++k) {
    if (recs[k].type == "VERTEX" || recs[k].type == "SEQEND") continue;
    if (++expanded_ > kMaxExpanded) {
      stop_ = true;
      note("BLK001", true, ent, "block expansion stopped after " + std::to_string(kMaxExpanded) + " entities", x,
           at_ocs);
      return;
    }
    entity(recs, k, ent, full, layer, depth + 1);
    if (stop_) return;
  }
}

void Reader::entity(const std::vector<Rec>& recs, size_t k, int ent, const Xform& x, const std::string& parent_layer,
                    int depth) {
  const Rec& r = recs[k];
  double tol = opt_->tol;
  std::string layer = str(r, 8);
  if (depth > 0 && (layer.empty() || layer == "0")) layer = parent_layer;  // layer 0 in a block takes the INSERT layer
  if (!keep_layer(layer)) return;
  Vec at{num(r, 10, 0), num(r, 20, 0)};

  bool curve = is_one_of(r.type, {"SPLINE", "ELLIPSE"});
  if (curve && !opt_->measure_curves) {
    note("GEO006", false, ent, r.type + " is not measured; cut length is too low", x, at);
    return;
  }
  bool expand = r.type == "INSERT" && opt_->expand_blocks;
  if (!expand && is_one_of(r.type, {"TEXT", "MTEXT", "DIMENSION", "INSERT", "HATCH", "POINT"})) {
    note("GEO007", false, ent, r.type + " is not part of the cut profile", x, at);
    return;
  }
  if (!curve && !expand && !is_one_of(r.type, {"LINE", "ARC", "CIRCLE", "LWPOLYLINE", "POLYLINE"})) return;

  double ex = num(r, 210, 0), ey = num(r, 220, 0), ez = num(r, 230, 1);
  bool flat = std::fabs(ex) < kDirTol && std::fabs(ey) < kDirTol;
  if (!flat || (std::fabs(ez - 1) >= kDirTol && std::fabs(ez + 1) >= kDirTol)) {
    note("GEO009", true, ent,
         "extrusion (" + fmt(ex) + ", " + fmt(ey) + ", " + fmt(ez) + ") is not (0,0,1) or (0,0,-1); entity skipped",
         x, at);
    return;
  }
  if (expand) {
    insert(r, ent, x, layer, depth, ez < 0);
    return;
  }
  if (r.type == "ELLIPSE") {
    ellipse(r, ent, x, ez < 0);
    return;
  }
  if (r.type == "SPLINE") {
    spline(r, ent, x);
    return;
  }
  // Extrusion (0,0,-1) mirrors X in the OCS. LINE points are world coordinates.
  double m = (ez < 0 && r.type != "LINE") ? -1.0 : 1.0;

  if (r.type == "LINE") {
    Segment s;
    s.p0 = at;
    s.p1 = Vec{num(r, 11, 0), num(r, 21, 0)};
    if (s.length() < tol)
      note("GEO003", true, ent, "zero-length line (length " + fmt(s.length()) + ")", x, at);
    else
      emit(s, x, ent);
  } else if (r.type == "ARC" || r.type == "CIRCLE") {
    Vec c{m * at.x, at.y};
    double rad = num(r, 40, 0);
    if (rad < tol) {
      note("GEO003", true, ent, r.type + " radius " + fmt(rad) + " is below tolerance", x, c);
      return;
    }
    if (r.type == "CIRCLE") {
      Circle ci;
      ci.center = c;
      ci.radius = rad;
      ci.entity = ent;
      if (!x.identity) {
        double scale = 1;
        bool mirror = false;
        if (!similar(x, scale, mirror)) {
          note("BLK002", true, ent, "non-uniform INSERT scale on a circle; circle skipped", x, c);
          return;
        }
        ci.center = x.apply(c);
        ci.radius = rad * scale;
        if (ci.radius < tol) {
          add_finding(*d_, "GEO003", true, ent,
                      "CIRCLE radius " + fmt(ci.radius) + " is below tolerance after INSERT scale", ci.center);
          return;
        }
      }
      d_->circles.push_back(ci);
      return;
    }
    double sa = num(r, 50, 0), ea = num(r, 51, 0);
    if (m < 0) {
      double ns = 180.0 - ea;
      ea = 180.0 - sa;
      sa = ns;
    }
    Segment a = make_arc(c, rad, sa, ea, ent);
    if (a.length() < tol)
      note("GEO003", true, ent, "zero-length arc (length " + fmt(a.length()) + ")", x, a.p0);
    else
      emit(a, x, ent);
  } else {
    int flags = 0;
    to_int(str(r, 70), flags);
    std::vector<Vertex> v;
    if (r.type == "LWPOLYLINE") {
      for (const Pair& p : r.g) {
        if (p.first == 10) {
          Vertex vx;
          vx.p.x = m * to_num(p.second);
          v.push_back(vx);
        } else if (p.first == 20 && !v.empty()) {
          v.back().p.y = to_num(p.second);
        } else if (p.first == 42 && !v.empty()) {
          v.back().bulge = m * to_num(p.second);
        }
      }
    } else {
      for (size_t j = k + 1; j < recs.size() && recs[j].type == "VERTEX"; ++j) {
        Vertex vx;
        vx.p = Vec{m * num(recs[j], 10, 0), num(recs[j], 20, 0)};
        vx.bulge = m * num(recs[j], 42, 0);
        v.push_back(vx);
      }
    }
    poly(v, (flags & 1) != 0, ent, x);
  }
}

}  // namespace

Drawing parse_dxf(const std::string& text, double tol) {
  Options opt;
  opt.tol = tol;
  return parse_dxf(text, opt);
}

Drawing parse_dxf(const std::string& text, const Options& opt) {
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

  // Walk the sections. Keep $INSUNITS, the BLOCKS records, and the ENTITIES records.
  bool has_section = false;
  std::string section;
  std::vector<Rec> recs, brecs;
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
    } else if (section == "ENTITIES" || section == "BLOCKS") {
      std::vector<Rec>& out = section == "ENTITIES" ? recs : brecs;
      if (code == 0)
        out.push_back(Rec{v, {}});
      else if (!out.empty())
        out.back().g.push_back(pairs[i]);
    }
  }
  if (!has_section) return fail(d);

  // Blocks by upper-case name: base point (10/20) and the entities up to ENDBLK.
  std::map<std::string, Block> blocks;
  Block* cur = nullptr;
  for (const Rec& r : brecs) {
    if (r.type == "BLOCK") {
      cur = &blocks[upper(str(r, 2))];
      *cur = Block{};
      cur->base = Vec{num(r, 10, 0), num(r, 20, 0)};
    } else if (r.type == "ENDBLK") {
      cur = nullptr;
    } else if (cur) {
      cur->recs.push_back(r);
    }
  }

  Reader reader(&d, &opt, &blocks);
  for (size_t k = 0; k < recs.size(); ++k) {
    const Rec& r = recs[k];
    if (r.type == "VERTEX" || r.type == "SEQEND") continue;  // read with their POLYLINE
    Entity e;
    e.type = r.type;
    e.handle = str(r, 5);
    e.layer = str(r, 8);
    d.entities.push_back(e);
    reader.entity(recs, k, static_cast<int>(d.entities.size()), Xform{}, "0", 0);
  }
  reader.finish();
  return d;
}

}  // namespace dxa
