PREFIX ?= $(HOME)/.local
DESTDIR ?=
PYTHON ?= python3
NFPM ?= nfpm
MAINTAINER ?= mibli
GLIBC_MIN ?= 2.38
VERSION := $(strip $(file <VERSION))
MACHINE := $(shell uname -m)
ARCH := $(subst x86_64,amd64,$(subst aarch64,arm64,$(MACHINE)))
TOOLS := obsctl obsosd obskeypad
ROOT := $(DESTDIR)$(PREFIX)
LIB := $(ROOT)/lib/obs-control
SHARE := $(ROOT)/share/obs-control
DOC := $(ROOT)/share/doc/obs-control
UNITDIR ?= $(if $(filter /usr /usr/local,$(PREFIX)),lib,share)/systemd/user
UNIT := $(ROOT)/$(UNITDIR)/obs-control.service
SOURCES := controller.py VERSION $(wildcard obs_control/*.py obs_control/modules/*.py)
DOCS := README.md $(wildcard docs/*.md)
EXAMPLES := config.yaml i3.conf

.PHONY: all $(TOOLS) test install uninstall stage packages deb rpm arch dist clean
all: $(TOOLS)

$(TOOLS):
	$(MAKE) -C utils/$@ $@

test: all
	$(MAKE) -C utils/obskeypad test
	$(PYTHON) -m unittest -v

install: all
	@set -e; for tool in $(TOOLS); do \
		$(MAKE) -C utils/$$tool install PREFIX="$(PREFIX)" DESTDIR="$(DESTDIR)"; \
	done
	install -d "$(LIB)/obs_control/modules" "$(SHARE)" "$(DOC)/docs" "$(dir $(UNIT))"
	install -m755 controller.py "$(LIB)/"
	install -m644 VERSION "$(LIB)/"
	install -m644 obs_control/*.py "$(LIB)/obs_control/"
	install -m644 obs_control/modules/*.py "$(LIB)/obs_control/modules/"
	ln -sfn ../lib/obs-control/controller.py "$(ROOT)/bin/obs-control"
	install -m644 $(EXAMPLES) "$(SHARE)/"
	install -m644 README.md "$(DOC)/"
	install -m644 docs/*.md "$(DOC)/docs/"
	sed 's|@PREFIX@|$(PREFIX)|g' packaging/obs-control.service.in > "$(UNIT)"
	chmod 644 "$(UNIT)"

uninstall:
	rm -f $(addprefix $(ROOT)/bin/,$(TOOLS) obs-control) "$(UNIT)"
	rm -f $(addprefix $(LIB)/,$(SOURCES))
	rm -f $(addprefix $(DOC)/,$(DOCS)) $(addprefix $(SHARE)/,$(EXAMPLES))
	@rmdir "$(LIB)/obs_control/modules" "$(LIB)/obs_control" "$(LIB)" \
		"$(DOC)/docs" "$(DOC)" "$(SHARE)" 2>/dev/null || true

# All package formats consume the same clean /usr tree, even with make -j.
stage: all
	rm -rf build/root
	$(MAKE) install PREFIX=/usr DESTDIR="$(CURDIR)/build/root"

packages: deb rpm arch

deb rpm arch: stage
	mkdir -p dist
	VERSION="$(VERSION)" ARCH="$(ARCH)" MAINTAINER="$(MAINTAINER)" GLIBC_MIN="$(GLIBC_MIN)" $(NFPM) package -f packaging/nfpm.yaml \
		-p $(if $(filter arch,$@),archlinux,$@) -t dist/

dist:
	mkdir -p dist
	tar -czf dist/obs-control-$(VERSION).tar.gz --transform='s,^,obs-control-$(VERSION)/,' \
		Makefile $(SOURCES) $(DOCS) $(EXAMPLES) requirements.txt tests/*.py \
		packaging/*.in packaging/*.yaml utils/*/Makefile utils/*/*.[ch] utils/*/*.sh

clean:
	@set -e; for tool in $(TOOLS); do $(MAKE) -C utils/$$tool clean; done
	rm -rf build/root dist

.PHONY: check-packages
check-packages: packages
	$(PYTHON) tests/check_packages.py
