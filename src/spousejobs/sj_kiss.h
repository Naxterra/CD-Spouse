#pragma once

#include <array>
#include <cstdint>

namespace nax::sj {

// Verified bone name hashes from Crimson Desert's phm_01.pab and phw_01.pab skeletons.
namespace bone_hash {
constexpr uint32_t kBip01 = 0xE19AE7B8u;
constexpr uint32_t kPelvis = 0x3C739A3Au;
constexpr uint32_t kSpine = 0xCCFA910Du;
constexpr uint32_t kSpine1 = 0xD9AB9D66u;
constexpr uint32_t kSpine2 = 0xD2E90AC9u;
constexpr uint32_t kNeck = 0xD439E9FAu;
constexpr uint32_t kHead = 0xA23A288Eu;
constexpr uint32_t kFaceCom = 0xF1C04C4Fu;

constexpr uint32_t kLClavicle = 0xB440B314u;
constexpr uint32_t kRClavicle = 0xDE3FCCCBu;
constexpr uint32_t kLUpperArm = 0x9B5DF434u;
constexpr uint32_t kRUpperArm = 0x24D97B45u;
constexpr uint32_t kLForearm = 0x53816873u;
constexpr uint32_t kRForearm = 0x44C419CBu;
constexpr uint32_t kLHand = 0x51406CF5u;
constexpr uint32_t kRHand = 0x2FB81C4Fu;

constexpr uint32_t kEyeballL = 0x8CAB2FD0u;
constexpr uint32_t kEyeballR = 0xA1359CF1u;

// Upper eyelid edge and crease bones (child of B_face_com; -Y closes eyelids cleanly).
constexpr std::array<uint32_t, 6> kUpperEyelidPrimary = {
    0x609777BEu, // B_Eyeside_01_L
    0x18A9BAC6u, // B_Eyeside_02_L
    0x1B6935FDu, // B_Eyeside_03_L
    0xF64C4766u, // B_Eyeside_01_R
    0x8C4EEE0Fu, // B_Eyeside_02_R
    0x7567A6CAu, // B_Eyeside_03_R
};
constexpr std::array<uint32_t, 6> kUpperEyelidCrease = {
    0x5164172Cu, // B_Eyeside_09_L
    0x76C4EA14u, // B_Eyeside_10_L
    0x0006B680u, // B_Eyeside_11_L
    0xA93312CEu, // B_Eyeside_09_R
    0x5A3FC704u, // B_Eyeside_10_R
    0x4BFCEB0Du, // B_Eyeside_11_R
};

// Lip bones (child of B_face_com; +X = forward out of face, +Y = up, +Z = character left).
constexpr uint32_t kLip00L = 0x845CBB9Du;
constexpr uint32_t kLip00R = 0xE12AE49Bu;
constexpr std::array<uint32_t, 4> kUpperLipCenter = {
    0x845CBB9Du, // B_Lip_00_L
    0xE12AE49Bu, // B_Lip_00_R
    0xC0741A01u, // B_Lip_01_L
    0x184C2A25u, // B_Lip_01_R
};
constexpr std::array<uint32_t, 4> kLowerLipCenter = {
    0xBC0D3F06u, // B_Lip_06_L
    0x2E88C32Du, // B_Lip_06_R
    0x3BF50462u, // B_Lip_05_L
    0xF9BA0E9Cu, // B_Lip_05_R
};
constexpr std::array<uint32_t, 8> kInnerLipCenter = {
    0x4558C918u, // B_Lip_07_L
    0xBE8FF16Bu, // B_Lip_07_R
    0xD151BAA8u, // B_Lip_08_L
    0x3E761ECBu, // B_Lip_08_R
    0x6412C1E3u, // B_Lip_12_L
    0x9E7D0D26u, // B_Lip_12_R
    0xF56AB164u, // B_Lip_13_L
    0xE5C949EEu, // B_Lip_13_R
};
constexpr std::array<uint32_t, 3> kLipCornerL = {
    0x8D3370DBu, // B_Lip_02_L
    0x47365AFCu, // B_Lip_03_L
    0x48FEB7D1u, // B_Lip_04_L
};
constexpr std::array<uint32_t, 3> kLipCornerR = {
    0xD38BD216u, // B_Lip_02_R
    0xC37BB2EAu, // B_Lip_03_R
    0x79DA9C9Bu, // B_Lip_04_R
};
} // namespace bone_hash

struct Vec3 {
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
};

struct Quat {
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
    float w = 1.0f;
};

// Row-major vector-on-left 4x4 matrix matching Crimson Desert's 0x57A370 / 0x1399800 layout.
// Translation lives in row 3: m[3][0..2].
struct alignas(16) Mat4 {
    float m[4][4] = {
        {1.0f, 0.0f, 0.0f, 0.0f},
        {0.0f, 1.0f, 0.0f, 0.0f},
        {0.0f, 0.0f, 1.0f, 0.0f},
        {0.0f, 0.0f, 0.0f, 1.0f},
    };
};

enum class KissSequenceMode : uint8_t {
    None = 0,
    CheekKissOverride = 1, // Triggered automatically when radial CheekKiss plays on married spouse (~7.4s).
    DirectEmbrace = 2,     // Triggered directly from Hub button or KissSpouse hotkey.
};

struct KissPhaseWeights {
    float body_w = 0.0f;   // Embrace + root glide + spine facing blend [0..1]
    float kiss_w = 0.0f;   // Lip-to-lip contact + head aim + lip closure blend [0..1]
    float eye_w = 0.0f;    // Eyelid closure blend [0..1] (closes slightly ahead of lip contact)
    float lip_w = 0.0f;    // Soft lip shaping blend [0..1]
    float sway_rad = 0.0f; // Gentle slow romantic head sway during hold
    float breath_m = 0.0f; // Subtle vertical breathing offset during hold
    bool finished = false;
};

struct KissActorTelemetry {
    Vec3 world_pos{};
    Vec3 pelvis_world{};
    Vec3 chest_world{};
    Vec3 head_world{};
    Vec3 lip_world{};
    Vec3 head_left_world{1.0f, 0.0f, 0.0f};
    Vec3 head_fwd_world{0.0f, 0.0f, -1.0f};
    uint64_t tick_ms = 0;
    bool valid = false;
};

struct KissAnchor {
    Vec3 mid_xz{};            // Horizontal center point between player and spouse (y = 0)
    Vec3 axis_p2s{};          // Horizontal unit vector from player toward spouse (y = 0)
    Vec3 lip_contact_world{}; // Shared world-space lip contact point
    Vec3 player_target_lip{}; // Player's lip bone target (offset slightly behind contact plane)
    Vec3 spouse_target_lip{}; // Spouse's lip bone target (offset slightly behind contact plane)
    float head_tilt_rad = 0.2268928f; // ~13 degrees complementary roll tilt so noses pass cleanly
    bool valid = false;
};

struct TwoBoneIkSolution {
    Mat4 upper_local{};
    Mat4 lower_local{};
    bool valid = false;
};

// Pure math helpers (exact row-major vector-on-left convention).
bool is_finite_vec3(const Vec3& v) noexcept;
bool is_finite_mat4(const Mat4& mat) noexcept;
Vec3 vec_add(const Vec3& a, const Vec3& b) noexcept;
Vec3 vec_sub(const Vec3& a, const Vec3& b) noexcept;
Vec3 vec_scale(const Vec3& v, float s) noexcept;
Vec3 vec_lerp(const Vec3& a, const Vec3& b, float t) noexcept;
float vec_dot(const Vec3& a, const Vec3& b) noexcept;
Vec3 vec_cross(const Vec3& a, const Vec3& b) noexcept;
float vec_len(const Vec3& v) noexcept;
Vec3 vec_normalize(const Vec3& v, const Vec3& fallback = Vec3{0.0f, 1.0f, 0.0f}) noexcept;
Vec3 vec_clamp_len(const Vec3& v, float max_len) noexcept;

Mat4 mat4_identity() noexcept;
Mat4 mat4_mul(const Mat4& a, const Mat4& b) noexcept;
Vec3 mat4_transform_point(const Vec3& p, const Mat4& m) noexcept;
Vec3 mat4_transform_dir(const Vec3& d, const Mat4& m) noexcept;
Vec3 mat4_translation(const Mat4& m) noexcept;
bool mat4_invert_affine(const Mat4& in, Mat4& out) noexcept;
Mat4 mat4_from_basis(const Vec3& row0, const Vec3& row1, const Vec3& row2, const Vec3& trans) noexcept;
Mat4 mat4_axis_angle(const Vec3& axis, float radians) noexcept;
Mat4 mat4_rotation_between(const Vec3& from_dir, const Vec3& to_dir) noexcept;

Quat mat4_to_quat(const Mat4& m) noexcept;
Mat4 quat_to_mat4(const Quat& q) noexcept;
Quat quat_slerp(const Quat& a, const Quat& b, float t) noexcept;

// Smoothly blends only the rotation component of a local bone matrix while preserving its translation and per-axis scale.
Mat4 blend_local_bone_rotation(const Mat4& vanilla_local, const Mat4& target_local, float weight) noexcept;

// Computes the local bone matrix that aligns a bone's current world-space (fwd, up) basis to (target_fwd, target_up).
Mat4 solve_local_aim_matrix(
    const Mat4& cur_local,
    const Mat4& cur_bone_world,
    const Mat4& parent_world,
    const Vec3& cur_fwd_world,
    const Vec3& cur_up_world,
    const Vec3& target_fwd_world,
    const Vec3& target_up_world,
    float max_angle_rad,
    float weight) noexcept;

// Evaluates smooth C1 quintic choreography curves for the active lip-to-lip kiss phase.
KissPhaseWeights evaluate_kiss_phase(
    float elapsed_sec,
    float duration_sec,
    KissSequenceMode mode,
    float cancel_elapsed_sec = -1.0f,
    float cancel_fade_sec = 0.35f) noexcept;

// Computes a shared, height- and slope-adaptive world-space lip contact anchor from both actors' live telemetry.
KissAnchor compute_kiss_anchor(
    const KissActorTelemetry& player,
    const KissActorTelemetry& spouse,
    float head_tilt_deg) noexcept;

// Computes the target face forward and tilted up vectors in world space for either player or spouse.
void compute_kiss_face_basis(
    const KissAnchor& anchor,
    bool is_player,
    const Vec3& own_head_world,
    float sway_rad,
    Vec3& out_target_fwd_world,
    Vec3& out_target_up_world) noexcept;

// Computes world-space embrace hand targets for player (cheek cradle + waist wrap) or spouse (chest/shoulders).
void compute_embrace_hand_targets(
    const KissAnchor& anchor,
    bool is_player,
    const KissActorTelemetry& partner,
    Vec3& out_left_hand_world,
    Vec3& out_right_hand_world,
    Vec3& out_left_elbow_pole_world,
    Vec3& out_right_elbow_pole_world) noexcept;

// Lightweight, NaN-proof 2-bone analytical arm IK returning blended local UpperArm and Forearm matrices.
TwoBoneIkSolution solve_two_bone_arm_ik(
    const Mat4& upper_local,
    const Mat4& lower_local,
    const Mat4& upper_parent_world,
    const Mat4& upper_world,
    const Mat4& lower_world,
    const Vec3& hand_world,
    const Vec3& target_hand_world,
    const Vec3& pole_world,
    float weight) noexcept;

} // namespace nax::sj
