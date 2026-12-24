# GordonOS fork modification (see NOTICE).
# Stripped library Makefile: gos target (none runtime sources) plus the
# test-only targets used by the upstream regression suite.
# ---- Display info during parsing phase ----
SILENT:=$(findstring s,$(word 1, $(MAKEFLAGS)))
ifneq ($(SILENT),s)
    $(info Using Makefile: $(realpath $(firstword $(MAKEFILE_LIST))) $(MAKECMDGOALS))
endif

ifneq ($(shell echo),)
  CMD_EXE = 1
endif

ifeq ($(SILENT),s)
  QUIET = 1
endif

ifdef QUIET
    .SILENT:
    PQ = "QUIET=1"
    PD = --no-print-directory
endif

TARGETS = gos

TARGETTEST = none     \
             sim6502  \
             sim65c02

OUTPUTDIRS := lib                                                                             \
              asminc                                                                          \
              cfg                                                                             \
              include                                                                         \
              $(subst ../,,$(filter-out $(wildcard ../include/*.*),$(wildcard ../include/*)))

.PHONY: all mostlyclean clean install zip lib libtest $(TARGETS) $(TARGETTEST)

.SUFFIXES:

ifdef CMD_EXE
  DIRLIST = $(strip $(foreach dir,$1,$(wildcard $(dir))))
  MKDIR = mkdir $(subst /,\,$1)
  RMDIR = $(if $(DIRLIST),rmdir /s /q $(DIRLIST))
else
  MKDIR = mkdir -p $1
  RMDIR = $(RM) -r $1
endif

# Every target requires its individual vpath setting but the vpath directive
# acts globally. Therefore each target is built in a separate make instance.

ifeq ($(words $(MAKECMDGOALS)),1)
  ifeq ($(MAKECMDGOALS),$(filter $(MAKECMDGOALS),$(TARGETS) $(TARGETTEST)))
    TARGET = $(MAKECMDGOALS)
  endif
endif

ifndef TARGET

datadir = $(PREFIX)/share/cc65

all lib: $(TARGETS)

libtest: $(TARGETTEST)

mostlyclean:
	$(call RMDIR,../libwrk)

clean:
	$(call RMDIR,../libwrk ../lib ../target)

ifdef CMD_EXE

install:

else # CMD_EXE

INSTALL = install

define INSTALL_recipe

$(INSTALL) -d $(DESTDIR)$(datadir)/$(dir)
$(INSTALL) -m0644 ../$(dir)/*.* $(DESTDIR)$(datadir)/$(dir)

endef # INSTALL_recipe

install:
	$(foreach dir,$(OUTPUTDIRS),$(INSTALL_recipe))

endif # CMD_EXE

define ZIP_recipe

@cd .. && zip cc65 $(dir)/*.*

endef # ZIP_recipe

zip:
	$(foreach dir,$(OUTPUTDIRS),$(ZIP_recipe))

$(TARGETS) $(TARGETTEST): | ../lib
	@$(MAKE) $(PD) $@ $(PQ)

# ../lib must be created globally before doing lib targets in parallel
../lib:
	@$(call MKDIR,$@)

else # TARGET

CA65FLAGS = -g
CC65FLAGS = -g -Or -W error

ifeq ($(TARGET),gos)
  SRCDIR = gos
  # GordonOS owns its target runtime: exclude cc65 target-driver modules
  # (conio/dbg/em/joystick/mouse/serial/tgi, now removed from this fork).
  SRCDIRS = $(SRCDIR) common runtime zlib
else ifeq ($(TARGET),sim65c02)
  SRCDIR = sim6502
  SRCDIRS = $(SRCDIR) common conio runtime zlib
else
  SRCDIR = $(TARGET)
  SRCDIRS = $(SRCDIR) common conio runtime zlib
endif

vpath %.s $(SRCDIRS)
vpath %.c $(SRCDIRS)

OBJS := $(patsubst %.s,%.o,$(foreach dir,$(SRCDIRS),$(wildcard $(dir)/*.s)))
OBJS += $(patsubst %.c,%.o,$(foreach dir,$(SRCDIRS),$(wildcard $(dir)/*.c)))

OBJS := $(addprefix ../libwrk/$(TARGET)/,$(sort $(notdir $(OBJS))))

DEPS = $(OBJS:.o=.d)

# GordonOS fork: always use the tools built by `make bin` in this tree.
AR65 := ../bin/ar65
CA65 := ../bin/ca65
CC65 := ../bin/cc65
LD65 := ../bin/ld65

export CC65_HOME := $(abspath ..)

define ASSEMBLE_recipe

    $(if $(QUIET),@echo $(TARGET) - $<)
    $(CA65) -t $(TARGET) $(CA65FLAGS) --create-dep $(@:.o=.d) -o $@ $<

endef # ASSEMBLE_recipe

define COMPILE_recipe

    $(if $(QUIET),@echo $(TARGET) - $<)
    $(CC65) -t $(TARGET) $(CC65FLAGS) --create-dep $(@:.o=.d) --dep-target $@ -o $(@:.o=.s) $<
    $(CA65) -t $(TARGET) -o $@ $(@:.o=.s)

endef # COMPILE_recipe

../libwrk/$(TARGET)/%.o: %.s | ../libwrk/$(TARGET)
	$(ASSEMBLE_recipe)

../libwrk/$(TARGET)/%.o: %.c | ../libwrk/$(TARGET)
	$(COMPILE_recipe)

../lib/$(TARGET).lib: $(OBJS) | ../lib
	$(if $(QUIET),@echo $(TARGET) - $<)
	$(AR65) a $@ $?

../libwrk/$(TARGET):
	@$(call MKDIR,$@)

$(TARGET): ../lib/$(TARGET).lib

-include $(DEPS)

endif # TARGET
