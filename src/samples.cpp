// samples.cpp - DXF writer and the built-in synthetic sample files.
#include <cmath>
#include <cstdio>

#include "dxfaudit.h"

namespace dxa {

DxfWriter::DxfWriter(int units) : units_(units) {}

void DxfWriter::pair(int code, const std::string& value) { body_ << code << '\n' << value << '\n'; }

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
  pair(8, "CUT");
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
  s += "0\nENDSEC\n0\nSECTION\n2\nENTITIES\n" + body_.str() + "0\nENDSEC\n0\nEOF\n";
  return s;
}

const std::vector<std::string>& sample_names() {
  static const std::vector<std::string> names = {"clean_plate", "open_gap", "near_miss",    "duplicates", "zero_length",
                                                 "branch",      "extras",   "mirrored_arc", "not_dxf"};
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
