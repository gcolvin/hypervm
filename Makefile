# hypervm: an inetd for code.  See README.md.
#
#   make              release build
#   make DEBUG=1      debug build with tracing to stderr
#   make test         build, then run test/smoke.sh (deterministic, no model)
#   make test-agent   model-in-the-loop test; needs OPENAI_BASE_URL or ANTHROPIC_API_KEY
#   make test-jail    nsjail test; Linux with nsjail installed
#   make SGX=0        also generate a Gramine manifest (gramine-direct)
#   make SGX=1        also sign for SGX (gramine-sgx)      [untested]
#   make clean

CC      ?= cc
CFLAGS  += -std=c99 -Wall -Wextra -pedantic -D_DEFAULT_SOURCE -D_DARWIN_C_SOURCE
LDFLAGS +=

ifeq ($(DEBUG),1)
  CFLAGS += -Og -g
  GRAMINE_LOG_LEVEL = debug
else
  CFLAGS += -O2 -DNDEBUG
  GRAMINE_LOG_LEVEL = error
endif

PROGRAMS = hypervm vmexec vmclient hyper-python hyper-rust

.PHONY: all test test-agent test-jail clean distclean

ifeq ($(SGX),1)
all: $(PROGRAMS) hypervm.manifest.sgx hypervm.sig
else ifeq ($(SGX),0)
all: $(PROGRAMS) hypervm.manifest
else
all: $(PROGRAMS)
endif

hypervm:      hypervm.o      vmutils.o
vmexec:       vmexec.o       vmutils.o
vmclient:     vmclient.o     vmutils.o
hyper-python: hyper-python.o vmutils.o
hyper-rust:   hyper-rust.o   vmutils.o

$(PROGRAMS):
	$(CC) $(CFLAGS) $^ -o $@ $(LDFLAGS)

%.o: %.c vmutils.h hypervm.h
	$(CC) $(CFLAGS) -c $< -o $@

test: all
	sh test/smoke.sh

test-agent: all
	sh test/agent.sh

test-jail: all
	sh test/jail.sh

# --- Gramine / SGX -----------------------------------------------------------
# Carried over from the original project; not exercised since the rewrite.
# See README.md "Status".

hypervm.manifest: hypervm.manifest.template
	gramine-manifest -Dlog_level=$(GRAMINE_LOG_LEVEL) $< $@

# gramine-sgx-sign produces both the .sig and .manifest.sgx; the intermediate
# target keeps `make -j` from running it twice.
hypervm.sig hypervm.manifest.sgx: sgx_sign
	@:
.INTERMEDIATE: sgx_sign
sgx_sign: hypervm.manifest hypervm
	gramine-sgx-sign --manifest $< --output $<.sgx

clean:
	$(RM) *.o $(PROGRAMS) *.manifest *.manifest.sgx *.sig *.token

distclean: clean
