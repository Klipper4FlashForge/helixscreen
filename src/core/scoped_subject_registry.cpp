// Copyright (C) 2025-2026 356C LLC
// SPDX-License-Identifier: GPL-3.0-or-later

#include "helix/xml/scoped_subject_registry.h"

#include "core/subject.h"
#include "core/subject_name.h"

#include <cstdint>
#include <deque>
#include <utility>

namespace helix::xml {

namespace {
// Per-thread: each thread maintains its own active scope. Tests may spin up
// libhv event loops / WebSocket workers; keeping this thread-local prevents
// cross-thread races if a scoped registration ever escapes the test thread.
thread_local lv_xml_component_scope_t* g_active_scope = nullptr;

/// One subject's hold on one name in one scope. The holds on a name form a chain, newest
/// first, whose head index sits on the interned name (SubjectName::owner_head()), so the
/// near-universal case of one owner costs one record and no lookup structure.
struct Owner {
    helix::SubjectName name; ///< keeps the interned name, and so the chain head, alive
    lv_xml_component_scope_t* scope = nullptr;
    lv_subject_t* subject = nullptr;
    /// subjects_lvgl_generation() at publish: an owner from an earlier LVGL holds a
    /// freed node and is never handed the name back.
    uint32_t generation = 0;
    uint32_t next = 0; ///< index of the next older hold, or of the next free record
};

/// Records by index, counted from 1 so 0 ends a chain. A deque never moves a record and
/// grows by small blocks; dropped records are reused through the free chain.
struct Owners {
    std::deque<Owner> records;
    uint32_t free_head = 0;

    Owner& at(uint32_t index) {
        return records[index - 1];
    }
    uint32_t take() {
        if (free_head != 0) {
            const uint32_t index = free_head;
            free_head = at(index).next;
            return index;
        }
        records.emplace_back();
        return static_cast<uint32_t>(records.size());
    }
    void give_back(uint32_t index) {
        at(index) = Owner{};
        at(index).next = free_head;
        free_head = index;
    }
};

/// Never destroyed: SubjectManager::deinit_all() reaches this from the atexit chain.
Owners& owners() {
    static auto* o = new Owners();
    return *o;
}

/// Removes `subject` from `name`'s owners; returns the newest live owner left that
/// belongs to the running LVGL, or nullptr.
lv_subject_t* drop_owner(const char* name, const lv_subject_t* subject) {
    auto& all = owners();
    // A name no handle holds has no owners: find() never interns.
    const helix::SubjectName key = helix::SubjectName::find(name);
    const uint32_t generation = helix::subjects_lvgl_generation();
    lv_subject_t* successor = nullptr;
    uint32_t newer = 0; // the hold kept just before `index`, 0 at the head
    for (uint32_t index = key.owner_head(); index != 0;) {
        Owner& owner = all.at(index);
        const uint32_t next = owner.next;
        if (owner.scope == g_active_scope &&
            (owner.subject == subject || owner.generation != generation)) {
            if (newer != 0) {
                all.at(newer).next = next;
            } else {
                key.set_owner_head(next);
            }
            all.give_back(index);
        } else {
            // Every owner left is still registered with a live SubjectManager on this LVGL,
            // so its node is allocated; one its owner has reset would only refuse the
            // bindings.
            if (successor == nullptr && owner.scope == g_active_scope &&
                helix::subject_is_live(owner.subject)) {
                successor = owner.subject;
            }
            newer = index;
        }
        index = next;
    }
    return successor;
}
} // namespace

ScopedSubjectRegistryOverride::ScopedSubjectRegistryOverride(lv_xml_component_scope_t* scope)
    : previous_(g_active_scope) {
    g_active_scope = scope;
}

ScopedSubjectRegistryOverride::~ScopedSubjectRegistryOverride() {
    g_active_scope = previous_;
}

lv_result_t register_subject_in_current_scope(const char* name, lv_subject_t* subject) {
    if (name == nullptr || subject == nullptr) {
        return LV_RESULT_INVALID;
    }
    return lv_xml_register_subject(g_active_scope, name, subject);
}

lv_result_t unregister_subject_in_current_scope(const char* name) {
    if (name == nullptr) {
        return LV_RESULT_INVALID;
    }
    // Symmetric with register_subject_in_current_scope(), including its use of
    // the *currently active* scope: an owner that registered under a scope
    // override must also deinit under it, or the name is looked up in the wrong
    // scope and survives. Everything registered at global scope (the common
    // case) round-trips correctly.
    return lv_xml_unregister_subject(g_active_scope, name);
}

lv_result_t unregister_subject_in_current_scope(const char* name, const lv_subject_t* subject) {
    if (name == nullptr || lv_xml_find_subject(g_active_scope, name) != subject) {
        return LV_RESULT_INVALID;
    }
    return lv_xml_unregister_subject(g_active_scope, name);
}

void note_subject_owner(const char* name, lv_subject_t* subject) {
    if (name == nullptr || subject == nullptr) {
        return;
    }
    auto& all = owners();
    helix::SubjectName key(name);
    const uint32_t head = key.owner_head();
    for (uint32_t index = head; index != 0; index = all.at(index).next) {
        if (all.at(index).subject == subject && all.at(index).scope == g_active_scope) {
            return;
        }
    }
    const uint32_t index = all.take();
    key.set_owner_head(index);
    all.at(index) =
        Owner{std::move(key), g_active_scope, subject, helix::subjects_lvgl_generation(), head};
}

void withdraw_owned_subject(const char* name, const lv_subject_t* subject) {
    if (name == nullptr) {
        return;
    }
    lv_subject_t* successor = drop_owner(name, subject);
    if (lv_xml_find_subject(g_active_scope, name) != subject) {
        return;
    }
    lv_xml_unregister_subject(g_active_scope, name);
    if (successor != nullptr) {
        lv_xml_register_subject(g_active_scope, name, successor);
    }
}

void forget_owned_subject(const char* name, const lv_subject_t* subject) {
    if (name != nullptr) {
        (void)drop_owner(name, subject);
    }
}

lv_xml_component_scope_t* current_scope() {
    return g_active_scope;
}

} // namespace helix::xml
