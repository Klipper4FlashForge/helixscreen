# SPDX-License-Identifier: GPL-3.0-or-later
#
# Precompiled headers for the native clang build
#
# Every app and test C++ source force-includes include/lvgl_pch.h
# ($(FORCED_INCLUDE)), and most go on to parse spdlog, nlohmann json or Catch2.
# Here clang parses those once: include/native_pch.h for src/ and
# tests/native_test_pch.h for tests/, each compiled with its objects' own flags.
#
#   make PCH=0      compile every source from its headers alone
#
# On for PLATFORM_TARGET=native with a clang that has the flags below. gcc, cross,
# yocto and the packaged x86 builds never load a PCH, so a source that forgot an
# include a PCH happens to supply still fails there, under PCH=0, and in
# scripts/syntax_check.py and the clang gate.
#
# The PCH reaches a compile only through its recipe ($(PCH_USE), which adds
# -include-pch). $(FORCED_INCLUDE) stays on the line and costs nothing: the PCH has
# seen that file and #pragma once skips it. So a .ccj fragment and
# print-compile-command describe the plain command, which any tool can replay with
# no PCH on disk.
PCH ?= 1

PCH_ENABLED :=
ifeq ($(PCH)-$(PLATFORM_TARGET)-$(CROSS_COMPILE),1-native-)
    PCH_ENABLED := $(shell $(cxx_bare) -fpch-instantiate-templates -x c++ -fsyntax-only /dev/null 2>/dev/null && echo yes)
endif

ifeq ($(PCH_ENABLED),yes)

PCH_DIR := $(OBJ_DIR)/pch
APP_PCH := $(PCH_DIR)/native_pch.pch
TEST_PCH := $(PCH_DIR)/native_test_pch.pch

# The flags each PCH is built with, fixed here so that they do not follow
# whichever target happens to ask for the PCH first ($(TEST_BIN) hands its
# target-specific CXXFLAGS to everything below it).
APP_PCH_CXXFLAGS := $(CXXFLAGS)
TEST_PCH_CXXFLAGS := $(CXXFLAGS) $(TEST_BIN_CXXFLAGS) $(TEST_DBG_FLAGS)

# -fpch-instantiate-templates: instantiate in the PCH what its own headers use,
#   once, instead of in every source.
# -fno-pch-timestamp: leave header mtimes out, so an identical rebuild is the same
#   bytes and a checkout that only moves mtimes does not make clang refuse it.
PCH_FLAGS := -fpch-instantiate-templates -Xclang -fno-pch-timestamp
APP_PCH_COMPILE := $(CXX) $(APP_PCH_CXXFLAGS) $(PCH_FLAGS) $(INCLUDES) $(LV_CONF)
TEST_PCH_COMPILE := $(CXX) $(TEST_PCH_CXXFLAGS) $(PCH_FLAGS) -I$(TEST_DIR) $(INCLUDES) $(LV_CONF)

# A PCH records absolute paths, so one copied from another tree (setup-worktree.sh
# clones build/obj) must not be used here: the stamp names this tree.
PCH_STAMP := $(PCH_DIR)/.pch-flags
PCH_STAMP_TEXT := $(CURDIR) $(APP_PCH_COMPILE) $(TEST_PCH_COMPILE)
$(eval $(call write_flags_stamp,$(PCH_STAMP),PCH_STAMP_TEXT))

# $(call pch_same,A,B): non-empty when the two flag strings are the same words.
pch_same = $(findstring |$(strip $(1))|,|$(strip $(2))|)

# clang takes a -D its PCH was not built with without a word, and the headers in
# the PCH then keep the old value. So a compile loads the PCH only when its flags
# are the PCH's, and a target-specific CXXFLAGS (LFS_OBJS) turns it off for that
# object. The one difference allowed is $(TEST_BIN_CXXFLAGS), which app objects
# carry when the test binary is what builds them, and only while $(CXXFLAGS) holds
# every one of those flags already (mk/cross.mk passes each gate), so that they say
# nothing new.
APP_PCH_CXXFLAGS_TEST := $(if $(filter-out $(CXXFLAGS),$(TEST_BIN_CXXFLAGS)),,$(CXXFLAGS) $(TEST_BIN_CXXFLAGS))
app_pch_fits = $(or $(call pch_same,$(CXXFLAGS),$(APP_PCH_CXXFLAGS)),$(call pch_same,$(CXXFLAGS),$(APP_PCH_CXXFLAGS_TEST)))
test_pch_fits = $(call pch_same,$(CXXFLAGS) $(TEST_DBG_FLAGS),$(TEST_PCH_CXXFLAGS))

# The objects that wait for a PCH and may load it. An object compiled by the same
# pattern rule but missing here compiles without one.
#
# The PCH is order-only: a rebuilt PCH alone rebuilds nothing. What an object
# depends on is in its .d, where clang lists the project headers it took from the
# PCH as well; third-party headers are left out there, PCH or not, and
# $(ABI_STAMP) and $(PATCHES_STAMP) cover those that matter.
APP_PCH_OBJS := $(filter-out $(LFS_OBJS),$(sort $(APP_OBJS) $(filter-out $(APP_C_OBJS),$(TEST_APP_OBJS))))
TEST_PCH_OBJS := $(UI_TEST_UTILS_OBJ) $(LVGL_TEST_FIXTURE_OBJ) $(HELIX_TEST_FIXTURE_OBJ) $(TEST_FIXTURES_OBJ) \
	$(LVGL_UI_TEST_FIXTURE_OBJ) $(TEST_OBJS) $(TEST_APP_OBJS_EXTRA) $(MOCK_OBJS)
$(APP_PCH_OBJS): | $(APP_PCH)
$(TEST_PCH_OBJS): | $(TEST_PCH)
$(APP_PCH_OBJS): private PCH_USE = $(if $(app_pch_fits),-include-pch $(APP_PCH))
$(TEST_PCH_OBJS): private PCH_USE = $(if $(test_pch_fits),-include-pch $(TEST_PCH))

# clang writes the headers an object took from the PCH into its .d by absolute
# path. Cut back to this tree, they read the same as without a PCH, and objects
# cloned into a worktree depend on that worktree's headers.
# Shell builtins only: it runs once per object, and a process or two here costs
# about as much as a ccache hit. (read fails at the end of the file, having read it.)
pch-fix-depfile = $(if $(PCH_USE),{ IFS= read -r -d '' DEPS < $(@:.o=.d) || [ -n "$$DEPS" ]; } && printf '%s' "$${DEPS//'$(CURDIR)/'/}" > $(@:.o=.d),:)

# $(call build-pch,<compile command>): build $@ from $<.
#
# ccache stays out: it would answer one tree with the PCH of another, absolute
# paths and all. For the objects compiled with it, ccache hashes $@.sum in place of
# the PCH (CCACHE_PCH_EXTSUM), and the .sum is the PCH's preprocessed text, macros
# included, with this tree's relative paths. Two trees with the same headers then
# share objects although their PCH files differ.
#
# -MD, not $(DEPFLAGS)'s -MMD: clang refuses a PCH after a system header under it
# changes size, so a libstdc++ or spdlog upgrade has to rebuild it. PWD is set
# because clang records the paths under it, and a shell started through a symlink
# would give another name for $(CURDIR). mk/rules.mk includes the .d with the
# objects' own.
define build-pch
	$(Q)mkdir -p $(PCH_DIR)
	$(ECHO) "$(BLUE)[PCH]$(RESET) $<"
	$(Q)export CCACHE_DISABLE=1 PWD='$(CURDIR)'; rm -f $@.sum; \
	$(1) -x c++-header -MD -MP -MT $@ -MF $(@:.pch=.d) $< -o $@.tmp && \
	set -o pipefail && $(1) -x c++-header -E -dD $< | git hash-object --stdin > $@.sum && \
	mv -f $@.tmp $@ || { \
		echo "$(RED)$(BOLD)✗ Precompiling failed:$(RESET) $< (make PCH=0 builds without it)"; \
		exit 1; \
	}
endef
export CCACHE_PCH_EXTSUM := true

$(APP_PCH): $(INC_DIR)/native_pch.h lv_conf.h $(LIBHV_LIB) $(LIBHV_JSON_HEADER) $(PATCHES_STAMP) $(ABI_STAMP) $(FLAGS_STAMP) $(PCH_STAMP) | $(PATCH_MARKER_STAMP)
	$(call build-pch,$(APP_PCH_COMPILE))

$(TEST_PCH): $(TEST_DIR)/native_test_pch.h lv_conf.h $(LIBHV_LIB) $(LIBHV_JSON_HEADER) $(PATCHES_STAMP) $(ABI_STAMP) $(FLAGS_STAMP) $(PCH_STAMP) | $(PATCH_MARKER_STAMP)
	$(call build-pch,$(TEST_PCH_COMPILE))

else
pch-fix-depfile = :
endif
