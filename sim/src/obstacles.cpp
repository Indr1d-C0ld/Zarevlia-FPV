#include "mfm/obstacles.hpp"
#include <algorithm>
#include <cmath>

namespace mfm {

namespace {

double sdBox(const Vec3& q, const Vec3& h) {
    const double dx = std::fabs(q.x) - h.x, dy = std::fabs(q.y) - h.y, dz = std::fabs(q.z) - h.z;
    const double outside = std::sqrt(std::pow(std::max(dx, 0.0), 2) + std::pow(std::max(dy, 0.0), 2) + std::pow(std::max(dz, 0.0), 2));
    return outside + std::min(std::max({dx, dy, dz}), 0.0);
}

double sdCylinder(const Vec3& q, double r, double hz) {
    const double dr = std::hypot(q.x, q.y) - r, dz = std::fabs(q.z) - hz;
    return std::min(std::max(dr, dz), 0.0) + std::hypot(std::max(dr, 0.0), std::max(dz, 0.0));
}

// Cono tronco con base di raggio r1 a z = −h e sommità di raggio r2 a z = +h (formula esatta del cono con calotte).
double sdCappedCone(const Vec3& p, double h, double r1, double r2) {
    const double qx = std::hypot(p.x, p.y), qy = p.z;
    const double k1x = r2, k1y = h;
    const double k2x = r2 - r1, k2y = 2.0 * h;
    const double cax = qx - std::min(qx, qy < 0.0 ? r1 : r2), cay = std::fabs(qy) - h;
    const double t = std::clamp(((k1x - qx) * k2x + (k1y - qy) * k2y) / (k2x * k2x + k2y * k2y), 0.0, 1.0);
    const double cbx = qx - k1x + k2x * t, cby = qy - k1y + k2y * t;
    const double s = (cbx < 0.0 && cay < 0.0) ? -1.0 : 1.0;
    return s * std::sqrt(std::min(cax * cax + cay * cay, cbx * cbx + cby * cby));
}

double localDistance(const Obstacle& o, const Vec3& q) {
    switch (o.shape) {
    case ObstacleShape::Box: return sdBox(q, o.halfExtents);
    case ObstacleShape::Cylinder: return sdCylinder(q, o.halfExtents.x, o.halfExtents.z);
    case ObstacleShape::Cone: return sdCappedCone(q, o.halfExtents.z, o.halfExtents.x, 0.0);
    }
    return 1e9;
}

}  // namespace

double obstacleDistance(const Obstacle& o, const Vec3& p, Vec3* normal) {
    const Vec3 q = o.orientation.inverseRotate(p - o.center);
    const double d = localDistance(o, q);
    if (normal) {
        // Normale per differenze centrali nel sistema locale, poi nel mondo.
        const double e = 1e-3;
        Vec3 g{localDistance(o, q + Vec3{e, 0, 0}) - localDistance(o, q - Vec3{e, 0, 0}),
               localDistance(o, q + Vec3{0, e, 0}) - localDistance(o, q - Vec3{0, e, 0}),
               localDistance(o, q + Vec3{0, 0, e}) - localDistance(o, q - Vec3{0, 0, e})};
        const double n = g.norm();
        *normal = n > 1e-12 ? o.orientation.rotate(g / n) : Vec3{0, 0, 1};
    }
    return d;
}

double obstacleBoundRadius(const Obstacle& o) { return o.halfExtents.norm(); }

}  // namespace mfm
