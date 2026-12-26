# Tests for the GordonOS ld65 output format (fork addition, see NOTICE).
# Requires Python 3 and a built lib/gos.lib; run from the repository root
# (make lib libtest test) or `make -C test/gos`.

PYTHON ?= python3

.PHONY: all clean
all:
	$(PYTHON) run.py
	$(PYTHON) check-lib.py
	$(PYTHON) check-whole-program.py
	$(PYTHON) check-stack-opt.py
	$(PYTHON) check-peephole.py
	$(PYTHON) check-fuzz.py

clean:
	-$(RM) -r ../../testwrk/gos
