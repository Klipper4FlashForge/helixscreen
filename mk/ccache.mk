# SPDX-License-Identifier: GPL-3.0-or-later
#
# ccache settings a fresh clone needs, passed in the environment so no config
# file is written (docs/devel/BUILD_SYSTEM.md, "The ccache settings").
#
# ccache's environment beats its config file, so this first reads the effective
# settings and sets only what neither one decides:
#
#   sloppiness  added to whatever is there. pch_defines and time_macros:
#               ccache refuses to cache a compile that uses a precompiled header
#               without them. locale: LANG and LC_* are otherwise in the key, so
#               a build from a script or an editor misses everything the shell
#               compiled (python alone sets LC_CTYPE for what it starts). They
#               change the language of a warning, never the object.
#   base_dir    this tree, when unset: absolute paths into it stop being part of
#               the key, so another clone or worktree can reuse the entry.
#   hash_dir    off, when unset: -g would otherwise put the working directory in
#               the key. Like base_dir, native builds only: a cross build always
#               compiles at /src inside its container.
#
# Not set, on purpose: depend_mode, because it learns the headers from -MMD,
# which omits every -isystem one, so an upgraded system library would still hit;
# and hard_link, because a cached object would share its inode with the build's:
# a strip or a compiler writing in place corrupts the cache entry, and a new
# mtime in one tree moves it in every other.
#
# One `ccache -p` answers all three. The exported marker spares the makes this
# one starts even that.
ifneq ($(CCACHE),)
ifndef HELIX_CCACHE_SET
export HELIX_CCACHE_SET := 1

# "(source) key = value" lines become: sloppy:<list> [base-unset] [hash-unset]
CCACHE_STATE := $(shell $(CCACHE) -p 2>/dev/null | awk ' \
	/ sloppiness = / { sub(/^.* = */, ""); gsub(/[ \t]/, ""); print "sloppy:" $$0 } \
	/^\(default\) base_dir =/ { print "base-unset" } \
	/^\(default\) hash_dir =/ { print "hash-unset" }')

ccache_comma := ,
ccache_space := $(subst ,, )
# No sloppiness line means `ccache -p` failed: set nothing over an unread config.
ifneq ($(filter sloppy:%,$(CCACHE_STATE)),)
CCACHE_SLOPPY_NOW := $(subst $(ccache_comma), ,$(patsubst sloppy:%,%,$(filter sloppy:%,$(CCACHE_STATE))))
CCACHE_SLOPPY_ADD := $(filter-out $(CCACHE_SLOPPY_NOW),pch_defines time_macros locale)
ifneq ($(CCACHE_SLOPPY_ADD),)
export CCACHE_SLOPPINESS := $(subst $(ccache_space),$(ccache_comma),$(strip $(CCACHE_SLOPPY_NOW) $(CCACHE_SLOPPY_ADD)))
endif
endif

ifeq ($(PLATFORM_TARGET),native)
ifneq ($(filter base-unset,$(CCACHE_STATE)),)
export CCACHE_BASEDIR := $(CURDIR)
endif
ifneq ($(filter hash-unset,$(CCACHE_STATE)),)
export CCACHE_NOHASHDIR := 1
endif
endif

endif
endif
