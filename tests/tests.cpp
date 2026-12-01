// tests.cpp - unit and command tests for dxfaudit. Each TEST is one CTest test.
#include <algorithm>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include "check.h"
#include "dxfaudit.h"

using namespace dxa;

namespace {

const double kEps = 1e-6;

const char* kLine =
    "0\nSECTION\n2\nENTITIES\n0\nLINE\n5\n1A\n8\nCUT\n10\n0.0\n20\n0.0\n11\n10.0\n21\n0.0\n0\nENDSEC\n0\nEOF\n";

Report audit_text(const std::string& text, double tol = 0.001) {
  Options o;
  o.tol = tol;
  return audit("t.dxf", text, o);
}

std::string sample(const std::string& name) {
  std::string s;
  sample_dxf(name, s);
  return s;
}

Report audit_sample(const std::string& name) { return audit_text(sample(name)); }

int count_rule(const Report& r, const std::string& id) {
  return static_cast<int>(
      std::count_if(r.findings.begin(), r.findings.end(), [&](const Finding& f) { return f.rule == id; }));
}

bool clean_has_no(const std::string& id) { return count_rule(audit_sample("clean_plate"), id) == 0; }

int run_cli(const std::vector<std::string>& args, std::string* text = nullptr) {
  std::ostringstream out, err;
  int code = run(args, out, err);
  if (text) *text = out.str();
  return code;
}

std::string write_sample(const std::string& name) {
  std::string path = "t_" + name + ".dxf";
  std::ofstream f(path, std::ios::binary);
  f << sample(name);
  return path;
}

std::string read_file(const std::string& path) {
  std::ifstream f(path, std::ios::binary);
  std::ostringstream ss;
  ss << f.rdbuf();
  return ss.str();
}

bool contains(const std::string& s, const std::string& sub) { return s.find(sub) != std::string::npos; }

int count_of(const std::string& s, const std::string& sub) {
  int n = 0;
  for (size_t p = s.find(sub); p != std::string::npos; p = s.find(sub, p + 1)) ++n;
  return n;
}

std::string last_line(const std::string& s) {
  std::string t = s;
  while (!t.empty() && (t.back() == '\n' || t.back() == '\r')) t.pop_back();
  size_t nl = t.rfind('\n');
  return nl == std::string::npos ? t : t.substr(nl + 1);
}

std::vector<std::string> rules_of(const Report& r) {
  std::vector<std::string> v;
  for (const Finding& f : r.findings) v.push_back(f.rule);
  return v;
}

std::string rect_lines(double gap_x = 100) {
  DxfWriter w;
  w.line({0, 0}, {gap_x, 0});
  w.line({100, 0}, {100, 60});
  w.line({100, 60}, {0, 60});
  w.line({0, 60}, {0, 0});
  return w.str();
}

}  // namespace

// ---------- Parser ----------

TEST(parser_pairs) {
  Drawing d = parse_dxf(kLine, 0.001);
  CHECK(d.ok);
  CHECK(d.units == -1);
  CHECK(d.entities.size() == 1);
  CHECK(d.segments.size() == 1);
  if (d.entities.size() != 1 || d.segments.size() != 1) return;
  CHECK(d.entities[0].type == "LINE");
  CHECK(d.entities[0].handle == "1A");
  CHECK(d.entities[0].layer == "CUT");
  CHECK_NEAR(d.segments[0].p1.x, 10.0, kEps);
  CHECK(d.segments[0].entity == 1);
}

TEST(parser_crlf) {
  std::string t = "  ";  // some writers indent the group codes
  for (char c : std::string(kLine)) {
    if (c == '\n')
      t += "\r\n";
    else
      t += c;
  }
  Drawing d = parse_dxf(t, 0.001);
  CHECK(d.ok);
  CHECK(d.segments.size() == 1);
  if (d.entities.size() != 1) return;
  CHECK(d.entities[0].layer == "CUT");
  CHECK(d.entities[0].handle == "1A");
}

TEST(parser_header_units) {
  DxfWriter mm(4);
  mm.line({0, 0}, {1, 0});
  CHECK(parse_dxf(mm.str(), 0.001).units == 4);
  DxfWriter in(1);
  in.line({0, 0}, {1, 0});
  CHECK(audit_text(in.str()).units == "inch");
  CHECK(audit_sample("clean_plate").units == "mm");
  CHECK(parse_dxf(kLine, 0.001).units == -1);
}

TEST(parser_lwpolyline_bulge) {
  DxfWriter w;
  w.lwpoly({{0, 0}, {10, 0}, {10, 10}}, {1, 0}, false);
  Drawing d = parse_dxf(w.str(), 0.001);
  CHECK(d.segments.size() == 2);
  if (d.segments.size() != 2) return;
  CHECK(d.segments[0].kind == Segment::Arc);
  CHECK_NEAR(d.segments[0].radius, 5.0, kEps);
  CHECK_NEAR(d.segments[0].sweep, kPi, kEps);
  CHECK(d.segments[1].kind == Segment::Line);
}

TEST(parser_polyline_vertex_seqend) {
  DxfWriter w;
  w.polyline({{0, 0}, {10, 0}, {10, 10}, {0, 10}}, {}, true);
  w.line({50, 50}, {60, 50});
  Drawing d = parse_dxf(w.str(), 0.001);
  CHECK(d.entities.size() == 2);  // VERTEX and SEQEND belong to the POLYLINE
  CHECK(d.segments.size() == 5);
  if (d.segments.size() != 5) return;
  CHECK(d.segments[0].entity == 1);
  CHECK(d.segments[4].entity == 2);
  CHECK(audit_text(w.str()).closed == 1);
}

TEST(parser_bad_file) {
  Drawing d = parse_dxf("hello\nworld\n", 0.001);
  CHECK(!d.ok);
  CHECK(d.findings.size() == 1 && d.findings[0].rule == "DXF001");
  CHECK(!parse_dxf("0\nSECTION\n2\n", 0.001).ok);  // odd line count
  CHECK(!parse_dxf("", 0.001).ok);
  Report r = audit_sample("not_dxf");
  CHECK(!r.ok);
  CHECK(count_rule(r, "DXF001") == 1);
}

// ---------- Geometry ----------

TEST(geom_arc_endpoints) {
  Segment s = make_arc({1, 2}, 2, 0, 90, 1);
  CHECK_NEAR(s.p0.x, 3.0, kEps);
  CHECK_NEAR(s.p0.y, 2.0, kEps);
  CHECK_NEAR(s.p1.x, 1.0, kEps);
  CHECK_NEAR(s.p1.y, 4.0, kEps);
  CHECK_NEAR(s.sweep, kPi / 2, kEps);
  CHECK_NEAR(s.length(), kPi, kEps);
}

TEST(geom_sweep_wrap) {
  CHECK_NEAR(make_arc({0, 0}, 1, 350, 10, 1).sweep, 20 * kPi / 180, kEps);
  CHECK_NEAR(make_arc({0, 0}, 1, 90, 90, 1).sweep, 2 * kPi, kEps);  // equal angles: full circle
  CHECK_NEAR(make_arc({0, 0}, 1, -90, 450, 1).sweep, kPi, kEps);
}

TEST(geom_bulge_radius_length) {
  Segment s = make_bulge({0, 0}, {10, 0}, 1.0, 1);
  CHECK_NEAR(s.radius, 5.0, kEps);
  CHECK_NEAR(s.length(), 5 * kPi, kEps);
  CHECK_NEAR(s.center.x, 5.0, kEps);
  CHECK_NEAR(s.center.y, 0.0, kEps);
  Segment q = make_bulge({0, 0}, {10, 0}, std::tan(kPi / 8), 1);
  CHECK_NEAR(q.radius, 10 / std::sqrt(2.0), kEps);
  CHECK_NEAR(q.sweep, kPi / 2, kEps);
  CHECK_NEAR(q.center.y, 5.0, kEps);
  Segment n = make_bulge({0, 0}, {10, 0}, -std::tan(kPi / 8), 1);
  CHECK_NEAR(n.sweep, -kPi / 2, kEps);
  CHECK_NEAR(n.center.y, -5.0, kEps);
}

TEST(geom_circle_length) {
  DxfWriter w;
  w.circle({3, 3}, 4);
  Report r = audit_text(w.str());
  CHECK_NEAR(r.cut_length, 8 * kPi, kEps);
  CHECK_NEAR(r.box.xmin, -1.0, kEps);
  CHECK_NEAR(r.box.ymax, 7.0, kEps);
}

TEST(geom_bbox_arc_extremes) {
  DxfWriter w;
  w.arc({0, 0}, 10, 45, 135);
  Report r = audit_text(w.str());
  CHECK_NEAR(r.box.ymax, 10.0, kEps);
  CHECK_NEAR(r.box.ymin, 10 * std::sin(kPi / 4), kEps);
  CHECK_NEAR(r.box.xmin, -10 * std::cos(kPi / 4), kEps);
  CHECK_NEAR(r.box.xmax, 10 * std::cos(kPi / 4), kEps);
  DxfWriter w2;
  w2.arc({0, 0}, 10, 315, 45);  // crosses 0 degrees
  Report r2 = audit_text(w2.str());
  CHECK_NEAR(r2.box.xmax, 10.0, kEps);
  CHECK_NEAR(r2.box.ymax, 10 * std::sin(kPi / 4), kEps);
}

TEST(geom_mirrored_arc) {
  DxfWriter w;
  w.extrusion(0, 0, -1);
  w.arc({-20, 0}, 10, 90, 180);
  Drawing d = parse_dxf(w.str(), 0.001);
  CHECK(d.segments.size() == 1);
  if (d.segments.size() != 1) return;
  CHECK_NEAR(d.segments[0].center.x, 20.0, kEps);
  CHECK_NEAR(d.segments[0].p0.x, 30.0, kEps);
  CHECK_NEAR(d.segments[0].p0.y, 0.0, kEps);
  CHECK_NEAR(d.segments[0].p1.x, 20.0, kEps);
  CHECK_NEAR(d.segments[0].p1.y, 10.0, kEps);
  Report r = audit_sample("mirrored_arc");
  CHECK(r.findings.empty());
  CHECK(r.closed == 1);
}

TEST(geom_shoelace_square) {
  DxfWriter w;
  w.polyline({{0, 0}, {10, 0}, {10, 10}, {0, 10}}, {}, true);
  CHECK_NEAR(audit_text(w.str()).outer_area, 100.0, kEps);
  DxfWriter cw;  // clockwise order gives the same absolute area
  cw.lwpoly({{0, 0}, {0, 10}, {10, 10}, {10, 0}}, {}, true);
  CHECK_NEAR(audit_text(cw.str()).outer_area, 100.0, kEps);
}

TEST(geom_area_with_bulge) {
  DxfWriter w;
  w.lwpoly({{0, 0}, {10, 0}, {10, 10}, {0, 10}}, {0, 1, 0, 0}, true);  // half disk on the right side
  Report r = audit_text(w.str());
  CHECK_NEAR(r.outer_area, 100 + 12.5 * kPi, kEps);
  CHECK_NEAR(r.cut_length, 30 + 5 * kPi, kEps);
  CHECK_NEAR(r.box.xmax, 15.0, kEps);
}

// ---------- Chaining ----------

TEST(chain_closed_rectangle) {
  Report r = audit_text(rect_lines());
  CHECK(r.contours == 1);
  CHECK(r.closed == 1);
  CHECK(r.open == 0);
  CHECK(r.findings.empty());
}

TEST(chain_open_l_shape) {
  DxfWriter w;
  w.line({0, 0}, {10, 0});
  w.line({10, 0}, {10, 10});
  Report r = audit_text(w.str());
  CHECK(r.contours == 1);
  CHECK(r.closed == 0);
  CHECK(r.open == 1);
  CHECK(r.open_ends.size() == 2);
  CHECK(count_rule(r, "GEO001") == 2);
}

TEST(chain_snap_within_tol) {
  DxfWriter w;
  w.line({0, 0}, {10, 0});
  w.line({10.0005, 0}, {10, 10});
  w.line({10, 10}, {0, 0});
  Report r = audit_text(w.str());
  CHECK(r.closed == 1);
  CHECK(count_rule(r, "GEO001") == 0);
}

TEST(chain_no_snap_beyond_tol) {
  DxfWriter w;
  w.line({0, 0}, {10, 0});
  w.line({10.002, 0}, {10, 10});
  w.line({10, 10}, {0, 0});
  Report r = audit_text(w.str());
  CHECK(r.closed == 0);
  CHECK(count_rule(r, "GEO001") == 2);
  CHECK(count_rule(r, "GEO004") == 1);
  CHECK(audit_text(w.str(), 0.01).closed == 1);  // a larger tol closes it
}

TEST(chain_circle_alone) {
  DxfWriter w;
  w.circle({0, 0}, 2);
  Report r = audit_text(w.str());
  CHECK(r.contours == 1);
  CHECK(r.closed == 1);
  CHECK_NEAR(r.outer_area, 4 * kPi, kEps);
  CHECK(r.findings.empty());
}

TEST(chain_branch) {
  DxfWriter w;
  w.line({0, 0}, {10, 0});
  w.line({0, 0}, {0, 10});
  w.line({0, 0}, {-10, 0});
  Report r = audit_text(w.str());
  CHECK(r.contours == 1);
  CHECK(r.closed == 0);
  CHECK(count_rule(r, "GEO005") == 1);
  CHECK(count_rule(r, "GEO001") == 3);
}

// ---------- Rules: each fires on its input and not on clean_plate ----------

TEST(rule_geo001) {
  Report r = audit_sample("open_gap");
  CHECK(count_rule(r, "GEO001") == 2);
  CHECK(!r.findings.empty() && r.findings[0].entity == 2);
  CHECK(clean_has_no("GEO001"));
}

TEST(rule_geo002) {
  CHECK(count_rule(audit_sample("duplicates"), "GEO002") == 2);
  DxfWriter arcs;
  arcs.arc({0, 0}, 5, 0, 90);
  arcs.arc({0, 0}, 5, 0, 90);
  CHECK(count_rule(audit_text(arcs.str()), "GEO002") == 1);
  DxfWriter complement;  // same center, radius, and end points, other side of the circle
  complement.arc({0, 0}, 5, 0, 90);
  complement.arc({0, 0}, 5, 90, 0);
  Report c = audit_text(complement.str());
  CHECK(count_rule(c, "GEO002") == 0);
  CHECK(c.closed == 1);
  DxfWriter circles;
  circles.circle({1, 1}, 3);
  circles.circle({1, 1}, 3);
  Report cr = audit_text(circles.str());
  CHECK(count_rule(cr, "GEO002") == 1);
  CHECK(cr.contours == 1);
  CHECK(clean_has_no("GEO002"));
}

TEST(rule_geo003) {
  CHECK(count_rule(audit_sample("zero_length"), "GEO003") == 2);
  DxfWriter w;  // repeated vertex
  w.lwpoly({{0, 0}, {10, 0}, {10, 0}, {10, 10}}, {}, true);
  Report r = audit_text(w.str());
  CHECK(count_rule(r, "GEO003") == 1);
  CHECK(r.closed == 1);
  CHECK(clean_has_no("GEO003"));
}

TEST(rule_geo004) {
  Report r = audit_sample("near_miss");
  CHECK(count_rule(r, "GEO004") == 1);
  bool gap_in_message = false;
  for (const Finding& f : r.findings)
    if (f.rule == "GEO004") gap_in_message = contains(f.message, "0.0050") && !f.error;
  CHECK(gap_in_message);
  CHECK(count_rule(audit_sample("open_gap"), "GEO004") == 0);
  CHECK(clean_has_no("GEO004"));
}

TEST(rule_geo005) {
  CHECK(count_rule(audit_sample("branch"), "GEO005") == 2);
  CHECK(clean_has_no("GEO005"));
}

TEST(rule_geo006) {
  CHECK(count_rule(audit_sample("extras"), "GEO006") == 1);
  DxfWriter w;
  w.other("ELLIPSE", {0, 0});
  CHECK(count_rule(audit_text(w.str()), "GEO006") == 1);
  CHECK(clean_has_no("GEO006"));
}

TEST(rule_geo007) {
  CHECK(count_rule(audit_sample("extras"), "GEO007") == 1);
  DxfWriter w;
  w.other("INSERT", {0, 0});
  w.other("POINT", {1, 1});
  CHECK(count_rule(audit_text(w.str()), "GEO007") == 2);
  CHECK(clean_has_no("GEO007"));
}

TEST(rule_geo008) {
  CHECK(count_rule(audit_sample("open_gap"), "GEO008") == 1);
  CHECK(count_rule(audit_text(DxfWriter().str()), "GEO008") == 1);  // empty file
  CHECK(clean_has_no("GEO008"));
}

TEST(rule_geo009) {
  Report r = audit_sample("extras");
  CHECK(count_rule(r, "GEO009") == 1);
  CHECK(r.dwg.segments.size() == 4);  // the 3D line is skipped
  CHECK(clean_has_no("GEO009"));
}

TEST(rule_unit001) {
  CHECK(count_rule(audit_sample("extras"), "UNIT001") == 1);
  DxfWriter w(0);
  w.circle({0, 0}, 1);
  Report r = audit_text(w.str());
  CHECK(count_rule(r, "UNIT001") == 1);
  CHECK(r.units == "unitless");
  CHECK(clean_has_no("UNIT001"));
}

// ---------- Output ----------

TEST(out_json_shape) {
  std::string path = write_sample("open_gap"), text;
  CHECK(run_cli({"check", "--format", "json", path}, &text) == 1);
  CHECK(text.rfind("{\"files\":[{\"file\":\"t_open_gap.dxf\",\"units\":\"mm\",\"bbox\":[", 0) == 0);
  CHECK(contains(text, "\"cut_length\":"));
  CHECK(contains(text, "\"contours\":1,\"closed\":0,\"open\":1"));
  CHECK(contains(text, "\"findings\":[{\"rule\":\"GEO001\",\"severity\":\"error\",\"entity\":2,\"handle\":\"1B\""));
  CHECK(contains(text, "\"x\":99.5000,\"y\":0.0000"));
  CHECK(contains(text, "\"summary\":{\"files\":1,\"errors\":3,\"warnings\":0}"));
  CHECK(count_of(text, "{") == count_of(text, "}"));
  CHECK(count_of(text, "[") == count_of(text, "]"));
}

TEST(out_text_summary_line) {
  std::string path = write_sample("open_gap"), text;
  CHECK(run_cli({"check", path}, &text) == 1);
  CHECK(last_line(text) == "1 file(s), 3 error(s), 0 warning(s)");
  CHECK(contains(text, "t_open_gap.dxf: GEO001 error: open contour end at (99.5000, 0.0000) "
                       "(entity #2, handle 1B, layer CUT)"));
  CHECK(contains(text, "t_open_gap.dxf: GEO008 error: no closed contour in file\n"));
}

TEST(out_exit_codes) {
  CHECK(run_cli({"check", write_sample("clean_plate")}) == 0);
  CHECK(run_cli({"check", write_sample("open_gap")}) == 1);
  CHECK(run_cli({"check", write_sample("not_dxf")}) == 2);
  CHECK(run_cli({"check", "t_no_such_file.dxf"}) == 2);
  CHECK(run_cli({"check"}) == 2);
  CHECK(run_cli({"bogus"}) == 2);
  CHECK(run_cli({"check", "--tol", "abc", write_sample("clean_plate")}) == 2);
  CHECK(run_cli({"check", "--format", "xml", write_sample("clean_plate")}) == 2);
  CHECK(run_cli({"check", "--warp", write_sample("clean_plate")}) == 2);
  CHECK(run_cli({"--version"}) == 0);
  CHECK(run_cli({"--help"}) == 0);
}

TEST(out_disable) {
  std::string path = write_sample("open_gap"), text;
  CHECK(run_cli({"check", "--disable", "GEO001,GEO008", path}, &text) == 0);
  CHECK(last_line(text) == "1 file(s), 0 error(s), 0 warning(s)");
  CHECK(run_cli({"check", "--disable", "GEO999", path}) == 2);
}

TEST(out_svg_red_marker) {
  CHECK(run_cli({"svg", write_sample("open_gap"), "-o", "t_open_gap.svg"}) == 0);
  std::string svg = read_file("t_open_gap.svg");
  CHECK(svg.rfind("<svg", 0) == 0);
  CHECK(count_of(svg, "class=\"open-end\"") == 2);
  CHECK(contains(svg, "stroke=\"red\""));
  CHECK(run_cli({"svg", write_sample("clean_plate"), "-o", "t_clean_plate.svg"}) == 0);
  std::string clean = read_file("t_clean_plate.svg");
  CHECK(!contains(clean, "stroke=\"red\""));
  CHECK(contains(clean, " A 5.0000 5.0000 "));  // bulge corners are SVG arcs
  CHECK(run_cli({"svg", write_sample("clean_plate")}) == 2);  // -o is required
}

// ---------- Samples, stats, demo ----------

TEST(samples_expected_table) {
  struct Row {
    const char* name;
    std::vector<std::string> rules;
  };
  const std::vector<Row> table = {
      {"clean_plate", {}},
      {"open_gap", {"GEO001", "GEO001", "GEO008"}},
      {"near_miss", {"GEO001", "GEO001", "GEO004", "GEO008"}},
      {"duplicates", {"GEO002", "GEO002"}},
      {"zero_length", {"GEO003", "GEO003"}},
      {"branch", {"GEO005", "GEO005"}},
      {"extras", {"GEO006", "GEO007", "GEO009", "UNIT001"}},
      {"mirrored_arc", {}},
      {"not_dxf", {"DXF001"}},
  };
  CHECK(table.size() == sample_names().size());
  for (const Row& row : table) {
    std::vector<std::string> got = rules_of(audit_sample(row.name));
    if (got != row.rules) {
      std::printf("sample %s:", row.name);
      for (const std::string& g : got) std::printf(" %s", g.c_str());
      std::printf("\n");
    }
    CHECK(got == row.rules);
  }
}

TEST(stats_clean_plate) {
  Report r = audit_sample("clean_plate");
  CHECK(fmt(r.cut_length) == "361.6814");
  CHECK(r.contours == 3);
  CHECK(r.closed == 3);
  CHECK(fmt(r.box.xmax - r.box.xmin) == "100.0000");
  CHECK(fmt(r.box.ymax - r.box.ymin) == "60.0000");
  CHECK_NEAR(r.outer_area, 6000 - (4 - kPi) * 25, 1e-6);  // rectangle minus the four corner pieces
  std::string text;
  CHECK(run_cli({"stats", write_sample("clean_plate")}, &text) == 0);
  CHECK(contains(text, "cut_length  361.6814"));
  CHECK(contains(text, "pierces     3"));
  CHECK(run_cli({"stats", "--format", "json", write_sample("clean_plate")}, &text) == 0);
  CHECK(contains(text, "\"findings\":[]"));
  CHECK(contains(text, "\"cut_length\":361.6814"));
}

TEST(demo_reports_every_rule) {
  std::string text;
  CHECK(run_cli({"demo", "t_demo"}, &text) == 0);
  CHECK(last_line(text).rfind("9 file(s), ", 0) == 0);
  CHECK(contains(text, "t_demo/clean_plate.dxf: OK  bbox 100.0000 x 60.0000 mm  cut 361.6814 mm  pierces 3\n"));
  CHECK(contains(text, "t_demo/not_dxf.dxf: DXF001 error: not an ASCII DXF file\n"));
  for (const std::string& id : rule_ids()) CHECK(contains(text, " " + id + " "));
  CHECK(run_cli({"check", "t_demo"}) == 1);  // a bad file inside a folder is an error finding
}

TEST(generate_writes_sample) {
  CHECK(run_cli({"generate", "branch", "t_gen.dxf"}) == 0);
  CHECK(read_file("t_gen.dxf") == sample("branch"));
  CHECK(run_cli({"generate", "no_such_sample", "t_gen2.dxf"}) == 2);
}

TEST(fmt_four_decimals) {
  CHECK(fmt(1.0) == "1.0000");
  CHECK(fmt(-2.5) == "-2.5000");
  CHECK(fmt(-0.00001) == "0.0000");
  CHECK(fmt(361.681409) == "361.6814");
}

int main(int argc, char** argv) { return check::run_all(argc, argv); }
