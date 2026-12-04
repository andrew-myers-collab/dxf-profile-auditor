// audit.cpp - apply the rules and compute the metrics for one file.
#include <algorithm>
#include <cmath>
#include <fstream>
#include <sstream>

#include "dxfaudit.h"

namespace dxa {
namespace {

std::string units_name(int u) {
  if (u == 4) return "mm";
  if (u == 1) return "inch";
  if (u <= 0) return "unitless";
  return "code " + std::to_string(u);
}

std::string pt(Vec p) { return "(" + fmt(p.x) + ", " + fmt(p.y) + ")"; }

void add(Report& r, const char* rule, bool error, int ent, const std::string& msg, Vec at) {
  Finding f;
  f.rule = rule;
  f.error = error;
  f.entity = ent;
  f.message = msg;
  f.x = at.x;
  f.y = at.y;
  r.findings.push_back(f);
}

struct OpenEnd {
  Vec p;
  int entity;
};

void analyze(Report& r, double tol) {
  const Drawing& d = r.dwg;
  const std::vector<Segment>& segs = d.segments;
  r.units = units_name(d.units);
  if (d.units < 0)
    add(r, "UNIT001", false, 0, "$INSUNITS is missing; units are unknown", Vec{});
  else if (d.units == 0)
    add(r, "UNIT001", false, 0, "$INSUNITS is 0 (unitless)", Vec{});

  // GEO002: a later copy is reported and left out of the contours.
  std::vector<bool> use(segs.size(), true);
  for (size_t i = 0; i < segs.size(); ++i) {
    for (size_t j = 0; j < i; ++j) {
      if (use[j] && same_geometry(segs[i], segs[j], tol)) {
        use[i] = false;
        add(r, "GEO002", true, segs[i].entity, "duplicate of entity #" + std::to_string(segs[j].entity),
            segs[i].p0);
        break;
      }
    }
  }
  std::vector<bool> circle_use(d.circles.size(), true);
  for (size_t i = 0; i < d.circles.size(); ++i) {
    for (size_t j = 0; j < i; ++j) {
      const Circle &a = d.circles[i], &b = d.circles[j];
      if (circle_use[j] && dist(a.center, b.center) <= tol && std::fabs(a.radius - b.radius) <= tol) {
        circle_use[i] = false;
        add(r, "GEO002", true, a.entity, "duplicate of entity #" + std::to_string(b.entity), a.center);
        break;
      }
    }
  }

  // Metrics. Cut length counts every measured entity, duplicates too.
  for (const Segment& s : segs) {
    r.cut_length += s.length();
    r.box.add(s);
  }
  for (const Circle& c : d.circles) {
    r.cut_length += 2.0 * kPi * c.radius;
    r.box.add(Vec{c.center.x - c.radius, c.center.y - c.radius});
    r.box.add(Vec{c.center.x + c.radius, c.center.y + c.radius});
  }

  Graph g = build_graph(segs, use, tol);
  r.seg_state.assign(segs.size(), 0);
  for (const Contour& c : g.contours) {
    ++r.contours;
    if (c.closed) {
      ++r.closed;
      r.outer_area = std::max(r.outer_area, std::fabs(contour_area(g, segs, c)));
    }
    for (int s : c.segs) r.seg_state[s] = c.closed ? 1 : 2;
  }
  for (size_t i = 0; i < d.circles.size(); ++i) {
    if (!circle_use[i]) continue;
    ++r.contours;
    ++r.closed;
    r.outer_area = std::max(r.outer_area, kPi * d.circles[i].radius * d.circles[i].radius);
  }
  r.open = r.contours - r.closed;

  // GEO001: one finding per node of degree 1.
  std::vector<OpenEnd> ends;
  for (size_t s = 0; s < segs.size(); ++s) {
    for (int e = 0; e < 2; ++e) {
      int n = g.end_node[s * 2 + e];
      if (n < 0 || g.node_ends[n].size() != 1) continue;
      Vec p = g.node_pos[n];
      ends.push_back(OpenEnd{p, segs[s].entity});
      r.open_ends.push_back(p);
      add(r, "GEO001", true, segs[s].entity, "open contour end at " + pt(p), p);
    }
  }

  // GEO004: two open ends closer than 10 * tol but farther than tol.
  for (size_t i = 0; i < ends.size(); ++i) {
    for (size_t j = i + 1; j < ends.size(); ++j) {
      double gap = dist(ends[i].p, ends[j].p);
      if (gap > tol && gap < 10.0 * tol)
        add(r, "GEO004", false, ends[i].entity,
            "near miss: open ends " + pt(ends[i].p) + " and " + pt(ends[j].p) + " are " + fmt(gap) +
                " apart (entity #" + std::to_string(ends[j].entity) + ")",
            ends[i].p);
    }
  }

  // GEO005: three or more entity ends meet at one node.
  for (size_t n = 0; n < g.node_ends.size(); ++n) {
    size_t deg = g.node_ends[n].size();
    if (deg >= 3)
      add(r, "GEO005", true, segs[g.node_ends[n][0] / 2].entity,
          "branch: " + std::to_string(deg) + " entity ends meet at " + pt(g.node_pos[n]), g.node_pos[n]);
  }

  if (r.closed == 0) add(r, "GEO008", true, 0, "no closed contour in file", Vec{});
}

}  // namespace

const std::vector<std::string>& rule_ids() {
  static const std::vector<std::string> ids = {"GEO001", "GEO002", "GEO003", "GEO004", "GEO005", "GEO006",
                                               "GEO007", "GEO008", "GEO009", "UNIT001"};
  return ids;
}

const std::vector<std::string>& extra_rule_ids() {
  static const std::vector<std::string> ids = {"BLK001", "BLK002", "BLK003", "LAY001"};
  return ids;
}

Report audit(const std::string& file, const std::string& text, const Options& opt) {
  Report r;
  r.file = file;
  r.dwg = parse_dxf(text, opt);
  r.ok = r.dwg.ok;
  r.findings = r.dwg.findings;
  if (r.ok) analyze(r, opt.tol);

  const std::vector<std::string>& off = opt.disabled;
  r.findings.erase(std::remove_if(r.findings.begin(), r.findings.end(),
                                  [&](const Finding& f) {
                                    return std::find(off.begin(), off.end(), f.rule) != off.end();
                                  }),
                   r.findings.end());
  std::stable_sort(r.findings.begin(), r.findings.end(),
                   [](const Finding& a, const Finding& b) { return a.rule < b.rule; });
  return r;
}

Report audit_file(const std::string& path, const Options& opt) {
  std::ifstream in(path, std::ios::binary);
  if (!in) {
    Report r;
    r.file = path;
    r.ok = false;
    add(r, "DXF001", true, 0, "cannot read file", Vec{});
    return r;
  }
  std::ostringstream ss;
  ss << in.rdbuf();
  return audit(path, ss.str(), opt);
}

int count_errors(const Report& r) {
  return static_cast<int>(std::count_if(r.findings.begin(), r.findings.end(), [](const Finding& f) { return f.error; }));
}

int count_warnings(const Report& r) { return static_cast<int>(r.findings.size()) - count_errors(r); }

}  // namespace dxa
