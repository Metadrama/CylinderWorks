#include "engine/core/parametric_2t.h"
#include "engine/core/mechanism.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <deque>
#include <numeric>
#include <utility>
#include <vector>

namespace engine {
namespace {

constexpr double pi = 3.14159265358979323846;

struct P3 { double x, y, z; };
P3 operator+(P3 a, P3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
P3 operator-(P3 a, P3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
P3 operator*(P3 a, double k) { return {a.x * k, a.y * k, a.z * k}; }
double Dot(P3 a, P3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
P3 Cross(P3 a, P3 b) {
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}
double Length(P3 a) { return std::sqrt(Dot(a, a)); }
P3 Normalize(P3 a) {
    const double l = Length(a);
    return l > 1e-12 ? a * (1.0 / l) : P3{0, 1, 0};
}

struct V { double x, y, z, nx, ny, nz; };

struct Mesh {
    std::vector<V> verts;
    std::vector<uint32_t> idx;

    void addTri(P3 a, P3 b, P3 c, P3 na, P3 nb, P3 nc) {
        P3 g = Cross(b - a, c - a);
        if (Length(g) < 1e-10) return;
        if (Dot(g, na + nb + nc) < 0) {
            std::swap(b, c);
            std::swap(nb, nc);
        }
        na = Normalize(na); nb = Normalize(nb); nc = Normalize(nc);
        const uint32_t i = static_cast<uint32_t>(verts.size());
        verts.push_back({a.x, a.y, a.z, na.x, na.y, na.z});
        verts.push_back({b.x, b.y, b.z, nb.x, nb.y, nb.z});
        verts.push_back({c.x, c.y, c.z, nc.x, nc.y, nc.z});
        idx.push_back(i); idx.push_back(i + 1); idx.push_back(i + 2);
    }
    void addQuad(P3 a, P3 b, P3 c, P3 d, P3 na, P3 nb, P3 nc, P3 nd) {
        addTri(a, b, c, na, nb, nc);
        addTri(a, c, d, na, nc, nd);
    }
    void addFlatTri(P3 a, P3 b, P3 c, P3 want) {
        P3 g = Cross(b - a, c - a);
        if (Length(g) < 1e-10) return;
        if (Dot(g, want) < 0) {
            std::swap(b, c);
            g = g * -1.0;
        }
        const P3 n = Normalize(g);
        addTri(a, b, c, n, n, n);
    }
    void addFlatQuad(P3 a, P3 b, P3 c, P3 d, P3 want) {
        addFlatTri(a, b, c, want);
        addFlatTri(a, c, d, want);
    }
};

// Append src transformed by translation t, optionally mirrored across z=0.
void AppendMesh(Mesh& dest, const Mesh& src, P3 t = {0, 0, 0}, bool mirrorZ = false) {
    const uint32_t base = static_cast<uint32_t>(dest.verts.size());
    for (const auto& v : src.verts) {
        dest.verts.push_back({v.x + t.x, v.y + t.y, (mirrorZ ? -v.z : v.z) + t.z,
                              v.nx, v.ny, mirrorZ ? -v.nz : v.nz});
    }
    for (size_t i = 0; i < src.idx.size(); i += 3) {
        const uint32_t a = base + src.idx[i], b = base + src.idx[i + 1], c = base + src.idx[i + 2];
        dest.idx.push_back(a);
        dest.idx.push_back(mirrorZ ? c : b);
        dest.idx.push_back(mirrorZ ? b : c);
    }
}

// Closed 2D profile point: radial coordinate r and axial coordinate s.
struct P2 { double r, s; };
enum Axis { AY, AZ, AX };

P3 Cyl(double r, double y, double theta) {
    return {r * std::cos(theta), y, r * std::sin(theta)};
}
P3 CylZ(double r, double z, double theta) {
    return {r * std::cos(theta), r * std::sin(theta), z};
}

void AddLathe(Mesh& m, std::vector<P2> profile, Axis axis, double theta0, double theta1,
              int segments, bool flat = false) {
    if (profile.size() < 3 || segments < 3) return;
    double area = 0;
    for (size_t i = 0; i < profile.size(); ++i) {
        const P2 a = profile[i], b = profile[(i + 1) % profile.size()];
        area += a.r * b.s - b.r * a.s;
    }
    if (area < 0) {
        for (size_t i = 0, j = profile.size(); i + 1 < j; ++i, --j)
            std::swap(profile[i], profile[j - 1]);
    }
    const auto pos = [axis](double r, double s, double th) -> P3 {
        if (axis == AY) return P3{r * std::cos(th), s, r * std::sin(th)};
        if (axis == AZ) return P3{r * std::cos(th), r * std::sin(th), s};
        return P3{s, r * std::cos(th), r * std::sin(th)};
    };
    const auto nrm = [axis](double nr, double ns, double th) -> P3 {
        if (axis == AY) return P3{nr * std::cos(th), ns, nr * std::sin(th)};
        if (axis == AZ) return P3{nr * std::cos(th), nr * std::sin(th), ns};
        return P3{ns, nr * std::cos(th), nr * std::sin(th)};
    };
    const size_t n = profile.size();
    for (size_t i = 0; i < n; ++i) {
        const P2 A = profile[i], B = profile[(i + 1) % n];
        const double dr = B.r - A.r, ds = B.s - A.s;
        const double len = std::hypot(dr, ds);
        if (len < 1e-9) continue;
        const double nr = ds / len, ns = -dr / len;
        for (int j = 0; j < segments; ++j) {
            const double th0 = theta0 + (theta1 - theta0) * (static_cast<double>(j) / segments);
            const double th1 = theta0 + (theta1 - theta0) * (static_cast<double>(j + 1) / segments);
            if (flat) {
                const P3 when = nrm(nr, ns, (th0 + th1) * 0.5);
                const P3 a0 = pos(A.r, A.s, th0), b0 = pos(B.r, B.s, th0);
                const P3 b1 = pos(B.r, B.s, th1), a1 = pos(A.r, A.s, th1);
                m.addFlatTri(a0, b0, b1, when);
                m.addFlatTri(a0, b1, a1, when);
                continue;
            }
            if (A.r < 1e-9 && B.r < 1e-9) continue;
            if (A.r < 1e-9) {
                const P3 apex = pos(0, A.s, th0);
                const P3 na = nrm(nr, ns, th0);
                m.addTri(apex, pos(B.r, B.s, th0), pos(B.r, B.s, th1),
                         na, nrm(nr, ns, th0), nrm(nr, ns, th1));
            } else if (B.r < 1e-9) {
                const P3 apex = pos(0, B.s, th0);
                const P3 nb = nrm(nr, ns, th0);
                m.addTri(pos(A.r, A.s, th0), apex, pos(A.r, A.s, th1),
                         nrm(nr, ns, th0), nb, nrm(nr, ns, th1));
            } else {
                const P3 na = nrm(nr, ns, th0), nb = nrm(nr, ns, th1);
                m.addQuad(pos(A.r, A.s, th0), pos(B.r, B.s, th0),
                          pos(B.r, B.s, th1), pos(A.r, A.s, th1), na, na, nb, nb);
            }
        }
    }
}

void AddRing(Mesh& m, Axis axis, double rIn, double rOut, double s0, double s1,
             P3 center, int segments = 48) {
    if (rOut <= rIn || s1 <= s0) return;
    Mesh tmp;
    AddLathe(tmp, {{rIn, s0}, {rOut, s0}, {rOut, s1}, {rIn, s1}}, axis, 0, 2 * pi, segments);
    AppendMesh(m, tmp, center);
}

double Cross2(P2 a, P2 b, P2 c) {
    return (b.r - a.r) * (c.s - a.s) - (b.s - a.s) * (c.r - a.r);
}
bool PointInTri(P2 p, P2 a, P2 b, P2 c) {
    return Cross2(a, b, p) >= -1e-9 && Cross2(b, c, p) >= -1e-9 && Cross2(c, a, p) >= -1e-9;
}
std::vector<std::array<P2, 3>> Triangulate(std::vector<P2> poly) {
    std::vector<std::array<P2, 3>> out;
    const int n = static_cast<int>(poly.size());
    if (n < 3) return out;
    double area = 0;
    for (int i = 0; i < n; ++i) {
        const P2 a = poly[i], b = poly[(i + 1) % n];
        area += a.r * b.s - b.r * a.s;
    }
    if (area < 0) {
        for (size_t i = 0, j = poly.size(); i + 1 < j; ++i, --j)
            std::swap(poly[i], poly[j - 1]);
    }
    std::vector<int> ids(static_cast<size_t>(n));
    std::iota(ids.begin(), ids.end(), 0);
    int guard = 0;
    while (ids.size() > 3 && guard++ < 4096) {
        bool clipped = false;
        const int count = static_cast<int>(ids.size());
        for (int i = 0; i < count; ++i) {
            const int ia = ids[(i + count - 1) % count], ib = ids[static_cast<size_t>(i)];
            const int ic = ids[static_cast<size_t>((i + 1) % count)];
            const P2 a = poly[static_cast<size_t>(ia)], b = poly[static_cast<size_t>(ib)];
            const P2 c = poly[static_cast<size_t>(ic)];
            if (Cross2(a, b, c) <= 1e-10) continue;
            bool ear = true;
            for (int id : ids) {
                if (id == ia || id == ib || id == ic) continue;
                if (PointInTri(poly[static_cast<size_t>(id)], a, b, c)) { ear = false; break; }
            }
            if (!ear) continue;
            out.push_back({a, b, c});
            ids.erase(ids.begin() + i);
            clipped = true;
            break;
        }
        if (!clipped) {
            // Degenerate input: drop the sharpest remaining convex corner.
            for (int i = 0; i < count; ++i) {
                const int ia = ids[(i + count - 1) % count], ib = ids[static_cast<size_t>(i)];
                const int ic = ids[static_cast<size_t>((i + 1) % count)];
                if (Cross2(poly[static_cast<size_t>(ia)], poly[static_cast<size_t>(ib)],
                           poly[static_cast<size_t>(ic)]) > 0) {
                    out.push_back({poly[static_cast<size_t>(ia)], poly[static_cast<size_t>(ib)],
                                   poly[static_cast<size_t>(ic)]});
                    ids.erase(ids.begin() + i);
                    clipped = true;
                    break;
                }
            }
            if (!clipped) break;
        }
    }
    if (ids.size() == 3)
        out.push_back({poly[static_cast<size_t>(ids[0])], poly[static_cast<size_t>(ids[1])],
                       poly[static_cast<size_t>(ids[2])]});
    return out;
}

struct Collector {
    int part = -1;
    struct Entry { int joint; unsigned modes; const char* material; int part; Mesh mesh; };
    // Deque keeps references stable while Build* holds several batch handles.
    std::deque<Entry> entries;
    Mesh& mesh(int joint, unsigned modes, const char* material) {
        for (auto& e : entries) {
            if (e.part == part && e.joint == joint && e.modes == modes &&
                std::strcmp(e.material, material) == 0) return e.mesh;
        }
        entries.push_back({joint, modes, material, part, {}});
        return entries.back().mesh;
    }
};

constexpr unsigned kBoth = kProceduralSection | kProceduralClosed;
// Joint2T indices (mirrors mechanism.h without pulling the solver in).
constexpr int kCrankJoint = 0, kRodJoint = 1, kPistonJoint = 2, kHousingJoint = 3;
constexpr int kReedJoint = 4, kPortsJoint = 5;

void BuildCrank(Collector& c, const Geometry2T& g) {
    const double R = g.radius;
    Mesh& crank = c.mesh(kCrankJoint, kBoth, "crank");
    Mesh& steel = c.mesh(kCrankJoint, kBoth, "steel");
    Mesh& bronze = c.mesh(kCrankJoint, kBoth, "bronze");
    Mesh& dark = c.mesh(kCrankJoint, kBoth, "dark");

    // Relieved web with turned face recesses, pair at z = +/-13..27. The outer
    // radius follows the throw so the web clears the crankcase for big strokes.
    const double ws = g.crankWebRadius / 40.0;
    const double r15 = 15.0 * ws, r33 = 33.0 * ws, r39 = 39.0 * ws, webR = g.crankWebRadius;
    const std::vector<P2> web = {
        {0, 13}, {r15, 13}, {r15, 14.5}, {r33, 14.5}, {r33, 13}, {r39, 13}, {webR, 14},
        {webR, 26}, {r39, 27}, {r33, 27}, {r33, 25.5}, {r15, 25.5}, {r15, 27}, {0, 27}
    };
    Mesh webMesh;
    AddLathe(webMesh, web, AZ, 0, 2 * pi, 72);
    AppendMesh(crank, webMesh);
    AppendMesh(crank, webMesh, {0, 0, 0}, true);

    // Crankpin with through bore, offset to the configured throw.
    AddRing(steel, AZ, 5.0, 11.0, -26.7, 26.7, {0, R, 0}, 48);
    // Bronze thrust collars against the rod eye.
    AddRing(bronze, AZ, 11.08, 13.6, 12.12, 12.94, {0, R, 0}, 40);
    AddRing(bronze, AZ, 11.08, 13.6, -12.94, -12.12, {0, R, 0}, 40);

    // Stepped shaft, pair mirrored across the centre plane.
    const std::vector<P2> shaft = {
        {0, 27}, {15, 27}, {15, 29}, {13, 29}, {13, 51}, {10, 51}, {10, 65}, {7, 65},
        {7, 74}, {5.5, 74}, {5.5, 78}, {0, 78}
    };
    Mesh shaftMesh;
    AddLathe(shaftMesh, shaft, AZ, 0, 2 * pi, 48);
    AppendMesh(steel, shaftMesh);
    AppendMesh(steel, shaftMesh, {0, 0, 0}, true);

    // Hex lock nut.
    const std::vector<P2> nut = {{0, 65}, {10.6, 65}, {10.6, 73}, {0, 73}};
    Mesh nutMesh;
    AddLathe(nutMesh, nut, AZ, 0, 2 * pi, 6, true);
    AppendMesh(dark, nutMesh);
    AppendMesh(dark, nutMesh, {0, 0, 0}, true);
}

struct LoftSection { double y, hx, hz; };
void AddLoft(Mesh& m, const std::vector<LoftSection>& s) {
    if (s.size() < 2) return;
    for (size_t i = 0; i + 1 < s.size(); ++i) {
        const LoftSection& A = s[i];
        const LoftSection& B = s[i + 1];
        const auto pa = [&](double sx, double sz) { return P3{sx * A.hx, A.y, sz * A.hz}; };
        const auto pb = [&](double sx, double sz) { return P3{sx * B.hx, B.y, sz * B.hz}; };
        m.addFlatQuad(pa(1, 1), pb(1, 1), pb(1, -1), pa(1, -1), {1, 0, 0});
        m.addFlatQuad(pa(-1, 1), pb(-1, 1), pb(-1, -1), pa(-1, -1), {-1, 0, 0});
        m.addFlatQuad(pa(1, 1), pa(-1, 1), pb(-1, 1), pb(1, 1), {0, 0, 1});
        m.addFlatQuad(pa(1, -1), pa(-1, -1), pb(-1, -1), pb(1, -1), {0, 0, -1});
    }
    const auto cap = [&](const LoftSection& A, double ny) {
        m.addFlatQuad({A.hx, A.y, A.hz}, {-A.hx, A.y, A.hz},
                      {-A.hx, A.y, -A.hz}, {A.hx, A.y, -A.hz}, {0, ny, 0});
    };
    cap(s.front(), -1);
    cap(s.back(), 1);
}

void BuildRod(Collector& c, const Geometry2T& g) {
    const double R = g.radius, pin = g.pinY;
    Mesh& steel = c.mesh(kRodJoint, kBoth, "steel");
    Mesh& bronze = c.mesh(kRodJoint, kBoth, "bronze");
    AddRing(steel, AZ, 11.09, 13.8, -12, 12, {0, R, 0}, 48);
    AddRing(steel, AZ, 10.4, 12.7, -10, 10, {0, pin, 0}, 48);
    AddRing(bronze, AZ, 9.55, 10.37, -10, 10, {0, pin, 0}, 40);
    AddLoft(steel, {{R + 8, 8.6, 6.4}, {R + 26, 6.0, 5.5}, {pin - 10, 5.0, 5.0}});
}

void BuildPiston(Collector& c, const Geometry2T& g) {
    Mesh& body = c.mesh(kPistonJoint, kBoth, "piston");
    Mesh& dark = c.mesh(kPistonJoint, kBoth, "dark");
    Mesh& steel = c.mesh(kPistonJoint, kBoth, "steel");
    const double crown = g.crownY;
    const double Rp = g.bore * 0.5 - 0.2;
    const double rPocket = Rp - 3.8;
    const double bottom = crown - g.pistonHeight;
    const double pocketTop = crown - 5.0;
    const double groA = crown - 8.5, groB = crown -4.5;
    const double rGroove = Rp - 1.9;

    const std::vector<P2> profile = {
        {0, pocketTop}, {rPocket, pocketTop}, {rPocket, bottom}, {Rp, bottom},
        {Rp, groA}, {rGroove, groA}, {rGroove, groA + 1.8}, {Rp, groA + 1.8},
        {Rp, groB}, {rGroove, groB}, {rGroove, groB + 1.8}, {Rp, groB + 1.8},
        {Rp, crown - 0.7}, {Rp - 0.7, crown}, {0, crown}
    };
    AddLathe(body, profile, AY, 0, 2 * pi, 72);

    for (const double gy : {groA, groB}) {
        AddLathe(dark, {{Rp - 1.8, gy + 0.12}, {Rp + 0.14, gy + 0.12},
                        {Rp + 0.14, gy + 1.68}, {Rp - 1.8, gy + 1.68}}, AY, 0, 2 * pi, 72);
    }

    const double zEnd = std::min(23.0, std::sqrt(std::max(1.0, (Rp - 0.3) * (Rp - 0.3) - 13.0 * 13.0)));
    const double pinHalf = std::min(23.6, std::sqrt(std::max(1.0, (Rp - 0.2) * (Rp - 0.2) - 9.45 * 9.45)));
    // Pin bosses are hollow so the wrist pin visibly passes into the skirt wall.
    for (const double sign : {-1.0, 1.0}) {
        const double s0 = sign * 9.0, s1 = sign * zEnd;
        AddRing(body, AZ, 9.56, 13.0, std::min(s0, s1), std::max(s0, s1), {0, g.pinY, 0}, 40);
    }
    AddRing(steel, AZ, 5.4, 9.45, -pinHalf, pinHalf, {0, g.pinY, 0}, 48);
}

// A skirt with a cross-drilled pin bore. Sweep the two shells above and
// below the circular opening, then join their edges along the bore itself.
void AddSkirt(Mesh& m, double inner, double outer, double bottom, double top, double pin) {
    constexpr double hole = 9.56;
    for (double sign : {-1., 1.}) {
        const auto at = [sign](double r, double x, double y) {
            return P3{x, y, sign * std::sqrt(std::max(0., r*r - x*x))};
        };
        for (int i = 0; i < 32; ++i) {
            const double a = i*pi/32, b = (i+1)*pi/32;
            const double x0 = hole*std::cos(a), x1 = hole*std::cos(b);
            for (double side : {-1., 1.}) {
                const double y0 = pin + side*hole*std::sin(a), y1 = pin + side*hole*std::sin(b);
                const double y = side > 0 ? top : bottom;
                m.addFlatQuad(at(inner,x0,y0), at(outer,x0,y0), at(outer,x1,y1), at(inner,x1,y1),
                              {-x0, pin-y0, 0});
                for (double r : {inner, outer}) {
                    const double n = r == inner ? -1. : 1.;
                    const P3 n0 = at(r,x0,0)*n, n1 = at(r,x1,0)*n;
                    m.addQuad(at(r,x0,y0), at(r,x1,y1), at(r,x1,y), at(r,x0,y), n0,n1,n1,n0);
                }
            }
        }
        for (double r : {inner, outer}) {
            const double a = std::asin(hole/r);
            const auto wall = [&](double start, double end) {
                for (int i=0; i<24; ++i) {
                    const double t0 = start+(end-start)*i/24, t1 = start+(end-start)*(i+1)/24;
                    const double x0 = r*std::sin(t0), x1 = r*std::sin(t1);
                    const double n = r == inner ? -1. : 1.;
                    const P3 n0 = at(r,x0,0)*n, n1 = at(r,x1,0)*n;
                    m.addQuad(at(r,x0,bottom),at(r,x1,bottom),at(r,x1,top),at(r,x0,top),n0,n1,n1,n0);
                }
            };
            wall(-pi/2,-a);
            wall(a,pi/2);
        }
    }
}

// Parallel filed ends for a feeler gauge. An extreme mismatch wider than
// the ring's ID has no possible parallel cut; use missing arc length there.
void AddSplitRing(Mesh& m, double radius, double y, double height, double angle, double gap) {
    const double h = height*.5, inner = radius - TopEndLayout2T::ringDepth;
    const std::vector<P2> profile = {{inner,y-h+.06},{inner+.06,y-h},{radius-.04,y-h},
        {radius,y-h+.04},{radius,y+h-.04},{radius-.04,y+h},{inner+.06,y+h},{inner,y+h-.06}};
    constexpr int segments = 192;
    const auto theta = [&](double r, int i) {
        const double cut = gap < 2*inner ? std::asin(gap/(2*r)) : gap/(2*radius);
        return angle + cut + (2*pi-2*cut)*i/segments;
    };
    const auto at = [&](P2 p, int i) { return Cyl(p.r,p.s,theta(p.r,i)); };
    for (size_t k = 0; k < profile.size(); ++k) {
        const P2 a = profile[k], b = profile[(k+1)%profile.size()];
        const auto n = [&](P2 p, int i) { return Cyl(b.s-a.s,a.r-b.r,theta(p.r,i)); };
        for (int i=0; i<segments; ++i)
            m.addQuad(at(a,i),at(b,i),at(b,i+1),at(a,i+1), n(a,i),n(b,i),n(b,i+1),n(a,i+1));
    }
    if (gap > 0) for (int i : {0, segments}) {
        const double t = theta(radius,i);
        const P3 normal = P3{std::sin(t),0,-std::cos(t)}*(i == 0 ? 1. : -1.);
        for (const auto& tri : Triangulate(profile))
            m.addFlatTri(at(tri[0],i),at(tri[1],i),at(tri[2],i),normal);
    }
}

void BuildServicePiston(Collector& c, const Geometry2T& g, const TopEndSpec& spec,
                        const TopEndLayout2T& d) {
    c.part = PistonBody2;
    Mesh& body = c.mesh(Piston2,kBoth,"piston");
    const double r = d.pistonRadius, pocket = r-3.8, bottom = g.crownY-g.pistonHeight;
    const double shoulder = g.pinY+9.65;
    AddSkirt(body,pocket,r,bottom,shoulder,g.pinY);
    // Revolve the crown and grooves, leaving the mating face to the skirt open.
    std::vector<P2> profile = {{0,g.crownY-5},{pocket,g.crownY-5},{pocket,shoulder},{r,shoulder}};
    for (int i = spec.ringCount-1; i >= 0; --i) {
        c.part = TopRing2+i;
        const double y = g.crownY-d.RingOffset(c.part), h = d.ringHeight*.5+.055;
        const double root = r-d.ringDepth-.18;
        profile.insert(profile.end(), {{r,y-h},{root,y-h},{root,y+h},{r,y+h}});
        constexpr const char* coatings[] = {"iron","steel","crank","dark"};
        AddSplitRing(c.mesh(Piston2,kBoth,coatings[spec.ringCoating]),g.bore*.5,y,
                     d.ringHeight,d.GapAngle(c.part),d.gap);
    }
    profile.insert(profile.end(), {{r,g.crownY-.7},{r-.7,g.crownY},{0,g.crownY}});
    AddLathe(body,profile,AY,0,2*pi,144);
    for (int i=0; i<144; ++i) {
        const double a = i*pi/72, b = (i+1)*pi/72;
        body.addFlatQuad(Cyl(pocket,bottom,a),Cyl(r,bottom,a),Cyl(r,bottom,b),Cyl(pocket,bottom,b),{0,-1,0});
    }
    const double bossEnd = std::min(d.pinHalf,std::sqrt(r*r-13*13));
    for (double s : {-1.,1.})
        AddRing(body,AZ,9.56,13,std::min(s*10.1,s*bossEnd),std::max(s*10.1,s*bossEnd),{0,g.pinY,0});
    c.part = WristPin2;
    AddRing(c.mesh(Piston2,kBoth,"steel"),AZ,5.4,9.45,-d.pinHalf,d.pinHalf,{0,g.pinY,0},64);
}

struct Window { double phi, halfWidth, y0, y1; };

void AddCylinderBand(Mesh& m, double r, double ya, double yb, const std::vector<Window>& windows,
                     bool inward, bool section) {
    const double th0 = section ? pi : 0.0, th1 = 2 * pi;
    std::vector<std::pair<double, double>> gaps;
    for (const auto& w : windows) {
        const double alpha = std::asin(std::min(1.0, w.halfWidth / r));
        for (int k = -1; k <= 1; ++k) {
            const double a = w.phi + k * 2 * pi - alpha, b = w.phi + k * 2 * pi + alpha;
            if (b > th0 + 1e-9 && a < th1 - 1e-9)
                gaps.push_back({std::max(a, th0), std::min(b, th1)});
        }
    }
    std::vector<double> angles;
    for (int i = 0; i <= 72; ++i) angles.push_back(2 * pi * i / 72.0);
    for (const auto& g : gaps) {
        angles.push_back(g.first);
        angles.push_back(g.second);
    }
    for (const double extra : {0.0, pi / 2, pi, 3 * pi / 2, 2 * pi}) angles.push_back(extra);
    std::sort(angles.begin(), angles.end());
    std::vector<double> keep;
    for (const double a : angles) {
        if (a < th0 - 1e-7 || a > th1 + 1e-7) continue;
        if (keep.empty() || a - keep.back() > 1e-6) keep.push_back(a);
    }
    if (keep.empty() || std::abs(keep.front() - th0) > 1e-6) keep.insert(keep.begin(), th0);
    if (std::abs(keep.back() - th1) > 1e-6) keep.push_back(th1);
    const double sign = inward ? -1.0 : 1.0;
    for (size_t i = 0; i + 1 < keep.size(); ++i) {
        const double a = keep[i], b = keep[i + 1];
        if (b - a < 1e-7) continue;
        const double mid = (a + b) * 0.5;
        bool gap = false;
        for (const auto& g : gaps)
            if (mid > g.first && mid < g.second) { gap = true; break; }
        if (gap) continue;
        const P3 na{sign * std::cos(a), 0, sign * std::sin(a)};
        const P3 nb{sign * std::cos(b), 0, sign * std::sin(b)};
        m.addQuad(Cyl(r, ya, a), Cyl(r, yb, a), Cyl(r, yb, b), Cyl(r, ya, b), na, na, nb, nb);
    }
}

void AddWindowReveals(Mesh& m, double rIn, double rOut, const std::vector<Window>& windows,
                      bool section) {
    for (const auto& w : windows) {
        const double aIn = std::asin(std::min(1.0, w.halfWidth / rIn));
        const double aOut = std::asin(std::min(1.0, w.halfWidth / rOut));
        for (int side = 0; side < 2; ++side) {
            const double y = side == 0 ? w.y0 : w.y1;
            const P3 want{0, side == 0 ? 1.0 : -1.0, 0};
            constexpr int k = 8;
            for (int i = 0; i < k; ++i) {
                const double t0 = static_cast<double>(i) / k, t1 = static_cast<double>(i + 1) / k;
                const double thI0 = w.phi - aIn + 2 * aIn * t0, thI1 = w.phi - aIn + 2 * aIn * t1;
                const double thO0 = w.phi - aOut + 2 * aOut * t0, thO1 = w.phi - aOut + 2 * aOut * t1;
                const P3 pi0 = Cyl(rIn, y, thI0), pi1 = Cyl(rIn, y, thI1);
                const P3 po0 = Cyl(rOut, y, thO0), po1 = Cyl(rOut, y, thO1);
                if (section && std::max({pi0.z, pi1.z, po0.z, po1.z}) > 1e-6) continue;
                m.addFlatQuad(pi0, po0, po1, pi1, want);
            }
        }
        const double xIn = std::sqrt(std::max(0.0, rIn * rIn - w.halfWidth * w.halfWidth));
        const double xOut = std::sqrt(std::max(0.0, rOut * rOut - w.halfWidth * w.halfWidth));
        const P3 rHat{std::cos(w.phi), 0, std::sin(w.phi)};
        const P3 tHat{-std::sin(w.phi), 0, std::cos(w.phi)};
        for (const double sign : {-1.0, 1.0}) {
            const auto at = [&](double x, double y) { return rHat * x + tHat * (sign * w.halfWidth) + P3{0, y, 0}; };
            const P3 p0 = at(xIn, w.y0), p1 = at(xOut, w.y0), p2 = at(xOut, w.y1), p3 = at(xIn, w.y1);
            if (section && std::max({p0.z, p1.z, p2.z, p3.z}) > 1e-6) continue;
            m.addFlatQuad(p0, p1, p2, p3, tHat * (sign > 0 ? -1.0 : 1.0));
        }
    }
}

void AddAnnulus(Mesh& m, double rIn, double rOut, double y, bool up, bool section) {
    const int n = section ? 36 : 72;
    const double t0 = section ? pi : 0.0, t1 = 2 * pi;
    const P3 want{0, up ? 1.0 : -1.0, 0};
    for (int i = 0; i < n; ++i) {
        const double a = t0 + (t1 - t0) * (static_cast<double>(i) / n);
        const double b = t0 + (t1 - t0) * (static_cast<double>(i + 1) / n);
        m.addFlatQuad(Cyl(rIn, y, a), Cyl(rOut, y, a), Cyl(rOut, y, b), Cyl(rIn, y, b), want);
    }
}

void AddFlatRingZ(Mesh& m, double rIn, double rOut, double z, double wantZ, int segments = 64) {
    const P3 want{0, 0, wantZ > 0 ? 1.0 : -1.0};
    for (int i = 0; i < segments; ++i) {
        const double a = 2 * pi * i / segments, b = 2 * pi * (i + 1) / segments;
        m.addFlatQuad(CylZ(rIn, z, a), CylZ(rOut, z, a),
                      CylZ(rOut, z, b), CylZ(rIn, z, b), want);
    }
}

void AddFlatDiskZ(Mesh& m, double cx, double cy, double r, double z, double wantZ) {
    const P3 want{0, 0, wantZ > 0 ? 1.0 : -1.0};
    for (int i = 0; i < 32; ++i) {
        const double a = 2 * pi * i / 32, b = 2 * pi * (i + 1) / 32;
        m.addFlatTri({cx, cy, z}, {cx + r * std::cos(a), cy + r * std::sin(a), z},
                     {cx + r * std::cos(b), cy + r * std::sin(b), z}, want);
    }
}

// Open half of a crankcase drum: z from z0 (rear) to z1 (front), outer and
// inner cylindrical walls, with an optional rear annular end face.
void AddOpenTubeZ(Mesh& m, double rIn, double rOut, double z0, double z1, bool rearCap) {
    constexpr int seg = 64;
    for (int i = 0; i < seg; ++i) {
        const double a = 2 * pi * i / seg, b = 2 * pi * (i + 1) / seg;
        const P3 oa{std::cos(a), std::sin(a), 0}, ob{std::cos(b), std::sin(b), 0};
        m.addQuad(CylZ(rOut, z0, a), CylZ(rOut, z1, a),
                  CylZ(rOut, z1, b), CylZ(rOut, z0, b), oa, oa, ob, ob);
        m.addQuad(CylZ(rIn, z0, a), CylZ(rIn, z1, a),
                  CylZ(rIn, z1, b), CylZ(rIn, z0, b), oa * -1.0, oa * -1.0, ob * -1.0, ob * -1.0);
    }
    if (rearCap) AddFlatRingZ(m, rIn, rOut, z0, -1.0, seg);
}

// Barrel outer casting: cylindrical wall above a crankcase-saddle lower edge,
// open at the exhaust/transfer windows. Used for oversize full procedural shells.
void AddSaddleBand(Mesh& m, double r, double yTop, double Rc, double portBottomY,
                   const std::vector<Window>& windows, bool section, double base = 0) {
    const double th0 = section ? pi : 0.0, th1 = 2 * pi;
    const double capBottom = portBottomY - 4.0;
    const auto bottomAt = [&](double th) {
        if (base > 0) return base;
        const double x = r * std::cos(th);
        return std::min(std::sqrt(std::max(0.0, Rc * Rc - x * x)), capBottom);
    };
    std::vector<std::pair<double, double>> gaps;
    for (const auto& w : windows) {
        const double alpha = std::asin(std::min(1.0, w.halfWidth / r));
        for (int k = -1; k <= 1; ++k) {
            const double a = w.phi + k * 2 * pi - alpha, b = w.phi + k * 2 * pi + alpha;
            if (b > th0 + 1e-9 && a < th1 - 1e-9)
                gaps.push_back({std::max(a, th0), std::min(b, th1)});
        }
    }
    std::vector<double> angles;
    for (int i = 0; i <= 72; ++i) angles.push_back(2 * pi * i / 72.0);
    for (const auto& gp : gaps) { angles.push_back(gp.first); angles.push_back(gp.second); }
    for (const double extra : {0.0, pi / 2, pi, 3 * pi / 2, 2 * pi}) angles.push_back(extra);
    std::sort(angles.begin(), angles.end());
    std::vector<double> keep;
    for (const double a : angles) {
        if (a < th0 - 1e-7 || a > th1 + 1e-7) continue;
        if (keep.empty() || a - keep.back() > 1e-6) keep.push_back(a);
    }
    if (keep.empty() || std::abs(keep.front() - th0) > 1e-6) keep.insert(keep.begin(), th0);
    if (std::abs(keep.back() - th1) > 1e-6) keep.push_back(th1);
    const auto band = [&](double a, double b, double loA, double hiA, double loB, double hiB) {
        if (b - a < 1e-7 || hiA - loA < 1e-7 || hiB - loB < 1e-7) return;
        const P3 na{std::cos(a), 0, std::sin(a)}, nb{std::cos(b), 0, std::sin(b)};
        m.addQuad(Cyl(r, loA, a), Cyl(r, loB, b), Cyl(r, hiB, b), Cyl(r, hiA, a),
                  na, nb, nb, na);
    };
    for (size_t i = 0; i + 1 < keep.size(); ++i) {
        const double a = keep[i], b = keep[i + 1];
        if (b - a < 1e-7) continue;
        const double mid = (a + b) * 0.5, loA = bottomAt(a), loB = bottomAt(b);
        const Window* hit = nullptr;
        for (const auto& w : windows) {
            const double alpha = std::asin(std::min(1.0, w.halfWidth / r));
            for (int k = -1; k <= 1; ++k) {
                const double center = w.phi + k * 2 * pi;
                if (mid >= center - alpha && mid <= center + alpha) { hit = &w; break; }
            }
            if (hit) break;
        }
        if (!hit) { band(a, b, loA, yTop, loB, yTop); continue; }
        band(a, b, loA, hit->y0, loB, hit->y0);
        band(a, b, hit->y1, yTop, hit->y1, yTop);
    }
}

double InlineRailX(const Geometry2T& g) { return std::max(42.0, g.crankcaseRadius * 0.75); }
double InlineRailY(const Geometry2T& g) {
    return -std::max(44.0, g.crankcaseRadius * (44.0 / 56.0));
}

void BuildLiner(Collector& c, const Geometry2T& g) {
    const double rIn = g.bore * 0.5, rOut = g.linerOuterRadius;
    const double yBottom = 43.0, yTop = g.crownY;
    const std::vector<Window> windows = {
        {0.0, g.exhaustWidth * 0.5, g.portBottomY, g.exhaustRoofY},
        {pi / 2, g.transferWidth * 0.5, g.portBottomY, g.transferRoofY},
        {3 * pi / 2, g.transferWidth * 0.5, g.portBottomY, g.transferRoofY},
    };
    std::vector<double> ys = {yBottom, g.portBottomY, g.transferRoofY, g.exhaustRoofY, yTop};
    std::sort(ys.begin(), ys.end());
    std::vector<double> breaks;
    for (const double y : ys)
        if (breaks.empty() || y - breaks.back() > 1e-6) breaks.push_back(y);

    for (const bool section : {true, false}) {
        const unsigned modes = section ? kProceduralSection : kProceduralClosed;
        Mesh& steel = c.mesh(kHousingJoint, modes, "steel");
        for (size_t i = 0; i + 1 < breaks.size(); ++i) {
            const double ya = breaks[i], yb = breaks[i + 1];
            if (yb - ya < 1e-6) continue;
            std::vector<Window> active;
            for (const auto& w : windows)
                if (w.y0 <= ya + 1e-6 && w.y1 >= yb - 1e-6) active.push_back(w);
            AddCylinderBand(steel, rIn, ya, yb, active, true, section);
            AddCylinderBand(steel, rOut, ya, yb, active, false, section);
        }
        AddWindowReveals(steel, rIn, rOut, windows, section);
        AddAnnulus(steel, rIn, rOut, yTop, true, section);
        AddAnnulus(steel, rIn, rOut, yBottom, false, section);
        if (section) {
            Mesh& sec = c.mesh(kHousingJoint, kProceduralSection, "section");
            sec.addFlatQuad({rIn, yBottom, 0}, {rOut, yBottom, 0},
                            {rOut, g.portBottomY, 0}, {rIn, g.portBottomY, 0}, {0, 0, 1});
            sec.addFlatQuad({rIn, g.exhaustRoofY, 0}, {rOut, g.exhaustRoofY, 0},
                            {rOut, yTop, 0}, {rIn, yTop, 0}, {0, 0, 1});
            sec.addFlatQuad({-rOut, yBottom, 0}, {-rIn, yBottom, 0},
                            {-rIn, yTop, 0}, {-rOut, yTop, 0}, {0, 0, 1});
        }
    }
}

void BuildHead(Collector& c, const Geometry2T& g) {
    const double rBore = g.bore * 0.5, roof = g.chamberRoofY;
    const double base = g.crownY;
    double bossR = 13.0, wellR = 6.05, studX = 26.0, studY0 = 167.0, studY1 = 186.0;
    const auto makeProfile = [&]() -> std::vector<P2> {
        if (!g.fullShell) {
            // Reference casting: exact stock profile so small custom builds keep
            // the same head casting as the bundled GLB reference assembly.
            return {
                {43, 160}, {43, 167}, {37, 167},
                {37, 168}, {48, 168}, {47, 170.5}, {37, 170.5},
                {37, 173}, {47, 173}, {46, 175.5}, {37, 175.5},
                {37, 178}, {46, 178}, {45, 180.5}, {37, 180.5},
                {37, 183}, {44, 183}, {43, 185.5}, {13, 185.5}, {13, 187}, {6.05, 187},
                {6.05, roof}, {rBore, roof}, {rBore, 160}
            };
        }
        const double top = base + 27.0;
        const double ps = std::clamp(rBore / 27.0, 1.0, 1.35);
        const double p0 = rBore + 16.0, p1 = rBore + 10.0;
        const double f1 = rBore + 21.0, f2 = rBore + 20.0;
        const double f3 = rBore + 19.0, f4 = rBore + 17.0;
        bossR = 13.0 * ps;
        wellR = 6.05 * ps;
        studX = c.part == Head2 ? (rBore + 10.0) / std::sqrt(2.) : rBore - 1.0;
        studY0 = base + 7.0;
        studY1 = base + 26.0;
        return {
            {p0, base}, {p0, base + 7}, {p1, base + 7},
            {p1, base + 8}, {f1, base + 8}, {f2, base + 10.5}, {p1, base + 10.5},
            {p1, base + 13}, {f2, base + 13}, {f3, base + 15.5}, {p1, base + 15.5},
            {p1, base + 18}, {f3, base + 18}, {f4, base + 20.5}, {p1, base + 20.5},
            {p1, base + 23}, {f4, base + 23}, {p0, base + 25.5},
            {bossR, base + 25.5}, {bossR, top}, {wellR, top}, {wellR, roof},
            {rBore, roof}, {rBore, base}
        };
    };
    const std::vector<P2> profile = makeProfile();
    Mesh& closed = c.mesh(kHousingJoint, kProceduralClosed, "fins");
    AddLathe(closed, profile, AY, 0, 2 * pi, 72);
    Mesh& section = c.mesh(kHousingJoint, kProceduralSection, "fins");
    AddLathe(section, profile, AY, pi, 2 * pi, 36);
    Mesh& caps = c.mesh(kHousingJoint, kProceduralSection, "section");
    for (const auto& t : Triangulate(profile)) {
        const P2 a = t[0], b = t[1], d = t[2];
        caps.addFlatTri({a.r, a.s, 0}, {b.r, b.s, 0}, {d.r, d.s, 0}, {0, 0, 1});
        caps.addFlatTri({-a.r, a.s, 0}, {-b.r, b.s, 0}, {-d.r, d.s, 0}, {0, 0, 1});
    }
    // Head stud bosses: all four when closed, the rear pair in the cutaway.
    const std::vector<P2> boss = {{3.22, studY0}, {6.5, studY0}, {6.5, studY1}, {3.22, studY1}};
    Mesh bossMesh;
    AddLathe(bossMesh, boss, AY, 0, 2 * pi, 32);
    for (const double x : {-studX, studX}) {
        AppendMesh(closed, bossMesh, {x, 0, -studX});
        AppendMesh(closed, bossMesh, {x, 0, studX});
        AppendMesh(section, bossMesh, {x, 0, -studX});
    }
}

// Barrel outer casting + cooling fins for oversize full procedural shells.
void BuildBarrel(Collector& c, const Geometry2T& g, double base = 0) {
    if (!g.fullShell) return;
    const double rIn = g.linerOuterRadius, rOut = g.barrelOuterRadius;
    const double yTop = g.crownY, Rc = g.crankcaseRadius;
    const std::vector<Window> windows = {
        {0.0, g.exhaustWidth * 0.5, g.portBottomY, g.exhaustRoofY},
        {pi / 2, g.transferWidth * 0.5, g.portBottomY, g.transferRoofY},
        {3 * pi / 2, g.transferWidth * 0.5, g.portBottomY, g.transferRoofY},
    };
    Mesh& castClosed = c.mesh(kHousingJoint, kProceduralClosed, "casting");
    Mesh& castSection = c.mesh(kHousingJoint, kProceduralSection, "casting");
    AddSaddleBand(castClosed, rOut, yTop, Rc, g.portBottomY, windows, false, base);
    AddSaddleBand(castSection, rOut, yTop, Rc, g.portBottomY, windows, true, base);
    if (base > 0) {
        AddAnnulus(castClosed,rIn,rOut,base,false,false);
        AddAnnulus(castSection,rIn,rOut,base,false,true);
        AddWindowReveals(castClosed,rIn,rOut,windows,false);
        AddWindowReveals(castSection,rIn,rOut,windows,true);
    }
    AddAnnulus(castClosed, rIn, rOut, yTop, true, false);
    AddAnnulus(castSection, rIn, rOut, yTop, true, true);

    Mesh& sec = c.mesh(kHousingJoint, kProceduralSection, "section");
    const double yCut = base > 0 ? base : std::sqrt(std::max(0.0, Rc * Rc - rOut * rOut));
    if (yCut < g.portBottomY) {
        sec.addFlatQuad({rIn, yCut, 0}, {rOut, yCut, 0},
                        {rOut, g.portBottomY, 0}, {rIn, g.portBottomY, 0}, {0, 0, 1});
    }
    sec.addFlatQuad({rIn, g.exhaustRoofY, 0}, {rOut, g.exhaustRoofY, 0},
                    {rOut, yTop, 0}, {rIn, yTop, 0}, {0, 0, 1});
    sec.addFlatQuad({-rOut, yCut, 0}, {-rIn, yCut, 0},
                    {-rIn, yTop, 0}, {-rOut, yTop, 0}, {0, 0, 1});

    Mesh& finClosed = c.mesh(kHousingJoint, kProceduralClosed, "fins");
    Mesh& finSection = c.mesh(kHousingJoint, kProceduralSection, "fins");
    const double rInFin = rOut - 0.5;
    const double rFin = std::max(rOut + 2.0, std::min(g.bore * 0.5 + 20.0,
                                                      g.inlinePitchMm * 0.5 - 1.0));
    const double finT = 2.35;
    const auto addFin = [&](double y0) {
        if (y0 < Rc + 1.5 || y0 + finT > yTop - 1.0) return;
        const std::vector<P2> prof = {
            {rInFin, y0}, {rFin, y0}, {rFin, y0 + finT}, {rInFin, y0 + finT}
        };
        AddLathe(finClosed, prof, AY, 0, 2 * pi, 64);
        AddLathe(finSection, prof, AY, pi, 2 * pi, 32);
        sec.addFlatQuad({rInFin, y0, 0}, {rFin, y0, 0},
                        {rFin, y0 + finT, 0}, {rInFin, y0 + finT, 0}, {0, 0, 1});
        sec.addFlatQuad({-rFin, y0, 0}, {-rInFin, y0, 0},
                        {-rInFin, y0 + finT, 0}, {-rFin, y0 + finT, 0}, {0, 0, 1});
    };
    const auto addFinZone = [&](double yStart, double yEnd) {
        if (yEnd - yStart < finT) return;
        const int count = 1 + static_cast<int>((yEnd - yStart - finT) / 8.0);
        const double step = count > 1 ? (yEnd - yStart - finT) / (count - 1) : 0.0;
        for (int i = 0; i < count; ++i) addFin(yStart + i * step);
    };
    addFinZone(Rc + 3.0, g.portBottomY - 3.0);
    addFinZone(std::max(g.exhaustRoofY, g.transferRoofY) + 3.0, yTop - 3.0);
}

// Spark plug body replacing the GLB plug in oversize full shells.
void BuildPlug(Collector& c, const Geometry2T& g) {
    if (!g.fullShell) return;
    const double rBore = g.bore * 0.5;
    const double ps = std::clamp(rBore / 27.0, 1.0, 1.35);
    const double base = g.crownY, top = base + 27.0, roof = g.chamberRoofY;
    Mesh& steel = c.mesh(kHousingJoint, kBoth, "steel");
    Mesh& dark = c.mesh(kHousingJoint, kBoth, "dark");
    Mesh& bronze = c.mesh(kHousingJoint, kBoth, "bronze");
    Mesh& ceramic = c.mesh(kHousingJoint, kBoth, "ceramic");
    // Dark steel thread body and central electrode.
    AddRing(dark, AY, 0.0, 5.45 * ps, roof, top, {0, 0, 0}, 24);
    AddRing(steel, AY, 0.0, 0.9 * ps, roof - 3.2, roof, {0, 0, 0}, 16);
    // Brass sealing ring, hex, ceramic insulator and terminal.
    AddRing(bronze, AY, 0.0, 9.5 * ps, top, top + 1.5, {0, 0, 0}, 32);
    Mesh hex;
    AddLathe(hex, {{0, top + 1.5}, {9.6 * ps, top + 1.5},
                   {9.6 * ps, top + 8.5}, {0, top + 8.5}}, AY, 0, 2 * pi, 6, true);
    AppendMesh(steel, hex);
    if (c.part == Plug2) {
        AddRing(steel, AY, 0, 6*ps, top+8.5, top+9.5, {}, 32);
        for (int i=0; i<5; ++i)
            AddRing(ceramic, AY, 4.7*ps, 5.5*ps, top+12+i*3, top+13.5+i*3, {}, 32);
    }
    AddRing(ceramic, AY, 0.0, 4.8 * ps, top + 9.5, top + 28.0, {0, 0, 0}, 32);
    AddRing(ceramic, AY, 0.0, 3.7 * ps, top + 28.0, top + 30.0, {0, 0, 0}, 32);
    AddRing(steel, AY, 0.0, 2.6 * ps, top + 30.0, top + 34.0, {0, 0, 0}, 24);
    AddRing(steel, AY, 0.0, 3.3 * ps, top + 34.0, top + 38.0, {0, 0, 0}, 24);
}

// Closed-box helper that optionally skips its +Z face: used for half-shell
// slabs that terminate on the cut plane z=0 behind an orange section face.
void AddSlab(Mesh& m, P3 c, double sx, double sy, double sz, bool frontFace = true) {
    const double x0 = c.x - sx * 0.5, x1 = c.x + sx * 0.5;
    const double y0 = c.y - sy * 0.5, y1 = c.y + sy * 0.5;
    const double z0 = c.z - sz * 0.5, z1 = c.z + sz * 0.5;
    if (frontFace)
        m.addFlatQuad({x0,y0,z1}, {x1,y0,z1}, {x1,y1,z1}, {x0,y1,z1}, {0,0,1});
    m.addFlatQuad({x1,y0,z0}, {x0,y0,z0}, {x0,y1,z0}, {x1,y1,z0}, {0,0,-1});
    m.addFlatQuad({x1,y0,z1}, {x1,y0,z0}, {x1,y1,z0}, {x1,y1,z1}, {1,0,0});
    m.addFlatQuad({x0,y0,z0}, {x0,y0,z1}, {x0,y1,z1}, {x0,y1,z0}, {-1,0,0});
    m.addFlatQuad({x0,y1,z1}, {x1,y1,z1}, {x1,y1,z0}, {x0,y1,z0}, {0,1,0});
    m.addFlatQuad({x0,y0,z0}, {x1,y0,z0}, {x1,y0,z1}, {x0,y0,z1}, {0,-1,0});
}

// Crankcase, intake tract, reed petal, transfer trunks and exhaust duct for
// oversize full procedural shells (stock castings cannot enclose the bore).
void BuildFullShell(Collector& c, const Geometry2T& g, bool bench = false) {
    if (!g.fullShell && !bench) return;
    const double Rc = g.crankcaseRadius, cavityR = Rc - 8.0;
    const double halfZ = std::clamp(g.barrelOuterRadius + 6.0, 37.0, 60.0);
    const double plate = 7.0;
    Mesh& castClosed = c.mesh(kHousingJoint, kProceduralClosed, "casting");
    Mesh& castSection = c.mesh(kHousingJoint, kProceduralSection, "casting");
    Mesh& sec = c.mesh(kHousingJoint, kProceduralSection, "section");
    Mesh& steelClosed = c.mesh(kHousingJoint, kProceduralClosed, "steel");
    Mesh& steelSection = c.mesh(kHousingJoint, kProceduralSection, "steel");

    // Drum crankcase with removable front half and through main bearings.
    AddRing(castClosed, AZ, cavityR, Rc, -halfZ, halfZ, {0, 0, 0}, 64);
    AddRing(castClosed, AZ, 20.4, cavityR, halfZ - plate, halfZ, {0, 0, 0}, 64);
    AddRing(castClosed, AZ, 20.4, cavityR, -halfZ, -halfZ + plate, {0, 0, 0}, 64);
    AddRing(steelClosed, AZ, 13.1, 20.4, halfZ - plate, halfZ, {0, 0, 0}, 64);
    AddRing(steelClosed, AZ, 13.1, 20.4, -halfZ, -halfZ + plate, {0, 0, 0}, 64);
    AddOpenTubeZ(castSection, cavityR, Rc, -halfZ, 0, true);
    AddRing(castSection, AZ, 20.4, cavityR, -halfZ, -halfZ + plate, {0, 0, 0}, 64);
    AddRing(steelSection, AZ, 13.1, 20.4, -halfZ, -halfZ + plate, {0, 0, 0}, 64);
    AddFlatRingZ(sec, cavityR, Rc, 0, 1.0, 64);

    // Mounting lugs under the crankcase (shared base rails attach here).
    const double railX = InlineRailX(g), railY = InlineRailY(g);
    for (const double x : {-railX, railX}) {
        const double s0 = -(halfZ + 2.0), s1 = halfZ + 2.0;
        AddRing(castClosed, AZ, 0.0, 10.0, s0, s1, {x, railY, 0}, 24);
        Mesh lug;
        AddOpenTubeZ(lug, 0.0, 10.0, s0, 0.0, true);
        AppendMesh(castSection, lug, {x, railY, 0});
        AddFlatDiskZ(sec, x, railY, 10.0, 0.0, 1.0);
    }

    // Intake tube (ports joint, rear half section) and reed petal.
    const double reedScale = Rc / 56.0;
    const double tubeIn = 22.0 * reedScale, tubeOut = 27.0 * reedScale;
    const double x0 = -Rc - 58.0 * reedScale, x1 = -Rc + 8.0 * reedScale;
    Mesh& intakeSec = c.mesh(kPortsJoint, kProceduralSection, "section");
    const std::vector<P2> tubeProf = {
        {tubeIn, x0}, {tubeOut, x0}, {tubeOut, x1}, {tubeIn, x1}
    };
    AddLathe(c.mesh(Ports2,kClosed,"casting"), tubeProf, AX, 0, 2 * pi, 40);
    AddLathe(c.mesh(Ports2,kSection,"casting"), tubeProf, AX, pi, 2 * pi, 20);
    intakeSec.addFlatQuad({x0, tubeIn, 0}, {x1, tubeIn, 0},
                          {x1, tubeOut, 0}, {x0, tubeOut, 0}, {0, 0, 1});
    intakeSec.addFlatQuad({x0, -tubeOut, 0}, {x1, -tubeOut, 0},
                          {x1, -tubeIn, 0}, {x0, -tubeIn, 0}, {0, 0, 1});
    if (!bench) {
        Mesh& reed = c.mesh(kReedJoint, kBoth, "steel");
        AddSlab(reed, {g.reedHingeX, 0.0, 0.0}, std::max(0.8, 1.6 * reedScale),
                g.reedHeight, g.reedLength);
    }

    // Exhaust and transfers lift with the barrel; the reed tract stays behind.
    if (bench) c.part = kBinding2T[Ports2].control;
    Mesh& portsClosed = c.mesh(kPortsJoint, kProceduralClosed, "casting");
    Mesh& portsSection = c.mesh(kPortsJoint, kProceduralSection, "casting");
    Mesh& portsSec = c.mesh(kPortsJoint, kProceduralSection, "section");
    const double ex0 = g.barrelOuterRadius - 2.0;
    const double ex1 = g.fullShell ? g.barrelOuterRadius + 38.0 : 106.0;
    const double exXm = (ex0 + ex1) * 0.5, exSx = ex1 - ex0;
    const double exYi0 = g.portBottomY, exYi1 = g.exhaustRoofY;
    const double exYo0 = exYi0 - 4.0, exYo1 = exYi1 + 4.0;
    const double exZi = g.exhaustWidth * 0.5, exZo = exZi + 4.0;
    if (exYi1 > exYi0) {
        // Closed: four full-length slabs enclosing the port.
        AddSlab(portsClosed, {exXm, (exYi1 + exYo1) * 0.5, 0}, exSx, exYo1 - exYi1, 2 * exZo);
        AddSlab(portsClosed, {exXm, (exYo0 + exYi0) * 0.5, 0}, exSx, exYi0 - exYo0, 2 * exZo);
        AddSlab(portsClosed, {exXm, (exYo0 + exYo1) * 0.5, (exZi + exZo) * 0.5},
                exSx, exYo1 - exYo0, exZo - exZi);
        AddSlab(portsClosed, {exXm, (exYo0 + exYo1) * 0.5, -(exZi + exZo) * 0.5},
                exSx, exYo1 - exYo0, exZo - exZi);
        // Section: keep the rear half (z <= 0), cut faces in orange.
        AddSlab(portsSection, {exXm, (exYi1 + exYo1) * 0.5, -exZo * 0.5},
                exSx, exYo1 - exYi1, exZo, false);
        AddSlab(portsSection, {exXm, (exYo0 + exYi0) * 0.5, -exZo * 0.5},
                exSx, exYi0 - exYo0, exZo, false);
        AddSlab(portsSection, {exXm, (exYo0 + exYo1) * 0.5, -(exZi + exZo) * 0.5},
                exSx, exYo1 - exYo0, exZo - exZi);
        portsSec.addFlatQuad({ex0, exYi1, 0}, {ex1, exYi1, 0},
                             {ex1, exYo1, 0}, {ex0, exYo1, 0}, {0, 0, 1});
        portsSec.addFlatQuad({ex0, exYo0, 0}, {ex1, exYo0, 0},
                             {ex1, exYi0, 0}, {ex0, exYi0, 0}, {0, 0, 1});
    }

    // Transfer trunks feeding each transfer window from the crankcase.
    const double trXi = g.transferWidth * 0.5, trXo = trXi + 4.0;
    const double trY0 = Rc - 8.0, trY1 = g.transferRoofY + 5.0;
    const double trZ0 = std::max(g.linerOuterRadius + 1.0, g.barrelOuterRadius - 8.0);
    const double trZ1 = g.barrelOuterRadius + 15.0;
    if (trY1 - trY0 > 12.0 && trZ1 > trZ0) {
        const auto addTrunk = [&](Mesh& m, double sign) {
            const double zc = sign * (trZ0 + trZ1) * 0.5, zs = trZ1 - trZ0;
            const double yIn0 = trY0 + 4.0, yIn1 = trY1 - 4.0;
            AddSlab(m, {0.0, trY0 + 2.0, zc}, 2 * trXo, 4.0, zs);
            AddSlab(m, {0.0, trY1 - 2.0, zc}, 2 * trXo, 4.0, zs);
            AddSlab(m, {(trXi + trXo) * 0.5, (yIn0 + yIn1) * 0.5, zc},
                    4.0, yIn1 - yIn0, zs);
            AddSlab(m, {-(trXi + trXo) * 0.5, (yIn0 + yIn1) * 0.5, zc},
                    4.0, yIn1 - yIn0, zs);
        };
        addTrunk(portsClosed, 1.0);
        addTrunk(portsClosed, -1.0);
        addTrunk(portsSection, -1.0);
    }
}

void AddBox(Mesh& m, P3 c, double sx, double sy, double sz) {
    const double x0 = c.x - sx * 0.5, x1 = c.x + sx * 0.5;
    const double y0 = c.y - sy * 0.5, y1 = c.y + sy * 0.5;
    const double z0 = c.z - sz * 0.5, z1 = c.z + sz * 0.5;
    m.addFlatQuad({x0,y0,z1}, {x1,y0,z1}, {x1,y1,z1}, {x0,y1,z1}, {0,0,1});
    m.addFlatQuad({x1,y0,z0}, {x0,y0,z0}, {x0,y1,z0}, {x1,y1,z0}, {0,0,-1});
    m.addFlatQuad({x1,y0,z1}, {x1,y0,z0}, {x1,y1,z0}, {x1,y1,z1}, {1,0,0});
    m.addFlatQuad({x0,y0,z0}, {x0,y0,z1}, {x0,y1,z1}, {x0,y1,z0}, {-1,0,0});
    m.addFlatQuad({x0,y1,z1}, {x1,y1,z1}, {x1,y1,z0}, {x0,y1,z0}, {0,1,0});
    m.addFlatQuad({x0,y0,z0}, {x1,y0,z0}, {x1,y0,z1}, {x0,y0,z1}, {0,-1,0});
}

void BuildInlineChassis(Collector& c, int cylinders, const Geometry2T& g) {
    if (cylinders <= 1) return;
    const double pitch = g.inlinePitchMm;
    const double first = -(cylinders - 1) * pitch * 0.5;
    const double last = (cylinders - 1) * pitch * 0.5;
    const double railX = InlineRailX(g), railY = InlineRailY(g);
    const double reach = g.fullShell
        ? std::max(47.0, std::min(60.0, g.barrelOuterRadius + 6.0) + 2.0)
        : 47.0;
    Mesh& rails = c.mesh(InlineHousing2, kBoth, "crank");
    Mesh& cross = c.mesh(InlineHousing2, kBoth, "crank");
    Mesh& dark = c.mesh(InlineHousing2, kBoth, "dark");
    Mesh& steel = c.mesh(InlineHousing2, kBoth, "steel");
    Mesh& bronze = c.mesh(InlineHousing2, kBoth, "bronze");
    // Tie the cast mounting lugs (x = +-railX, y = railY) into one continuous base.
    for (const double x : {-railX, railX})
        AddRing(rails, AZ, 0.0, 7.0, first - reach, last + reach, {x, railY, 0.0}, 24);
    const double pedTop = -19.0, pedBottom = railY - 1.0;
    const double pedH = pedTop - pedBottom;
    for (int i = 0; i + 1 < cylinders; ++i) {
        const double z = first + (i + 0.5) * pitch;
        AddBox(cross, {0.0, railY, z}, 2 * (railX + 2.0), 13.0, 12.0);
        AddBox(dark, {0.0, (pedTop + pedBottom) * 0.5, z}, 18.0, pedH, 10.0);
        // Bearing collar clears the 26 mm journal and sits inside the case bore.
        AddRing(steel, AZ, 13.10, 20.40, z - 4.2, z + 4.2, {0.0, 0.0, 0.0}, 48);
        AddRing(bronze, AZ, 13.06, 15.60, z - 5.6, z - 4.3, {0.0, 0.0, 0.0}, 40);
        AddRing(bronze, AZ, 13.06, 15.60, z + 4.3, z + 5.6, {0.0, 0.0, 0.0}, 40);
        for (const double x : {-(railX - 6.0), railX - 6.0})
            AddBox(dark, {x, railY + 6.0, z}, 10.0, 9.0, 13.0);
    }
}

// Expansion chamber from the same dimensions as ExhaustPipe and the audio
// chamber. Flow bore matches the solver diameters; the thin steel wall adds
// thickness outside them. Stock-sized outer castings end in the GLB stub at
// x = 106 mm; the full procedural shell's exhaust duct ends at +38 mm.
void BuildExpansionChamber(Collector& c, const Geometry2T& g) {
    const double header = g.pipeHeaderMm, diffuser = g.pipeDiffuserMm;
    const double belly = g.pipeBellyMm, baffle = g.pipeBaffleMm;
    const double stinger = g.pipeStingerMm;
    const double rH = g.pipeHeaderDiameterMm * 0.5;
    const double rB = g.pipeBellyDiameterMm * 0.5;
    const double rS = g.pipeStingerDiameterMm * 0.5;
    if (!(header > 0 && diffuser > 0 && belly > 0 && baffle > 0 && stinger > 0 &&
          rH > 0 && rB > 0 && rS > 0)) return;
    const double wall = std::clamp(g.pipeBellyDiameterMm * 0.0225, 1.5, 4.0);
    const double s1 = header;
    const double s2 = s1 + diffuser;
    const double s3 = s2 + belly;
    const double s4 = s3 + baffle;
    const double s5 = s4 + stinger;
    const std::vector<P2> profile = {
        {rH + wall, 0}, {rH + wall, s1}, {rB + wall, s2}, {rB + wall, s3},
        {rS + wall, s4}, {rS + wall, s5},
        {rS, s5}, {rS, s4}, {rB, s3}, {rB, s2}, {rH, s1}, {rH, 0}
    };
    const double startX = g.fullShell ? g.barrelOuterRadius + 38.0 : 106.0;
    const double y = (g.fullShell ? (g.portBottomY + g.exhaustRoofY) * 0.5
                                  : (reed::portBottomY + reed::exhaustRoofY) * 0.5);
    Mesh shell;
    AddLathe(shell, profile, AX, 0, 2 * pi, 48);
    Mesh& exhaust = c.mesh(kPortsJoint, kBoth, "exhaust");
    AppendMesh(exhaust, shell, {startX, y, 0});

    Mesh& steel = c.mesh(kPortsJoint, kBoth, "steel");
    // Slip-joint collar where the chamber meets the barrel's exhaust stub.
    AddRing(steel, AX, std::max(rH - 0.3, 0.5), rH + wall + 5.5,
            startX - 2.0, startX + 7.0, {0, y, 0}, 48);
    // Rolled bands at the cone junctions.
    const auto band = [&](double s, double r, double half, double out) {
        AddRing(steel, AX, std::max(r - 0.3, 0.5), r + wall + out,
                startX + s - half, startX + s + half, {0, y, 0}, 48);
    };
    band(s1, rH, 3.0, 0.9);
    band(s2, rB, 4.0, 1.1);
    band(s3, rB, 4.0, 1.1);
    band(s4, rS, 3.0, 0.9);
    Mesh& dark = c.mesh(kPortsJoint, kBoth, "dark");
    AddRing(dark, AX, std::max(rS - 0.3, 0.5), rS + wall + 0.9,
            startX + s5 - 7.0, startX + s5, {0, y, 0}, 48);
}

void BuildBenchStand(Collector& c, int cylinders, const Geometry2T& g) {
    const double railX = InlineRailX(g);
    const double railY = InlineRailY(g);
    const double floorY = BenchFloorYMm2T(g);
    const double baseH = 9.0;
    const double baseTop = floorY + baseH;
    const double spanHalfZ = cylinders > 1
        ? (cylinders - 1) * g.inlinePitchMm * 0.5 + 48.0
        : 44.0;
    const double baseHalfX = std::max(railX + 26.0, 68.0);
    const double baseHalfZ = spanHalfZ + 18.0;

    Mesh& base = c.mesh(InlineHousing2, kBoth, "dark");
    Mesh& frame = c.mesh(InlineHousing2, kBoth, "crank");
    Mesh& steel = c.mesh(InlineHousing2, kBoth, "steel");

    // Heavy anodized bench baseplate + 4 rubber corner pads on floorY.
    AddBox(base, {0.0, floorY + baseH * 0.5 + 2.0, 0.0},
           baseHalfX * 2.0, baseH - 2.0, baseHalfZ * 2.0);
    for (const double sx : {-1.0, 1.0}) {
        for (const double sz : {-1.0, 1.0}) {
            AddBox(base, {sx * (baseHalfX - 10.0), floorY + 1.5, sz * (baseHalfZ - 10.0)},
                   16.0, 3.0, 16.0);
        }
    }

    // Two machined upright stanchion rails reaching up to the crankcase mounting lugs.
    const double legTop = railY + 7.0;
    const double legH = std::max(12.0, legTop - baseTop);
    const double zPosts[2] = {-spanHalfZ + 12.0, spanHalfZ - 12.0};
    for (const double sx : {-1.0, 1.0}) {
        const double x = sx * railX;
        // Horizontal cradle bar along Z under the crankcase lugs.
        AddBox(frame, {x, railY - 5.5, 0.0}, 14.0, 11.0, spanHalfZ * 2.0);
        for (const double z : zPosts) {
            AddBox(frame, {x, baseTop + legH * 0.5, z}, 14.0, legH, 14.0);
            // Diagonal outer gusset foot onto baseplate.
            AddBox(frame, {x + sx * 10.0, baseTop + 7.0, z}, 12.0, 14.0, 10.0);
            // Machined mounting bolt head on lug axis.
            AddRing(steel, AZ, 0.0, 5.2, z - 10.5, z + 10.5, {x, railY, 0.0}, 6);
        }
    }
    // Lower transverse tie-beams joining left and right stanchions.
    for (const double z : zPosts) {
        AddBox(frame, {0.0, baseTop + 7.0, z}, railX * 2.0 - 10.0, 10.0, 10.0);
    }
}

std::vector<ProceduralBatch> ExportCollector(Collector& c, bool pipe = false, bool stand = false) {
    std::vector<ProceduralBatch> out;
    for (auto& e : c.entries) {
        if (e.mesh.idx.empty()) continue;
        ProceduralBatch b;
        b.joint = e.joint;
        b.part = e.part;
        b.modes = e.modes;
        b.material = e.material;
        b.pipe = pipe;
        b.stand = stand;
        b.vertices.reserve(e.mesh.verts.size());
        for (const auto& v : e.mesh.verts) {
            ProceduralVertex pv{};
            pv.position[0] = static_cast<float>(v.x * 0.001);
            pv.position[1] = static_cast<float>(v.y * 0.001);
            pv.position[2] = static_cast<float>(v.z * 0.001);
            pv.normal[0] = static_cast<float>(v.nx);
            pv.normal[1] = static_cast<float>(v.ny);
            pv.normal[2] = static_cast<float>(v.nz);
            // Subtle analytic sky/cavity ambient occlusion so fin troughs,
            // ring grooves and underside faces read with depth instead of flat 1.0.
            const float up = 0.5f + 0.5f * static_cast<float>(v.ny);
            float ao = 0.76f + 0.24f * up;
            if (!stand && !pipe && v.y < -15.0) ao *= 0.90f;
            pv.ao = std::clamp(ao, 0.65f, 1.0f);
            b.vertices.push_back(pv);
        }
        b.indices = std::move(e.mesh.idx);
        out.push_back(std::move(b));
    }
    return out;
}

} // namespace

TopEndLayout2T::TopEndLayout2T(const Geometry2T& g, const EngineAssemblySpec& spec) {
    const auto s = spec.gaskets.Clamped();
    const auto t = spec.topEnd.Clamped();
    deck = g.crownY + s.BaseDeltaMm();
    headBase = deck + s.headGasketMm;
    base = std::min(g.crankcaseRadius+1.,g.portBottomY-s.BaseDeltaMm()-6.);
    stud = (g.bore*.5+10.)/std::sqrt(2.);
    pistonRadius = (g.bore-t.coldClearanceMm)*.5;
    pinHalf = std::sqrt((pistonRadius-.4)*(pistonRadius-.4)-9.45*9.45);
    ringHeight = t.ringProfile == 1 ? .8 : t.ringProfile == 2 ? 1.2 : 1.;
    // In inspection mode the caller can supply the effective value directly
    // (nominal == actual). It may be zero or exceed the filed-gap UI limit.
    gap = spec.topEnd.EffectiveColdEndGapMm(g.bore);
    if (!std::isfinite(gap)) gap = t.EffectiveColdEndGapMm(g.bore);
}

std::vector<ProceduralBatch> BuildWorkbench2T(const Geometry2T& g, const EngineAssemblySpec& spec) {
    const auto s = spec.gaskets.Clamped();
    const TopEndLayout2T d(g,spec);
    Collector c;
    BuildFullShell(c,g,true);
    BuildServicePiston(c,g,spec.topEnd.Clamped(),d);
    // Retain the configured roof and port coordinates (MakeGeometry2T already
    // applied both gasket deltas). Only the casting datums change here.
    Geometry2T casting = g;
    casting.fullShell = true;
    casting.crownY = d.deck;
    c.part = Liner2;
    BuildLiner(c,casting);
    c.part = Barrel2;
    BuildBarrel(c,casting,d.base+s.baseGasketMm);
    casting.crownY = d.headBase;
    c.part = Head2;
    BuildHead(c,casting);
    c.part = Plug2;
    BuildPlug(c,casting);

    const double bore = g.bore*.5, flange = g.barrelOuterRadius+4;
    const double lip = std::max(flange,bore+16.);
    constexpr const char* headStock[] = {"bronze","steel","dark"};
    constexpr const char* baseStock[] = {"dark","brass","bronze"};
    for (bool section : {false,true}) {
        const unsigned mode = section ? kSection : kClosed;
        const auto band = [&](int part,const char* material,double ri,double ro,double y,double h) {
            if (h <= 0) return;
            c.part = part;
            Mesh& m = c.mesh(Housing2,mode,material);
            AddLathe(m,{{ri,y},{ro,y},{ro,y+h},{ri,y+h}},AY,section ? pi : 0,2*pi,section ? 36 : 72);
            if (section) for (double sign : {-1.,1.})
                m.addFlatQuad({ri*sign,y,0},{ro*sign,y,0},{ro*sign,y+h,0},{ri*sign,y+h,0},{0,0,1});
        };
        band(-1,"casting",g.linerOuterRadius,flange,d.base-6,6);
        band(BaseGasket2,baseStock[s.baseMaterial],g.linerOuterRadius,flange+.5,d.base,s.baseGasketMm);
        band(Barrel2,"casting",g.barrelOuterRadius,flange,d.base+s.baseGasketMm,3);
        band(Barrel2,"casting",g.barrelOuterRadius,lip,d.deck-3,3);
        band(HeadGasket2,headStock[s.headMaterial],bore,lip+.4,d.deck,s.headGasketMm);
        c.part = Fasteners2;
        const double y = d.headBase+26.;
        Mesh bolt;
        AddLathe(bolt,{{0,y+1},{5.8,y+1},{5.8,y+5.5},{5.2,y+6},{0,y+6}},AY,0,2*pi,6,true);
        for (double x : {-d.stud,d.stud}) for (double z : {-d.stud,d.stud}) {
            if (section && z > 0) continue;
            const P3 p{x,0,z};
            AddRing(c.mesh(Housing2,mode,"steel"),AY,0,3,d.headBase-8,y+1,p,20);
            AddRing(c.mesh(Housing2,mode,"bronze"),AY,3,6.3,y,y+1,p,24);
            AppendMesh(c.mesh(Housing2,mode,"dark"),bolt,p);
        }
    }
    return ExportCollector(c);
}

std::vector<ProceduralBatch> BuildInline2T(int cylinders, const Geometry2T& geometry) {
    Collector c;
    BuildInlineChassis(c, cylinders, geometry);
    return ExportCollector(c);
}

std::vector<ProceduralBatch> BuildParametric2T(const Geometry2T& g) {
    Collector c;
    BuildCrank(c, g);
    BuildRod(c, g);
    BuildPiston(c, g);
    BuildLiner(c, g);
    BuildHead(c, g);
    BuildBarrel(c, g);
    BuildPlug(c, g);
    BuildFullShell(c, g);
    return ExportCollector(c);
}

std::vector<ProceduralBatch> BuildExpansionChamber2T(const Geometry2T& g) {
    Collector c;
    BuildExpansionChamber(c, g);
    return ExportCollector(c, true, false);
}

std::vector<ProceduralBatch> BuildBenchStand2T(int cylinders, const Geometry2T& g) {
    Collector c;
    BuildBenchStand(c, cylinders, g);
    return ExportCollector(c, false, true);
}

} // namespace engine
