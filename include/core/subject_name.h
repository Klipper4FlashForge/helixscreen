// Copyright (C) 2025-2026 356C LLC
// SPDX-License-Identifier: GPL-3.0-or-later

/**
 * @file subject_name.h
 * @brief Interned, reference-counted subject names
 *
 * A subject's XML name is held by several bookkeeping structures at once (the
 * SubjectManager that owns it, the XML scope owner list and
 * SubjectDebugRegistry). SubjectName lets them share one heap copy per distinct
 * name: a pointer-sized handle onto a pooled node, freed when the last handle
 * goes, so per-instance names (next_instance_prefix()) do not accumulate.
 *
 * Handles compare by identity: two handles to the same text share a node, so
 * handle-to-handle equality never touches the characters; the
 * std::string_view overloads compare the text itself. Safe on any thread (the
 * pool takes a mutex), and during static destruction (the pool is never
 * destroyed).
 */

#pragma once

#include <cstddef>
#include <cstdint>
#include <string_view>

namespace helix {

class SubjectName {
  public:
    struct Node;

    /// No name: c_str() is "" and empty() is true.
    SubjectName() noexcept = default;
    /// Interns @p name, sharing the node of any live handle with the same text.
    explicit SubjectName(std::string_view name);
    /// Interns @p name; null gives the no-name handle.
    explicit SubjectName(const char* name);

    /// The live handle for @p name, or the no-name handle when no holder has
    /// that text. Never allocates.
    static SubjectName find(std::string_view name);

    SubjectName(const SubjectName& other) noexcept;
    SubjectName(SubjectName&& other) noexcept : node_(other.node_) {
        other.node_ = nullptr;
    }
    SubjectName& operator=(const SubjectName& other) noexcept;
    SubjectName& operator=(SubjectName&& other) noexcept;
    ~SubjectName();

    /// NUL-terminated text, valid while this handle (or any copy) lives.
    const char* c_str() const noexcept;
    std::string_view view() const noexcept;
    bool empty() const noexcept {
        return view().empty();
    }

    friend bool operator==(const SubjectName& a, const SubjectName& b) noexcept {
        return a.node_ == b.node_;
    }
    friend bool operator!=(const SubjectName& a, const SubjectName& b) noexcept {
        return a.node_ != b.node_;
    }
    friend bool operator==(const SubjectName& a, std::string_view text) noexcept {
        return a.view() == text;
    }
    friend bool operator!=(const SubjectName& a, std::string_view text) noexcept {
        return a.view() != text;
    }

    /// @name Side data on the interned name
    /// Shared by all its handles, zero until set and gone with the last of them. Each word
    /// has one user, which would otherwise keep a map keyed by name, and that user's rules
    /// guard it; the no-name handle reads zero and stores nothing.
    /// @{
    /// Head of the owner chain scoped_subject_registry.cpp keeps per name. Main thread only.
    std::uint32_t owner_head() const noexcept;
    void set_owner_head(std::uint32_t head) const noexcept;
    /// The subject SubjectDebugRegistry last registered under the name. Under its mutex only.
    void* debug_subject() const noexcept;
    void set_debug_subject(void* subject) const noexcept;
    /// @}

    /// Distinct names currently interned (diagnostics and tests).
    static std::size_t pool_size();

  private:
    explicit SubjectName(Node* node) noexcept : node_(node) {}
    void release() noexcept;

    Node* node_ = nullptr;
};

} // namespace helix
