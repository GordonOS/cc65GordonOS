# GordonOS fork modification (see NOTICE).
# Stripped top-level Makefile: host tools plus the gos target library.
# ---- Display info during parsing phase ----
SILENT:=$(findstring s,$(word 1, $(MAKEFLAGS)))
ifneq ($(SILENT),s)
    $(info Using Makefile: $(realpath $(firstword $(MAKEFILE_LIST))) $(MAKECMDGOALS))
endif

.PHONY: all mostlyclean clean install bin lib libtest test checkprefix

.SUFFIXES:

all: bin lib

bin:
	@$(MAKE) -C src         --no-print-directory bin
	@$(MAKE) checkprefix    --no-print-directory

lib: | bin
	@$(MAKE) -C libsrc      --no-print-directory lib

libtest: | bin
	@$(MAKE) -C libsrc      --no-print-directory libtest

test:
	@$(MAKE) -C test        --no-print-directory test

install:
ifndef PREFIX
ifndef DESTDIR
	$(error Error: PREFIX or DESTDIR must be set for install to work)
endif
endif
	@$(MAKE) -C src        --no-print-directory install
	@$(MAKE) -C libsrc     --no-print-directory install

mostlyclean clean:
	@$(MAKE) -C src        --no-print-directory $@
	@$(MAKE) -C libsrc     --no-print-directory $@
	@$(MAKE) -C test       --no-print-directory $@

%65:
	@$(MAKE) -C src        --no-print-directory $@

%:
	@$(MAKE) -C libsrc     --no-print-directory $@

checkprefix:
ifndef PREFIX
ifndef DESTDIR
	$(warning Warning: PREFIX and DESTDIR are empty - make install will not work)
endif
endif
