# A hypervm node: the server, the Python and WebAssembly VMs, and nsjail, listening on TCP
# 6666 and running every program inside a jail (no network, read-only
# system, scratch /tmp, uid nobody).
#
#   docker build -t hypervm -f sample/Dockerfile .
#   docker run --rm -p 6666:6666 hypervm
#
# Then from the host:
#   python3 client/hypervm.py 127.0.0.1:6666 'print("hello from the node")'
#   python3 sample/agent.py 127.0.0.1:6666
#
# nsjail needs user namespaces and the ability to mount inside them.  Docker's
# default seccomp/apparmor profiles block that; run with
#   docker run --rm -p 6666:6666 --security-opt seccomp=unconfined --security-opt apparmor=unconfined hypervm
# or, more tightly, a custom seccomp profile that allows clone/unshare/mount.
# Without that, start the node with JAIL= empty (see ENTRYPOINT) and you get
# the unjailed node: vmexec's own limits, no isolation beyond uid.
#
# The limits below (vmexec -t/-c/-m/-p and jail/nsjail.cfg) are the node's
# policy; tune to taste.

# ---- build hypervm ----------------------------------------------------------
FROM debian:bookworm-slim AS build
RUN apt-get update && apt-get install -y --no-install-recommends gcc libc6-dev make && rm -rf /var/lib/apt/lists/*
WORKDIR /src
COPY Makefile vmutils.c vmutils.h hypervm.c hypervm.h vmexec.c vmclient.c hyper-python.c hyper-rust.c hyper-wasm.c ./
COPY client/hypervm.py client/
RUN make

# ---- build nsjail (no distro package) ----------------------------------------
FROM debian:bookworm-slim AS nsjail
RUN apt-get update && apt-get install -y --no-install-recommends \
      git ca-certificates build-essential pkg-config protobuf-compiler \
      libprotobuf-dev libnl-route-3-dev libnl-3-dev flex bison \
    && rm -rf /var/lib/apt/lists/*
RUN git clone --depth 1 --branch 3.6 https://github.com/google/nsjail.git /nsjail \
    && make -C /nsjail -j"$(nproc)"

# ---- wasmtime, for the metered WebAssembly VM ------------------------------
FROM debian:bookworm-slim AS wasmtime
RUN apt-get update && apt-get install -y --no-install-recommends curl ca-certificates xz-utils \
    && rm -rf /var/lib/apt/lists/* \
    && curl -sSL https://github.com/bytecodealliance/wasmtime/releases/download/v27.0.0/wasmtime-v27.0.0-x86_64-linux.tar.xz \
       | tar xJ -C /tmp && mv /tmp/wasmtime-v27.0.0-x86_64-linux/wasmtime /usr/local/bin/

# ---- the node ---------------------------------------------------------------
FROM debian:bookworm-slim
RUN apt-get update && apt-get install -y --no-install-recommends \
      python3 libprotobuf32 libnl-route-3-200 libnl-3-200 \
    && rm -rf /var/lib/apt/lists/* \
    && mkdir -p /hypervm/vms /hypervm/code /hypervm/jail && chown nobody:nogroup /hypervm/code
COPY --from=build  /src/build/hypervm /src/build/vmexec /hypervm/
COPY --from=build  /src/build/hyper-python /src/build/hyper-wasm /hypervm/vms/
COPY --from=wasmtime /usr/local/bin/wasmtime /usr/local/bin/wasmtime
COPY --from=build  /src/build/lib/hypervm.py /hypervm/vms/lib/
COPY --from=nsjail /nsjail/nsjail /usr/local/bin/nsjail
COPY jail/nsjail.cfg /hypervm/jail/nsjail.cfg
EXPOSE 6666
ENV JAIL=/hypervm/jail/nsjail.cfg
# hypervm runs as root only so each program can be confined (nsjail or, without
# it, a plain uid drop to nobody); the server itself touches nothing but the
# socket and the code directory.
CMD ["sh", "-c", "exec /hypervm/hypervm -n 32 0.0.0.0:6666 /hypervm/vmexec \
      -t 30 -c 10 -m 512 -p 32 -u nobody ${JAIL:+-j $JAIL} /hypervm/vms /hypervm/code"]
