// Copyright (C) 2025-2026 356C LLC
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <algorithm>
#include <cstddef>
#include <cstring>
#include <string>
#include <string_view>

namespace helix {

/**
 * @brief Picks one version's section out of a Keep a Changelog file fed in pieces
 *
 * The section runs from the line after "## [version]" (or "## [vversion]") to the
 * next "## [" line or the end of the file. Holds the section, cut off at
 * @p max_bytes, and never more of the file than one heading's length besides.
 */
class ChangelogSectionReader {
  public:
    ChangelogSectionReader(const std::string& version, size_t max_bytes)
        : heading_("## [" + version + "]"), v_heading_("## [v" + version + "]"),
          max_bytes_(max_bytes) {}

    /// Read the next piece, split anywhere. False once the section is complete:
    /// nothing after it is needed.
    bool feed(const char* data, size_t size) {
        while (size > 0 && !done_) {
            const auto* newline = static_cast<const char*>(std::memchr(data, '\n', size));
            const size_t n = newline ? static_cast<size_t>(newline - data) + 1 : size;
            if (in_section_) {
                take_section(data, n, newline != nullptr);
            } else {
                line_.append(data, std::min(n, v_heading_.size() - line_.size()));
                if (newline) {
                    in_section_ = starts_with(line_, heading_) || starts_with(line_, v_heading_);
                    line_.clear();
                }
            }
            data += n;
            size -= n;
        }
        return !done_;
    }

    /// Start over at the first byte of the file.
    void restart() {
        line_.clear();
        section_.clear();
        line_start_ = 0;
        in_section_ = false;
        done_ = false;
    }

    /// The section read so far without its surrounding blank lines. Empty when the
    /// version has none.
    std::string section() const {
        const size_t first = section_.find_first_not_of("\r\n");
        if (first == std::string::npos) {
            return {};
        }
        return section_.substr(first, section_.find_last_not_of("\r\n") - first + 1);
    }

  private:
    static constexpr std::string_view kAnyHeading = "## [";

    static bool starts_with(std::string_view text, std::string_view prefix) {
        return text.substr(0, prefix.size()) == prefix;
    }

    void take_section(const char* data, size_t n, bool line_ends) {
        section_.append(data, std::min(n, max_bytes_ - section_.size()));
        if (starts_with(std::string_view(section_).substr(line_start_), kAnyHeading)) {
            section_.resize(line_start_);
            done_ = true;
        } else if (section_.size() == max_bytes_) {
            done_ = true;
        } else if (line_ends) {
            line_start_ = section_.size();
        }
    }

    std::string heading_;
    std::string v_heading_;
    size_t max_bytes_;
    /// The start of the line being read, up to a heading's length, before the section.
    std::string line_;
    std::string section_;
    size_t line_start_ = 0;
    bool in_section_ = false;
    bool done_ = false;
};

} // namespace helix
