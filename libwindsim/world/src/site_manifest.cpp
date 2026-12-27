#include "windsim/world/site_manifest.hpp"

#include "windsim/core/hash.hpp"
#include "windsim/core/json_mini.hpp"

#include <fstream>
#include <sstream>
#include <stdexcept>

namespace windsim {

WorldCapabilities SiteManifest::capabilities() const {
    WorldCapabilities caps;
    if (has_terrain_layer) {
        caps.available_layers.insert("terrain");
    }
    if (has_wind_mean_layer) {
        caps.available_layers.insert("wind.mean");
    }
    return caps;
}

SiteManifest SiteManifest::from_json(std::string_view json_text) {
    const JsonValue root = json_parse(json_text);
    if (!root.is_object()) {
        throw std::runtime_error("Site manifest root must be a JSON object");
    }

    SiteManifest m;
    m.manifest_sha256 = sha256_hex(json_text);

    const auto* sv = root.find("schema_version");
    if (sv == nullptr || !sv->is_number()) {
        throw std::runtime_error("Site manifest missing required field 'schema_version'");
    }
    m.schema_version = static_cast<std::uint32_t>(sv->as_u64());
    if (m.schema_version != 0) {
        throw std::runtime_error("Unsupported site manifest schema_version: expected 0, found " +
                                 std::to_string(m.schema_version));
    }

    const auto* id = root.find("id");
    if (id == nullptr || !id->is_string() || id->as_string().empty()) {
        throw std::runtime_error("Site manifest missing required string field 'id'");
    }
    m.id = id->as_string();

    if (const auto* ver = root.find("version"); ver && ver->is_string()) {
        m.version = ver->as_string();
    }

    const auto* origin = root.find("origin");
    if (origin == nullptr || !origin->is_object()) {
        throw std::runtime_error("Site manifest missing required object field 'origin'");
    }
    if (const auto* x = origin->find("lat_deg")) {
        m.origin_lat_deg = x->as_number();
    }
    if (const auto* x = origin->find("lon_deg")) {
        m.origin_lon_deg = x->as_number();
    }
    if (const auto* x = origin->find("height_m")) {
        m.origin_height_m = x->as_number();
    }

    const auto* frame = root.find("frame");
    if (frame == nullptr || !frame->is_object()) {
        throw std::runtime_error("Site manifest missing required object field 'frame'");
    }
    if (const auto* x = frame->find("horizontal"); x && x->is_string()) {
        m.horizontal_proj = x->as_string();
    }
    if (const auto* x = frame->find("vertical_datum"); x && x->is_string()) {
        m.vertical_datum = x->as_string();
    }
    if (const auto* x = frame->find("axes"); x && x->is_string()) {
        m.axes = x->as_string();
    }
    if (const auto* x = frame->find("units"); x && x->is_string()) {
        m.units = x->as_string();
    }

    const auto* bounds = root.find("bounds_m");
    if (bounds == nullptr || !bounds->is_object()) {
        throw std::runtime_error("Site manifest missing required object field 'bounds_m'");
    }
    m.bounds_m.x_min = bounds->find("x_min") ? bounds->find("x_min")->as_number() : 0.0;
    m.bounds_m.x_max = bounds->find("x_max") ? bounds->find("x_max")->as_number() : 0.0;
    m.bounds_m.y_min = bounds->find("y_min") ? bounds->find("y_min")->as_number() : 0.0;
    m.bounds_m.y_max = bounds->find("y_max") ? bounds->find("y_max")->as_number() : 0.0;
    if (m.bounds_m.x_max <= m.bounds_m.x_min || m.bounds_m.y_max <= m.bounds_m.y_min) {
        throw std::runtime_error("Site manifest 'bounds_m' has invalid min/max extents");
    }

    const auto* layers = root.find("layers");
    if (layers == nullptr || !layers->is_object()) {
        throw std::runtime_error("Site manifest missing required object field 'layers'");
    }

    if (const auto* terr = layers->find("terrain"); terr && terr->is_object()) {
        m.has_terrain_layer = true;
        if (const auto* f = terr->find("format"); f && f->is_string()) {
            m.terrain.format = f->as_string();
        }
        if (const auto* f = terr->find("cell_size_m")) {
            m.terrain.cell_size_m = f->as_number(1.0);
        }
        if (const auto* f = terr->find("height_scale_m")) {
            m.terrain.height_scale_m = f->as_number(0.01);
        }
        if (const auto* f = terr->find("height_offset_m")) {
            m.terrain.height_offset_m = f->as_number(0.0);
        }
        if (const auto* f = terr->find("row_order"); f && f->is_string()) {
            m.terrain.row_order = f->as_string();
        }
        if (const auto* f = terr->find("triangle_diagonal"); f && f->is_string()) {
            m.terrain.triangle_diagonal = f->as_string();
        }
        if (m.terrain.triangle_diagonal != "nw-se") {
            throw std::runtime_error(
                "Unsupported terrain triangle_diagonal: expected 'nw-se', found '" +
                m.terrain.triangle_diagonal + "'");
        }
        if (const auto* tiles = terr->find("tiles"); tiles && tiles->is_array()) {
            for (const auto& t : tiles->as_array()) {
                if (!t.is_object()) {
                    continue;
                }
                TerrainTileEntry entry;
                if (const auto* f = t.find("file"); f && f->is_string()) {
                    entry.file = f->as_string();
                }
                if (const auto* f = t.find("sha256"); f && f->is_string()) {
                    entry.sha256 = f->as_string();
                }
                if (const auto* f = t.find("width")) {
                    entry.width = static_cast<std::uint32_t>(f->as_u64());
                } else if (const auto* fnx = t.find("nx")) {
                    entry.width = static_cast<std::uint32_t>(fnx->as_u64());
                }
                if (const auto* f = t.find("height")) {
                    entry.height = static_cast<std::uint32_t>(f->as_u64());
                } else if (const auto* fny = t.find("ny")) {
                    entry.height = static_cast<std::uint32_t>(fny->as_u64());
                }
                if (const auto* f = t.find("origin_x_m")) {
                    entry.origin_x_m = f->as_number(m.bounds_m.x_min);
                } else if (const auto* fx = t.find("x_min")) {
                    entry.origin_x_m = fx->as_number(m.bounds_m.x_min);
                } else {
                    entry.origin_x_m = m.bounds_m.x_min;
                }
                if (const auto* f = t.find("origin_y_m")) {
                    entry.origin_y_m = f->as_number(m.bounds_m.y_min);
                } else if (const auto* fy = t.find("y_min")) {
                    entry.origin_y_m = fy->as_number(m.bounds_m.y_min);
                } else {
                    entry.origin_y_m = m.bounds_m.y_min;
                }
                if (const auto* f = t.find("cell_size_m")) {
                    entry.cell_size_m = f->as_number();
                    if (!(*entry.cell_size_m > 0.0)) {
                        throw std::runtime_error("Terrain tile '" + entry.file +
                                                 "' needs cell_size_m above zero");
                    }
                }
                if (const auto* f = t.find("height_scale_m")) {
                    entry.height_scale_m = f->as_number();
                }
                if (const auto* f = t.find("height_offset_m")) {
                    entry.height_offset_m = f->as_number();
                }
                m.terrain.tiles.push_back(std::move(entry));
            }
        }
    }

    if (const auto* wm = layers->find("wind.mean"); wm && wm->is_object()) {
        m.has_wind_mean_layer = true;
        if (const auto* cases = wm->find("cases"); cases && cases->is_array()) {
            for (const auto& c : cases->as_array()) {
                if (!c.is_object()) {
                    continue;
                }
                WindCaseEntry entry;
                if (const auto* f = c.find("id"); f && f->is_string()) {
                    entry.id = f->as_string();
                }
                if (const auto* f = c.find("from_deg")) {
                    entry.from_deg = f->as_number();
                }
                if (const auto* f = c.find("speed_ms")) {
                    entry.speed_ms = f->as_number();
                }
                if (const auto* f = c.find("ref_height_agl_m")) {
                    entry.ref_height_agl_m = f->as_number(10.0);
                }
                if (const auto* f = c.find("stability"); f && f->is_string()) {
                    entry.stability = f->as_string();
                }
                if (const auto* f = c.find("generator"); f && f->is_string()) {
                    entry.generator = f->as_string();
                }
                if (const auto* f = c.find("file"); f && f->is_string()) {
                    entry.file = f->as_string();
                }
                if (const auto* f = c.find("sha256"); f && f->is_string()) {
                    entry.sha256 = f->as_string();
                }
                m.wind_cases.push_back(std::move(entry));
            }
        }
    }

    if (const auto* sports = root.find("sports"); sports && sports->is_object()) {
        for (const auto& [sport_id, val] : sports->as_object()) {
            if (val.is_string()) {
                m.sport_overlays.emplace(sport_id, val.as_string());
            }
        }
    }

    return m;
}

SiteManifest SiteManifest::load_file(const std::filesystem::path& path) {
    std::ifstream ifs(path, std::ios::binary);
    if (!ifs) {
        throw std::runtime_error("Failed to open site manifest: " + path.string());
    }
    std::ostringstream ss;
    ss << ifs.rdbuf();
    return from_json(ss.str());
}

}  // namespace windsim
