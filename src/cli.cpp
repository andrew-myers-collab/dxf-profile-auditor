// cli.cpp - command line: check, stats, svg, generate, demo.
#include <algorithm>
#include <cctype>
#include <cerrno>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <ostream>

#include "dxfaudit.h"

#ifdef _WIN32
#include <direct.h>
#else
#include <sys/stat.h>
#endif

namespace dxa {
namespace {

namespace fs = std::filesystem;

const char* kUsage =
    "usage:\n"
    "  dxfaudit check PATH... [--tol T] [--format text|json] [--disable ID,ID]\n"
    "  dxfaudit stats FILE [--tol T] [--format text|json]\n"
    "  dxfaudit svg FILE -o OUT.svg [--tol T]\n"
    "  dxfaudit generate NAME OUT.dxf\n"
    "  dxfaudit demo DIR\n"
    "  dxfaudit --help | --version\n"
    "  dxfaudit demo DIR --extended          (also writes and checks the extra samples)\n"
    "  check, stats, svg, and demo also take:\n"
    "    --measure-curves                    measure ELLIPSE and SPLINE (else GEO006)\n"
    "    --expand-blocks                     expand INSERT from the BLOCKS section (else GEO007)\n"
    "    --layers L,L                        only these layers form contours\n"
    "    --ignore-layers L,L                 leave these layers out (wins over --layers)\n"
    "PATH is a .dxf file or a folder (all *.dxf, not recursive). Default --tol 0.001.\n"
    "Exit codes: 0 no errors, 1 error findings, 2 usage error or bad file.\n";

int usage_error(std::ostream& err, const std::string& msg) {
  err << "dxfaudit: " << msg << '\n' << kUsage;
  return 2;
}

bool make_dir(const std::string& p) {
#ifdef _WIN32
  return _mkdir(p.c_str()) == 0 || errno == EEXIST;
#else
  return mkdir(p.c_str(), 0755) == 0 || errno == EEXIST;
#endif
}

bool ends_with_dxf(const std::string& n) {
  if (n.size() < 4) return false;
  std::string ext = n.substr(n.size() - 4);
  for (char& c : ext) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  return ext == ".dxf";
}

// List *.dxf in a folder, sorted by name. Returns false when PATH is not a folder.
bool list_dxf(const std::string& dir, std::vector<std::string>& files) {
  std::error_code ec;
  fs::directory_iterator it(dir, ec);
  if (ec) return false;
  std::vector<std::string> names;
  for (; it != fs::directory_iterator(); it.increment(ec)) {
    if (ec) break;
    std::string n = it->path().filename().string();
    if (ends_with_dxf(n)) names.push_back(n);
  }
  std::sort(names.begin(), names.end());
  for (const std::string& n : names) files.push_back((fs::path(dir) / n).generic_string());
  return true;
}

bool write_file(const std::string& path, const std::string& text) {
  std::ofstream f(path, std::ios::binary);
  f << text;
  return static_cast<bool>(f);
}

// Split "A,B,,C" into names; empty names are dropped.
std::vector<std::string> split_list(const std::string& s) {
  std::vector<std::string> out;
  std::string list = s + ",";
  size_t start = 0, comma;
  while ((comma = list.find(',', start)) != std::string::npos) {
    std::string item = list.substr(start, comma - start);
    start = comma + 1;
    if (!item.empty()) out.push_back(item);
  }
  return out;
}

bool known_rule(const std::string& id) {
  const std::vector<std::string>& a = rule_ids();
  const std::vector<std::string>& b = extra_rule_ids();
  return std::find(a.begin(), a.end(), id) != a.end() || std::find(b.begin(), b.end(), id) != b.end();
}

struct Input {
  std::string path;
  bool from_folder;
};

// A bad file named on the command line gives exit 2. A bad file found in a folder
// is a DXF001 error finding (exit 1), so the other files in the folder still get checked.
int check(const std::vector<std::string>& paths, const Options& opt, bool json, std::ostream& out,
          std::ostream& err) {
  std::vector<Input> inputs;
  for (const std::string& p : paths) {
    std::vector<std::string> files;
    if (list_dxf(p, files)) {
      for (const std::string& f : files) inputs.push_back(Input{f, true});
    } else {
      inputs.push_back(Input{p, false});
    }
  }
  std::vector<Report> reps;
  bool bad = false;
  int errors = 0, warnings = 0;
  for (const Input& in : inputs) {
    Report r = audit_file(in.path, opt);
    if (!r.ok && !in.from_folder) bad = true;
    errors += count_errors(r);
    warnings += count_warnings(r);
    if (!json) write_text(out, r);
    reps.push_back(r);
  }
  if (json)
    write_json(out, reps, true);
  else
    out << reps.size() << " file(s), " << errors << " error(s), " << warnings << " warning(s)\n";
  (void)err;
  if (bad) return 2;
  return errors > 0 ? 1 : 0;
}

}  // namespace

int run(const std::vector<std::string>& args, std::ostream& out, std::ostream& err) {
  if (args.empty()) return usage_error(err, "missing sub-command");
  const std::string& cmd = args[0];
  if (cmd == "--help" || cmd == "-h") {
    out << kUsage;
    return 0;
  }
  if (cmd == "--version") {
    out << "dxfaudit " << kVersion << '\n';
    return 0;
  }

  Options opt;
  bool json = false, extended = false;
  std::string outfile;
  std::vector<std::string> pos;
  for (size_t i = 1; i < args.size(); ++i) {
    const std::string& a = args[i];
    bool has_value = i + 1 < args.size();
    if (a == "--help" || a == "-h") {
      out << kUsage;
      return 0;
    } else if (a == "--tol") {
      if (!has_value) return usage_error(err, "--tol needs a value");
      const std::string& v = args[++i];
      char* end = nullptr;
      opt.tol = std::strtod(v.c_str(), &end);
      if (v.empty() || *end != '\0' || !(opt.tol > 0)) return usage_error(err, "--tol needs a positive number");
    } else if (a == "--format") {
      if (!has_value) return usage_error(err, "--format needs a value");
      const std::string& v = args[++i];
      if (v != "text" && v != "json") return usage_error(err, "--format must be text or json");
      json = v == "json";
    } else if (a == "--disable") {
      if (!has_value) return usage_error(err, "--disable needs a value");
      std::string list = args[++i] + ",";
      size_t start = 0, comma;
      while ((comma = list.find(',', start)) != std::string::npos) {
        std::string id = list.substr(start, comma - start);
        start = comma + 1;
        if (id.empty()) continue;
        if (!known_rule(id)) return usage_error(err, "unknown rule ID " + id);
        opt.disabled.push_back(id);
      }
    } else if (a == "--measure-curves") {
      opt.measure_curves = true;
    } else if (a == "--expand-blocks") {
      opt.expand_blocks = true;
    } else if (a == "--extended") {
      extended = true;
    } else if (a == "--layers" || a == "--ignore-layers") {
      if (!has_value) return usage_error(err, a + " needs a value");
      std::vector<std::string> names = split_list(args[++i]);
      if (names.empty()) return usage_error(err, a + " needs at least one layer name");
      if (a == "--layers")
        opt.layers = names;
      else
        opt.ignore_layers = names;
    } else if (a == "-o") {
      if (!has_value) return usage_error(err, "-o needs a value");
      outfile = args[++i];
    } else if (a.size() > 1 && a[0] == '-') {
      return usage_error(err, "unknown option " + a);
    } else {
      pos.push_back(a);
    }
  }

  if (extended && cmd != "demo") return usage_error(err, "--extended is for demo only");
  if (cmd == "check") {
    if (pos.empty()) return usage_error(err, "check needs at least one PATH");
    return check(pos, opt, json, out, err);
  }
  if (cmd == "stats" || cmd == "svg") {
    if (pos.size() != 1) return usage_error(err, cmd + " needs exactly one FILE");
    if (cmd == "svg" && outfile.empty()) return usage_error(err, "svg needs -o OUT.svg");
    Report r = audit_file(pos[0], opt);
    if (!r.ok) {
      write_text(err, r);
      return 2;
    }
    if (cmd == "svg") {
      if (!write_file(outfile, make_svg(r))) {
        err << "dxfaudit: cannot write " << outfile << '\n';
        return 2;
      }
      out << "wrote " << outfile << " (" << r.closed << " closed, " << r.open << " open contour(s), "
          << r.open_ends.size() << " open end(s))\n";
      return 0;
    }
    if (json)
      write_json(out, {r}, false);
    else
      write_stats(out, r);
    return 0;
  }
  if (cmd == "generate") {
    if (pos.size() != 2) return usage_error(err, "generate needs NAME and OUT.dxf");
    std::string text;
    if (!sample_dxf(pos[0], text)) {
      std::string names;
      for (const std::string& n : sample_names()) names += " " + n;
      for (const std::string& n : extra_sample_names()) names += " " + n;
      return usage_error(err, "unknown sample " + pos[0] + "; names:" + names);
    }
    if (!write_file(pos[1], text)) {
      err << "dxfaudit: cannot write " << pos[1] << '\n';
      return 2;
    }
    out << "wrote " << pos[1] << '\n';
    return 0;
  }
  if (cmd == "demo") {
    if (pos.size() != 1) return usage_error(err, "demo needs DIR");
    if (!make_dir(pos[0])) {
      err << "dxfaudit: cannot create " << pos[0] << '\n';
      return 2;
    }
    std::vector<std::string> names = sample_names();
    if (extended) names.insert(names.end(), extra_sample_names().begin(), extra_sample_names().end());
    for (const std::string& n : names) {
      std::string text, path = (fs::path(pos[0]) / (n + ".dxf")).generic_string();
      sample_dxf(n, text);
      if (!write_file(path, text)) {
        err << "dxfaudit: cannot write " << path << '\n';
        return 2;
      }
    }
    check({pos[0]}, opt, false, out, err);
    return 0;  // the samples have findings on purpose
  }
  return usage_error(err, "unknown sub-command " + cmd);
}

}  // namespace dxa
