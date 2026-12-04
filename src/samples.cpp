// samples.cpp - DXF writer and the built-in synthetic sample files.
#include <cmath>
#include <cstdio>

#include "dxfaudit.h"

namespace dxa {

DxfWriter::DxfWriter(int units) : units_(units) {}

void DxfWriter::pair(int code, const std::string& value) {
  std::ostringstream& o = in_block_ ? blocks_ : body_;
  o << code << '\n' << value << '\n';
}

void DxfWriter::num(int code, double v) {
  char buf[64];
  std::snprintf(buf, sizeof buf, "%.12g", v);
  pair(code, buf);
}

void DxfWriter::begin(const std::string& type) {
  char handle[16];
  std::snprintf(handle, sizeof handle, "%X", static_cast<unsigned>(next_handle_++));
  pair(0, type);
  pair(5, handle);
  pair(8, layer_);
  if (has_ext_) {
    num(210, ext_[0]);
    num(220, ext_[1]);
    num(230, ext_[2]);
    has_ext_ = false;
  }
}

void DxfWriter::extrusion(double x, double y, double z) {
  ext_[0] = x;
  ext_[1] = y;
  ext_[2] = z;
  has_ext_ = true;
}

void DxfWriter::layer(const std::string& name) { layer_ = name; }

void DxfWriter::begin_block(const std::string& name, Vec base) {
  in_block_ = true;
  pair(0, "BLOCK");
  pair(8, "0");
  pair(2, name);
  pair(70, "0");
  num(10, base.x);
  num(20, base.y);
}

void DxfWriter::end_block() {
  pair(0, "ENDBLK");
  in_block_ = false;
}

void DxfWriter::insert(const std::string& name, Vec at, double sx, double sy, double rot_deg) {
  begin("INSERT");
  pair(2, name);
  num(10, at.x);
  num(20, at.y);
  num(41, sx);
  num(42, sy);
  num(50, rot_deg);
}

void DxfWriter::ellipse(Vec c, Vec major, double ratio, double t0, double t1) {
  begin("ELLIPSE");
  num(10, c.x);
  num(20, c.y);
  num(11, major.x);
  num(21, major.y);
  num(40, ratio);
  num(41, t0);
  num(42, t1);
}

void DxfWriter::spline(int degree, const std::vector<double>& knots, const std::vector<Vec>& ctrl,
                       const std::vector<double>& weights) {
  begin("SPLINE");
  pair(70, weights.empty() ? "8" : "12");  // 8 planar, 4 rational
  pair(71, std::to_string(degree));
  pair(72, std::to_string(knots.size()));
  pair(73, std::to_string(ctrl.size()));
  pair(74, "0");
  for (double k : knots) num(40, k);
  for (size_t i = 0; i < ctrl.size(); ++i) {
    num(10, ctrl[i].x);
    num(20, ctrl[i].y);
    num(30, 0);
    if (i < weights.size()) num(41, weights[i]);
  }
}

void DxfWriter::line(Vec a, Vec b) {
  begin("LINE");
  num(10, a.x);
  num(20, a.y);
  num(11, b.x);
  num(21, b.y);
}

void DxfWriter::arc(Vec c, double r, double start_deg, double end_deg) {
  begin("ARC");
  num(10, c.x);
  num(20, c.y);
  num(40, r);
  num(50, start_deg);
  num(51, end_deg);
}

void DxfWriter::circle(Vec c, double r) {
  begin("CIRCLE");
  num(10, c.x);
  num(20, c.y);
  num(40, r);
}

void DxfWriter::lwpoly(const std::vector<Vec>& pts, const std::vector<double>& bulges, bool closed) {
  begin("LWPOLYLINE");
  pair(90, std::to_string(pts.size()));
  pair(70, closed ? "1" : "0");
  for (size_t i = 0; i < pts.size(); ++i) {
    num(10, pts[i].x);
    num(20, pts[i].y);
    if (i < bulges.size() && std::fabs(bulges[i]) > 0) num(42, bulges[i]);
  }
}

void DxfWriter::polyline(const std::vector<Vec>& pts, const std::vector<double>& bulges, bool closed) {
  begin("POLYLINE");
  pair(66, "1");
  pair(70, closed ? "1" : "0");
  for (size_t i = 0; i < pts.size(); ++i) {
    begin("VERTEX");
    num(10, pts[i].x);
    num(20, pts[i].y);
    if (i < bulges.size() && std::fabs(bulges[i]) > 0) num(42, bulges[i]);
  }
  begin("SEQEND");
}

void DxfWriter::other(const std::string& type, Vec at) {
  begin(type);
  num(10, at.x);
  num(20, at.y);
  if (type == "TEXT") pair(1, "DEMO TEXT");
}

std::string DxfWriter::str() const {
  std::string s = "0\nSECTION\n2\nHEADER\n9\n$ACADVER\n1\nAC1015\n";
  if (units_ >= 0) s += "9\n$INSUNITS\n70\n" + std::to_string(units_) + "\n";
  s += "0\nENDSEC\n";
  std::string blocks = blocks_.str();
  if (!blocks.empty()) s += "0\nSECTION\n2\nBLOCKS\n" + blocks + "0\nENDSEC\n";
  s += "0\nSECTION\n2\nENTITIES\n" + body_.str() + "0\nENDSEC\n0\nEOF\n";
  return s;
}

const std::vector<std::string>& sample_names() {
  static const std::vector<std::string> names = {"clean_plate", "open_gap", "near_miss",    "duplicates", "zero_length",
                                                 "branch",      "extras",   "mirrored_arc", "not_dxf"};
  return names;
}

const std::vector<std::string>& extra_sample_names() {
  static const std::vector<std::string> names = {"curves", "blocks", "layers"};
  return names;
}

static void rect(DxfWriter& w) {
  w.line({0, 0}, {100, 0});
  w.line({100, 0}, {100, 60});
  w.line({100, 60}, {0, 60});
  w.line({0, 60}, {0, 0});
}

// All samples use layer CUT and handles 1A, 1B, ... Geometry is synthetic.
bool sample_dxf(const std::string& name, std::string& out) {
  DxfWriter w(name == "extras" ? -1 : 4);
  if (name == "clean_plate") {
    double b = std::tan(kPi / 8.0);  // 90 degree corner arc
    w.lwpoly({{5, 0}, {95, 0}, {100, 5}, {100, 55}, {95, 60}, {5, 60}, {0, 55}, {0, 5}}, {0, b, 0, b, 0, b, 0, b},
             true);
    w.circle({20, 30}, 4);
    w.circle({80, 30}, 4);
  } else if (name == "open_gap" || name == "near_miss") {
    w.line({0, 60}, {0, 0});
    w.line({0, 0}, {name == "open_gap" ? 99.5 : 99.995, 0});
    w.line({100, 0}, {100, 60});
    w.line({100, 60}, {0, 60});
  } else if (name == "duplicates") {
    rect(w);
    w.line({0, 0}, {100, 0});    // same line twice
    w.line({0, 60}, {100, 60});  // reversed copy
  } else if (name == "zero_length") {
    rect(w);
    w.line({50, 30}, {50, 30});
    w.arc({20, 20}, 0, 0, 90);
  } else if (name == "branch") {
    w.line({0, 0}, {50, 0});
    w.line({50, 0}, {100, 0});
    w.line({100, 0}, {100, 60});
    w.line({100, 60}, {50, 60});
    w.line({50, 60}, {0, 60});
    w.line({0, 60}, {0, 0});
    w.line({50, 0}, {50, 60});  // T-joints at both ends
    w.circle({25, 30}, 4);
  } else if (name == "extras") {
    w.lwpoly({{0, 0}, {100, 0}, {100, 60}, {0, 60}}, {}, true);
    w.other("SPLINE", {10, 10});
    w.other("TEXT", {10, 50});
    w.extrusion(1, 0, 0);
    w.line({20, 20}, {40, 20});
  } else if (name == "mirrored_arc") {
    // In the OCS the arc is at x = -20; after the mirror it closes the quarter disk.
    w.line({20, 0}, {30, 0});
    w.line({20, 0}, {20, 10});
    w.extrusion(0, 0, -1);
    w.arc({-20, 0}, 10, 90, 180);
  } else if (name == "curves") {
    // Half ellipse on top, cubic spline below, full ellipse as a hole. Needs --measure-curves.
    w.ellipse({50, 0}, {50, 0}, 0.6, 0, kPi);
    w.spline(3, {0, 0, 0, 0, 1, 1, 1, 1}, {{0, 0}, {25, -30}, {75, -30}, {100, 0}});
    w.ellipse({50, 5}, {15, 0}, 0.4, 0, 2 * kPi);
  } else if (name == "blocks") {
    // A plate block with two nested hole inserts, placed twice. Needs --expand-blocks.
    w.begin_block("HOLE", {0, 0});
    w.circle({0, 0}, 4);
    w.end_block();
    w.begin_block("PLATE", {0, 0});
    rect(w);
    w.insert("HOLE", {20, 30});
    w.insert("HOLE", {80, 30}, 1.5, 1.5);
    w.end_block();
    w.insert("PLATE", {10, 10});
    w.insert("PLATE", {200, 10}, 1, 1, 90);
  } else if (name == "layers") {
    // A plate on CUT, a dimension line on DIM, and a note on NOTES. Use --ignore-layers DIM,NOTES.
    rect(w);
    w.layer("DIM");
    w.line({0, -10}, {100, -10});
    w.layer("NOTES");
    w.other("TEXT", {10, 50});
  } else if (name == "not_dxf") {
    out = "This is a plain text file, not a DXF drawing.\nDEMO-1001\n";
    return true;
  } else {
    return false;
  }
  out = w.str();
  return true;
}

}  // namespace dxa
