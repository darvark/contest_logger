#pragma once

#include <hamlib/rig.h>

#include <mutex>

namespace logger {

// Shared by CAT and CW: older Hamlib (e.g. 4.5) aborts the process with
// "Hash collision" if the backends are loaded more than once.
inline void loadHamlibBackends()
{
    static std::once_flag backendsLoaded;
    std::call_once(backendsLoaded, [] {
        rig_set_debug(RIG_DEBUG_NONE);
        rig_load_all_backends();
    });
}

// rig_init() that returns nullptr for unknown models. With all backends loaded,
// Hamlib 4.5 would instead abort the process.
inline RIG *initRig(rig_model_t modelId)
{
    loadHamlibBackends();
    struct Query {
        rig_model_t id;
        bool found;
    } query{modelId, false};
    rig_list_foreach(
        [](const struct rig_caps *caps, rig_ptr_t data) {
            auto *query = static_cast<Query *>(data);
            query->found = caps->rig_model == query->id;
            return query->found ? 0 : 1;
        },
        &query);
    return query.found ? rig_init(modelId) : nullptr;
}

} // namespace logger
