// Copyright (C) 2025-2026 356C LLC
// SPDX-License-Identifier: GPL-3.0-or-later

#include "json_utils.h"

#include <cctype>
#include <cmath>
#include <cstdint>
#include <limits>
#include <string>
#include <utility>
#include <vector>

namespace helix::json_util {

std::string safe_dump(const nlohmann::json& j, int indent) {
    return j.dump(indent, ' ', false, nlohmann::json::error_handler_t::replace);
}

namespace detail {

bool to_i64(const nlohmann::json& v, std::int64_t& out) {
    if (v.is_number_unsigned()) {
        const std::uint64_t u = v.get<std::uint64_t>();
        if (u > static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max())) {
            return false;
        }
        out = static_cast<std::int64_t>(u);
        return true;
    }
    if (v.is_number_integer()) {
        out = v.get<std::int64_t>();
        return true;
    }
    if (v.is_number_float()) {
        const double d = v.get<double>();
        // -2^63 is exactly representable as a double; 2^63 is too, hence the
        // asymmetric comparison (values >= 2^63 do not fit).
        if (!std::isfinite(d) || d < -9223372036854775808.0 || d >= 9223372036854775808.0) {
            return false;
        }
        out = static_cast<std::int64_t>(d);
        return true;
    }
    if (v.is_string()) {
        const auto parsed = text_io::parse_leading<long long>(v.get_ref<const std::string&>());
        if (!parsed) {
            return false;
        }
        out = *parsed;
        return true;
    }
    return false;
}

bool to_u64(const nlohmann::json& v, std::uint64_t& out) {
    if (v.is_number_unsigned()) {
        out = v.get<std::uint64_t>();
        return true;
    }
    if (v.is_number_integer()) {
        const std::int64_t i = v.get<std::int64_t>();
        if (i < 0) {
            return false;
        }
        out = static_cast<std::uint64_t>(i);
        return true;
    }
    if (v.is_number_float()) {
        const double d = v.get<double>();
        // 2^64 is exactly representable as a double; values >= it do not fit.
        if (!std::isfinite(d) || d < 0.0 || d >= 18446744073709551616.0) {
            return false;
        }
        out = static_cast<std::uint64_t>(d);
        return true;
    }
    if (v.is_string()) {
        const std::string& s = v.get_ref<const std::string&>();
        // strtoull silently WRAPS a negative literal ("-1" -> 2^64-1), so
        // reject a sign explicitly before parsing.
        for (char c : s) {
            if (std::isspace(static_cast<unsigned char>(c))) {
                continue;
            }
            if (c == '-') {
                return false;
            }
            break;
        }
        const auto parsed = text_io::parse_leading<unsigned long long>(s);
        if (!parsed) {
            return false;
        }
        out = *parsed;
        return true;
    }
    return false;
}

} // namespace detail

std::string as_string(const nlohmann::json& v, const std::string& def, bool accept_number) {
    if (v.is_string()) {
        return v.get<std::string>();
    }
    if (accept_number && v.is_number_integer()) {
        return std::to_string(v.get<long long>());
    }
    return def;
}

bool as_bool(const nlohmann::json& v, bool def) {
    if (v.is_boolean()) {
        return v.get<bool>();
    }
    if (v.is_number()) {
        const double d = v.get<double>();
        if (!std::isfinite(d)) {
            return def;
        }
        return d != 0.0;
    }
    if (v.is_string()) {
        std::string s = v.get<std::string>();
        for (char& c : s) {
            c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        }
        if (s == "true" || s == "1" || s == "yes" || s == "on") {
            return true;
        }
        if (s == "false" || s == "0" || s == "no" || s == "off") {
            return false;
        }
        return def;
    }
    return def;
}

// noinline: under LTO the call sites are in other partitions, and inlining the
// loop back into each of them would rebuild the per-site code this replaces.
[[gnu::noinline]] nlohmann::json string_array(std::initializer_list<const char*> items) {
    nlohmann::json::array_t arr;
    arr.reserve(items.size());
    for (const char* item : items) {
        arr.emplace_back(item);
    }
    return nlohmann::json(std::move(arr));
}

[[gnu::noinline]] nlohmann::json string_array(const std::vector<std::string>& items) {
    nlohmann::json::array_t arr;
    arr.reserve(items.size());
    for (const std::string& item : items) {
        arr.emplace_back(item);
    }
    return nlohmann::json(std::move(arr));
}

// noinline: see string_array. Both forms share one lookup so the tree walk is
// instantiated once for const and mutable callers.
[[gnu::noinline]] const nlohmann::json* find_member(const nlohmann::json& j, detail::KeyRef key) {
    if (!j.is_object()) {
        return nullptr;
    }
    const auto it = j.find(key.c_str);
    return it == j.end() ? nullptr : &*it;
}

[[gnu::noinline]] nlohmann::json* find_member(nlohmann::json& j, detail::KeyRef key) {
    return const_cast<nlohmann::json*>(find_member(std::as_const(j), key));
}

// noinline for the same reason as string_array: the walk must stay one copy.
[[gnu::noinline]] void
for_each_member(const nlohmann::json& j,
                detail::FunctionRef<void(const std::string&, const nlohmann::json&)> fn) {
    if (!j.is_object()) {
        return;
    }
    for (auto it = j.begin(); it != j.end(); ++it) {
        fn(it.key(), it.value());
    }
}

[[gnu::noinline]] void for_each_element(const nlohmann::json& j,
                                        detail::FunctionRef<void(const nlohmann::json&)> fn) {
    if (!j.is_array()) {
        return;
    }
    for (auto it = j.begin(); it != j.end(); ++it) {
        fn(*it);
    }
}

[[gnu::noinline]] bool any_element(const nlohmann::json& j,
                                   detail::FunctionRef<bool(const nlohmann::json&)> pred) {
    if (!j.is_array()) {
        return false;
    }
    for (auto it = j.begin(); it != j.end(); ++it) {
        if (pred(*it)) {
            return true;
        }
    }
    return false;
}

[[gnu::noinline]] bool
any_member(const nlohmann::json& j,
           detail::FunctionRef<bool(const std::string&, const nlohmann::json&)> pred) {
    if (!j.is_object()) {
        return false;
    }
    for (auto it = j.begin(); it != j.end(); ++it) {
        if (pred(it.key(), it.value())) {
            return true;
        }
    }
    return false;
}

// The mutable forms reuse the const walks, as find_member does, so each walk is one copy.
[[gnu::noinline]] void
for_each_member(nlohmann::json& j,
                detail::FunctionRef<void(const std::string&, nlohmann::json&)> fn) {
    for_each_member(std::as_const(j), [&](const std::string& key, const nlohmann::json& value) {
        fn(key, const_cast<nlohmann::json&>(value));
    });
}

[[gnu::noinline]] void for_each_element(nlohmann::json& j,
                                        detail::FunctionRef<void(nlohmann::json&)> fn) {
    for_each_element(std::as_const(j), [&](const nlohmann::json& element) {
        fn(const_cast<nlohmann::json&>(element));
    });
}

[[gnu::noinline]] nlohmann::json null_object(std::initializer_list<const char*> names) {
    nlohmann::json obj = nlohmann::json::object();
    for (const char* name : names) {
        obj[name] = nullptr;
    }
    return obj;
}

[[gnu::noinline]] nlohmann::json null_object(const std::vector<std::string>& names) {
    nlohmann::json obj = nlohmann::json::object();
    for (const std::string& name : names) {
        obj[name] = nullptr;
    }
    return obj;
}

[[gnu::noinline]] nlohmann::json objects_params(nlohmann::json objects) {
    nlohmann::json params = nlohmann::json::object();
    params["objects"] = std::move(objects);
    return params;
}

[[gnu::noinline]] nlohmann::json configfile_params(std::initializer_list<const char*> fields) {
    nlohmann::json objects = nlohmann::json::object();
    objects["configfile"] = string_array(fields);
    return objects_params(std::move(objects));
}

ObjectBuilder::ObjectBuilder() : object_(nlohmann::json::object()) {}
ObjectBuilder::~ObjectBuilder() = default;

ObjectBuilder& ObjectBuilder::add(const char* key, const char* value) {
    if (value == nullptr) {
        object_[key] = nullptr;
    } else {
        object_[key] = value;
    }
    return *this;
}

ObjectBuilder& ObjectBuilder::add(const char* key, std::nullptr_t) {
    object_[key] = nullptr;
    return *this;
}

ObjectBuilder& ObjectBuilder::add(const char* key, const std::string& value) {
    object_[key] = value;
    return *this;
}

ObjectBuilder& ObjectBuilder::add(const char* key, bool value) {
    object_[key] = value;
    return *this;
}

ObjectBuilder& ObjectBuilder::add(const char* key, int value) {
    object_[key] = value;
    return *this;
}

ObjectBuilder& ObjectBuilder::add(const char* key, long value) {
    object_[key] = value;
    return *this;
}

ObjectBuilder& ObjectBuilder::add(const char* key, long long value) {
    object_[key] = value;
    return *this;
}

ObjectBuilder& ObjectBuilder::add(const char* key, double value) {
    object_[key] = value;
    return *this;
}

ObjectBuilder& ObjectBuilder::add(const char* key, nlohmann::json value) {
    object_[key] = std::move(value);
    return *this;
}

ObjectBuilder& ObjectBuilder::add_strings(const char* key, const std::vector<std::string>& values) {
    nlohmann::json::array_t arr;
    arr.reserve(values.size());
    for (const std::string& v : values) {
        arr.emplace_back(v);
    }
    object_[key] = nlohmann::json(std::move(arr));
    return *this;
}

nlohmann::json ObjectBuilder::build() {
    nlohmann::json out = std::move(object_);
    object_ = nlohmann::json::object();
    return out;
}

} // namespace helix::json_util
