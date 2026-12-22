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

const char* kiss_variant_name(KissVariant variant) noexcept {
    switch (variant) {
    case KissVariant::ClassicEmbrace:    return "ClassicEmbrace";
    case KissVariant::CheekCuppedDeep:   return "CheekCuppedDeep";
    case KissVariant::PlayfulDoublePeck: return "PlayfulDoublePeck";
    case KissVariant::PassionatePullIn:  return "PassionatePullIn";
    case KissVariant::ForeheadToLips:    return "ForeheadToLips";
    case KissVariant::JawlineCaressSway: return "JawlineCaressSway";
    case KissVariant::SensualEmbrace:    return "SensualEmbrace";
    case KissVariant::VoidEmbrace:       return "VoidEmbrace";
    default:                             return "ClassicEmbrace";
    }
}

KissPhaseWeights evaluate_kiss_phase(
    float elapsed_sec,
    float duration_sec,
    KissSequenceMode mode,
    float cancel_elapsed_sec,
    float cancel_fade_sec,
    KissVariant variant) noexcept {
    KissPhaseWeights out{};
    if (mode == KissSequenceMode::None || !std::isfinite(elapsed_sec) || elapsed_sec < 0.0f || !std::isfinite(duration_sec)) {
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

    // Smooth 5-beat living choreography across the active hold window:
    //   Beat 1 (u=0.00..0.16): Tender approach & soft first lip touch (+0.85x tilt)
    //   Beat 2 (u=0.16..0.44): First passionate kiss with rhythmic lip/jaw/head motion & neck caress (+1.35x tilt)
    //   Beat 3 (u=0.44..0.61): Intimate breath micro-part (+2.2cm), shared inhale, and smooth head-tilt switch (+ -> -)
    //   Beat 4 (u=0.61..0.85): Second deeper, lingering passionate kiss on the opposite tilt (-1.45x tilt)
    //   Beat 5 (u=0.85..1.00): Slow tender linger, soft smile, and warm release
    const float hold_env = out.kiss_w * out.kiss_w;
    const float body_env = out.body_w;
    const float hold_span = std::max(1.0f, kiss_out_end - kiss_in_start);
    const float u = std::clamp((elapsed_sec - kiss_in_start) / hold_span, 0.0f, 1.0f);

    // Enable the Beat 3 breath micro-part and opposite-side tilt flip whenever the sequence has enough duration (>= 4.5s).
    const float flip_enabled = quintic_smoothstep(4.2f, 5.2f, dur);
    const float breath_rise = quintic_smoothstep(0.42f, 0.525f, u);
    const float breath_fall = 1.0f - quintic_smoothstep(0.525f, 0.63f, u);
    const float breath_pause = flip_enabled * hold_env * std::clamp(breath_rise * breath_fall, 0.0f, 1.0f);

    // Beat envelopes: beat2 peaks during first kiss, beat4 peaks during second deeper kiss.
    const float beat2_env = hold_env * quintic_smoothstep(0.10f, 0.22f, u) * (1.0f - quintic_smoothstep(0.41f, 0.50f, u));
    const float beat4_env = hold_env * quintic_smoothstep(0.56f, 0.66f, u) * (1.0f - quintic_smoothstep(0.83f, 0.94f, u));
    const float active_kiss_env = std::clamp(beat2_env + beat4_env + (1.0f - flip_enabled) * hold_env * 0.85f, 0.0f, 1.0f);

    // Smooth complementary head-tilt progression: starts softly at +0.85x, deepens to +1.35x in Beat 2,
    // glides cleanly through 0.0 right at the Beat 3 breath micro-part (3.3cm lip clearance = zero nose clip),
    // and deepens to -1.45x in Beat 4!
    const float tilt_mag_b1_b2 = 0.85f + 0.50f * quintic_smoothstep(0.12f, 0.36f, u);
    const float tilt_flip_t = flip_enabled * quintic_smoothstep(0.44f, 0.61f, u);
    const float tilt_target_b4 = -1.45f;
    out.tilt_scale = tilt_mag_b1_b2 * (1.0f - tilt_flip_t) + tilt_target_b4 * tilt_flip_t;

    // Rhythmic organic kissing pulses (~0.95 Hz in Beat 2, slightly slower deeper ~0.82 Hz in Beat 4).
    const float kiss_phase = (elapsed_sec - kiss_in_start) * 5.65f; // ~0.90 Hz
    const float pulse_wave = 0.65f * std::sin(kiss_phase) + 0.35f * std::sin(kiss_phase * 0.52f + 0.9f);
    const float pulse_pos = 0.5f + 0.5f * std::sin(kiss_phase - 0.6f); // [0..1]

    // Lip spacing delta: presses 3-3.5mm closer on passionate kiss beats, softly eases 3mm between pulses,
    // and opens smoothly to +2.2cm during Beat 3's tender breath pause.
    const float press_depth = (-0.0022f - 0.0014f * beat4_env) + 0.0030f * (1.0f - pulse_pos);
    out.lip_gap_m = active_kiss_env * press_depth + breath_pause * 0.022f;

    // Visible rhythmic lip shaping and subtle lower-lip + chin parting so mouths feel alive and kissing.
    out.lip_pulse = active_kiss_env * pulse_wave;
    out.jaw_open = std::clamp(
        active_kiss_env * (0.18f + 0.52f * pulse_pos * (0.85f + 0.25f * beat4_env)) + breath_pause * 0.36f,
        0.0f, 0.92f);

    // Subtle warm half-smile during Beat 3 breath pause and Beat 5 slow linger/release.
    const float release_linger = quintic_smoothstep(0.80f, 0.93f, u) * body_env;
    out.smile_w = std::clamp(breath_pause * 0.65f + release_linger * 0.80f, 0.0f, 1.0f);

    // Slight tender eyelid flutter (~18% soften) during Beat 3 breath pause.
    out.eye_w = std::clamp(out.eye_w * (1.0f - 0.18f * breath_pause), 0.0f, 1.0f);

    // Dynamic head interplay: organic roll sway (~4.2 deg) + gentle kissing pitch nod (~3.6 deg).
    out.sway_rad = active_kiss_env * (4.2f * kDegToRad) * std::sin(elapsed_sec * 1.85f + 0.4f);
    out.head_nod_rad = active_kiss_env * (3.6f * kDegToRad) * std::sin(kiss_phase + 0.35f)
                     + breath_pause * (2.2f * kDegToRad);

    // Visible breathing chest/lip rise (up to +1.1cm on Beat 3 shared inhale, gentle 6mm rhythm during holds).
    out.breath_m = hold_env * (0.0055f * std::sin(elapsed_sec * 1.95f)) + breath_pause * 0.011f;

    // Coupled whole-body slow romantic sway (both partners sway together along anchor_left so lips stay locked).
    const float slow_sway = std::sin((elapsed_sec - body_in_start) * 1.45f);
    out.body_sway_m = hold_env * 0.024f * slow_sway;
    out.torso_sway_rad = hold_env * (3.0f * kDegToRad) * slow_sway;

    // Animated chest heave & passionate lean-in pitch on Spine/Spine1/Spine2.
    out.torso_lean_rad = active_kiss_env * ((2.6f + 1.2f * beat4_env) * kDegToRad)
                       + hold_env * (1.6f * kDegToRad) * std::sin(elapsed_sec * 1.95f)
                       - breath_pause * (2.4f * kDegToRad);

    // Dynamic pelvis intimacy: pulls both bodies closer during Beats 2 and 4, eases slightly during Beat 3 breath.
    out.pelvis_pull_m = body_env * (-0.012f * beat2_env - 0.022f * beat4_env + 0.008f * breath_pause);

    // Embrace deepening & hand caress motion:
    // Kliff's right hand gently caresses along her jawline/neck, left hand draws her waist in,
    // and Elowen's hands rise higher onto Kliff's shoulders/neck collar as the kiss deepens!
    const float embrace_ramp = quintic_smoothstep(0.08f, 0.35f, u) * 0.65f
                             + quintic_smoothstep(0.55f, 0.76f, u) * 0.35f;
    out.embrace_deepen = std::clamp(body_env * embrace_ramp * (1.0f - 0.20f * breath_pause), 0.0f, 1.0f);
    out.caress_phase = body_env * std::sin((elapsed_sec - body_in_start) * 1.35f - 0.5f);
    out.finger_curl = std::clamp(body_env * (0.72f + 0.28f * out.embrace_deepen), 0.0f, 1.0f);

    // Apply distinct, rock-solid lip-to-lip choreography across all real kiss variants
    // (zero off-center forehead/cheek/neck offsets and zero broken torso dip angles).
    if (variant == KissVariant::CheekCuppedDeep) {
        // Deep cheek-cupped lip-to-lip kiss: both of Kliff's hands cradle her face, slow tender rhythm.
        out.pelvis_pull_m = body_env * (-0.022f * beat2_env - 0.032f * beat4_env + 0.004f * breath_pause);
        out.embrace_deepen = std::clamp(body_env * (0.45f + 0.55f * quintic_smoothstep(0.05f, 0.38f, u)), 0.0f, 1.0f);
        out.breath_m = hold_env * (0.0065f * std::sin(elapsed_sec * 1.45f)) + breath_pause * 0.011f;
        out.caress_phase = body_env * std::sin((elapsed_sec - body_in_start) * 0.95f);
        out.smile_w = std::clamp(breath_pause * 0.70f + release_linger * 0.88f, 0.0f, 1.0f);
    } else if (variant == KissVariant::PlayfulDoublePeck) {
        // Two quick teasing lip pecks with a tight 3.5 cm smile breath between them, then a deep third lip kiss.
        const float peck1 = hold_env * quintic_smoothstep(0.06f, 0.14f, u) * (1.0f - quintic_smoothstep(0.20f, 0.26f, u));
        const float peck2 = hold_env * quintic_smoothstep(0.32f, 0.39f, u) * (1.0f - quintic_smoothstep(0.45f, 0.51f, u));
        const float deep3 = hold_env * quintic_smoothstep(0.58f, 0.66f, u) * (1.0f - quintic_smoothstep(0.84f, 0.95f, u));
        const float gap12 = hold_env * quintic_smoothstep(0.21f, 0.27f, u) * (1.0f - quintic_smoothstep(0.31f, 0.37f, u));
        const float gap23 = hold_env * quintic_smoothstep(0.46f, 0.52f, u) * (1.0f - quintic_smoothstep(0.57f, 0.63f, u));
        const float p_env = std::clamp(peck1 + peck2 + deep3, 0.0f, 1.0f);
        out.tilt_scale = 1.00f * peck1 - 1.10f * peck2 + 1.38f * deep3 + (1.0f - p_env) * 0.15f;
        out.lip_gap_m = -0.0030f * (peck1 + peck2) - 0.0042f * deep3 + 0.035f * (gap12 + gap23);
        out.pelvis_pull_m = body_env * (-0.022f * p_env);
        out.smile_w = std::clamp((gap12 + gap23) * 0.85f + release_linger * 0.88f, 0.0f, 1.0f);
        out.head_nod_rad = (peck1 + peck2) * (4.2f * kDegToRad) * std::sin(elapsed_sec * 7.5f)
                         + deep3 * (3.0f * kDegToRad) * std::sin(kiss_phase);
        out.lip_pulse = p_env * std::sin(elapsed_sec * 6.5f);
        out.eye_w = std::clamp(out.eye_w * (1.0f - 0.35f * (gap12 + gap23)), 0.0f, 1.0f);
    } else if (variant == KissVariant::PassionatePullIn) {
        // Intense close waist-pull lip kiss: both hands draw her hips flush, deeper tilt & faster pulse (zero broken dip).
        const float fast_phase = (elapsed_sec - kiss_in_start) * 6.4f;
        out.tilt_scale = std::clamp(out.tilt_scale * 1.15f, -1.55f, 1.55f);
        out.pelvis_pull_m = body_env * (-0.030f * beat2_env - 0.038f * beat4_env + 0.002f * breath_pause);
        out.torso_lean_rad = active_kiss_env * ((2.4f + 1.0f * beat4_env) * kDegToRad);
        out.embrace_deepen = std::clamp(body_env * (0.60f + 0.40f * quintic_smoothstep(0.04f, 0.25f, u)), 0.0f, 1.0f);
        out.lip_pulse = active_kiss_env * std::sin(fast_phase);
        out.lip_gap_m = active_kiss_env * (-0.0042f - 0.0010f * beat4_env) + breath_pause * 0.012f;
    } else if (variant == KissVariant::ForeheadToLips || variant == KissVariant::JawlineCaressSway) {
        // Remapped to slow swaying lip-to-lip kiss (no forehead/cheek/neck miss).
        const float sway2 = std::sin((elapsed_sec - body_in_start) * 1.10f);
        out.pelvis_pull_m = body_env * (-0.024f * beat2_env - 0.030f * beat4_env);
        out.body_sway_m = hold_env * 0.028f * sway2;
        out.torso_sway_rad = hold_env * (3.5f * kDegToRad) * sway2;
        out.sway_rad = active_kiss_env * (4.4f * kDegToRad) * std::sin(elapsed_sec * 1.40f + 0.2f);
        out.caress_phase = body_env * std::sin((elapsed_sec - body_in_start) * 1.65f);
        out.embrace_deepen = std::clamp(body_env * (0.50f + 0.45f * (0.5f + 0.5f * sway2)), 0.0f, 1.0f);
        out.lip_gap_m = active_kiss_env * (-0.0038f) + breath_pause * 0.014f;
    } else if (variant == KissVariant::SensualEmbrace) {
        // Deeply intimate, slow sensual married-couple lip-to-lip kiss:
        // Tight hip-to-hip pull-in, two slow opposite-tilt lip waves with a brief 1.4 cm breath pause,
        // Kliff's hands on her hip and behind her nape, her hands behind his neck and on his cheek.
        const float wave1 = hold_env * quintic_smoothstep(0.04f, 0.14f, u) * (1.0f - quintic_smoothstep(0.32f, 0.39f, u));
        const float catch_b = hold_env * quintic_smoothstep(0.34f, 0.40f, u) * (1.0f - quintic_smoothstep(0.43f, 0.49f, u));
        const float wave2 = hold_env * quintic_smoothstep(0.44f, 0.54f, u) * (1.0f - quintic_smoothstep(0.86f, 0.97f, u));
        const float active_s = std::clamp(wave1 + wave2, 0.0f, 1.0f);
        const float slow_pulse = std::sin((elapsed_sec - kiss_in_start) * 3.15f);
        const float slow_pulse_pos = 0.5f + 0.5f * slow_pulse;
        const float sens_sway = std::sin((elapsed_sec - body_in_start) * 0.95f);

        out.pelvis_pull_m = body_env * (-0.036f * wave1 - 0.042f * wave2 - 0.026f * catch_b);
        out.tilt_scale = 1.40f * wave1 - 1.50f * wave2 + 0.15f * catch_b;
        out.lip_gap_m = active_s * (-0.0046f - 0.0008f * wave2 + 0.0016f * (1.0f - slow_pulse_pos))
                      + catch_b * 0.014f;
        out.lip_pulse = active_s * slow_pulse;
        out.jaw_open = std::clamp(active_s * (0.28f + 0.48f * slow_pulse_pos) + catch_b * 0.28f, 0.0f, 0.82f);
        out.breath_m = hold_env * (0.0080f * std::sin(elapsed_sec * 1.45f)) + catch_b * 0.012f;
        out.body_sway_m = hold_env * 0.026f * sens_sway;
        out.torso_sway_rad = hold_env * (3.6f * kDegToRad) * sens_sway;
        out.sway_rad = active_s * (4.8f * kDegToRad) * std::sin(elapsed_sec * 1.25f);
        out.head_nod_rad = active_s * (3.4f * kDegToRad) * slow_pulse + catch_b * (1.8f * kDegToRad);
        out.smile_w = std::clamp(catch_b * 0.50f + release_linger * 0.85f, 0.0f, 1.0f);
        out.eye_w = std::clamp(out.eye_w * (1.0f - 0.08f * catch_b), 0.0f, 1.0f);
        out.embrace_deepen = std::clamp(body_env * (0.65f + 0.35f * quintic_smoothstep(0.05f, 0.45f, u)), 0.0f, 1.0f);
        out.caress_phase = body_env * std::sin((elapsed_sec - body_in_start) * 1.05f);
        out.finger_curl = std::clamp(body_env * (0.82f + 0.18f * out.embrace_deepen), 0.0f, 1.0f);
        out.whisper_window = (catch_b >= 0.45f);
    } else if (variant == KissVariant::VoidEmbrace) {
        // Signature Witch outworldly multi-beat embrace:
        // Slow magnetic draw-in, deep unhurried lip lock, Beat-3 breathless micro-part for a whisper,
        // shared 16 cm anti-gravity levitation, and a deeper possessive second wave on the opposite tilt.
        const float wave1 = hold_env * quintic_smoothstep(0.05f, 0.16f, u) * (1.0f - quintic_smoothstep(0.36f, 0.43f, u));
        const float whisper_b = hold_env * quintic_smoothstep(0.39f, 0.46f, u) * (1.0f - quintic_smoothstep(0.51f, 0.59f, u));
        const float wave2 = hold_env * quintic_smoothstep(0.54f, 0.64f, u) * (1.0f - quintic_smoothstep(0.87f, 0.97f, u));
        const float active_v = std::clamp(wave1 + wave2, 0.0f, 1.0f);
        const float slow_pulse = std::sin((elapsed_sec - kiss_in_start) * 2.65f);
        const float slow_pulse_pos = 0.5f + 0.5f * slow_pulse;
        const float void_sway = std::sin((elapsed_sec - body_in_start) * 0.78f);

        out.pelvis_pull_m = body_env * (-0.038f * wave1 - 0.045f * wave2 - 0.024f * whisper_b);
        out.tilt_scale = 1.42f * wave1 - 1.52f * wave2 + 0.12f * whisper_b;
        out.lip_gap_m = active_v * (-0.0048f - 0.0009f * wave2 + 0.0014f * (1.0f - slow_pulse_pos))
                      + whisper_b * 0.016f;
        out.lip_pulse = active_v * slow_pulse;
        out.jaw_open = std::clamp(active_v * (0.30f + 0.50f * slow_pulse_pos) + whisper_b * 0.34f, 0.0f, 0.86f);
        out.breath_m = hold_env * (0.0085f * std::sin(elapsed_sec * 1.25f)) + whisper_b * 0.013f;
        out.body_sway_m = hold_env * 0.028f * void_sway;
        out.torso_sway_rad = hold_env * (3.8f * kDegToRad) * void_sway;
        out.sway_rad = active_v * (5.0f * kDegToRad) * std::sin(elapsed_sec * 1.05f);
        out.head_nod_rad = active_v * (3.6f * kDegToRad) * slow_pulse + whisper_b * (2.0f * kDegToRad);
        out.smile_w = std::clamp(whisper_b * 0.62f + release_linger * 0.88f, 0.0f, 1.0f);
        out.eye_w = std::clamp(out.eye_w * (1.0f - 0.12f * whisper_b), 0.0f, 1.0f);
        out.embrace_deepen = std::clamp(body_env * (0.70f + 0.30f * quintic_smoothstep(0.05f, 0.42f, u)), 0.0f, 1.0f);
        out.caress_phase = body_env * std::sin((elapsed_sec - body_in_start) * 0.88f);
        out.finger_curl = std::clamp(body_env * (0.85f + 0.15f * out.embrace_deepen), 0.0f, 1.0f);
        const float hover_wave = 1.0f + 0.12f * std::sin((elapsed_sec - kiss_in_start) * 1.40f);
        out.levitate_m = std::clamp(hold_env * 0.16f * hover_wave, 0.0f, 0.22f);
        out.whisper_window = (whisper_b >= 0.40f);
    } else {
        out.whisper_window = (breath_pause >= 0.45f);
    }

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
        out.head_nod_rad *= mult;
        out.lip_gap_m *= mult;
        out.lip_pulse *= mult;
        out.jaw_open *= mult;
        out.smile_w *= mult;
        out.body_sway_m *= mult;
        out.torso_sway_rad *= mult;
        out.torso_lean_rad *= mult;
        out.pelvis_pull_m *= mult;
        out.embrace_deepen *= mult;
        out.caress_phase *= mult;
        out.finger_curl *= mult;
        out.player_lip_y_off_m *= mult;
        out.spouse_lip_y_off_m *= mult;
        out.contact_side_m *= mult;
        out.player_yaw_rad *= mult;
        out.spouse_yaw_rad *= mult;
        out.player_pitch_off_rad *= mult;
        out.spouse_pitch_off_rad *= mult;
        out.player_torso_lean_off_rad *= mult;
        out.spouse_torso_lean_off_rad *= mult;
        out.levitate_m *= mult;
        out.whisper_window = false;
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

    // Keep 1.1cm center-to-center lip bone pivot spacing (5.5mm each side of contact plane) for snug direct
    // skin-to-skin lip contact while keeping foreheads and noses cleanly separated.
    constexpr float kHalfLipThicknessM = 0.0055f;
    anchor.player_target_lip = vec_sub(anchor.lip_contact_world, vec_scale(anchor.axis_p2s, kHalfLipThicknessM));
    anchor.spouse_target_lip = vec_add(anchor.lip_contact_world, vec_scale(anchor.axis_p2s, kHalfLipThicknessM));

    const float safe_tilt_deg = std::isfinite(head_tilt_deg) ? head_tilt_deg : 13.0f;
    anchor.head_tilt_rad = std::clamp(safe_tilt_deg, 0.0f, 25.0f) * kDegToRad;
    anchor.valid = true;
    return anchor;
}

void compute_kiss_face_basis(
    const KissAnchor& anchor,
    bool is_player,
    const Vec3& own_head_world,
    float sway_rad,
    Vec3& out_target_fwd_world,
    Vec3& out_target_up_world,
    float tilt_scale,
    float head_nod_rad,
    float extra_yaw_rad,
    float extra_pitch_rad) noexcept {
    const Vec3 raw_fwd = is_player ? anchor.axis_p2s : vec_scale(anchor.axis_p2s, -1.0f);
    const Vec3 target_lip = is_player ? anchor.spouse_target_lip : anchor.player_target_lip;
    const Vec3 world_up{0.0f, 1.0f, 0.0f};
    const Vec3 raw_left = vec_normalize(vec_cross(raw_fwd, world_up), Vec3{1.0f, 0.0f, 0.0f});

    // Apply optional variant yaw around world_up (e.g. cheek turn or neck-kiss turn).
    const float yaw = std::clamp(std::isfinite(extra_yaw_rad) ? extra_yaw_rad : 0.0f, -0.55f, 0.55f);
    const Vec3 base_fwd = vec_normalize(
        vec_add(vec_scale(raw_fwd, std::cos(yaw)), vec_scale(raw_left, std::sin(yaw))),
        raw_fwd);
    const Vec3 char_left = vec_normalize(vec_cross(base_fwd, world_up), raw_left);

    // Taller partner (Kliff) stays level (0 deg bias) while shorter partner lifts her chin (+9 deg bias)
    // so both mouths meet dead-center instead of Kliff aiming above her upper lip.
    const float dy = target_lip.y - (own_head_world.y - 0.015f);
    const float chin_bias = is_player ? 0.0f : 0.16f;
    const float nod = is_player ? head_nod_rad : (-head_nod_rad * 0.85f);
    const float epitch = std::isfinite(extra_pitch_rad) ? extra_pitch_rad : 0.0f;
    const float pitch_rad = std::clamp(dy * 1.10f + chin_bias + nod + epitch, -0.38f, 0.46f);

    // Apply pitch around character's left axis: positive pitch lifts chin slightly (+Y), negative tilts chin down (-Y).
    const Vec3 pitched_fwd = vec_normalize(
        vec_add(vec_scale(base_fwd, std::cos(pitch_rad)), vec_scale(world_up, std::sin(pitch_rad))),
        base_fwd);
    const Vec3 pitched_up = vec_normalize(vec_cross(char_left, pitched_fwd), world_up);

    // Complementary head tilt: BOTH partners tilt toward their own right shoulder when tilt_scale > 0
    // (or own left shoulder when tilt_scale < 0 after the Beat 3 breath switch).
    // Because they face opposite directions, their heads tilt in opposite world planes so noses pass cleanly side-by-side.
    const float clamped_scale = std::clamp(std::isfinite(tilt_scale) ? tilt_scale : 1.0f, -1.65f, 1.65f);
    const float tilt_sign_smooth = std::clamp(clamped_scale, -1.0f, 1.0f);
    const float base_tilt = std::clamp(anchor.head_tilt_rad * clamped_scale, -24.0f * kDegToRad, 24.0f * kDegToRad);
    const float roll_play = is_player ? (sway_rad * tilt_sign_smooth) : (sway_rad * tilt_sign_smooth * 0.80f);
    const float tilt = std::clamp(base_tilt + roll_play, -26.0f * kDegToRad, 26.0f * kDegToRad);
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
    Vec3& out_right_elbow_pole_world,
    float embrace_deepen,
    float caress_phase,
    KissVariant variant) noexcept {
    const Vec3 world_up{0.0f, 1.0f, 0.0f};
    const Vec3 own_fwd = is_player ? anchor.axis_p2s : vec_scale(anchor.axis_p2s, -1.0f);
    // Right-handed Y-up, -Z forward, +X left: own_left = own_fwd x world_up.
    const Vec3 own_left = vec_normalize(vec_cross(own_fwd, world_up), Vec3{1.0f, 0.0f, 0.0f});
    const float deep = std::clamp(embrace_deepen, 0.0f, 1.0f);
    const float caress = std::clamp(caress_phase, -1.0f, 1.0f);

    if (is_player) {
        if (variant == KissVariant::SensualEmbrace || variant == KissVariant::VoidEmbrace) {
            // Intimate sensual hold: Kliff's left hand rests low on her hip/small of back pulling her flush,
            // while his right hand slides behind her nape/neck guiding her face into his kiss.
            const Vec3 l_hip = vec_add(partner.pelvis_world,
                vec_add(vec_scale(own_left, 0.095f - 0.015f * deep),
                    vec_add(vec_scale(own_fwd, 0.032f + 0.025f * deep), Vec3{0.0f, 0.065f + 0.020f * caress, 0.0f})));
            const Vec3 r_nape = vec_add(partner.head_world,
                vec_add(vec_scale(own_left, -0.055f),
                    vec_add(vec_scale(own_fwd, 0.075f + 0.015f * deep), Vec3{0.0f, -0.068f + 0.018f * caress, 0.0f})));
            out_left_hand_world = l_hip;
            out_right_hand_world = r_nape;
            out_left_elbow_pole_world = vec_add(l_hip, vec_add(vec_scale(own_left, 0.34f), vec_add(vec_scale(own_fwd, -0.26f), Vec3{0.0f, -0.32f, 0.0f})));
            out_right_elbow_pole_world = vec_add(r_nape, vec_add(vec_scale(own_left, -0.30f), vec_add(vec_scale(own_fwd, -0.32f), Vec3{0.0f, -0.48f, 0.0f})));
        } else if (variant == KissVariant::PassionatePullIn) {
            // Both of Kliff's hands draw her waist/lower back tightly against his chest.
            const Vec3 l_waist = vec_add(partner.pelvis_world,
                vec_add(vec_scale(own_left, 0.115f - 0.018f * deep),
                    vec_add(vec_scale(own_fwd, 0.020f + 0.035f * deep), Vec3{0.0f, 0.140f, 0.0f})));
            const Vec3 r_waist = vec_add(partner.pelvis_world,
                vec_add(vec_scale(own_left, -0.115f + 0.018f * deep),
                    vec_add(vec_scale(own_fwd, 0.020f + 0.035f * deep), Vec3{0.0f, 0.165f + 0.025f * caress, 0.0f})));
            out_left_hand_world = l_waist;
            out_right_hand_world = r_waist;
            out_left_elbow_pole_world = vec_add(l_waist, vec_add(vec_scale(own_left, 0.36f), vec_add(vec_scale(own_fwd, -0.28f), Vec3{0.0f, -0.34f, 0.0f})));
            out_right_elbow_pole_world = vec_add(r_waist, vec_add(vec_scale(own_left, -0.36f), vec_add(vec_scale(own_fwd, -0.28f), Vec3{0.0f, -0.34f, 0.0f})));
        } else if (variant == KissVariant::CheekCuppedDeep || variant == KissVariant::ForeheadToLips) {
            // Kliff cradles both sides of her jaw/cheeks tenderly.
            const Vec3 l_jaw = vec_add(partner.head_world,
                vec_add(vec_scale(own_left, 0.105f - 0.008f * deep),
                    vec_add(vec_scale(own_fwd, 0.036f + 0.010f * caress), Vec3{0.0f, -0.095f + 0.012f * deep, 0.0f})));
            const Vec3 r_jaw = vec_add(partner.head_world,
                vec_add(vec_scale(own_left, -0.105f + 0.008f * deep),
                    vec_add(vec_scale(own_fwd, 0.036f - 0.010f * caress), Vec3{0.0f, -0.095f + 0.012f * deep, 0.0f})));
            out_left_hand_world = l_jaw;
            out_right_hand_world = r_jaw;
            out_left_elbow_pole_world = vec_add(l_jaw, vec_add(vec_scale(own_left, 0.30f), vec_add(vec_scale(own_fwd, -0.34f), Vec3{0.0f, -0.52f, 0.0f})));
            out_right_elbow_pole_world = vec_add(r_jaw, vec_add(vec_scale(own_left, -0.30f), vec_add(vec_scale(own_fwd, -0.34f), Vec3{0.0f, -0.52f, 0.0f})));
        } else {
            // Classic / Playful / JawlineCaressSway: right hand cups & caresses jawline/neck, left wraps waist.
            const float caress_amp = (variant == KissVariant::JawlineCaressSway) ? 1.55f : 1.0f;
            const Vec3 spouse_jaw = vec_add(
                partner.head_world,
                vec_add(
                    vec_scale(own_left, -0.105f + 0.008f * deep),
                    vec_add(
                        vec_scale(own_fwd, 0.044f + 0.014f * caress * caress_amp),
                        Vec3{0.0f, -0.104f + 0.014f * deep + 0.024f * caress * caress_amp, 0.0f})));
            const Vec3 spouse_waist = vec_add(
                partner.pelvis_world,
                vec_add(
                    vec_scale(own_left, 0.105f - 0.014f * deep),
                    vec_add(
                        vec_scale(own_fwd, -0.012f + 0.030f * deep),
                        Vec3{0.0f, 0.120f + 0.018f * std::sin(caress * 1.4f), 0.0f})));

            out_left_hand_world = spouse_waist;
            out_right_hand_world = spouse_jaw;
            out_left_elbow_pole_world = vec_add(
                spouse_waist,
                vec_add(vec_scale(own_left, 0.35f), vec_add(vec_scale(own_fwd, -0.28f), Vec3{0.0f, -0.36f, 0.0f})));
            out_right_elbow_pole_world = vec_add(
                spouse_jaw,
                vec_add(vec_scale(own_left, -0.28f), vec_add(vec_scale(own_fwd, -0.35f), Vec3{0.0f, -0.55f, 0.0f})));
        }
    } else {
        // Spouse embrace hand placement tailored to each KissVariant.
        const Vec3 chest_base = partner.chest_world;
        if (variant == KissVariant::SensualEmbrace) {
            // Wife's left hand wraps behind Kliff's nape pulling him close; right hand caresses his cheek/jawline.
            out_left_hand_world = vec_add(partner.head_world,
                vec_add(vec_scale(own_left, 0.048f),
                    vec_add(vec_scale(own_fwd, 0.090f + 0.020f * deep), Vec3{0.0f, -0.065f + 0.015f * caress, 0.0f})));
            out_right_hand_world = vec_add(partner.head_world,
                vec_add(vec_scale(own_left, -0.098f + 0.008f * deep),
                    vec_add(vec_scale(own_fwd, 0.032f + 0.012f * caress), Vec3{0.0f, -0.088f + 0.016f * caress, 0.0f})));
        } else if (variant == KissVariant::CheekCuppedDeep) {
            // Both of her hands gently cup Kliff's cheeks/jawline.
            out_left_hand_world = vec_add(partner.head_world,
                vec_add(vec_scale(own_left, 0.105f - 0.006f * deep),
                    vec_add(vec_scale(own_fwd, 0.030f + 0.010f * caress), Vec3{0.0f, -0.088f + 0.012f * deep, 0.0f})));
            out_right_hand_world = vec_add(partner.head_world,
                vec_add(vec_scale(own_left, -0.105f + 0.006f * deep),
                    vec_add(vec_scale(own_fwd, 0.030f - 0.010f * caress), Vec3{0.0f, -0.088f + 0.012f * deep, 0.0f})));
        } else if (variant == KissVariant::PassionatePullIn) {
            // Left hand wraps behind Kliff's neck/nape pulling him close; right hand grips his upper shoulder/collar.
            out_left_hand_world = vec_add(partner.head_world,
                vec_add(vec_scale(own_left, 0.055f),
                    vec_add(vec_scale(own_fwd, 0.085f + 0.025f * deep), Vec3{0.0f, -0.115f + 0.015f * deep, 0.0f})));
            out_right_hand_world = vec_add(chest_base,
                vec_add(vec_scale(own_left, -0.130f + 0.020f * deep),
                    vec_add(vec_scale(own_fwd, 0.020f + 0.035f * deep), Vec3{0.0f, 0.215f + 0.035f * deep, 0.0f})));
        } else if (variant == KissVariant::ForeheadToLips) {
            // Hands rest warmly over Kliff's heart/chest, rising subtly toward his collar as they kiss.
            out_left_hand_world = vec_add(chest_base,
                vec_add(vec_scale(own_left, 0.110f),
                    vec_add(vec_scale(own_fwd, -0.035f + 0.025f * deep), Vec3{0.0f, 0.095f + 0.055f * deep, 0.0f})));
            out_right_hand_world = vec_add(chest_base,
                vec_add(vec_scale(own_left, -0.110f),
                    vec_add(vec_scale(own_fwd, -0.035f + 0.025f * deep), Vec3{0.0f, 0.085f + 0.055f * deep, 0.0f})));
        } else {
            // Classic / Playful / JawlineCaressSway: hands rise onto his shoulders/collar with active caress glide.
            const float c_scale = (variant == KissVariant::JawlineCaressSway) ? 1.8f : 1.0f;
            out_left_hand_world = vec_add(
                chest_base,
                vec_add(
                    vec_scale(own_left, 0.145f - 0.020f * deep),
                    vec_add(
                        vec_scale(own_fwd, 0.010f + 0.036f * deep),
                        Vec3{0.0f, 0.190f + 0.045f * deep + 0.018f * caress * c_scale, 0.0f})));
            out_right_hand_world = vec_add(
                chest_base,
                vec_add(
                    vec_scale(own_left, -0.145f + 0.020f * deep),
                    vec_add(
                        vec_scale(own_fwd, -0.010f + 0.032f * deep),
                        Vec3{0.0f, 0.165f + 0.045f * deep - 0.016f * caress * c_scale, 0.0f})));
        }
        out_left_elbow_pole_world = vec_add(
            out_left_hand_world,
            vec_add(vec_scale(own_left, 0.32f), vec_add(vec_scale(own_fwd, -0.24f), Vec3{0.0f, -0.44f, 0.0f})));
        out_right_elbow_pole_world = vec_add(
            out_right_hand_world,
            vec_add(vec_scale(own_left, -0.32f), vec_add(vec_scale(own_fwd, -0.24f), Vec3{0.0f, -0.44f, 0.0f})));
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
