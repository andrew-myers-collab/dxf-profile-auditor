// geometry.cpp - arcs, bulges, bounding box, endpoint chaining, and area.
#include <cmath>
#include <map>
#include <numeric>
#include <utility>

#include "dxfaudit.h"

namespace dxa {

double dist(Vec a, Vec b) { return std::hypot(b.x - a.x, b.y - a.y); }

double Segment::length() const { return kind == Arc ? std::fabs(sweep) * radius : dist(p0, p1); }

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

static Vec arc_mid(const Segment& s) { return on_circle(s.center, s.radius, start_angle(s) + s.sweep / 2.0); }

bool same_geometry(const Segment& a, const Segment& b, double tol) {
  if (a.kind != b.kind) return false;
  bool same_ends = (dist(a.p0, b.p0) <= tol && dist(a.p1, b.p1) <= tol) ||
                   (dist(a.p0, b.p1) <= tol && dist(a.p1, b.p0) <= tol);
  if (!same_ends) return false;
  if (a.kind == Segment::Line) return true;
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
