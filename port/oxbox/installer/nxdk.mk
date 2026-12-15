# The Halo 1 Unlimited installer (port/oxbox/installer/README.md), with nxdk:
#     make -C port/oxbox/installer -f nxdk.mk NXDK_DIR=/path/to/nxdk     (with $NXDK_DIR/bin on the PATH)
# makes bin/default.xbe. (nxdk's own objects go beside its sources; this folder's beside these, and Mbed TLS's in
# mbedtls_obj.) It trusts the public keys in keys.txt (KEYS=other.txt for another list, to test with keys of your own).
XBE_TITLE = Halo\ 1\ Unlimited\ installer
MONOCYPHER = $(CURDIR)/../../third_party/monocypher
MBEDTLS = $(CURDIR)/../../third_party/mbedtls
SRCS = $(CURDIR)/main.c $(CURDIR)/package.c $(CURDIR)/packs.c $(CURDIR)/packart.c $(CURDIR)/pictures.c $(CURDIR)/screen.c $(CURDIR)/sha256.c \
	$(CURDIR)/stockmaps.c $(CURDIR)/mapstream.c $(CURDIR)/consolidate.c $(CURDIR)/scancache.c \
	$(CURDIR)/download.c $(CURDIR)/library.c $(CURDIR)/logs.c $(CURDIR)/xiso.c $(CURDIR)/xisowrite.c $(MONOCYPHER)/monocypher.c $(MONOCYPHER)/monocypher-ed25519.c
NXDK_SDL = y
KEYS ?= $(CURDIR)/keys.txt
# (and the map library's catalog's: library_keys.txt, LIBRARY_KEYS=other.txt to test with a key of your own)
LIBRARY_KEYS ?= $(CURDIR)/library_keys.txt
# (nxdk's libraries, zlib among them, are built with these flags too when this build is the one that makes them: README.md)
# (single precision in SSE, in the order written: the pictures come out as the PC tool makes them)
CFLAGS += -O2 -mfpmath=sse -ffp-contract=off -Wall -I$(MONOCYPHER) -I$(MBEDTLS)/include -I$(CURDIR) \
	'-DMBEDTLS_CONFIG_FILE="tls_config.h"'
# (INSTALLER_VERSION=N: built as another version than main.c's, to test updating it)
ifneq ($(INSTALLER_VERSION),)
CFLAGS += -DINSTALLER_VERSION=$(INSTALLER_VERSION)
endif

include $(NXDK_DIR)/Makefile

# (the pictures' code, hashed: what an install kept of them (updater\pictures.bin) is used again only by the same code)
PICTURES_CODE := $(shell cat $(CURDIR)/pictures.c $(CURDIR)/pictures.h | sha256sum | cut -c1-8)
ifneq ($(PICTURES_CODE),)
$(CURDIR)/pictures.obj: CFLAGS += -DPICTURES_CODE=0x$(PICTURES_CODE)ul
endif

# the keys it trusts, as C (rewritten only when they change)
$(CURDIR)/keys.h: FORCE
	python3 $(CURDIR)/../tools/mkkeys.py $(KEYS) $@
# the notices it writes beside itself (THIRD_PARTY.txt), as C
$(CURDIR)/notices.h: $(CURDIR)/THIRD_PARTY.txt $(CURDIR)/../tools/mkembed.py
	python3 $(CURDIR)/../tools/mkembed.py $< $@ notices
$(CURDIR)/library_keys.h: FORCE
	python3 $(CURDIR)/../tools/mkkeys.py $(LIBRARY_KEYS) $@ library
$(CURDIR)/library.obj: $(CURDIR)/library_keys.h
$(CURDIR)/main.obj: $(CURDIR)/keys.h $(CURDIR)/notices.h
$(CURDIR)/oxpatch.obj: $(CURDIR)/keys.h
.PHONY: FORCE
FORCE:

# Mbed TLS (port/third_party/mbedtls, as tls_config.h has it), a library, so only what download.c uses is linked.
# (x509_crt.c: without _WIN32, which nxdk's compiler defines, it doesn't look for Windows' sockets)
MBEDTLS_OBJS = $(patsubst $(MBEDTLS)/library/%.c,$(CURDIR)/mbedtls_obj/%.obj,$(wildcard $(MBEDTLS)/library/*.c))
$(CURDIR)/mbedtls_obj/x509_crt.obj: MBEDTLS_FLAGS = -U_WIN32
$(CURDIR)/mbedtls_obj/%.obj: $(MBEDTLS)/library/%.c $(CURDIR)/tls_config.h
	@mkdir -p $(dir $@)
	@echo "[ CC       ] $@"
	$(VE) $(CC) $(NXDK_CFLAGS) -O2 -I$(MBEDTLS)/include -I$(CURDIR) '-DMBEDTLS_CONFIG_FILE="tls_config.h"' \
		$(MBEDTLS_FLAGS) -c -o '$@' '$<'
$(CURDIR)/mbedtls_obj/libmbedtls.lib: $(MBEDTLS_OBJS)
main.exe: $(CURDIR)/mbedtls_obj/libmbedtls.lib
