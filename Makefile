CFLAGS = -Wall -Wextra -std=c99 -pedantic -I/usr/include/python3.10/

ifeq ($(DEBUG),1)
GRAMINE_LOG_LEVEL = debug
CFLAGS += -Og -g 
else
GRAMINE_LOG_LEVEL = error
CFLAGS += -O3
endif

.PHONY: allvmutils.o 
all: hypervm vmclient pythonvm vmutils.o hypervm.manifest
ifeq ($(SGX),1)
all: hypervm vmclient pythonvm vmutils.o hypervm.manifest.sgx hypervm.sig
endif

hypervm: hypervm.o vmutils.o

hypervm.o: hypervm.c

vmclient: vmclient.o vmutils.o

vmclient.o: vmclient.c

vmutils.o: vmutils.c

pythonvm: pythonvm.o vmutils.o
	cc vmutils.o pythonvm.o -o pythonvm -L/usr/lib/python3.10/config-3.10-x86_64-linux-gnu -L/usr/lib/x86_64-linux-gnu -lpython3.10 -lcrypt -ldl  -lm -lm 

pythonvm.o: pythonvm.c
	cc $(CFLAGS) -I/usr/include/python3.10 -I/usr/include/python3.10  -Wno-unused-result -Wsign-compare -g -fstack-protector-strong -Wformat -Werror=format-security  -DNDEBUG -fwrapv -Wall -c pythonvm.c -o pythonvm.o 

hypervm.manifest: hypervm.manifest.template
	gramine-manifest \
		-Dlog_level=$(GRAMINE_LOG_LEVEL) \
		$< $@

# gramine-sgx-sign generates both a .sig file and a .manifest.sgx file. This is somewhat
# hard to express properly in Make. The simple solution would be to use
# "Rules with Grouped Targets" (`&:`), however make on Ubuntu <= 20.04 doesn't support it.
#
# Simply using a normal rule with "two targets" is equivalent to creating separate rules
# for each of the targets, and when using `make -j`, this might cause two instances
# of gramine-sgx-sign to get launched simultaneously, potentially breaking the build.
#
# As a workaround, we use a dummy intermediate target, and mark both files as depending on it, to
# get the dependency graph we want. We mark this dummy target as .INTERMEDIATE, which means
# that make will consider the source tree up-to-date even if the sgx_sign file doesn't exist,
# as long as the other dependencies check out. This is in contrast to .PHONY, which would
# be rebuilt on every invocation of make.
hypervm.sig hypervm.manifest.sgx: sgx_sign
	@:

.INTERMEDIATE: sgx_sign
sgx_sign: hypervm.manifest hypervm vmclient pythonvm.o
	gramine-sgx-sign \
		--manifest $< \
		--output $<.sgx

ifeq ($(SGX),)
GRAMINE = gramine-direct
else
GRAMINE = gramine-sgx
endif

.PHONY: check
check: all
	$(GRAMINE) hypervm > OUTPUT
	echo "Hello, world" | diff OUTPUT -
	@echo "[ Success ]"

.PHONY: clean
clean:
	$(RM) *.token *.sig *.manifest.sgx *.manifest vmutils.o vmutils vmclient.o vmclient hypervm.o hypervm pythonvm.o pythonvm OUTPUT

.PHONY: distclean
distclean: clean
