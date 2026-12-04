// dxfaudit.h - shared types and functions for the dxfaudit tool.
#pragma once

#include <iosfwd>
#include <sstream>
#include <string>
#include <vector>

namespace dxa {

constexpr double kPi = 3.14159265358979323846;
constexpr const char* kVersion = "1.0.0";

struct Vec {
  double x = 0, y = 0;
};
double dist(Vec a, Vec b);

// One 2D profile piece: a straight line, a circular arc, or a measured curve.
struct Segment {
  enum Kind { Line, Arc, Curve };
  Kind kind = Line;
  Vec p0, p1, center;
  double radius = 0;
  double sweep = 0;     // signed radians, positive = counterclockwise
  int entity = 0;       // 1-based entity number in the ENTITIES section
  std::vector<Vec> pts; // Curve only: flattened points from p0 to p1
  double len = 0;       // Curve only: measured length
  double length() const;
};

struct Circle {
  Vec center;
  double radius = 0;
  int entity = 0;
};

struct Entity {
  std::string type, handle, layer;
};

struct Finding {
  std::string rule;
  bool error = true;
  int entity = 0;  // 0 = finding for the whole file
  std::string message;
  double x = 0, y = 0;
};

// Parse result: measured geometry plus findings found while reading.
struct Drawing {
  bool ok = true;   // false: not an ASCII DXF file
  int units = -1;   // -1: $INSUNITS missing
  std::vector<Entity> entities;
  std::vector<Segment> segments;
  std::vector<Circle> circles;
  std::vector<Finding> findings;
};

struct Options {
  double tol = 0.001;
  std::vector<std::string> disabled;
  bool measure_curves = false;             // --measure-curves: measure ELLIPSE and SPLINE
  bool expand_blocks = false;              // --expand-blocks: expand INSERT
  std::vector<std::string> layers;         // --layers: only these layers form contours
  std::vector<std::string> ignore_layers;  // --ignore-layers: leave these layers out
};

Drawing parse_dxf(const std::string& text, double tol);
Drawing parse_dxf(const std::string& text, const Options& opt);

// Geometry helpers.
Segment make_arc(Vec c, double r, double start_deg, double end_deg, int entity);
Segment make_bulge(Vec a, Vec b, double bulge, int entity);
bool same_geometry(const Segment& a, const Segment& b, double tol);
// Ellipse c + cos(t) u + sin(t) v for t from t0 to t0 + sweep. Length by Simpson's rule.
Segment make_ellipse(Vec c, Vec u, Vec v, double t0, double sweep, int entity);
// B-spline by de Boor's algorithm (rational when weights are given). False for bad data.
bool make_spline(int degree, const std::vector<double>& knots, const std::vector<Vec>& ctrl,
                 const std::vector<double>& weights, int entity, Segment& out);

struct Box {
  double xmin = 0, ymin = 0, xmax = 0, ymax = 0;
  bool empty = true;
  void add(Vec p);
  void add(const Segment& s);
};

struct Contour {
  std::vector<int> segs;
  bool closed = false;
};

// Endpoint graph. An "end" is segment * 2 + (0 for p0, 1 for p1).
struct Graph {
  std::vector<Vec> node_pos;
  std::vector<std::vector<int>> node_ends;
  std::vector<int> end_node;  // -1 when the segment is not used
  std::vector<Contour> contours;
};
Graph build_graph(const std::vector<Segment>& segs, const std::vector<bool>& use, double tol);
double contour_area(const Graph& g, const std::vector<Segment>& segs, const Contour& c);

struct Report {
  std::string file;
  bool ok = true;
  std::string units;
  Box box;
  double cut_length = 0, outer_area = 0;
  int contours = 0, closed = 0, open = 0;
  std::vector<Finding> findings;
  Drawing dwg;
  std::vector<int> seg_state;  // 0 = not in a contour, 1 = closed, 2 = open
  std::vector<Vec> open_ends;
};

const std::vector<std::string>& rule_ids();
const std::vector<std::string>& extra_rule_ids();  // rules added after version 1.0.0
Report audit(const std::string& file, const std::string& text, const Options& opt);
Report audit_file(const std::string& path, const Options& opt);
int count_errors(const Report& r);
int count_warnings(const Report& r);

// Output.
std::string fmt(double v);
void write_text(std::ostream& o, const Report& r);
void write_stats(std::ostream& o, const Report& r);
void write_json(std::ostream& o, const std::vector<Report>& reps, bool with_findings);
std::string make_svg(const Report& r);

// Writes simple ASCII DXF text. Used by the sample generator and the tests.
class DxfWriter {
 public:
  explicit DxfWriter(int units = 4);  // units < 0: no $INSUNITS in the header
  void line(Vec a, Vec b);
  void arc(Vec c, double r, double start_deg, double end_deg);
  void circle(Vec c, double r);
  void lwpoly(const std::vector<Vec>& pts, const std::vector<double>& bulges, bool closed);
  void polyline(const std::vector<Vec>& pts, const std::vector<double>& bulges, bool closed);
  void other(const std::string& type, Vec at);
  void extrusion(double x, double y, double z);  // applies to the next entity only
  void ellipse(Vec c, Vec major, double ratio, double t0, double t1);
  void spline(int degree, const std::vector<double>& knots, const std::vector<Vec>& ctrl,
              const std::vector<double>& weights = {});
  void insert(const std::string& name, Vec at, double sx = 1, double sy = 1, double rot_deg = 0);
  void begin_block(const std::string& name, Vec base);  // next entities go into this block
  void end_block();
  void layer(const std::string& name);  // layer of the next entities (default CUT)
  std::string str() const;

 private:
  void begin(const std::string& type);
  void pair(int code, const std::string& value);
  void num(int code, double v);
  std::ostringstream body_, blocks_;
  bool in_block_ = false;
  std::string layer_ = "CUT";
  int units_;
  int next_handle_ = 0x1A;
  bool has_ext_ = false;
  double ext_[3] = {0, 0, 1};
};

const std::vector<std::string>& sample_names();
const std::vector<std::string>& extra_sample_names();  // samples added after version 1.0.0
bool sample_dxf(const std::string& name, std::string& out);

int run(const std::vector<std::string>& args, std::ostream& out, std::ostream& err);

}  // namespace dxa
