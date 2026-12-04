// report.cpp - text, JSON, and SVG output.
#include <cmath>
#include <cstdio>
#include <ostream>
#include <sstream>

#include "dxfaudit.h"

namespace dxa {

// Numbers print with 4 decimals; tiny negatives print as 0.0000.
std::string fmt(double v) {
  if (std::fabs(v) < 0.00005) v = 0;
  char buf[64];
  std::snprintf(buf, sizeof buf, "%.4f", v);
  return buf;
}

static std::string quote(const std::string& s) {
  std::string q = "\"";
  for (char ch : s) {
    unsigned char c = static_cast<unsigned char>(ch);
    if (c == '"' || c == '\\') {
      q += '\\';
      q += ch;
    } else if (c < 0x20) {
      char buf[8];
      std::snprintf(buf, sizeof buf, "\\u%04x", c);
      q += buf;
    } else {
      q += ch;
    }
  }
  return q + "\"";
}

static std::string or_dash(const std::string& s) { return s.empty() ? "-" : s; }

static double box_w(const Box& b) { return b.xmax - b.xmin; }
static double box_h(const Box& b) { return b.ymax - b.ymin; }

// One line per finding, then one stats line ("OK" when there are no findings).
void write_text(std::ostream& o, const Report& r) {
  for (const Finding& f : r.findings) {
    o << r.file << ": " << f.rule << ' ' << (f.error ? "error" : "warning") << ": " << f.message;
    if (f.entity > 0 && f.entity <= static_cast<int>(r.dwg.entities.size())) {
      const Entity& e = r.dwg.entities[f.entity - 1];
      o << " (entity #" << f.entity << ", handle " << or_dash(e.handle) << ", layer " << or_dash(e.layer) << ")";
    }
    o << '\n';
  }
  if (!r.ok) return;
  o << r.file << ": " << (r.findings.empty() ? "OK  " : "") << "bbox " << fmt(box_w(r.box)) << " x "
    << fmt(box_h(r.box)) << ' ' << r.units << "  cut " << fmt(r.cut_length) << ' ' << r.units << "  pierces "
    << r.contours << '\n';
}

void write_stats(std::ostream& o, const Report& r) {
  o << r.file << '\n'
    << "  units       " << r.units << '\n'
    << "  bbox        " << fmt(r.box.xmin) << ", " << fmt(r.box.ymin) << " to " << fmt(r.box.xmax) << ", "
    << fmt(r.box.ymax) << " (" << fmt(box_w(r.box)) << " x " << fmt(box_h(r.box)) << ")\n"
    << "  cut_length  " << fmt(r.cut_length) << '\n'
    << "  contours    " << r.contours << " (closed " << r.closed << ", open " << r.open << ")\n"
    << "  pierces     " << r.contours << '\n'
    << "  outer_area  " << fmt(r.outer_area) << '\n';
}

void write_json(std::ostream& o, const std::vector<Report>& reps, bool with_findings) {
  int errors = 0, warnings = 0;
  o << "{\"files\":[";
  for (size_t i = 0; i < reps.size(); ++i) {
    const Report& r = reps[i];
    if (i) o << ',';
    o << "{\"file\":" << quote(r.file) << ",\"units\":" << quote(r.units) << ",\"bbox\":[" << fmt(r.box.xmin)
      << ',' << fmt(r.box.ymin) << ',' << fmt(r.box.xmax) << ',' << fmt(r.box.ymax)
      << "],\"cut_length\":" << fmt(r.cut_length) << ",\"contours\":" << r.contours << ",\"closed\":" << r.closed
      << ",\"open\":" << r.open << ",\"outer_area\":" << fmt(r.outer_area) << ",\"findings\":[";
    if (with_findings) {
      errors += count_errors(r);
      warnings += count_warnings(r);
      for (size_t k = 0; k < r.findings.size(); ++k) {
        const Finding& f = r.findings[k];
        std::string handle;
        if (f.entity > 0 && f.entity <= static_cast<int>(r.dwg.entities.size()))
          handle = r.dwg.entities[f.entity - 1].handle;
        if (k) o << ',';
        o << "{\"rule\":" << quote(f.rule) << ",\"severity\":" << quote(f.error ? "error" : "warning")
          << ",\"entity\":" << f.entity << ",\"handle\":" << quote(handle) << ",\"message\":" << quote(f.message)
          << ",\"x\":" << fmt(f.x) << ",\"y\":" << fmt(f.y) << '}';
      }
    }
    o << "]}";
  }
  o << "],\"summary\":{\"files\":" << reps.size() << ",\"errors\":" << errors << ",\"warnings\":" << warnings
    << "}}\n";
}

// Closed contours black, open contours red, red circle at each open end.
std::string make_svg(const Report& r) {
  Box b = r.box;
  if (b.empty) b.add(Vec{0, 0});
  double size = std::fmax(box_w(b), box_h(b));
  if (size < 1e-9) size = 1;
  double margin = size * 0.05, stroke = size / 400.0, mark = size / 80.0;
  double vw = box_w(b) + 2 * margin, vh = box_h(b) + 2 * margin;
  auto X = [&](double x) { return fmt(x - b.xmin + margin); };
  auto Y = [&](double y) { return fmt(b.ymax - y + margin); };  // SVG Y points down
  const char* colors[] = {"gray", "black", "red"};

  std::ostringstream o;
  o << "<svg xmlns=\"http://www.w3.org/2000/svg\" viewBox=\"0 0 " << fmt(vw) << ' ' << fmt(vh)
    << "\" width=\"800\" height=\"" << fmt(800.0 * vh / vw) << "\">\n";
  o << "<rect x=\"0\" y=\"0\" width=\"" << fmt(vw) << "\" height=\"" << fmt(vh) << "\" fill=\"white\"/>\n";
  o << "<g fill=\"none\" stroke-width=\"" << fmt(stroke) << "\">\n";
  const std::vector<Segment>& segs = r.dwg.segments;
  for (size_t i = 0; i < segs.size(); ++i) {
    const Segment& s = segs[i];
    const char* color = colors[i < r.seg_state.size() ? r.seg_state[i] : 0];
    if (s.kind == Segment::Arc && std::fabs(s.sweep) > 2 * kPi - 1e-6) {
      o << "<circle cx=\"" << X(s.center.x) << "\" cy=\"" << Y(s.center.y) << "\" r=\"" << fmt(s.radius)
        << "\" stroke=\"" << color << "\"/>\n";
      continue;
    }
    o << "<path d=\"M " << X(s.p0.x) << ' ' << Y(s.p0.y);
    if (s.kind == Segment::Curve) {
      for (size_t k = 1; k < s.pts.size(); ++k) o << " L " << X(s.pts[k].x) << ' ' << Y(s.pts[k].y);
      o << "\" stroke=\"" << color << "\"/>\n";
      continue;
    }
    if (s.kind == Segment::Line) {
      o << " L ";
    } else {
      // Y is flipped, so a counterclockwise arc uses sweep-flag 1.
      o << " A " << fmt(s.radius) << ' ' << fmt(s.radius) << " 0 " << (std::fabs(s.sweep) > kPi ? 1 : 0) << ' '
        << (s.sweep > 0 ? 1 : 0) << ' ';
    }
    o << X(s.p1.x) << ' ' << Y(s.p1.y) << "\" stroke=\"" << color << "\"/>\n";
  }
  for (const Circle& c : r.dwg.circles)
    o << "<circle cx=\"" << X(c.center.x) << "\" cy=\"" << Y(c.center.y) << "\" r=\"" << fmt(c.radius)
      << "\" stroke=\"black\"/>\n";
  for (const Vec& p : r.open_ends)
    o << "<circle class=\"open-end\" cx=\"" << X(p.x) << "\" cy=\"" << Y(p.y) << "\" r=\"" << fmt(mark)
      << "\" stroke=\"red\"/>\n";
  o << "</g>\n</svg>\n";
  return o.str();
}

}  // namespace dxa
