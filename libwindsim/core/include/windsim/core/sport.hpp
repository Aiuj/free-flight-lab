#pragma once

#include "windsim/core/hash.hpp"
#include "windsim/core/types.hpp"
#include "windsim/core/world_query.hpp"

#include <functional>
#include <map>
#include <memory>
#include <span>
#include <string>
#include <vector>

namespace windsim {

struct SportDescriptor {
    std::string_view sport_id;
    SemVer module_version;
    SchemaVersions schemas;
    std::span<const LayerId> required_layers;
    std::span<const StartMode> start_modes;
};

// Sport interface following the §3.2 session contract (§5.2, task B4).
class Sport {
public:
    virtual ~Sport() = default;

    [[nodiscard]] virtual const SportDescriptor& describe() const = 0;
    [[nodiscard]] virtual ValidationResult validate(const Scenario& scenario,
                                                    const WorldCapabilities& world_caps) const = 0;
    virtual void create(const Scenario& scenario, const WorldQuery& world,
                        const SeedSet& seeds) = 0;
    virtual void reset() = 0;
    virtual void step(Tick tick, CommandView cmd, const WorldQuery& world, EventSink& events) = 0;
    virtual void snapshot(SnapshotWriter& writer) const = 0;
    virtual void hash_state(StateHasher& hasher) const = 0;
};

// Ordered registry of statically linked sport modules.
class SportRegistry {
public:
    using Factory = std::function<std::unique_ptr<Sport>()>;

    bool register_sport(std::string sport_id, Factory factory);
    [[nodiscard]] bool has_sport(std::string_view sport_id) const;
    [[nodiscard]] std::unique_ptr<Sport> create_sport(std::string_view sport_id) const;
    [[nodiscard]] std::vector<std::string> list_sports() const;

    static SportRegistry& instance();

private:
    std::map<std::string, Factory> factories_;
};

}  // namespace windsim
