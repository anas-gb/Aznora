#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace aznora::quest {

enum class QuestState : std::uint8_t {
    Locked = 0,
    Available = 1,
    Completed = 2
};

struct PlaytimeMetrics {
    std::int64_t dialogue_word_count = 0;
    double traversal_distance_m = 0.0;
    double combat_seconds = 0.0;
    double cutscene_seconds = 0.0;

    [[nodiscard]] double estimated_hours() const noexcept;
};

struct QuestNode {
    std::string id;
    std::string title;
    std::string category;
    std::int64_t timeline_order = 0;
    std::vector<std::string> prerequisites;
    std::vector<std::string> required_alive_character_ids;
    std::vector<std::string> required_item_ids;
    PlaytimeMetrics playtime;
    QuestState state = QuestState::Locked;
};

/// Deterministic QuestGraph runtime enforcing prerequisites, items, and Canon Bible death rules.
class QuestRuntime {
public:
    static QuestRuntime load_from_json(const std::filesystem::path& quest_graph_path,
                                       const std::filesystem::path& canon_bible_path = {});

    void grant_item(const std::string& item_id);
    void refresh_availability();
    bool complete_quest(const std::string& quest_id);

    [[nodiscard]] QuestState state_of(const std::string& quest_id) const;
    [[nodiscard]] double total_estimated_hours() const noexcept;
    [[nodiscard]] std::size_t quest_count() const noexcept { return quests_.size(); }
    [[nodiscard]] const std::vector<QuestNode>& quests() const noexcept { return quests_; }
    [[nodiscard]] const std::string& campaign_title() const noexcept { return campaign_title_; }

private:
    [[nodiscard]] bool violates_canon_death(const QuestNode& q) const noexcept;

    std::string campaign_title_;
    std::vector<QuestNode> quests_;
    std::unordered_map<std::string, std::size_t> index_by_id_;
    std::unordered_map<std::string, std::int64_t> permanent_death_order_;
    std::unordered_set<std::string> owned_items_;
};

}  // namespace aznora::quest
