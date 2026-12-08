# hypervm: an inetd for code.  See README.md.
#
#   make              release build; everything goes in build/
#   make DEBUG=1      debug build with tracing to stderr
#   make test         build, then run test/smoke.sh (deterministic, no model)
#   make test-agent   model-in-the-loop test; needs OPENAI_BASE_URL or ANTHROPIC_API_KEY
#   make test-jail    nsjail test; Linux with nsjail installed
#   make SGX=0        also generate a Gramine manifest (gramine-direct)
#   make SGX=1        also sign for SGX (gramine-sgx)      [untested]
#   make clean        remove build/
#
# `make hypervm` (or any other program name) builds that one program.

CC      ?= cc
CFLAGS  += -std=c99 -Wall -Wextra -pedantic -D_DEFAULT_SOURCE -D_DARWIN_C_SOURCE
LDFLAGS +=
BUILD   ?= build

ifeq ($(DEBUG),1)
  CFLAGS += -Og -g
  GRAMINE_LOG_LEVEL = debug
else
  CFLAGS += -O2 -DNDEBUG
  GRAMINE_LOG_LEVEL = error
endif

PROGRAMS = hypervm vmexec vmclient hyper-python hyper-rust hyper-wasm
BINS     = $(addprefix $(BUILD)/,$(PROGRAMS))

.PHONY: all test test-agent test-jail clean distclean $(PROGRAMS)

ifeq ($(SGX),1)
all: $(BINS) $(BUILD)/hypervm.manifest.sgx $(BUILD)/hypervm.sig
else ifeq ($(SGX),0)
all: $(BINS) $(BUILD)/hypervm.manifest
else
all: $(BINS)
endif

# the runtime libraries a program may use, beside the VMs: the Python
# module (hyper-python.c) and the Rust runtime and driver (hyper-rust.c)
all: $(BUILD)/lib/hypervm.py $(BUILD)/lib/rust/hypervm.rs $(BUILD)/lib/rust/driver.rs
$(BUILD)/lib/hypervm.py: client/hypervm.py | $(BUILD)
	mkdir -p $(BUILD)/lib && cp $< $@
$(BUILD)/lib/rust/%.rs: rust/%.rs | $(BUILD)
	mkdir -p $(BUILD)/lib/rust && cp $< $@

$(BUILD)/hypervm:      $(BUILD)/hypervm.o      $(BUILD)/vmutils.o
$(BUILD)/vmexec:       $(BUILD)/vmexec.o       $(BUILD)/vmutils.o
$(BUILD)/vmclient:     $(BUILD)/vmclient.o     $(BUILD)/vmutils.o
$(BUILD)/hyper-python: $(BUILD)/hyper-python.o $(BUILD)/vmutils.o
$(BUILD)/hyper-rust:   $(BUILD)/hyper-rust.o   $(BUILD)/vmutils.o
$(BUILD)/hyper-wasm:   $(BUILD)/hyper-wasm.o   $(BUILD)/vmutils.o

$(BINS):
	$(CC) $(CFLAGS) $^ -o $@ $(LDFLAGS)

$(BUILD)/%.o: %.c vmutils.h hypervm.h | $(BUILD)
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD):
	mkdir -p $@

# `make hypervm` builds build/hypervm
$(PROGRAMS): %: $(BUILD)/%

test: all
	sh test/smoke.sh

test-agent: all
	sh test/agent.sh

test-jail: all
	sh test/jail.sh

# --- Gramine / SGX -----------------------------------------------------------
# Carried over from the original project; not exercised since the rewrite.
# See README.md "Status".  The manifest names the program as `file:hypervm`,
# relative to the working directory, so run Gramine from build/:
#   cd build && gramine-direct hypervm ...

$(BUILD)/hypervm.manifest: hypervm.manifest.template | $(BUILD)
	gramine-manifest -Dlog_level=$(GRAMINE_LOG_LEVEL) $< $@

# gramine-sgx-sign produces both the .sig and .manifest.sgx; the intermediate
# target keeps `make -j` from running it twice.
$(BUILD)/hypervm.sig $(BUILD)/hypervm.manifest.sgx: sgx_sign
	@:
.INTERMEDIATE: sgx_sign
sgx_sign: $(BUILD)/hypervm.manifest $(BUILD)/hypervm
	cd $(BUILD) && gramine-sgx-sign --manifest hypervm.manifest --output hypervm.manifest.sgx

clean:
	$(RM) -r $(BUILD)

distclean: clean
