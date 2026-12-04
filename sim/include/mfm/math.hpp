// Melchior Flight Model — matematica di base.
// Convenzioni: corpo FLU destrorso (x avanti, y sinistra, z su); mondo con z verso l'alto.
// Unità SI ovunque (m, kg, s, N, rad) salvo dove il nome indica altro (es. _deg, _dps).
#pragma once
#include <algorithm>
#include <cmath>

namespace mfm {

inline constexpr double kPi = 3.14159265358979323846;
inline constexpr double kDeg2Rad = kPi / 180.0;
inline constexpr double kRad2Deg = 180.0 / kPi;
inline constexpr double kGravity = 9.80665;

struct Vec3 {
    double x = 0, y = 0, z = 0;
    constexpr Vec3() = default;
    constexpr Vec3(double ax, double ay, double az) : x(ax), y(ay), z(az) {}
    constexpr Vec3 operator+(const Vec3& o) const { return {x + o.x, y + o.y, z + o.z}; }
    constexpr Vec3 operator-(const Vec3& o) const { return {x - o.x, y - o.y, z - o.z}; }
    constexpr Vec3 operator-() const { return {-x, -y, -z}; }
    constexpr Vec3 operator*(double s) const { return {x * s, y * s, z * s}; }
    constexpr Vec3 operator/(double s) const { return {x / s, y / s, z / s}; }
    Vec3& operator+=(const Vec3& o) { x += o.x; y += o.y; z += o.z; return *this; }
    Vec3& operator-=(const Vec3& o) { x -= o.x; y -= o.y; z -= o.z; return *this; }
    Vec3& operator*=(double s) { x *= s; y *= s; z *= s; return *this; }
    double norm() const { return std::sqrt(x * x + y * y + z * z); }
    double norm2() const { return x * x + y * y + z * z; }
};
inline constexpr Vec3 operator*(double s, const Vec3& v) { return v * s; }
inline constexpr double dot(const Vec3& a, const Vec3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline constexpr Vec3 cross(const Vec3& a, const Vec3& b) {
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}

struct Mat3 {
    double m[3][3] = {{0, 0, 0}, {0, 0, 0}, {0, 0, 0}};
    static Mat3 diag(double a, double b, double c) { Mat3 r; r.m[0][0] = a; r.m[1][1] = b; r.m[2][2] = c; return r; }
    Vec3 operator*(const Vec3& v) const {
        return {m[0][0] * v.x + m[0][1] * v.y + m[0][2] * v.z,
                m[1][0] * v.x + m[1][1] * v.y + m[1][2] * v.z,
                m[2][0] * v.x + m[2][1] * v.y + m[2][2] * v.z};
    }
    Mat3 operator+(const Mat3& o) const { Mat3 r; for (int i = 0; i < 3; ++i) for (int j = 0; j < 3; ++j) r.m[i][j] = m[i][j] + o.m[i][j]; return r; }
    double det() const {
        return m[0][0] * (m[1][1] * m[2][2] - m[1][2] * m[2][1]) - m[0][1] * (m[1][0] * m[2][2] - m[1][2] * m[2][0]) +
               m[0][2] * (m[1][0] * m[2][1] - m[1][1] * m[2][0]);
    }
    Mat3 inverse() const {
        const double d = det();
        Mat3 r;
        r.m[0][0] = (m[1][1] * m[2][2] - m[1][2] * m[2][1]) / d;
        r.m[0][1] = (m[0][2] * m[2][1] - m[0][1] * m[2][2]) / d;
        r.m[0][2] = (m[0][1] * m[1][2] - m[0][2] * m[1][1]) / d;
        r.m[1][0] = (m[1][2] * m[2][0] - m[1][0] * m[2][2]) / d;
        r.m[1][1] = (m[0][0] * m[2][2] - m[0][2] * m[2][0]) / d;
        r.m[1][2] = (m[0][2] * m[1][0] - m[0][0] * m[1][2]) / d;
        r.m[2][0] = (m[1][0] * m[2][1] - m[1][1] * m[2][0]) / d;
        r.m[2][1] = (m[0][1] * m[2][0] - m[0][0] * m[2][1]) / d;
        r.m[2][2] = (m[0][0] * m[1][1] - m[0][1] * m[1][0]) / d;
        return r;
    }
};

// Quaternione unitario: rotazione dal corpo al mondo.
struct Quat {
    double w = 1, x = 0, y = 0, z = 0;
    static Quat fromAxisAngle(const Vec3& axis, double angle) {
        const double n = axis.norm();
        if (n < 1e-12) return {};
        const double s = std::sin(angle * 0.5) / n;
        return {std::cos(angle * 0.5), axis.x * s, axis.y * s, axis.z * s};
    }
    // Angoli di Eulero (roll attorno a x, pitch attorno a y, yaw attorno a z), sequenza ZYX.
    static Quat fromEuler(double roll, double pitch, double yaw) {
        return fromAxisAngle({0, 0, 1}, yaw) * fromAxisAngle({0, 1, 0}, pitch) * fromAxisAngle({1, 0, 0}, roll);
    }
    Quat operator*(const Quat& q) const {
        return {w * q.w - x * q.x - y * q.y - z * q.z, w * q.x + x * q.w + y * q.z - z * q.y,
                w * q.y - x * q.z + y * q.w + z * q.x, w * q.z + x * q.y - y * q.x + z * q.w};
    }
    Quat conj() const { return {w, -x, -y, -z}; }
    void normalize() {
        const double n = std::sqrt(w * w + x * x + y * y + z * z);
        w /= n; x /= n; y /= n; z /= n;
    }
    Vec3 rotate(const Vec3& v) const {  // corpo -> mondo
        const Vec3 u{x, y, z};
        const Vec3 t = 2.0 * cross(u, v);
        return v + w * t + cross(u, t);
    }
    Vec3 inverseRotate(const Vec3& v) const { return conj().rotate(v); }  // mondo -> corpo
    // Integrazione con velocità angolare nel corpo (rad/s), rotazione esatta per passo costante.
    void integrateBody(const Vec3& omega, double dt) {
        const double angle = omega.norm() * dt;
        if (angle > 1e-15) { *this = *this * fromAxisAngle(omega, angle); normalize(); }
    }
    double roll() const { return std::atan2(2 * (w * x + y * z), 1 - 2 * (x * x + y * y)); }
    double pitch() const { return std::asin(std::clamp(2 * (w * y - z * x), -1.0, 1.0)); }
    double yaw() const { return std::atan2(2 * (w * z + x * y), 1 - 2 * (y * y + z * z)); }
    // Inclinazione rispetto alla verticale (angolo fra z del corpo e z del mondo).
    double tilt() const { return std::acos(std::clamp(rotate({0, 0, 1}).z, -1.0, 1.0)); }
};

// Interpolazione lineare su tabella ordinata per x (clamp agli estremi).
template <size_t N>
double interp(const double (&xs)[N], const double (&ys)[N], double x) {
    if (x <= xs[0]) return ys[0];
    for (size_t i = 1; i < N; ++i)
        if (x <= xs[i]) {
            const double t = (x - xs[i - 1]) / (xs[i] - xs[i - 1]);
            return ys[i - 1] + t * (ys[i] - ys[i - 1]);
        }
    return ys[N - 1];
}

// Filtro passa-basso del primo ordine.
struct LowPass {
    double state = 0;
    bool primed = false;
    double apply(double in, double cutoffHz, double dt) {
        if (!primed) { state = in; primed = true; return state; }
        const double rc = 1.0 / (2.0 * kPi * cutoffHz);
        state += (dt / (rc + dt)) * (in - state);
        return state;
    }
    void reset() { primed = false; state = 0; }
};

// Filtro biquadratico (forma diretta I), coefficienti RBJ; usato per i notch del filtro RPM.
struct Biquad {
    double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0;
    double x1 = 0, x2 = 0, y1 = 0, y2 = 0;
    void setNotch(double f0, double q, double fs) {
        const double w0 = 2.0 * kPi * f0 / fs, cw = std::cos(w0), alpha = std::sin(w0) / (2.0 * q);
        const double a0 = 1.0 + alpha;
        b0 = 1.0 / a0; b1 = -2.0 * cw / a0; b2 = 1.0 / a0; a1 = -2.0 * cw / a0; a2 = (1.0 - alpha) / a0;
    }
    double apply(double x) {
        const double y = b0 * x + b1 * x1 + b2 * x2 - a1 * y1 - a2 * y2;
        x2 = x1; x1 = x; y2 = y1; y1 = y;
        return y;
    }
};

}  // namespace mfm
