// Copyright (C) 2025-2026 356C LLC
// SPDX-License-Identifier: GPL-3.0-or-later

#include "core/subject_name.h"

#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <vector>

namespace helix {

/// One interned name: its pool chain link, a count of the handles on it, and its
/// NUL-terminated text stored right after the header in the same allocation. Allocated
/// once at its exact size and never moved.
struct SubjectName::Node {
    Node* next; ///< next node in the same pool bucket
    std::uint32_t refs;
    std::uint32_t hash;
    std::uint32_t length;
    std::uint32_t owner_head;
    void* debug_subject;

    char* text() noexcept {
        return reinterpret_cast<char*>(this + 1);
    }
    std::string_view view() noexcept {
        return std::string_view(text(), length);
    }
};

namespace {

/// A chained hash set threaded through the nodes themselves: a name costs its node and
/// a share of the bucket array, with no container node beside it.
struct Pool {
    std::mutex mutex;
    std::vector<SubjectName::Node*> buckets = std::vector<SubjectName::Node*>(kInitialBuckets);
    std::size_t count = 0;

    static constexpr std::size_t kInitialBuckets = 256; ///< a power of two, as every size is
    static constexpr std::size_t kMaxLoad = 2;          ///< mean chain length that grows it

    static std::uint32_t hash_of(std::string_view name) noexcept {
        return static_cast<std::uint32_t>(std::hash<std::string_view>()(name));
    }
    SubjectName::Node*& bucket(std::uint32_t hash) noexcept {
        return buckets[hash & (buckets.size() - 1)];
    }
    SubjectName::Node* find(std::string_view name, std::uint32_t hash) noexcept {
        SubjectName::Node* node = bucket(hash);
        while (node != nullptr && (node->hash != hash || node->view() != name)) {
            node = node->next;
        }
        return node;
    }
    void insert(SubjectName::Node* node) {
        if (count >= buckets.size() * kMaxLoad) {
            grow();
        }
        SubjectName::Node*& head = bucket(node->hash);
        node->next = head;
        head = node;
        ++count;
    }
    void erase(SubjectName::Node* node) noexcept {
        SubjectName::Node** link = &bucket(node->hash);
        while (*link != node) {
            link = &(*link)->next;
        }
        *link = node->next;
        --count;
    }

  private:
    void grow() {
        std::vector<SubjectName::Node*> old(buckets.size() * 2);
        old.swap(buckets);
        for (SubjectName::Node* node : old) {
            while (node != nullptr) {
                SubjectName::Node* next = node->next;
                SubjectName::Node*& head = bucket(node->hash);
                node->next = head;
                head = node;
                node = next;
            }
        }
    }
};

/// Never destroyed: handles held by statics are released from the atexit chain.
Pool& pool() {
    static auto* p = new Pool();
    return *p;
}

SubjectName::Node* make_node(std::string_view name, std::uint32_t hash) {
    auto* node =
        static_cast<SubjectName::Node*>(std::malloc(sizeof(SubjectName::Node) + name.size() + 1));
    if (node == nullptr) {
        std::abort();
    }
    node->next = nullptr;
    node->refs = 1;
    node->hash = hash;
    node->length = static_cast<std::uint32_t>(name.size());
    node->owner_head = 0;
    node->debug_subject = nullptr;
    std::memcpy(node->text(), name.data(), name.size());
    node->text()[name.size()] = '\0';
    return node;
}

} // namespace

SubjectName::SubjectName(std::string_view name) {
    auto& p = pool();
    const std::uint32_t hash = Pool::hash_of(name);
    std::lock_guard<std::mutex> lock(p.mutex);
    node_ = p.find(name, hash);
    if (node_ != nullptr) {
        ++node_->refs;
        return;
    }
    node_ = make_node(name, hash);
    p.insert(node_);
}

SubjectName::SubjectName(const char* name) : SubjectName() {
    if (name != nullptr) {
        *this = SubjectName(std::string_view(name));
    }
}

SubjectName SubjectName::find(std::string_view name) {
    auto& p = pool();
    const std::uint32_t hash = Pool::hash_of(name);
    std::lock_guard<std::mutex> lock(p.mutex);
    Node* node = p.find(name, hash);
    if (node != nullptr) {
        ++node->refs;
    }
    return SubjectName(node);
}

SubjectName::SubjectName(const SubjectName& other) noexcept : node_(other.node_) {
    if (node_ != nullptr) {
        std::lock_guard<std::mutex> lock(pool().mutex);
        ++node_->refs;
    }
}

SubjectName& SubjectName::operator=(const SubjectName& other) noexcept {
    if (node_ != other.node_) {
        SubjectName copy(other);
        release();
        node_ = copy.node_;
        copy.node_ = nullptr;
    }
    return *this;
}

SubjectName& SubjectName::operator=(SubjectName&& other) noexcept {
    if (this != &other) {
        release();
        node_ = other.node_;
        other.node_ = nullptr;
    }
    return *this;
}

SubjectName::~SubjectName() {
    release();
}

void SubjectName::release() noexcept {
    if (node_ == nullptr) {
        return;
    }
    Node* node = node_;
    node_ = nullptr;
    auto& p = pool();
    std::lock_guard<std::mutex> lock(p.mutex);
    // The count drops under the same lock find() takes, so a node at zero is
    // never handed out again between the decrement and the erase.
    if (--node->refs == 0) {
        p.erase(node);
        std::free(node);
    }
}

const char* SubjectName::c_str() const noexcept {
    return node_ != nullptr ? node_->text() : "";
}

std::string_view SubjectName::view() const noexcept {
    return node_ != nullptr ? node_->view() : std::string_view();
}

std::uint32_t SubjectName::owner_head() const noexcept {
    return node_ != nullptr ? node_->owner_head : 0;
}

void SubjectName::set_owner_head(std::uint32_t head) const noexcept {
    if (node_ != nullptr) {
        node_->owner_head = head;
    }
}

void* SubjectName::debug_subject() const noexcept {
    return node_ != nullptr ? node_->debug_subject : nullptr;
}

void SubjectName::set_debug_subject(void* subject) const noexcept {
    if (node_ != nullptr) {
        node_->debug_subject = subject;
    }
}

std::size_t SubjectName::pool_size() {
    auto& p = pool();
    std::lock_guard<std::mutex> lock(p.mutex);
    return p.count;
}

} // namespace helix
