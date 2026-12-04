// geometry.cpp - arcs, bulges, bounding box, endpoint chaining, and area.
#include <cmath>
#include <map>
#include <numeric>
#include <utility>

#include "dxfaudit.h"

namespace dxa {

double dist(Vec a, Vec b) { return std::hypot(b.x - a.x, b.y - a.y); }

double Segment::length() const {
  if (kind == Arc) return std::fabs(sweep) * radius;
  return kind == Curve ? len : dist(p0, p1);
}

static double start_angle(const Segment& s) { return std::atan2(s.p0.y - s.center.y, s.p0.x - s.center.x); }

static Vec on_circle(Vec c, double r, double a) { return Vec{c.x + r * std::cos(a), c.y + r * std::sin(a)}; }

// Sweep = (end - start) normalized to (0, 360] degrees, counterclockwise.
Segment make_arc(Vec c, double r, double start_deg, double end_deg, int entity) {
  double sw = std::fmod(end_deg - start_deg, 360.0);
  if (sw <= 0) sw += 360.0;
  Segment s;
  s.kind = Segment::Arc;
  s.center = c;
  s.radius = r;
  s.sweep = sw * kPi / 180.0;
  s.entity = entity;
  s.p0 = on_circle(c, r, start_deg * kPi / 180.0);
  s.p1 = on_circle(c, r, end_deg * kPi / 180.0);
  return s;
}

// Bulge b from a to b: theta = 4 atan(b), r = c / (2 |sin(theta/2)|).
Segment make_bulge(Vec a, Vec b, double bulge, int entity) {
  Segment s;
  s.kind = Segment::Arc;
  s.p0 = a;
  s.p1 = b;
  s.entity = entity;
  double c = dist(a, b);
  double theta = 4.0 * std::atan(bulge);
  s.sweep = theta;
  s.radius = c / (2.0 * std::fabs(std::sin(theta / 2.0)));
  double h = c / (2.0 * std::tan(theta / 2.0));  // signed offset of the center from the chord midpoint
  Vec n{-(b.y - a.y) / c, (b.x - a.x) / c};       // left normal of the chord
  s.center = Vec{(a.x + b.x) / 2.0 + n.x * h, (a.y + b.y) / 2.0 + n.y * h};
  return s;
}

// Point on the ellipse at parameter t.
static Vec ellipse_at(Vec c, Vec u, Vec v, double t) {
  double ct = std::cos(t), st = std::sin(t);
  return Vec{c.x + ct * u.x + st * v.x, c.y + ct * u.y + st * v.y};
}

// Speed |dP/dt| on the ellipse at parameter t.
static double ellipse_speed(Vec u, Vec v, double t) {
  double ct = std::cos(t), st = std::sin(t);
  return std::hypot(-st * u.x + ct * v.x, -st * u.y + ct * v.y);
}

Segment make_ellipse(Vec c, Vec u, Vec v, double t0, double sweep, int entity) {
  Segment s;
  s.kind = Segment::Curve;
  s.entity = entity;
  // Composite Simpson's rule with 1024 intervals.
  const int kSimpson = 1024;
  double h = sweep / kSimpson;
  double sum = ellipse_speed(u, v, t0) + ellipse_speed(u, v, t0 + sweep);
  for (int i = 1; i < kSimpson; ++i) sum += (i % 2 ? 4.0 : 2.0) * ellipse_speed(u, v, t0 + i * h);
  s.len = std::fabs(sum * h / 3.0);
  // Flatten with 64 points per full turn (pro rata), at least 2 intervals.
  int n = static_cast<int>(std::ceil(64.0 * std::fabs(sweep) / (2.0 * kPi) - 1e-9));
  if (n < 2) n = 2;
  for (int i = 0; i <= n; ++i) s.pts.push_back(ellipse_at(c, u, v, t0 + sweep * i / n));
  s.p0 = s.pts.front();
  s.p1 = s.pts.back();
  return s;
}

// De Boor's algorithm in homogeneous coordinates. The caller checks the data.
static Vec de_boor(int p, const std::vector<double>& t, const std::vector<Vec>& ctrl, const std::vector<double>& w,
                   double u) {
  int n = static_cast<int>(ctrl.size());
  int k = p;  // last non-empty knot span [t[k], t[k+1]) that starts at or before u
  for (int i = p; i < n; ++i)
    if (t[i] <= u && t[i] < t[i + 1]) k = i;
  size_t m = static_cast<size_t>(p) + 1;
  std::vector<double> dx(m), dy(m), dw(m);
  for (int j = 0; j <= p; ++j) {
    int i = j + k - p;
    double wi = w.empty() ? 1.0 : w[i];
    dx[j] = ctrl[i].x * wi;
    dy[j] = ctrl[i].y * wi;
    dw[j] = wi;
  }
  for (int r = 1; r <= p; ++r) {
    for (int j = p; j >= r; --j) {
      double lo = t[j + k - p], hi = t[j + 1 + k - r];
      double a = (u - lo) / (hi - lo);
      dx[j] = (1 - a) * dx[j - 1] + a * dx[j];
      dy[j] = (1 - a) * dy[j - 1] + a * dy[j];
      dw[j] = (1 - a) * dw[j - 1] + a * dw[j];
    }
  }
  return Vec{dx[p] / dw[p], dy[p] / dw[p]};
}

bool make_spline(int degree, const std::vector<double>& knots, const std::vector<Vec>& ctrl,
                 const std::vector<double>& weights, int entity, Segment& out) {
  int p = degree;
  int n = static_cast<int>(ctrl.size());
  if (p < 1 || p > n - 1 || static_cast<int>(knots.size()) != n + p + 1) return false;
  if (!weights.empty() && static_cast<int>(weights.size()) != n) return false;
  for (double w : weights)
    if (!(w > 0)) return false;
  for (size_t i = 1; i < knots.size(); ++i)
    if (!(knots[i] >= knots[i - 1])) return false;  // also rejects NaN
  double a = knots[p], b = knots[n];
  if (!(b - a > 0)) return false;

  Segment s;
  s.kind = Segment::Curve;
  s.entity = entity;
  int steps = 16 * n;
  for (int i = 0; i <= steps; ++i) {
    double u = i == steps ? b : a + (b - a) * i / steps;
    s.pts.push_back(de_boor(p, knots, ctrl, weights, u));
  }
  for (size_t i = 1; i < s.pts.size(); ++i) s.len += dist(s.pts[i - 1], s.pts[i]);
  s.p0 = s.pts.front();
  s.p1 = s.pts.back();
  out = s;
  return true;
}

static Vec arc_mid(const Segment& s) { return on_circle(s.center, s.radius, start_angle(s) + s.sweep / 2.0); }

bool same_geometry(const Segment& a, const Segment& b, double tol) {
  if (a.kind != b.kind) return false;
  bool same_ends = (dist(a.p0, b.p0) <= tol && dist(a.p1, b.p1) <= tol) ||
                   (dist(a.p0, b.p1) <= tol && dist(a.p1, b.p0) <= tol);
  if (!same_ends) return false;
  if (a.kind == Segment::Line) return true;
  if (a.kind == Segment::Curve) {
    if (a.pts.size() != b.pts.size()) return false;
    bool same_dir = dist(a.p0, b.p0) <= tol;
    size_t n = a.pts.size();
    for (size_t i = 0; i < n; ++i)
      if (dist(a.pts[i], b.pts[same_dir ? i : n - 1 - i]) > tol) return false;
    return true;
  }
  // The midpoint check keeps an arc apart from its complement.
  return dist(a.center, b.center) <= tol && std::fabs(a.radius - b.radius) <= tol &&
         dist(arc_mid(a), arc_mid(b)) <= tol;
}

void Box::add(Vec p) {
  if (empty) {
    xmin = xmax = p.x;
    ymin = ymax = p.y;
    empty = false;
    return;
  }
  xmin = std::fmin(xmin, p.x);
  xmax = std::fmax(xmax, p.x);
  ymin = std::fmin(ymin, p.y);
  ymax = std::fmax(ymax, p.y);
}

// Endpoints, plus each axis extreme (0, 90, 180, 270 degrees) inside the arc sweep.
void Box::add(const Segment& s) {
  add(s.p0);
  add(s.p1);
  for (const Vec& p : s.pts) add(p);
  if (s.kind != Segment::Arc) return;
  double a0 = start_angle(s);
  for (int k = 0; k < 4; ++k) {
    double ax = k * kPi / 2.0;
    double d = std::fmod(s.sweep > 0 ? ax - a0 : a0 - ax, 2.0 * kPi);
    if (d < 0) d += 2.0 * kPi;
    if (d <= std::fabs(s.sweep)) add(on_circle(s.center, s.radius, ax));
  }
}

static int find_root(std::vector<int>& parent, int i) {
  while (parent[i] != i) {
    parent[i] = parent[parent[i]];
    i = parent[i];
  }
  return i;
}

// Snap endpoints into a grid with cell size tol. Points within tol share one node.
Graph build_graph(const std::vector<Segment>& segs, const std::vector<bool>& use, double tol) {
  Graph g;
  g.end_node.assign(segs.size() * 2, -1);
  std::map<std::pair<long long, long long>, std::vector<int>> grid;
  for (size_t s = 0; s < segs.size(); ++s) {
    if (!use[s]) continue;
    for (int e = 0; e < 2; ++e) {
      Vec p = e ? segs[s].p1 : segs[s].p0;
      long long cx = static_cast<long long>(std::floor(p.x / tol));
      long long cy = static_cast<long long>(std::floor(p.y / tol));
      int found = -1;
      for (long long dx = -1; dx <= 1 && found < 0; ++dx) {
        for (long long dy = -1; dy <= 1 && found < 0; ++dy) {
          auto it = grid.find({cx + dx, cy + dy});
          if (it == grid.end()) continue;
          for (int n : it->second) {
            if (dist(g.node_pos[n], p) <= tol) {
              found = n;
              break;
            }
          }
        }
      }
      if (found < 0) {
        found = static_cast<int>(g.node_pos.size());
        g.node_pos.push_back(p);
        g.node_ends.emplace_back();
        grid[{cx, cy}].push_back(found);
      }
      int end = static_cast<int>(s) * 2 + e;
      g.node_ends[found].push_back(end);
      g.end_node[end] = found;
    }
  }

  // A contour is a connected component of segments.
  std::vector<int> parent(segs.size());
  std::iota(parent.begin(), parent.end(), 0);
  for (const auto& ends : g.node_ends)
    for (size_t i = 1; i < ends.size(); ++i)
      parent[find_root(parent, ends[i] / 2)] = find_root(parent, ends[0] / 2);

  std::map<int, int> contour_of_root;
  for (size_t s = 0; s < segs.size(); ++s) {
    if (!use[s]) continue;
    int root = find_root(parent, static_cast<int>(s));
    auto it = contour_of_root.find(root);
    if (it == contour_of_root.end()) {
      it = contour_of_root.emplace(root, static_cast<int>(g.contours.size())).first;
      g.contours.emplace_back();
    }
    g.contours[it->second].segs.push_back(static_cast<int>(s));
  }

  // Closed when every node has degree 2.
  for (Contour& c : g.contours) {
    c.closed = true;
    for (int s : c.segs)
      for (int e = 0; e < 2; ++e)
        if (g.node_ends[g.end_node[s * 2 + e]].size() != 2) c.closed = false;
  }
  return g;
}

// Signed area: shoelace over the nodes plus 0.5 r^2 (theta - sin theta) for each arc.
double contour_area(const Graph& g, const std::vector<Segment>& segs, const Contour& c) {
  if (c.segs.empty()) return 0;
  int s = c.segs[0];
  int out = 1;  // leave segment s by this end
  double area = 0;
  for (size_t step = 0; step < c.segs.size(); ++step) {
    int to = g.end_node[s * 2 + out];
    Vec a = g.node_pos[g.end_node[s * 2 + (1 - out)]];
    Vec b = g.node_pos[to];
    area += 0.5 * (a.x * b.y - b.x * a.y);
    const Segment& sg = segs[s];
    if (sg.kind == Segment::Arc) {
      double th = out == 1 ? sg.sweep : -sg.sweep;
      area += 0.5 * sg.radius * sg.radius * (th - std::sin(th));
    } else if (sg.kind == Segment::Curve && sg.pts.size() > 1) {
      // Area between the flattened curve and its chord, signed by the walk direction.
      double extra = 0;
      for (size_t i = 1; i < sg.pts.size(); ++i)
        extra += 0.5 * (sg.pts[i - 1].x * sg.pts[i].y - sg.pts[i].x * sg.pts[i - 1].y);
      const Vec &f = sg.pts.front(), &l = sg.pts.back();
      extra -= 0.5 * (f.x * l.y - l.x * f.y);
      area += out == 1 ? extra : -extra;
    }
    int next = -1;
    for (int k : g.node_ends[to])
      if (k != s * 2 + out) {
        next = k;
        break;
      }
    if (next < 0) break;
    s = next / 2;
    out = 1 - next % 2;
  }
  return area;
}

}  // namespace dxa
