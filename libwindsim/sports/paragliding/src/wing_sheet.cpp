#include "windsim/sports/paragliding/wing_sheet.hpp"

#include "windsim/core/json_mini.hpp"

#include <cmath>
#include <fstream>
#include <iomanip>
#include <locale>
#include <sstream>
#include <stdexcept>

namespace windsim::paragliding {

namespace {

double read_num(const JsonValue* obj, const std::string& key, double fallback) {
    if (obj == nullptr || !obj->is_object()) {
        return fallback;
    }
    if (const auto* v = obj->find(key); v != nullptr && v->is_number()) {
        return v->as_number(fallback);
    }
    return fallback;
}

}  // namespace

WingSheet WingSheet::from_json(std::string_view json_text) {
    const JsonValue root = json_parse(json_text);
    if (!root.is_object()) {
        throw std::runtime_error("WingSheet JSON root must be an object");
    }

    WingSheet s;
    if (const auto* f = root.find("schema_version")) {
        s.schema_version = static_cast<std::uint32_t>(f->as_u64());
        if (s.schema_version != 0) {
            throw std::runtime_error("Unsupported WingSheet schema_version: expected 0, found " +
                                     std::to_string(s.schema_version));
        }
    }
    if (const auto* f = root.find("id"); f && f->is_string()) {
        s.id = f->as_string();
    }
    if (const auto* f = root.find("type"); f && f->is_string()) {
        s.type = f->as_string();
    }
    if (const auto* f = root.find("class"); f && f->is_string()) {
        s.wing_class = f->as_string();
    }
    if (const auto* f = root.find("archetype"); f && f->is_string()) {
        s.archetype = f->as_string();
    }
    if (const auto* f = root.find("estimate"); f && f->is_bool()) {
        s.is_estimate = f->as_bool();
    }

    const JsonValue* geom = root.find("geometry");
    const JsonValue* gsrc = (geom && geom->is_object()) ? geom : &root;
    s.flat_area_m2 = read_num(gsrc, "flat_area_m2", s.flat_area_m2);
    s.flat_span_m = read_num(gsrc, "flat_span_m", s.flat_span_m);
    s.flat_aspect_ratio = read_num(gsrc, "flat_aspect_ratio", s.flat_aspect_ratio);
    s.projected_area_m2 = read_num(gsrc, "projected_area_m2", s.projected_area_m2);
    s.projected_span_m = read_num(gsrc, "projected_span_m", s.projected_span_m);
    s.projected_aspect_ratio = read_num(gsrc, "projected_aspect_ratio", s.projected_aspect_ratio);
    s.mean_chord_m = read_num(gsrc, "mean_chord_m", s.mean_chord_m);
    s.cells = static_cast<std::uint32_t>(read_num(gsrc, "cells", static_cast<double>(s.cells)));
    s.arc_anhedral_deg_estimate =
        read_num(gsrc, "arc_anhedral_deg_estimate", s.arc_anhedral_deg_estimate);
    s.panel_span_offset_fraction =
        read_num(gsrc, "panel_span_offset_fraction", s.panel_span_offset_fraction);
    s.canopy_height_above_pilot_m_estimate = read_num(gsrc, "canopy_height_above_pilot_m_estimate",
                                                      s.canopy_height_above_pilot_m_estimate);

    const JsonValue* mass = root.find("mass");
    const JsonValue* msrc = (mass && mass->is_object()) ? mass : &root;
    s.glider_weight_kg = read_num(msrc, "glider_weight_kg", s.glider_weight_kg);
    s.takeoff_weight_min_kg = read_num(msrc, "takeoff_weight_min_kg", s.takeoff_weight_min_kg);
    s.takeoff_weight_max_kg = read_num(msrc, "takeoff_weight_max_kg", s.takeoff_weight_max_kg);
    s.default_pilot_harness_mass_kg =
        read_num(msrc, "default_pilot_harness_mass_kg", s.default_pilot_harness_mass_kg);

    const JsonValue* lines = root.find("lines");
    const JsonValue* lsrc = (lines && lines->is_object()) ? lines : &root;
    if (const auto* ll = lsrc->find("line_lengths_m"); ll && ll->is_object()) {
        s.line_length_a_m = read_num(ll, "A", s.line_length_a_m);
        s.line_length_b_m = read_num(ll, "B", s.line_length_b_m);
        s.line_length_c_m = read_num(ll, "C", s.line_length_c_m);
    }
    s.speed_bar_travel_mm = read_num(lsrc, "speed_bar_travel_mm", s.speed_bar_travel_mm);
    s.speed_bar_rigging_shift_deg_estimate = read_num(lsrc, "speed_bar_rigging_shift_deg_estimate",
                                                      s.speed_bar_rigging_shift_deg_estimate);
    s.weight_shift_max_offset_m_estimate =
        read_num(lsrc, "weight_shift_max_offset_m_estimate", s.weight_shift_max_offset_m_estimate);

    if (const auto* ctrl = root.find("controls_dynamics"); ctrl && ctrl->is_object()) {
        s.control_tau_s_estimate =
            read_num(ctrl, "smoothing_time_constant_s_estimate", s.control_tau_s_estimate);
        s.control_rate_limit_per_s_estimate =
            read_num(ctrl, "travel_rate_limit_per_s_estimate", s.control_rate_limit_per_s_estimate);
    }

    if (const auto* aero = root.find("aerodynamics_p0_estimate"); aero && aero->is_object()) {
        s.rigging_angle_deg_estimate =
            read_num(aero, "rigging_angle_deg_estimate", s.rigging_angle_deg_estimate);
        s.cl_0_estimate = read_num(aero, "cl_0_estimate", s.cl_0_estimate);
        s.cl_alpha_per_rad_estimate =
            read_num(aero, "cl_alpha_per_rad_estimate", s.cl_alpha_per_rad_estimate);
        s.alpha_stall_deg_estimate =
            read_num(aero, "alpha_stall_deg_estimate", s.alpha_stall_deg_estimate);
        s.cd_0_profile_estimate = read_num(aero, "cd_0_profile_estimate", s.cd_0_profile_estimate);
        s.induced_drag_k_estimate =
            read_num(aero, "induced_drag_k_estimate", s.induced_drag_k_estimate);
        s.brake_delta_cl_estimate =
            read_num(aero, "brake_delta_cl_estimate", s.brake_delta_cl_estimate);
        s.brake_delta_cd_estimate =
            read_num(aero, "brake_delta_cd_estimate", s.brake_delta_cd_estimate);
        s.lines_cda_m2_estimate = read_num(aero, "lines_cda_m2_estimate", s.lines_cda_m2_estimate);
        s.pilot_cda_m2_estimate = read_num(aero, "pilot_cda_m2_estimate", s.pilot_cda_m2_estimate);
        s.cm_0_estimate = read_num(aero, "cm_0_estimate", s.cm_0_estimate);
        s.cm_alpha_per_rad_estimate =
            read_num(aero, "cm_alpha_per_rad_estimate", s.cm_alpha_per_rad_estimate);
        if (const auto* rd = aero->find("rotational_damping_estimate"); rd && rd->is_object()) {
            s.roll_damping_nms_estimate =
                read_num(rd, "roll_p_nms_per_rad", s.roll_damping_nms_estimate);
            s.pitch_damping_nms_estimate =
                read_num(rd, "pitch_q_nms_per_rad", s.pitch_damping_nms_estimate);
            s.yaw_damping_nms_estimate =
                read_num(rd, "yaw_r_nms_per_rad", s.yaw_damping_nms_estimate);
        }
    }

    if (const auto* beh = root.find("class_behaviour_estimate"); beh && beh->is_object()) {
        const auto read_factor = [beh](const char* key, double& value) {
            value = read_num(beh, key, value);
            if (!(value > 0.0 && value <= 5.0)) {
                throw std::runtime_error(std::string("WingSheet class factor out of range: ") +
                                         key);
            }
        };
        read_factor("steering_authority", s.steering_authority);
        read_factor("collapse_size", s.collapse_size);
        read_factor("collapse_growth", s.collapse_growth);
        read_factor("collapse_reopen_alone", s.collapse_reopen_alone);
        read_factor("collapse_turn", s.collapse_turn);
        read_factor("surge_gain", s.surge_gain);
        read_factor("surge_damping", s.surge_damping);
        read_factor("spiral_entry_time", s.spiral_entry_time);
        read_factor("spiral_dive", s.spiral_dive);
        read_factor("spiral_load", s.spiral_load);
        read_factor("spiral_exit_time", s.spiral_exit_time);
        if (s.collapse_size > 1.3) {
            throw std::runtime_error("WingSheet collapse_size leaves no open wing");
        }
        read_factor("spiral_let_go_drive", s.spiral_let_go_drive);
        if (s.spiral_let_go_drive > 0.7) {
            throw std::runtime_error("WingSheet spiral_let_go_drive out of range");
        }
        s.collapse_margin_rad = read_num(beh, "collapse_margin_rad", s.collapse_margin_rad);
        if (!(std::abs(s.collapse_margin_rad) <= 0.2)) {
            throw std::runtime_error("WingSheet collapse_margin_rad out of range");
        }
    }

    if (const auto* ref = root.find("reference_performance_estimate"); ref && ref->is_object()) {
        s.ref_trim_speed_kmh_estimate =
            read_num(ref, "trim_speed_kmh_estimate", s.ref_trim_speed_kmh_estimate);
        s.ref_max_speed_kmh_estimate =
            read_num(ref, "max_speed_kmh_estimate", s.ref_max_speed_kmh_estimate);
        s.ref_min_sink_ms_estimate =
            read_num(ref, "min_sink_ms_estimate", s.ref_min_sink_ms_estimate);
        s.ref_max_glide_estimate = read_num(ref, "max_glide_estimate", s.ref_max_glide_estimate);
    }

    if (s.projected_area_m2 <= 0.0 || s.projected_span_m <= 0.0 || s.glider_weight_kg <= 0.0) {
        throw std::runtime_error("WingSheet contains non-positive geometry or mass parameters");
    }

    return s;
}

WingSheet WingSheet::load_file(const std::filesystem::path& path) {
    std::ifstream ifs(path, std::ios::binary);
    if (!ifs) {
        throw std::runtime_error("Failed to open WingSheet: " + path.string());
    }
    std::ostringstream ss;
    ss << ifs.rdbuf();
    return from_json(ss.str());
}

DerivedWingModel DerivedWingModel::derive(const WingSheet& sheet, double pilot_mass_kg) {
    DerivedWingModel d;
    d.pilot_mass_kg = pilot_mass_kg > 0.0 ? pilot_mass_kg : sheet.default_pilot_harness_mass_kg;
    d.wing_mass_kg = sheet.glider_weight_kg;
    d.total_mass_kg = d.pilot_mass_kg + d.wing_mass_kg;
    d.half_wing_area_m2 = 0.5 * sheet.projected_area_m2;
    d.panel_y_offset_m = sheet.panel_span_offset_fraction * sheet.projected_span_m;
    d.canopy_z_above_pilot_m = sheet.canopy_height_above_pilot_m_estimate;
    d.arc_anhedral_rad = sheet.arc_anhedral_deg_estimate * kDegToRad;
    d.rigging_angle_rad = sheet.rigging_angle_deg_estimate * kDegToRad;
    d.speed_bar_rigging_shift_rad = sheet.speed_bar_rigging_shift_deg_estimate * kDegToRad;
    d.alpha_stall_rad = sheet.alpha_stall_deg_estimate * kDegToRad;

    // Composite inertia about neutral CG (pilot at z=0, canopy split at ±panel_y_offset, z=-h)
    const double z_cg = -(d.wing_mass_kg / d.total_mass_kg) * d.canopy_z_above_pilot_m;
    const double dz_pilot = 0.0 - z_cg;
    const double dz_wing = -d.canopy_z_above_pilot_m - z_cg;
    const double b = sheet.projected_span_m;
    const double c = sheet.mean_chord_m;

    // Pilot point mass + small torso inertia + distributed canopy inertia
    const double ixx = d.pilot_mass_kg * (dz_pilot * dz_pilot) + 12.0 +
                       d.wing_mass_kg * (dz_wing * dz_wing + (b * b) / 12.0);
    const double iyy = d.pilot_mass_kg * (dz_pilot * dz_pilot) + 14.0 +
                       d.wing_mass_kg * (dz_wing * dz_wing + (c * c) / 12.0);
    const double izz = 8.0 + d.wing_mass_kg * ((b * b + c * c) / 12.0);
    d.base_inertia_kgm2 = Mat3::diagonal(ixx, iyy, izz);
    return d;
}

std::string DerivedWingModel::summary_text(const WingSheet& sheet) const {
    std::ostringstream os;
    os.imbue(std::locale::classic());
    os << std::fixed << std::setprecision(3);
    os << "Wing ID: " << sheet.id << " (" << sheet.wing_class << ", " << sheet.archetype
       << ") [ESTIMATE - unvalidated]\n"
       << "  Projected area / span: " << sheet.projected_area_m2 << " m^2 / "
       << sheet.projected_span_m << " m (AR " << sheet.projected_aspect_ratio << ")\n"
       << "  Mass (pilot + wing = total): " << pilot_mass_kg << " + " << wing_mass_kg << " = "
       << total_mass_kg << " kg\n"
       << "  Wing loading (estimate): " << (total_mass_kg / sheet.projected_area_m2) << " kg/m^2\n"
       << "  Panel offset (+/-span/4): +/-" << panel_y_offset_m << " m, anhedral "
       << sheet.arc_anhedral_deg_estimate << " deg, canopy height " << canopy_z_above_pilot_m
       << " m\n"
       << "  Base inertia diag (Ixx, Iyy, Izz): (" << base_inertia_kgm2.at(0, 0) << ", "
       << base_inertia_kgm2.at(1, 1) << ", " << base_inertia_kgm2.at(2, 2) << ") kg*m^2\n"
       << "  Reference band (estimate): trim " << sheet.ref_trim_speed_kmh_estimate
       << " km/h, min sink " << sheet.ref_min_sink_ms_estimate << " m/s, max glide "
       << sheet.ref_max_glide_estimate << "\n";
    return os.str();
}

}  // namespace windsim::paragliding
