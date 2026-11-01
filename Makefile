CFLAGS = -Wall -Wextra -std=c99 -pedantic -I/usr/include/python3.11/
OS := $(shell uname)

ifeq ($(OS), Darwin)
CFLAGS += -Wno-unused-result -Wsign-compare -g -fstack-protector-strong -Wformat -Werror=format-security -fwrapv -Wall
endif

ifeq ($(OS), Linux)

endif

ifeq ($(DEBUG),1)
GRAMINE_LOG_LEVEL = debug
CFLAGS += -Og -g
else
GRAMINE_LOG_LEVEL = error
CFLAGS += -O3 -DNDEBUG
endif

.PHONY: all

ifeq ($(SGX),1)
all: hypervm vmexec vmclient hyper-python hypervm.manifest.sgx hypervm.sig
CFLAGS += -DGRAMINE=gramine-sgx
else ifeq ($(SGX),0)
all: hypervm vmexec vmclient hyper-python hypervm.manifest
CFLAGS += -DGRAMINE=gramine-direct
else
all: hypervm vmexec vmclient hyper-python
endif

hypervm: hypervm.o vmutils.o
ifeq ($(OS), Linux)
	cc $(CFLAGS) hypervm.o vmutils.o -o hypervm -L/usr/lib/python3.10/config-3.10-x86_64-linux-gnu -L/usr/lib/x86_64-linux-gnu -lpython3.10 -ldl -lm
endif

hypervm.o: hypervm.c vmutils.h
	cc $(CFLAGS) -c hypervm.c -o hypervm.o

vmutils.o: vmutils.c vmutils.h
	cc $(CFLAGS) -c vmutils.c -o vmutils.o

vmutils: vmutils.o
ifeq ($(OS), Linux)
	cc $(CFLAGS) vmutils.o -o vmutils -L/usr/lib/python3.10/config-3.10-x86_64-linux-gnu -L/usr/lib/x86_64-linux-gnu -lpython3.10 -ldl -lm
endif
ifeq ($(OS), Darwin)
	cc $(CFLAGS) vmutils.o -o vmutils -L/Library/Frameworks/Python.framework/Versions/3.11/lib -lpython3.11 -ldl
endif

vmexec: vmexec.o vmutils.o
ifeq ($(OS), Linux)
	cc $(CFLAGS) vmexec.o vmutils.o -o vmexec -L/usr/lib/python3.10/config-3.10-x86_64-linux-gnu -L/usr/lib/x86_64-linux-gnu -lpython3.10 -ldl -lm
endif
ifeq ($(OS), Darwin)
	cc $(CFLAGS) vmexec.o vmutils.o -o vmexec -L/Library/Frameworks/Python.framework/Versions/3.11/lib -lpython3.11 -ldl
endif

vmexec.o: vmexec.c vmutils.h
	cc $(CFLAGS) -c vmexec.c -o vmexec.o

vmclient.o: vmclient.c vmutils.h
	cc $(CFLAGS) -c vmclient.c -o vmclient.o

vmclient: vmclient.o vmutils.o
ifeq ($(OS), Linux)
	cc $(CFLAGS) vmclient.o vmutils.o -o vmclient -L/usr/lib/python3.10/config-3.10-x86_64-linux-gnu -L/usr/lib/x86_64-linux-gnu -lpython3.10 -ldl -lm
endif
ifeq ($(OS), Darwin)
	cc $(CFLAGS) vmclient.o vmutils.o -o vmclient -L/Library/Frameworks/Python.framework/Versions/3.11/lib -lpython3.11 -ldl
endif

hyper-python: hyper-python.o vmutils.o
ifeq ($(OS), Linux)
	cc hyper-python.o vmutils.o -o hyper-python -L/usr/lib/python3.10/config-3.10-x86_64-linux-gnu -L/usr/lib/x86_64-linux-gnu -lpython3.10 -lcrypt -ldl  -lm -lm
endif
ifeq ($(OS), Darwin)
	cc $(CFLAGS) hyper-python.o vmutils.o -o hyper-python -L/Library/Frameworks/Python.framework/Versions/3.11/lib -lpython3.11 -ldl
endif

hyper-python.o: hyper-python.c vmutils.h
ifeq ($(OS), Linux)
	cc $(CFLAGS) -I/usr/include/python3.10 -I/usr/include/python3.10  -Wno-unused-result -Wsign-compare -g -fstack-protector-strong -Wformat -Werror=format-security -fwrapv -Wall -c hyper-python.c -o hyper-python.o
endif
ifeq ($(OS), Darwin)
	cc $(CFLAGS) -I/Library/Frameworks/Python.framework/Versions/3.11/include/python3.11 -Wno-unused-result -Wsign-compare -Wunreachable-code -fno-common -dynamic -g -fstack-protector-strong -Wformat -Werror=format-security -fwrapv -Wall -c hyper-python.c -o hyper-python.o
endif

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
sgx_sign: hypervm.manifest hypervm
	gramine-sgx-sign \
		--manifest $< \
		--output $<.sgx

ifeq ($(SGX),1)
GRAMINE = gramine-direct
else ifeq ($(SGX),0)
GRAMINE = gramine-sgx
endif

.PHONY: check
check: all
	$(GRAMINE) hypervm > OUTPUT
	echo "Hello, world" | diff OUTPUT -
	@echo "[ Success ]"

.PHONY: clean
clean:
	$(RM) *.token *.sig *.manifest.sgx *.manifest *.o vmexec vmclient hypervm hyper-python OUTPUT

.PHONY: distclean
distclean: clean
