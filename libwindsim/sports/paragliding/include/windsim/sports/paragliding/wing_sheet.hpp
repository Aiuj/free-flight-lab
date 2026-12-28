#pragma once

#include "windsim/core/math.hpp"

#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>

namespace windsim::paragliding {

// Wing sheet schema v0 (task D1, design §4.4).
// All unvalidated aerodynamic and performance parameters are explicitly marked as estimates.
struct WingSheet {
    std::uint32_t schema_version = 0;
    std::string id = "generic-en-b-p0";
    std::string type = "paraglider";
    std::string wing_class = "EN-B";
    std::string archetype = "en-b-mid-ar";
    bool is_estimate = true;

    // Geometry
    double flat_area_m2 = 22.5;
    double flat_span_m = 11.6;
    double flat_aspect_ratio = 5.95;
    double projected_area_m2 = 19.4;
    double projected_span_m = 9.2;
    double projected_aspect_ratio = 4.36;
    double mean_chord_m = 1.94;
    std::uint32_t cells = 54;
    double arc_anhedral_deg_estimate = 14.0;
    double panel_span_offset_fraction = 0.25;
    double canopy_height_above_pilot_m_estimate = 6.8;

    // Mass
    double glider_weight_kg = 4.3;
    double takeoff_weight_min_kg = 75.0;
    double takeoff_weight_max_kg = 95.0;
    double default_pilot_harness_mass_kg = 85.0;

    // Lines & controls geometry
    double line_length_a_m = 7.1;
    double line_length_b_m = 7.0;
    double line_length_c_m = 7.2;
    double speed_bar_travel_mm = 150.0;
    double speed_bar_rigging_shift_deg_estimate = -4.5;
    double weight_shift_max_offset_m_estimate = 0.15;

    // Control dynamics (estimates)
    double control_tau_s_estimate = 0.2;
    double control_rate_limit_per_s_estimate = 2.5;

    // Aerodynamics P0 (estimates)
    double rigging_angle_deg_estimate = 7.0;
    double cl_0_estimate = 0.35;
    double cl_alpha_per_rad_estimate = 3.8;
    double alpha_stall_deg_estimate = 16.0;
    double cd_0_profile_estimate = 0.032;
    double induced_drag_k_estimate = 0.078;
    double brake_delta_cl_estimate = 0.45;
    double brake_delta_cd_estimate = 0.085;
    double lines_cda_m2_estimate = 0.28;
    double pilot_cda_m2_estimate = 0.45;
    double cm_0_estimate = -0.04;
    double cm_alpha_per_rad_estimate = -0.35;
    double roll_damping_nms_estimate = 18.0;
    double pitch_damping_nms_estimate = 24.0;
    double yaw_damping_nms_estimate = 14.0;

    // How the class of the wing changes its reactions (estimates, ADR-0032). The EN-B is the
    // reference: factors of 1 and no margin, also for a sheet without this block.
    double steering_authority = 1.0;     // Turning moments of the brakes and the weight shift
    double collapse_margin_rad = 0.0;    // Extra angle of attack to lose before a side folds
    double collapse_size = 1.0;          // Part of the wing that folds
    double collapse_growth = 1.0;        // How fast it folds
    double collapse_reopen_alone = 1.0;  // How fast it reopens without the brakes
    double collapse_turn = 1.0;          // Turn towards the folded side
    double surge_gain = 1.0;             // Dive of the canopy in rough air and after a collapse
    double surge_damping = 1.0;
    double spiral_entry_time = 1.0;    // Time and turn needed to lock into a spiral dive
    double spiral_dive = 1.0;          // Yaw moment in the locked spiral: nose down and sink
    double spiral_load = 1.0;          // Roll moment in the locked spiral: load
    double spiral_let_go_drive = 0.4;  // Control (brake and weight) below which it ends by itself
    double spiral_exit_time = 1.0;     // Time to come out of it

    // Reference performance bands (estimates, not independent validation)
    double ref_trim_speed_kmh_estimate = 38.0;
    double ref_max_speed_kmh_estimate = 52.0;
    double ref_min_sink_ms_estimate = 1.05;
    double ref_max_glide_estimate = 9.8;

    [[nodiscard]] static WingSheet generic_en_b_p0() noexcept { return WingSheet{}; }
    [[nodiscard]] static WingSheet from_json(std::string_view json_text);
    [[nodiscard]] static WingSheet load_file(const std::filesystem::path& path);
};

// Model parameters derived from a WingSheet and pilot mass.
struct DerivedWingModel {
    double total_mass_kg = 0.0;
    double pilot_mass_kg = 0.0;
    double wing_mass_kg = 0.0;
    double half_wing_area_m2 = 0.0;
    double panel_y_offset_m = 0.0;
    double canopy_z_above_pilot_m = 0.0;
    double arc_anhedral_rad = 0.0;
    double rigging_angle_rad = 0.0;
    double speed_bar_rigging_shift_rad = 0.0;
    double alpha_stall_rad = 0.0;
    Mat3 base_inertia_kgm2 = Mat3::identity();

    [[nodiscard]] static DerivedWingModel derive(const WingSheet& sheet, double pilot_mass_kg);
    [[nodiscard]] std::string summary_text(const WingSheet& sheet) const;
};

}  // namespace windsim::paragliding
