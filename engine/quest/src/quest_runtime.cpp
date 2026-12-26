#include "aznora/quest/quest_runtime.hpp"
#include "aznora/core/json.hpp"

#include <algorithm>
#include <stdexcept>

namespace aznora::quest {

double PlaytimeMetrics::estimated_hours() const noexcept {
    const double secs = (static_cast<double>(dialogue_word_count) / 130.0) * 60.0 +
                        (traversal_distance_m / 8.0) +
                        combat_seconds +
                        cutscene_seconds;
    return secs / 3600.0;
}

QuestRuntime QuestRuntime::load_from_json(const std::filesystem::path& quest_graph_path,
                                          const std::filesystem::path& canon_bible_path) {
    const auto qg = core::load_json_file(quest_graph_path);
    QuestRuntime rt;
    rt.campaign_title_ = qg.require_string("campaign_title");

    for (const auto& q : qg.require("quests").as_array()) {
        QuestNode node;
        node.id = q.require_string("id");
        node.title = q.require_string("title");
        node.category = q.require_string("category");
        node.timeline_order = q.require_i64("timeline_order");

        for (const auto& p : q.require("prerequisite_quest_ids").as_array()) {
            node.prerequisites.push_back(p.as_string());
        }
        for (const auto& c : q.require("required_alive_character_ids").as_array()) {
            node.required_alive_character_ids.push_back(c.as_string());
        }
        for (const auto& it : q.require("required_item_ids").as_array()) {
            node.required_item_ids.push_back(it.as_string());
        }

        const auto& pm = q.require("playtime_metrics");
        node.playtime.dialogue_word_count = pm.require_i64("dialogue_word_count");
        node.playtime.traversal_distance_m = pm.require_double("traversal_distance_m");
        node.playtime.combat_seconds = pm.require_double("combat_seconds");
        node.playtime.cutscene_seconds = pm.require_double("cutscene_seconds");

        rt.index_by_id_[node.id] = rt.quests_.size();
        rt.quests_.push_back(std::move(node));
    }

    if (!canon_bible_path.empty()) {
        const auto cb = core::load_json_file(canon_bible_path);
        for (const auto& ev : cb.require("timeline_events").as_array()) {
            const std::int64_t order = ev.require_i64("order_index");
            for (const auto& mut : ev.require("state_mutations").as_array()) {
                if (mut.require_string("new_status") == "dead" && mut.require_bool("permanent")) {
                    const std::string ent_id = mut.require_string("entity_id");
                    auto it = rt.permanent_death_order_.find(ent_id);
                    if (it == rt.permanent_death_order_.end() || order < it->second) {
                        rt.permanent_death_order_[ent_id] = order;
                    }
                }
            }
        }
    }

    rt.refresh_availability();
    return rt;
}

bool QuestRuntime::violates_canon_death(const QuestNode& q) const noexcept {
    for (const auto& cid : q.required_alive_character_ids) {
        auto it = permanent_death_order_.find(cid);
        if (it != permanent_death_order_.end() && q.timeline_order > it->second) {
            return true;
        }
    }
    return false;
}

void QuestRuntime::grant_item(const std::string& item_id) {
    owned_items_.insert(item_id);
    refresh_availability();
}

void QuestRuntime::refresh_availability() {
    for (auto& q : quests_) {
        if (q.state == QuestState::Completed) continue;
        if (violates_canon_death(q)) {
            q.state = QuestState::Locked;
            continue;
        }
        bool ready = true;
        for (const auto& pre : q.prerequisites) {
            auto it = index_by_id_.find(pre);
            if (it == index_by_id_.end() || quests_[it->second].state != QuestState::Completed) {
                ready = false;
                break;
            }
        }
        if (ready) {
            for (const auto& req_item : q.required_item_ids) {
                if (!owned_items_.contains(req_item)) {
                    ready = false;
                    break;
                }
            }
        }
        q.state = ready ? QuestState::Available : QuestState::Locked;
    }
}

bool QuestRuntime::complete_quest(const std::string& quest_id) {
    auto it = index_by_id_.find(quest_id);
    if (it == index_by_id_.end()) return false;
    auto& q = quests_[it->second];
    if (q.state != QuestState::Available) return false;
    q.state = QuestState::Completed;
    refresh_availability();
    return true;
}

QuestState QuestRuntime::state_of(const std::string& quest_id) const {
    auto it = index_by_id_.find(quest_id);
    if (it == index_by_id_.end()) {
        throw std::runtime_error("Unknown quest id: " + quest_id);
    }
    return quests_[it->second].state;
}

double QuestRuntime::total_estimated_hours() const noexcept {
    double total = 0.0;
    for (const auto& q : quests_) {
        total += q.playtime.estimated_hours();
    }
    return total;
}

}  // namespace aznora::quest
