# For the Makefile of a project which uses mcl.
# mcl/Makefile builds libmcl.a, so the project does not have to know how it is built
# (the objects, asm/LLVM/MSM, ...), and libmcl.a is rebuilt when a source of mcl is updated.
# usage:
#   MCL_DIR=../mcl
#   include $(MCL_DIR)/common.mk
#   MCL_BUILD_DIR=obj/mcl
#   MCL_MAKE_OPT=MCL_FP_BIT=256 MCL_FR_BIT=256
#   include $(MCL_DIR)/use_mcl.mk
#   obj/%.o: %.cpp $(MCL_DEFS)
#   	$(CXX) -c $< -o $@ $(CFLAGS) `cat $(MCL_DEFS)`
#   bin/%.exe: obj/%.o $(MCL_LIB)
#   	$(CXX) $< -o $@ $(MCL_LIB) $(LDFLAGS)
# input:
#   MCL_DIR: the directory of mcl
#   MCL_BUILD_DIR: the directory where libmcl.a and its objects are built (default: lib/ and obj/ of mcl)
#     Give a directory to each configuration (MCL_FP_BIT, ARCH, ...) because the names of the objects do not depend on it.
#   MCL_MAKE_OPT: the variables passed to mcl/Makefile
#   MCL_DEFS: the file to save the -D options with which libmcl.a is built
#     (default: $(MCL_BUILD_DIR)/defs.txt, not made if neither MCL_DEFS nor MCL_BUILD_DIR is given)
#   MCL_DEFS_EXCLUDE: the patterns of the options which are not saved in $(MCL_DEFS) (e.g. -DMCL_FP_BIT=%)
# output:
#   MCL_LIB: the path of libmcl.a
#   MCL_MAKE: the command to call mcl/Makefile
#   the rules of $(MCL_LIB) and $(MCL_DEFS)
ifeq ($(MCL_BUILD_DIR),)
  MCL_LIB=$(MCL_DIR)/lib/libmcl.a
  MCL_LIB_TARGET=lib/libmcl.a
  MCL_MAKE_DIR_OPT=LIB_DIR=lib OBJ_DIR=obj
else
  # mcl/Makefile runs in $(MCL_DIR), then it needs the absolute path
  MCL_BUILD_DIR_ABS:=$(abspath $(MCL_BUILD_DIR))
  MCL_LIB=$(MCL_BUILD_DIR)/libmcl.a
  MCL_LIB_TARGET=$(MCL_BUILD_DIR_ABS)/libmcl.a
  MCL_MAKE_DIR_OPT=LIB_DIR=$(MCL_BUILD_DIR_ABS) OBJ_DIR=$(MCL_BUILD_DIR_ABS)
  MCL_DEFS?=$(MCL_BUILD_DIR)/defs.txt
endif
# LIB_DIR and OBJ_DIR are always given so that those of the caller are not passed to mcl/Makefile.
MCL_MAKE=$(MAKE) -C $(MCL_DIR) $(MCL_MAKE_DIR_OPT) $(MCL_MAKE_OPT)

# the rules of this file do not become the default goal of the caller
MCL_SAVED_DEFAULT_GOAL:=$(.DEFAULT_GOAL)

# always ask mcl/Makefile whether libmcl.a is up to date
$(MCL_LIB): FORCE
	@mkdir -p $(dir $@)
	+$(MCL_MAKE) $(MCL_LIB_TARGET)

ifneq ($(MCL_DEFS),)
# The sources which include the headers of mcl must be compiled with the same -D options as libmcl.a
# because the layout of the classes of mcl depends on them.
# This file is updated only when the options change.
$(MCL_DEFS): FORCE
	@mkdir -p $(dir $@)
	+@$(MCL_MAKE) -s --no-print-directory print_defs MCL_DEFS_EXCLUDE='$(MCL_DEFS_EXCLUDE)' > $@.tmp
	@cmp -s $@.tmp $@ || cp $@.tmp $@
	@$(RM) $@.tmp
endif

# FORCE must be phony: if the caller has `.SECONDARY:` (all the targets are secondary),
# a prerequisite which does not exist does not remake its targets, and libmcl.a is never updated.
.PHONY: FORCE
FORCE:

.DEFAULT_GOAL:=$(MCL_SAVED_DEFAULT_GOAL)
