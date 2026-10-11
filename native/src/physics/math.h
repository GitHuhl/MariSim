#pragma once
// Double-precision vector math for the physics core. Pure C++, header-only.
//
// Frames follow Godot: +Y up. Hull (body) frame: -Z is forward (bow), +X starboard, +Y up.

#include <cmath>

namespace marisim::physics {

struct Vec3 {
	double x = 0.0, y = 0.0, z = 0.0;

	constexpr Vec3() = default;
	constexpr Vec3(double x_, double y_, double z_) :
			x(x_), y(y_), z(z_) {}

	Vec3 operator+(const Vec3 &o) const { return { x + o.x, y + o.y, z + o.z }; }
	Vec3 operator-(const Vec3 &o) const { return { x - o.x, y - o.y, z - o.z }; }
	Vec3 operator-() const { return { -x, -y, -z }; }
	Vec3 operator*(double s) const { return { x * s, y * s, z * s }; }
	Vec3 operator/(double s) const { return { x / s, y / s, z / s }; }
	Vec3 &operator+=(const Vec3 &o) {
		x += o.x;
		y += o.y;
		z += o.z;
		return *this;
	}
	Vec3 &operator-=(const Vec3 &o) {
		x -= o.x;
		y -= o.y;
		z -= o.z;
		return *this;
	}
	Vec3 &operator*=(double s) {
		x *= s;
		y *= s;
		z *= s;
		return *this;
	}
};

inline Vec3 operator*(double s, const Vec3 &v) { return v * s; }
inline double dot(const Vec3 &a, const Vec3 &b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline Vec3 cross(const Vec3 &a, const Vec3 &b) {
	return { a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x };
}
inline double length(const Vec3 &v) { return std::sqrt(dot(v, v)); }
inline Vec3 normalized(const Vec3 &v) {
	const double l = length(v);
	return l > 0.0 ? v / l : Vec3();
}

struct Mat3 {
	double m[3][3] = { { 1, 0, 0 }, { 0, 1, 0 }, { 0, 0, 1 } };

	static Mat3 diagonal(double a, double b, double c) {
		Mat3 r;
		r.m[0][0] = a;
		r.m[1][1] = b;
		r.m[2][2] = c;
		return r;
	}
	Vec3 operator*(const Vec3 &v) const {
		return { m[0][0] * v.x + m[0][1] * v.y + m[0][2] * v.z,
			m[1][0] * v.x + m[1][1] * v.y + m[1][2] * v.z,
			m[2][0] * v.x + m[2][1] * v.y + m[2][2] * v.z };
	}
	Mat3 operator*(const Mat3 &o) const {
		Mat3 r;
		for (int i = 0; i < 3; ++i) {
			for (int j = 0; j < 3; ++j) {
				r.m[i][j] = m[i][0] * o.m[0][j] + m[i][1] * o.m[1][j] + m[i][2] * o.m[2][j];
			}
		}
		return r;
	}
	Mat3 transposed() const {
		Mat3 r;
		for (int i = 0; i < 3; ++i) {
			for (int j = 0; j < 3; ++j) {
				r.m[i][j] = m[j][i];
			}
		}
		return r;
	}
};

struct Quat {
	double w = 1.0, x = 0.0, y = 0.0, z = 0.0;

	static Quat from_axis_angle(const Vec3 &axis, double angle) {
		const Vec3 a = physics::normalized(axis);
		const double s = std::sin(0.5 * angle);
		return { std::cos(0.5 * angle), a.x * s, a.y * s, a.z * s };
	}
	Quat operator*(const Quat &o) const {
		return { w * o.w - x * o.x - y * o.y - z * o.z,
			w * o.x + x * o.w + y * o.z - z * o.y,
			w * o.y - x * o.z + y * o.w + z * o.x,
			w * o.z + x * o.y - y * o.x + z * o.w };
	}
	Quat normalized() const {
		const double l = std::sqrt(w * w + x * x + y * y + z * z);
		return { w / l, x / l, y / l, z / l };
	}
	Mat3 to_mat3() const {
		Mat3 r;
		r.m[0][0] = 1 - 2 * (y * y + z * z);
		r.m[0][1] = 2 * (x * y - w * z);
		r.m[0][2] = 2 * (x * z + w * y);
		r.m[1][0] = 2 * (x * y + w * z);
		r.m[1][1] = 1 - 2 * (x * x + z * z);
		r.m[1][2] = 2 * (y * z - w * x);
		r.m[2][0] = 2 * (x * z - w * y);
		r.m[2][1] = 2 * (y * z + w * x);
		r.m[2][2] = 1 - 2 * (x * x + y * y);
		return r;
	}
};

} // namespace marisim::physics
