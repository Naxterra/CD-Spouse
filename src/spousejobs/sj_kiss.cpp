#include "sj_kiss.h"

#include <algorithm>
#include <cmath>

namespace nax::sj {

namespace {

constexpr float kPi = 3.14159265358979323846f;
constexpr float kDegToRad = kPi / 180.0f;

float quintic_smoothstep(float edge0, float edge1, float x) noexcept {
    if (edge1 <= edge0) {
        return (x >= edge1) ? 1.0f : 0.0f;
    }
    const float t = std::clamp((x - edge0) / (edge1 - edge0), 0.0f, 1.0f);
    return t * t * t * (t * (t * 6.0f - 15.0f) + 10.0f);
}

void extract_orthonormal_rot_and_scale(const Mat4& m, Mat4& out_rot, Vec3& out_scale) noexcept {
    out_rot = mat4_identity();
    const Vec3 r0{m.m[0][0], m.m[0][1], m.m[0][2]};
    const Vec3 r1{m.m[1][0], m.m[1][1], m.m[1][2]};
    const Vec3 r2{m.m[2][0], m.m[2][1], m.m[2][2]};

    const float sx = vec_len(r0);
    const float sy = vec_len(r1);
    const float sz = vec_len(r2);
    out_scale = Vec3{
        (sx > 1e-5f) ? sx : 1.0f,
        (sy > 1e-5f) ? sy : 1.0f,
        (sz > 1e-5f) ? sz : 1.0f,
    };

    Vec3 n0 = (sx > 1e-5f) ? vec_scale(r0, 1.0f / sx) : Vec3{1.0f, 0.0f, 0.0f};
    Vec3 n1 = (sy > 1e-5f) ? vec_scale(r1, 1.0f / sy) : Vec3{0.0f, 1.0f, 0.0f};
    Vec3 n2 = (sz > 1e-5f) ? vec_scale(r2, 1.0f / sz) : Vec3{0.0f, 0.0f, 1.0f};

    // Preserve handedness if determinant is negative (mirrored R-side skeleton bones).
    const float det = vec_dot(n0, vec_cross(n1, n2));
    if (det < 0.0f) {
        out_scale.z = -out_scale.z;
        n2 = vec_scale(n2, -1.0f);
    }

    // Gram-Schmidt re-orthonormalization for clean quaternion extraction.
    n0 = vec_normalize(n0, Vec3{1.0f, 0.0f, 0.0f});
    n1 = vec_normalize(vec_sub(n1, vec_scale(n0, vec_dot(n1, n0))), Vec3{0.0f, 1.0f, 0.0f});
    n2 = vec_normalize(vec_cross(n0, n1), Vec3{0.0f, 0.0f, 1.0f});

    out_rot = mat4_from_basis(n0, n1, n2, Vec3{0.0f, 0.0f, 0.0f});
}

Mat4 recombine_rot_scale_trans(const Mat4& rot, const Vec3& scale, const Vec3& trans) noexcept {
    Mat4 out = mat4_identity();
    out.m[0][0] = rot.m[0][0] * scale.x;
    out.m[0][1] = rot.m[0][1] * scale.x;
    out.m[0][2] = rot.m[0][2] * scale.x;
    out.m[1][0] = rot.m[1][0] * scale.y;
    out.m[1][1] = rot.m[1][1] * scale.y;
    out.m[1][2] = rot.m[1][2] * scale.y;
    out.m[2][0] = rot.m[2][0] * scale.z;
    out.m[2][1] = rot.m[2][1] * scale.z;
    out.m[2][2] = rot.m[2][2] * scale.z;
    out.m[3][0] = trans.x;
    out.m[3][1] = trans.y;
    out.m[3][2] = trans.z;
    out.m[3][3] = 1.0f;
    return out;
}

Mat4 orthonormal_basis_from_fwd_up(const Vec3& fwd, const Vec3& up_hint) noexcept {
    const Vec3 f = vec_normalize(fwd, Vec3{0.0f, 0.0f, -1.0f});
    // Right-handed Y-up, -Z forward, +X left: Left = Fwd x Up, Up = Left x Fwd.
    Vec3 l = vec_cross(f, up_hint);
    if (vec_len(l) < 1e-4f) {
        l = vec_cross(f, Vec3{1.0f, 0.0f, 0.0f});
    }
    l = vec_normalize(l, Vec3{1.0f, 0.0f, 0.0f});
    const Vec3 u = vec_normalize(vec_cross(l, f), Vec3{0.0f, 1.0f, 0.0f});
    return mat4_from_basis(l, u, f, Vec3{0.0f, 0.0f, 0.0f});
}

Mat4 transpose_3x3(const Mat4& m) noexcept {
    Mat4 out = mat4_identity();
    for (int r = 0; r < 3; ++r) {
        for (int c = 0; c < 3; ++c) {
            out.m[r][c] = m.m[c][r];
        }
    }
    return out;
}

} // namespace

bool is_finite_vec3(const Vec3& v) noexcept {
    return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
}

bool is_finite_mat4(const Mat4& mat) noexcept {
    for (int r = 0; r < 4; ++r) {
        for (int c = 0; c < 4; ++c) {
            if (!std::isfinite(mat.m[r][c])) {
                return false;
            }
        }
    }
    return true;
}

Vec3 vec_add(const Vec3& a, const Vec3& b) noexcept {
    return Vec3{a.x + b.x, a.y + b.y, a.z + b.z};
}

Vec3 vec_sub(const Vec3& a, const Vec3& b) noexcept {
    return Vec3{a.x - b.x, a.y - b.y, a.z - b.z};
}

Vec3 vec_scale(const Vec3& v, float s) noexcept {
    return Vec3{v.x * s, v.y * s, v.z * s};
}

Vec3 vec_lerp(const Vec3& a, const Vec3& b, float t) noexcept {
    const float u = std::clamp(t, 0.0f, 1.0f);
    return Vec3{
        a.x + (b.x - a.x) * u,
        a.y + (b.y - a.y) * u,
        a.z + (b.z - a.z) * u,
    };
}

float vec_dot(const Vec3& a, const Vec3& b) noexcept {
    return a.x * b.x + a.y * b.y + a.z * b.z;
}

Vec3 vec_cross(const Vec3& a, const Vec3& b) noexcept {
    return Vec3{
        a.y * b.z - a.z * b.y,
        a.z * b.x - a.x * b.z,
        a.x * b.y - a.y * b.x,
    };
}

float vec_len(const Vec3& v) noexcept {
    return std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z);
}

Vec3 vec_normalize(const Vec3& v, const Vec3& fallback) noexcept {
    const float len = vec_len(v);
    if (!std::isfinite(len) || len < 1e-6f) {
        return fallback;
    }
    const float inv = 1.0f / len;
    return Vec3{v.x * inv, v.y * inv, v.z * inv};
}

Vec3 vec_clamp_len(const Vec3& v, float max_len) noexcept {
    if (max_len <= 0.0f || !is_finite_vec3(v)) {
        return Vec3{};
    }
    const float len = vec_len(v);
    if (len <= max_len || len < 1e-6f) {
        return v;
    }
    return vec_scale(v, max_len / len);
}

Mat4 mat4_identity() noexcept {
    return Mat4{};
}

Mat4 mat4_mul(const Mat4& a, const Mat4& b) noexcept {
    Mat4 out{};
    for (int r = 0; r < 4; ++r) {
        for (int c = 0; c < 4; ++c) {
            out.m[r][c] =
                a.m[r][0] * b.m[0][c] +
                a.m[r][1] * b.m[1][c] +
                a.m[r][2] * b.m[2][c] +
                a.m[r][3] * b.m[3][c];
        }
    }
    return out;
}

Vec3 mat4_transform_point(const Vec3& p, const Mat4& m) noexcept {
    return Vec3{
        p.x * m.m[0][0] + p.y * m.m[1][0] + p.z * m.m[2][0] + m.m[3][0],
        p.x * m.m[0][1] + p.y * m.m[1][1] + p.z * m.m[2][1] + m.m[3][1],
        p.x * m.m[0][2] + p.y * m.m[1][2] + p.z * m.m[2][2] + m.m[3][2],
    };
}

Vec3 mat4_transform_dir(const Vec3& d, const Mat4& m) noexcept {
    return Vec3{
        d.x * m.m[0][0] + d.y * m.m[1][0] + d.z * m.m[2][0],
        d.x * m.m[0][1] + d.y * m.m[1][1] + d.z * m.m[2][1],
        d.x * m.m[0][2] + d.y * m.m[1][2] + d.z * m.m[2][2],
    };
}

Vec3 mat4_translation(const Mat4& m) noexcept {
    return Vec3{m.m[3][0], m.m[3][1], m.m[3][2]};
}

bool mat4_invert_affine(const Mat4& in, Mat4& out) noexcept {
    if (!is_finite_mat4(in)) {
        return false;
    }
    const float a00 = in.m[0][0], a01 = in.m[0][1], a02 = in.m[0][2];
    const float a10 = in.m[1][0], a11 = in.m[1][1], a12 = in.m[1][2];
    const float a20 = in.m[2][0], a21 = in.m[2][1], a22 = in.m[2][2];

    const float c00 = a11 * a22 - a12 * a21;
    const float c01 = -(a10 * a22 - a12 * a20);
    const float c02 = a10 * a21 - a11 * a20;
    const float c10 = -(a01 * a22 - a02 * a21);
    const float c11 = a00 * a22 - a02 * a20;
    const float c12 = -(a00 * a21 - a01 * a20);
    const float c20 = a01 * a12 - a02 * a11;
    const float c21 = -(a00 * a12 - a02 * a10);
    const float c22 = a00 * a11 - a01 * a10;

    const float det = a00 * c00 + a01 * c01 + a02 * c02;
    if (!std::isfinite(det) || std::fabs(det) < 1e-7f) {
        return false;
    }
    const float inv_det = 1.0f / det;

    out = mat4_identity();
    out.m[0][0] = c00 * inv_det;
    out.m[0][1] = c10 * inv_det;
    out.m[0][2] = c20 * inv_det;
    out.m[1][0] = c01 * inv_det;
    out.m[1][1] = c11 * inv_det;
    out.m[1][2] = c21 * inv_det;
    out.m[2][0] = c02 * inv_det;
    out.m[2][1] = c12 * inv_det;
    out.m[2][2] = c22 * inv_det;

    const Vec3 t = mat4_translation(in);
    const Vec3 inv_t = mat4_transform_dir(Vec3{-t.x, -t.y, -t.z}, out);
    out.m[3][0] = inv_t.x;
    out.m[3][1] = inv_t.y;
    out.m[3][2] = inv_t.z;
    out.m[3][3] = 1.0f;
    return is_finite_mat4(out);
}

Mat4 mat4_from_basis(const Vec3& row0, const Vec3& row1, const Vec3& row2, const Vec3& trans) noexcept {
    Mat4 out = mat4_identity();
    out.m[0][0] = row0.x; out.m[0][1] = row0.y; out.m[0][2] = row0.z;
    out.m[1][0] = row1.x; out.m[1][1] = row1.y; out.m[1][2] = row1.z;
    out.m[2][0] = row2.x; out.m[2][1] = row2.y; out.m[2][2] = row2.z;
    out.m[3][0] = trans.x; out.m[3][1] = trans.y; out.m[3][2] = trans.z;
    return out;
}

Mat4 mat4_axis_angle(const Vec3& axis, float radians) noexcept {
    if (!std::isfinite(radians) || std::fabs(radians) < 1e-6f) {
        return mat4_identity();
    }
    const Vec3 a = vec_normalize(axis, Vec3{0.0f, 1.0f, 0.0f});
    const float half = radians * 0.5f;
    const float s = std::sin(half);
    const float c = std::cos(half);
    return quat_to_mat4(Quat{a.x * s, a.y * s, a.z * s, c});
}

Mat4 mat4_rotation_between(const Vec3& from_dir, const Vec3& to_dir) noexcept {
    const Vec3 f = vec_normalize(from_dir, Vec3{0.0f, 0.0f, -1.0f});
    const Vec3 t = vec_normalize(to_dir, f);
    const float d = std::clamp(vec_dot(f, t), -1.0f, 1.0f);
    if (d > 0.99999f) {
        return mat4_identity();
    }
    if (d < -0.99999f) {
        Vec3 ortho = vec_cross(Vec3{0.0f, 1.0f, 0.0f}, f);
        if (vec_len(ortho) < 1e-4f) {
            ortho = vec_cross(Vec3{1.0f, 0.0f, 0.0f}, f);
        }
        return mat4_axis_angle(vec_normalize(ortho), kPi);
    }
    const Vec3 axis = vec_normalize(vec_cross(f, t));
    const float angle = std::acos(d);
    return mat4_axis_angle(axis, angle);
}

// Matches Crimson Desert's row-major vector-on-left quaternion matrix layout verified at 0x57A370:
//   row0 = (1 - 2(yy+zz), 2(xy+wz), 2(xz-wy))
//   row1 = (2(xy-wz), 1 - 2(xx+zz), 2(yz+wx))
//   row2 = (2(xz+wy), 2(yz-wx), 1 - 2(xx+yy))
Mat4 quat_to_mat4(const Quat& q_in) noexcept {
    const float n = std::sqrt(q_in.x * q_in.x + q_in.y * q_in.y + q_in.z * q_in.z + q_in.w * q_in.w);
    if (!std::isfinite(n) || n < 1e-6f) {
        return mat4_identity();
    }
    const float x = q_in.x / n;
    const float y = q_in.y / n;
    const float z = q_in.z / n;
    const float w = q_in.w / n;

    const float xx = x * x, yy = y * y, zz = z * z;
    const float xy = x * y, xz = x * z, yz = y * z;
    const float wx = w * x, wy = w * y, wz = w * z;

    Mat4 out = mat4_identity();
    out.m[0][0] = 1.0f - 2.0f * (yy + zz);
    out.m[0][1] = 2.0f * (xy + wz);
    out.m[0][2] = 2.0f * (xz - wy);

    out.m[1][0] = 2.0f * (xy - wz);
    out.m[1][1] = 1.0f - 2.0f * (xx + zz);
    out.m[1][2] = 2.0f * (yz + wx);

    out.m[2][0] = 2.0f * (xz + wy);
    out.m[2][1] = 2.0f * (yz - wx);
    out.m[2][2] = 1.0f - 2.0f * (xx + yy);
    return out;
}

Quat mat4_to_quat(const Mat4& m) noexcept {
    const float trace = m.m[0][0] + m.m[1][1] + m.m[2][2];
    Quat q{};
    if (trace > 0.0f) {
        const float s = std::sqrt(trace + 1.0f) * 2.0f;
        q.w = 0.25f * s;
        q.x = (m.m[1][2] - m.m[2][1]) / s;
        q.y = (m.m[2][0] - m.m[0][2]) / s;
        q.z = (m.m[0][1] - m.m[1][0]) / s;
    } else if (m.m[0][0] > m.m[1][1] && m.m[0][0] > m.m[2][2]) {
        const float s = std::sqrt(std::max(1e-8f, 1.0f + m.m[0][0] - m.m[1][1] - m.m[2][2])) * 2.0f;
        q.w = (m.m[1][2] - m.m[2][1]) / s;
        q.x = 0.25f * s;
        q.y = (m.m[0][1] + m.m[1][0]) / s;
        q.z = (m.m[0][2] + m.m[2][0]) / s;
    } else if (m.m[1][1] > m.m[2][2]) {
        const float s = std::sqrt(std::max(1e-8f, 1.0f + m.m[1][1] - m.m[0][0] - m.m[2][2])) * 2.0f;
        q.w = (m.m[2][0] - m.m[0][2]) / s;
        q.x = (m.m[0][1] + m.m[1][0]) / s;
        q.y = 0.25f * s;
        q.z = (m.m[1][2] + m.m[2][1]) / s;
    } else {
        const float s = std::sqrt(std::max(1e-8f, 1.0f + m.m[2][2] - m.m[0][0] - m.m[1][1])) * 2.0f;
        q.w = (m.m[0][1] - m.m[1][0]) / s;
        q.x = (m.m[0][2] + m.m[2][0]) / s;
        q.y = (m.m[1][2] + m.m[2][1]) / s;
        q.z = 0.25f * s;
    }
    const float n = std::sqrt(q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w);
    if (!std::isfinite(n) || n < 1e-6f) {
        return Quat{};
    }
    return Quat{q.x / n, q.y / n, q.z / n, q.w / n};
}

Quat quat_slerp(const Quat& a, const Quat& b_in, float t_in) noexcept {
    const float t = std::clamp(t_in, 0.0f, 1.0f);
    Quat b = b_in;
    float dot = a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w;
    if (dot < 0.0f) {
        dot = -dot;
        b = Quat{-b.x, -b.y, -b.z, -b.w};
    }
    if (dot > 0.9995f) {
        Quat r{
            a.x + (b.x - a.x) * t,
            a.y + (b.y - a.y) * t,
            a.z + (b.z - a.z) * t,
            a.w + (b.w - a.w) * t,
        };
        const float n = std::sqrt(r.x * r.x + r.y * r.y + r.z * r.z + r.w * r.w);
        if (n < 1e-6f) return Quat{};
        return Quat{r.x / n, r.y / n, r.z / n, r.w / n};
    }
    const float theta = std::acos(std::clamp(dot, -1.0f, 1.0f));
    const float sin_theta = std::sin(theta);
    const float w0 = std::sin((1.0f - t) * theta) / sin_theta;
    const float w1 = std::sin(t * theta) / sin_theta;
    return Quat{
        a.x * w0 + b.x * w1,
        a.y * w0 + b.y * w1,
        a.z * w0 + b.z * w1,
        a.w * w0 + b.w * w1,
    };
}

Mat4 blend_local_bone_rotation(const Mat4& vanilla_local, const Mat4& target_local, float weight) noexcept {
    const float w = std::clamp(weight, 0.0f, 1.0f);
    if (w <= 1e-4f || !is_finite_mat4(target_local)) {
        return vanilla_local;
    }
    Mat4 rot_a{}, rot_b{};
    Vec3 scale_a{}, scale_b{};
    extract_orthonormal_rot_and_scale(vanilla_local, rot_a, scale_a);
    extract_orthonormal_rot_and_scale(target_local, rot_b, scale_b);
    const Quat qa = mat4_to_quat(rot_a);
    const Quat qb = mat4_to_quat(rot_b);
    const Mat4 rot_blend = quat_to_mat4(quat_slerp(qa, qb, w));
    return recombine_rot_scale_trans(rot_blend, scale_a, mat4_translation(vanilla_local));
}

Mat4 solve_local_aim_matrix(
    const Mat4& cur_local,
    const Mat4& cur_bone_world,
    const Mat4& parent_world,
    const Vec3& cur_fwd_world,
    const Vec3& cur_up_world,
    const Vec3& target_fwd_world,
    const Vec3& target_up_world,
    float max_angle_rad,
    float weight) noexcept {
    const float w = std::clamp(weight, 0.0f, 1.0f);
    if (w <= 1e-4f || !is_finite_mat4(cur_local) || !is_finite_mat4(cur_bone_world) || !is_finite_mat4(parent_world)) {
        return cur_local;
    }

    const Mat4 cur_basis = orthonormal_basis_from_fwd_up(cur_fwd_world, cur_up_world);
    const Mat4 dst_basis = orthonormal_basis_from_fwd_up(target_fwd_world, target_up_world);
    // R_delta maps cur_basis -> dst_basis in world space: cur_basis * R_delta = dst_basis => R_delta = cur_basis^T * dst_basis.
    Mat4 r_delta = mat4_mul(transpose_3x3(cur_basis), dst_basis);

    // Clamp total rotation angle so extreme relative angles never twist a neck or spine unnaturally.
    const Quat q_delta = mat4_to_quat(r_delta);
    const float clamped_w = std::clamp(std::fabs(q_delta.w), 0.0f, 1.0f);
    const float full_angle = 2.0f * std::acos(clamped_w);
    if (full_angle > max_angle_rad && full_angle > 1e-5f) {
        const float ratio = max_angle_rad / full_angle;
        r_delta = quat_to_mat4(quat_slerp(Quat{}, q_delta, ratio));
    }

    // Apply world delta rotation directly to the unstripped 3x3 world linear transform, then invert parent_world.
    // This preserves negative-determinant (mirrored right-side) skeleton bones without 180-degree flips.
    Mat4 inv_parent_w{};
    if (!mat4_invert_affine(parent_world, inv_parent_w)) {
        return cur_local;
    }
    Mat4 cur_world_lin = cur_bone_world;
    cur_world_lin.m[3][0] = 0.0f; cur_world_lin.m[3][1] = 0.0f; cur_world_lin.m[3][2] = 0.0f;
    Mat4 inv_parent_lin = inv_parent_w;
    inv_parent_lin.m[3][0] = 0.0f; inv_parent_lin.m[3][1] = 0.0f; inv_parent_lin.m[3][2] = 0.0f;

    Mat4 target_local = mat4_mul(mat4_mul(cur_world_lin, r_delta), inv_parent_lin);
    target_local.m[3][0] = cur_local.m[3][0];
    target_local.m[3][1] = cur_local.m[3][1];
    target_local.m[3][2] = cur_local.m[3][2];
    target_local.m[3][3] = 1.0f;
    return blend_local_bone_rotation(cur_local, target_local, w);
}

KissPhaseWeights evaluate_kiss_phase(
    float elapsed_sec,
    float duration_sec,
    KissSequenceMode mode,
    float cancel_elapsed_sec,
    float cancel_fade_sec) noexcept {
    KissPhaseWeights out{};
    if (mode == KissSequenceMode::None || !std::isfinite(elapsed_sec) || elapsed_sec < 0.0f) {
        out.finished = true;
        return out;
    }

    const float dur = std::clamp(duration_sec, 2.5f, 12.0f);
    if (elapsed_sec >= dur) {
        out.finished = true;
        return out;
    }

    float body_in_start = 0.0f, body_in_end = 0.90f;
    float kiss_in_start = 0.25f, kiss_in_end = 1.15f;
    float kiss_out_start = dur - 1.35f, kiss_out_end = dur - 0.35f;
    float body_out_start = dur - 1.05f, body_out_end = dur;

    if (mode == KissSequenceMode::CheekKissOverride) {
        // Matches vanilla CheekKiss 7.6667s paired clip: let approach begin smoothly, hold deep lip kiss, release cleanly.
        body_in_start = 0.15f;
        body_in_end = 1.20f;
        kiss_in_start = 0.45f;
        kiss_in_end = 1.45f;
        kiss_out_start = std::max(kiss_in_end + 0.5f, dur - 1.75f);
        kiss_out_end = std::max(kiss_out_start + 0.4f, dur - 0.65f);
        body_out_start = std::max(body_in_end + 0.5f, dur - 1.35f);
        body_out_end = dur;
    }

    const float body_in = quintic_smoothstep(body_in_start, body_in_end, elapsed_sec);
    const float body_out = 1.0f - quintic_smoothstep(body_out_start, body_out_end, elapsed_sec);
    out.body_w = std::clamp(body_in * body_out, 0.0f, 1.0f);

    const float kiss_in = quintic_smoothstep(kiss_in_start, kiss_in_end, elapsed_sec);
    const float kiss_out = 1.0f - quintic_smoothstep(kiss_out_start, kiss_out_end, elapsed_sec);
    out.kiss_w = std::clamp(kiss_in * kiss_out, 0.0f, 1.0f);

    // Eyes close slightly before lips touch and open softly right as lips part.
    const float eye_in = quintic_smoothstep(std::max(0.0f, kiss_in_start - 0.20f), kiss_in_end - 0.20f, elapsed_sec);
    const float eye_out = 1.0f - quintic_smoothstep(kiss_out_start + 0.10f, std::min(dur, kiss_out_end + 0.15f), elapsed_sec);
    out.eye_w = std::clamp(eye_in * eye_out, 0.0f, 1.0f);

    out.lip_w = out.kiss_w;

    // Gentle living motion during the hold so neither actor looks frozen.
    const float hold_env = out.kiss_w * out.kiss_w;
    out.sway_rad = hold_env * (1.8f * kDegToRad) * std::sin(elapsed_sec * 1.25f);
    out.breath_m = hold_env * 0.0045f * std::sin(elapsed_sec * 1.65f);

    if (cancel_elapsed_sec >= 0.0f) {
        const float fade = std::max(0.10f, cancel_fade_sec);
        if (cancel_elapsed_sec >= fade) {
            out = KissPhaseWeights{};
            out.finished = true;
            return out;
        }
        const float mult = 1.0f - quintic_smoothstep(0.0f, fade, cancel_elapsed_sec);
        out.body_w *= mult;
        out.kiss_w *= mult;
        out.eye_w *= mult;
        out.lip_w *= mult;
        out.sway_rad *= mult;
        out.breath_m *= mult;
    }

    return out;
}

KissAnchor compute_kiss_anchor(
    const KissActorTelemetry& player,
    const KissActorTelemetry& spouse,
    float head_tilt_deg) noexcept {
    KissAnchor anchor{};
    if (!player.valid || !spouse.valid ||
        !is_finite_vec3(player.pelvis_world) || !is_finite_vec3(spouse.pelvis_world) ||
        !is_finite_vec3(player.lip_world) || !is_finite_vec3(spouse.lip_world)) {
        return anchor;
    }

    Vec3 horiz = vec_sub(spouse.pelvis_world, player.pelvis_world);
    horiz.y = 0.0f;
    const float dist = vec_len(horiz);
    if (dist < 0.05f || dist > 4.0f) {
        // Fallback to player's facing direction if pelvis points coincide; abort if too far apart.
        if (dist > 4.0f) {
            return anchor;
        }
        horiz = Vec3{player.head_fwd_world.x, 0.0f, player.head_fwd_world.z};
    }
    anchor.axis_p2s = vec_normalize(horiz, Vec3{0.0f, 0.0f, -1.0f});

    anchor.mid_xz = Vec3{
        0.5f * (player.pelvis_world.x + spouse.pelvis_world.x),
        0.0f,
        0.5f * (player.pelvis_world.z + spouse.pelvis_world.z),
    };

    // Meet cleanly at the symmetric midpoint between both partners' lip heights so neither hunches down awkwardly.
    const float low_y = std::min(player.lip_world.y, spouse.lip_world.y);
    const float high_y = std::max(player.lip_world.y, spouse.lip_world.y);
    const float contact_y = low_y + 0.50f * (high_y - low_y);

    anchor.lip_contact_world = Vec3{anchor.mid_xz.x, contact_y, anchor.mid_xz.z};

    // Keep 1.3cm center-to-center lip bone pivot spacing (6.5mm each side of contact plane) so outer lip
    // skin surfaces touch directly with zero daylight gap while lifted chins keep foreheads and noses clear.
    constexpr float kHalfLipThicknessM = 0.0065f;
    anchor.player_target_lip = vec_sub(anchor.lip_contact_world, vec_scale(anchor.axis_p2s, kHalfLipThicknessM));
    anchor.spouse_target_lip = vec_add(anchor.lip_contact_world, vec_scale(anchor.axis_p2s, kHalfLipThicknessM));

    anchor.head_tilt_rad = std::clamp(head_tilt_deg, 0.0f, 25.0f) * kDegToRad;
    anchor.valid = true;
    return anchor;
}

void compute_kiss_face_basis(
    const KissAnchor& anchor,
    bool is_player,
    const Vec3& own_head_world,
    float sway_rad,
    Vec3& out_target_fwd_world,
    Vec3& out_target_up_world) noexcept {
    const Vec3 base_fwd = is_player ? anchor.axis_p2s : vec_scale(anchor.axis_p2s, -1.0f);
    const Vec3 target_lip = is_player ? anchor.spouse_target_lip : anchor.player_target_lip;

    // Natural kissing chin-lift (+6 deg for Kliff, +9 deg for shorter spouse) plus height-adaptive pitch so
    // lips meet dead-center and foreheads stay cleanly separated.
    const float dy = target_lip.y - (own_head_world.y - 0.015f);
    const float chin_bias = is_player ? 0.105f : 0.155f;
    const float pitch_rad = std::clamp(dy * 1.10f + chin_bias, -0.10f, 0.36f);

    const Vec3 world_up{0.0f, 1.0f, 0.0f};
    // Right-handed Y-up, -Z forward, +X left: Left = Fwd x Up, Up = Left x Fwd.
    const Vec3 char_left = vec_normalize(vec_cross(base_fwd, world_up), Vec3{1.0f, 0.0f, 0.0f});

    // Apply pitch around character's left axis: positive pitch lifts chin slightly (+Y), negative tilts chin down (-Y).
    const Vec3 pitched_fwd = vec_normalize(
        vec_add(vec_scale(base_fwd, std::cos(pitch_rad)), vec_scale(world_up, std::sin(pitch_rad))),
        base_fwd);
    const Vec3 pitched_up = vec_normalize(vec_cross(char_left, pitched_fwd), world_up);

    // Complementary head tilt: BOTH partners tilt toward their own right shoulder (+right = -char_left).
    // Because they face opposite directions, their heads tilt in opposite world planes so noses pass cleanly side-by-side.
    const float tilt = anchor.head_tilt_rad + (is_player ? sway_rad : -sway_rad);
    const Vec3 tilted_up = vec_normalize(
        vec_sub(vec_scale(pitched_up, std::cos(tilt)), vec_scale(char_left, std::sin(tilt))),
        pitched_up);

    out_target_fwd_world = pitched_fwd;
    out_target_up_world = tilted_up;
}

void compute_embrace_hand_targets(
    const KissAnchor& anchor,
    bool is_player,
    const KissActorTelemetry& partner,
    Vec3& out_left_hand_world,
    Vec3& out_right_hand_world,
    Vec3& out_left_elbow_pole_world,
    Vec3& out_right_elbow_pole_world) noexcept {
    const Vec3 world_up{0.0f, 1.0f, 0.0f};
    const Vec3 own_fwd = is_player ? anchor.axis_p2s : vec_scale(anchor.axis_p2s, -1.0f);
    // Right-handed Y-up, -Z forward, +X left: own_left = own_fwd x world_up.
    const Vec3 own_left = vec_normalize(vec_cross(own_fwd, world_up), Vec3{1.0f, 0.0f, 0.0f});

    if (is_player) {
        // Kliff's right hand gently cups the side of her neck / lower jawline (low and back enough that his
        // gauntlet never covers their lips or faces); left hand rests snugly on her waist / lower back.
        const Vec3 spouse_jaw = vec_add(
            partner.head_world,
            vec_add(
                vec_scale(own_left, -0.105f), // Kliff's right = spouse's left neck/lower jaw
                vec_add(vec_scale(own_fwd, 0.045f), Vec3{0.0f, -0.105f, 0.0f})));
        const Vec3 spouse_waist = vec_add(
            partner.pelvis_world,
            vec_add(
                vec_scale(own_left, 0.105f),
                vec_add(vec_scale(own_fwd, -0.015f), Vec3{0.0f, 0.12f, 0.0f})));

        out_left_hand_world = spouse_waist;
        out_right_hand_world = spouse_jaw;
        out_left_elbow_pole_world = vec_add(
            spouse_waist,
            vec_add(vec_scale(own_left, 0.35f), vec_add(vec_scale(own_fwd, -0.28f), Vec3{0.0f, -0.36f, 0.0f})));
        out_right_elbow_pole_world = vec_add(
            spouse_jaw,
            vec_add(vec_scale(own_left, -0.28f), vec_add(vec_scale(own_fwd, -0.35f), Vec3{0.0f, -0.55f, 0.0f})));
    } else {
        // Spouse's hands rest warmly on Kliff's upper chest and shoulders.
        const Vec3 chest_base = vec_add(partner.chest_world, Vec3{0.0f, 0.11f, 0.0f});
        out_left_hand_world = vec_add(
            chest_base,
            vec_add(vec_scale(own_left, 0.135f), vec_scale(own_fwd, -0.065f)));
        out_right_hand_world = vec_add(
            chest_base,
            vec_add(vec_scale(own_left, -0.135f), vec_scale(own_fwd, -0.065f)));
        out_left_elbow_pole_world = vec_add(
            out_left_hand_world,
            vec_add(vec_scale(own_left, 0.30f), vec_add(vec_scale(own_fwd, -0.22f), Vec3{0.0f, -0.42f, 0.0f})));
        out_right_elbow_pole_world = vec_add(
            out_right_hand_world,
            vec_add(vec_scale(own_left, -0.30f), vec_add(vec_scale(own_fwd, -0.22f), Vec3{0.0f, -0.42f, 0.0f})));
    }
}

TwoBoneIkSolution solve_two_bone_arm_ik(
    const Mat4& upper_local,
    const Mat4& lower_local,
    const Mat4& upper_parent_world,
    const Mat4& upper_world,
    const Mat4& lower_world,
    const Vec3& hand_world,
    const Vec3& target_hand_world,
    const Vec3& pole_world,
    float weight) noexcept {
    TwoBoneIkSolution sol{};
    sol.upper_local = upper_local;
    sol.lower_local = lower_local;

    const float w = std::clamp(weight, 0.0f, 1.0f);
    if (w <= 1e-4f ||
        !is_finite_mat4(upper_local) || !is_finite_mat4(lower_local) ||
        !is_finite_mat4(upper_parent_world) || !is_finite_mat4(upper_world) || !is_finite_mat4(lower_world) ||
        !is_finite_vec3(hand_world) || !is_finite_vec3(target_hand_world) || !is_finite_vec3(pole_world)) {
        return sol;
    }

    const Vec3 shoulder = mat4_translation(upper_world);
    const Vec3 elbow = mat4_translation(lower_world);

    const Vec3 v_upper_cur = vec_sub(elbow, shoulder);
    const Vec3 v_lower_cur = vec_sub(hand_world, elbow);
    const float len1 = vec_len(v_upper_cur);
    const float len2 = vec_len(v_lower_cur);
    if (len1 < 0.08f || len2 < 0.08f) {
        return sol;
    }

    const Vec3 to_target = vec_sub(target_hand_world, shoulder);
    const float raw_dist = vec_len(to_target);
    if (raw_dist < 1e-4f) {
        return sol;
    }

    const float min_reach = std::max(0.06f, std::fabs(len1 - len2) + 0.03f);
    const float max_reach = (len1 + len2) * 0.965f;
    const float dist = std::clamp(raw_dist, min_reach, max_reach);
    const Vec3 dir_t = vec_scale(to_target, 1.0f / raw_dist);

    // Law of cosines for shoulder angle alpha between shoulder->target and shoulder->elbow.
    const float cos_alpha = std::clamp((len1 * len1 + dist * dist - len2 * len2) / (2.0f * len1 * dist), -1.0f, 1.0f);
    const float sin_alpha = std::sqrt(std::max(0.0f, 1.0f - cos_alpha * cos_alpha));

    // Bend plane orthogonal component toward pole_world.
    const Vec3 to_pole = vec_sub(pole_world, shoulder);
    Vec3 bend_dir = vec_sub(to_pole, vec_scale(dir_t, vec_dot(to_pole, dir_t)));
    if (vec_len(bend_dir) < 1e-4f) {
        bend_dir = vec_sub(Vec3{0.0f, -1.0f, 0.0f}, vec_scale(dir_t, -dir_t.y));
    }
    bend_dir = vec_normalize(bend_dir, Vec3{0.0f, -1.0f, 0.0f});

    const Vec3 desired_upper_dir = vec_normalize(
        vec_add(vec_scale(dir_t, cos_alpha), vec_scale(bend_dir, sin_alpha)),
        dir_t);
    const Vec3 desired_elbow = vec_add(shoulder, vec_scale(desired_upper_dir, len1));
    const Vec3 clamped_target = vec_add(shoulder, vec_scale(dir_t, dist));
    const Vec3 desired_lower_dir = vec_normalize(vec_sub(clamped_target, desired_elbow), dir_t);

    // 1. Rotate UpperArm in world space using unstripped 3x3 linear transforms + exact parent inverse
    // so mirrored right-arm bones (det < 0) never flip 180 degrees.
    Mat4 inv_upper_parent{};
    if (!mat4_invert_affine(upper_parent_world, inv_upper_parent)) {
        return sol;
    }
    const Mat4 r_upper_delta = mat4_rotation_between(v_upper_cur, desired_upper_dir);
    Mat4 upper_w_lin = upper_world;
    upper_w_lin.m[3][0] = 0.0f; upper_w_lin.m[3][1] = 0.0f; upper_w_lin.m[3][2] = 0.0f;
    Mat4 inv_up_lin = inv_upper_parent;
    inv_up_lin.m[3][0] = 0.0f; inv_up_lin.m[3][1] = 0.0f; inv_up_lin.m[3][2] = 0.0f;

    Mat4 full_upper_local = mat4_mul(mat4_mul(upper_w_lin, r_upper_delta), inv_up_lin);
    full_upper_local.m[3][0] = upper_local.m[3][0];
    full_upper_local.m[3][1] = upper_local.m[3][1];
    full_upper_local.m[3][2] = upper_local.m[3][2];
    full_upper_local.m[3][3] = 1.0f;
    sol.upper_local = blend_local_bone_rotation(upper_local, full_upper_local, w);

    // 2. Recompute LowerArm's actual world transform under the updated UpperArm, then rotate Forearm to desired_lower_dir.
    const Mat4 updated_upper_world = mat4_mul(sol.upper_local, upper_parent_world);
    const Mat4 updated_lower_world = mat4_mul(lower_local, updated_upper_world);

    Mat4 inv_orig_lower{}, inv_upd_upper{};
    if (!mat4_invert_affine(lower_world, inv_orig_lower) ||
        !mat4_invert_affine(updated_upper_world, inv_upd_upper)) {
        sol.upper_local = upper_local;
        sol.lower_local = lower_local;
        return sol;
    }

    // Express current forearm vector in original forearm local frame, then transform into updated forearm world frame.
    const Vec3 lower_local_dir = mat4_transform_dir(v_lower_cur, inv_orig_lower);
    const Vec3 cur_lower_dir_after_upper = mat4_transform_dir(lower_local_dir, updated_lower_world);
    const Mat4 r_lower_delta = mat4_rotation_between(cur_lower_dir_after_upper, desired_lower_dir);

    Mat4 lower_w_lin = updated_lower_world;
    lower_w_lin.m[3][0] = 0.0f; lower_w_lin.m[3][1] = 0.0f; lower_w_lin.m[3][2] = 0.0f;
    Mat4 inv_upd_up_lin = inv_upd_upper;
    inv_upd_up_lin.m[3][0] = 0.0f; inv_upd_up_lin.m[3][1] = 0.0f; inv_upd_up_lin.m[3][2] = 0.0f;

    Mat4 full_lower_local = mat4_mul(mat4_mul(lower_w_lin, r_lower_delta), inv_upd_up_lin);
    full_lower_local.m[3][0] = lower_local.m[3][0];
    full_lower_local.m[3][1] = lower_local.m[3][1];
    full_lower_local.m[3][2] = lower_local.m[3][2];
    full_lower_local.m[3][3] = 1.0f;
    sol.lower_local = blend_local_bone_rotation(lower_local, full_lower_local, w);

    sol.valid = is_finite_mat4(sol.upper_local) && is_finite_mat4(sol.lower_local);
    if (!sol.valid) {
        sol.upper_local = upper_local;
        sol.lower_local = lower_local;
    }
    return sol;
}

} // namespace nax::sj
