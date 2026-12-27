#include "windsim/core/sport.hpp"

namespace windsim {

bool SportRegistry::register_sport(std::string sport_id, Factory factory) {
    if (sport_id.empty() || !factory) {
        return false;
    }
    return factories_.emplace(std::move(sport_id), std::move(factory)).second;
}

bool SportRegistry::has_sport(std::string_view sport_id) const {
    return factories_.find(std::string(sport_id)) != factories_.end();
}

std::unique_ptr<Sport> SportRegistry::create_sport(std::string_view sport_id) const {
    const auto it = factories_.find(std::string(sport_id));
    if (it == factories_.end()) {
        return nullptr;
    }
    return it->second();
}

std::vector<std::string> SportRegistry::list_sports() const {
    std::vector<std::string> out;
    out.reserve(factories_.size());
    for (const auto& [id, _] : factories_) {
        out.push_back(id);
    }
    return out;
}

SportRegistry& SportRegistry::instance() {
    static SportRegistry registry;
    return registry;
}

}  // namespace windsim
