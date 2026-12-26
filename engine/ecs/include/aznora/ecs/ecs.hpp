#pragma once

#include <cassert>
#include <cstdint>
#include <limits>
#include <memory>
#include <typeindex>
#include <unordered_map>
#include <utility>
#include <vector>

namespace aznora::ecs {

struct Entity {
    std::uint32_t index = std::numeric_limits<std::uint32_t>::max();
    std::uint32_t generation = 0;

    [[nodiscard]] constexpr bool valid() const noexcept {
        return index != std::numeric_limits<std::uint32_t>::max();
    }
    [[nodiscard]] constexpr bool operator==(const Entity& o) const noexcept {
        return index == o.index && generation == o.generation;
    }
    [[nodiscard]] constexpr bool operator!=(const Entity& o) const noexcept {
        return !(*this == o);
    }
};

struct IComponentPool {
    virtual ~IComponentPool() = default;
    virtual void remove_if_present(std::uint32_t entity_index) = 0;
    [[nodiscard]] virtual bool has(std::uint32_t entity_index) const noexcept = 0;
    [[nodiscard]] virtual std::size_t size() const noexcept = 0;
};

/// Contiguous Structure-of-Arrays sparse-set component pool for cache-friendly hot iteration.
template <typename T>
class ComponentPool final : public IComponentPool {
public:
    static constexpr std::uint32_t kInvalid = std::numeric_limits<std::uint32_t>::max();

    template <typename... Args>
    T& emplace(std::uint32_t entity_index, Args&&... args) {
        if (entity_index >= sparse_.size()) {
            sparse_.resize(static_cast<std::size_t>(entity_index) + 1, kInvalid);
        }
        const std::uint32_t existing = sparse_[entity_index];
        if (existing != kInvalid) {
            dense_data_[existing] = T(std::forward<Args>(args)...);
            return dense_data_[existing];
        }
        const std::uint32_t dense_idx = static_cast<std::uint32_t>(dense_entities_.size());
        sparse_[entity_index] = dense_idx;
        dense_entities_.push_back(entity_index);
        dense_data_.emplace_back(std::forward<Args>(args)...);
        return dense_data_.back();
    }

    [[nodiscard]] bool has(std::uint32_t entity_index) const noexcept override {
        return entity_index < sparse_.size() && sparse_[entity_index] != kInvalid;
    }

    [[nodiscard]] T& get(std::uint32_t entity_index) {
        assert(has(entity_index));
        return dense_data_[sparse_[entity_index]];
    }

    [[nodiscard]] const T& get(std::uint32_t entity_index) const {
        assert(has(entity_index));
        return dense_data_[sparse_[entity_index]];
    }

    void remove_if_present(std::uint32_t entity_index) override {
        if (!has(entity_index)) return;
        const std::uint32_t dense_idx = sparse_[entity_index];
        const std::uint32_t last_idx = static_cast<std::uint32_t>(dense_entities_.size() - 1);
        if (dense_idx != last_idx) {
            const std::uint32_t last_entity = dense_entities_[last_idx];
            dense_entities_[dense_idx] = last_entity;
            dense_data_[dense_idx] = std::move(dense_data_[last_idx]);
            sparse_[last_entity] = dense_idx;
        }
        dense_entities_.pop_back();
        dense_data_.pop_back();
        sparse_[entity_index] = kInvalid;
    }

    [[nodiscard]] std::size_t size() const noexcept override { return dense_data_.size(); }
    [[nodiscard]] const std::vector<std::uint32_t>& dense_entities() const noexcept { return dense_entities_; }
    [[nodiscard]] std::vector<T>& dense_data() noexcept { return dense_data_; }
    [[nodiscard]] const std::vector<T>& dense_data() const noexcept { return dense_data_; }

private:
    std::vector<std::uint32_t> sparse_;
    std::vector<std::uint32_t> dense_entities_;
    std::vector<T> dense_data_;
};

/// Generational SoA ECS Registry supporting O(1) create/destroy/add/remove and tight iteration.
class Registry {
public:
    void reserve_entities(std::size_t count) {
        generations_.reserve(count);
        alive_.reserve(count);
    }

    [[nodiscard]] Entity create() {
        std::uint32_t idx = 0;
        if (!free_list_.empty()) {
            idx = free_list_.back();
            free_list_.pop_back();
            alive_[idx] = true;
        } else {
            idx = static_cast<std::uint32_t>(generations_.size());
            generations_.push_back(0);
            alive_.push_back(true);
        }
        ++alive_count_;
        return Entity{idx, generations_[idx]};
    }

    [[nodiscard]] bool is_alive(Entity e) const noexcept {
        return e.index < generations_.size() && alive_[e.index] && generations_[e.index] == e.generation;
    }

    void destroy(Entity e) {
        if (!is_alive(e)) return;
        for (auto& [_, pool] : pools_) {
            pool->remove_if_present(e.index);
        }
        alive_[e.index] = false;
        ++generations_[e.index];
        free_list_.push_back(e.index);
        --alive_count_;
    }

    template <typename T, typename... Args>
    T& emplace(Entity e, Args&&... args) {
        assert(is_alive(e));
        return get_or_create_pool<T>().emplace(e.index, std::forward<Args>(args)...);
    }

    template <typename T>
    [[nodiscard]] bool has(Entity e) const noexcept {
        if (!is_alive(e)) return false;
        const auto* pool = find_pool<T>();
        return pool != nullptr && pool->has(e.index);
    }

    template <typename T>
    [[nodiscard]] T& get(Entity e) {
        assert(is_alive(e));
        auto* pool = find_pool<T>();
        assert(pool != nullptr);
        return pool->get(e.index);
    }

    template <typename T>
    [[nodiscard]] const T& get(Entity e) const {
        assert(is_alive(e));
        const auto* pool = find_pool<T>();
        assert(pool != nullptr);
        return pool->get(e.index);
    }

    template <typename T>
    void remove(Entity e) {
        if (!is_alive(e)) return;
        if (auto* pool = find_pool<T>()) {
            pool->remove_if_present(e.index);
        }
    }

    template <typename T>
    [[nodiscard]] std::size_t count() const noexcept {
        const auto* pool = find_pool<T>();
        return pool ? pool->size() : 0;
    }

    template <typename First, typename... Rest, typename Fn>
    void each(Fn&& fn) {
        auto* primary = find_pool<First>();
        if (!primary) return;
        auto& entities = primary->dense_entities();
        auto& first_data = primary->dense_data();
        for (std::size_t i = 0; i < entities.size(); ++i) {
            const std::uint32_t eidx = entities[i];
            if (!alive_[eidx]) continue;
            if ((has_index<Rest>(eidx) && ...)) {
                Entity ent{eidx, generations_[eidx]};
                fn(ent, first_data[i], find_pool<Rest>()->get(eidx)...);
            }
        }
    }

    [[nodiscard]] std::size_t alive_count() const noexcept { return alive_count_; }

private:
    template <typename T>
    [[nodiscard]] bool has_index(std::uint32_t entity_index) const noexcept {
        const auto* pool = find_pool<T>();
        return pool != nullptr && pool->has(entity_index);
    }

    template <typename T>
    ComponentPool<T>& get_or_create_pool() {
        const std::type_index key(typeid(T));
        auto it = pools_.find(key);
        if (it == pools_.end()) {
            auto ptr = std::make_unique<ComponentPool<T>>();
            auto* raw = ptr.get();
            pools_.emplace(key, std::move(ptr));
            return *raw;
        }
        return *static_cast<ComponentPool<T>*>(it->second.get());
    }

    template <typename T>
    ComponentPool<T>* find_pool() {
        auto it = pools_.find(std::type_index(typeid(T)));
        return it == pools_.end() ? nullptr : static_cast<ComponentPool<T>*>(it->second.get());
    }

    template <typename T>
    const ComponentPool<T>* find_pool() const {
        auto it = pools_.find(std::type_index(typeid(T)));
        return it == pools_.end() ? nullptr : static_cast<const ComponentPool<T>*>(it->second.get());
    }

    std::vector<std::uint32_t> generations_;
    std::vector<bool> alive_;
    std::vector<std::uint32_t> free_list_;
    std::unordered_map<std::type_index, std::unique_ptr<IComponentPool>> pools_;
    std::size_t alive_count_ = 0;
};

}  // namespace aznora::ecs
