# A hypervm node: the server, the Python VM, and nothing else, listening on
# TCP 6666 and running every program as an unprivileged user.
#
#   docker build -t hypervm -f sample/Dockerfile .
#   docker run --rm -p 6666:6666 hypervm
#
# Then from the host:
#   python3 client/hypervm.py 127.0.0.1:6666 'print("hello from the node")'
#   python3 sample/agent.py 127.0.0.1:6666
#
# The limits below (vmexec -t/-c/-m/-p) are the node's policy; tune to taste.
# The container is itself the outer sandbox: no network from the VM is
# enforced here with --network none at run time if you want it, and the
# filesystem the VM sees is this image's.

FROM debian:bookworm-slim AS build
RUN apt-get update && apt-get install -y --no-install-recommends gcc libc6-dev make && rm -rf /var/lib/apt/lists/*
WORKDIR /src
COPY Makefile vmutils.c vmutils.h hypervm.c hypervm.h vmexec.c vmclient.c hyper-python.c hyper-rust.c ./
RUN make hypervm vmexec hyper-python

FROM debian:bookworm-slim
RUN apt-get update && apt-get install -y --no-install-recommends python3 && rm -rf /var/lib/apt/lists/* \
 && mkdir -p /hypervm/vms /hypervm/code && chown nobody:nogroup /hypervm/code
COPY --from=build /src/hypervm /src/vmexec /hypervm/
COPY --from=build /src/hyper-python /hypervm/vms/
EXPOSE 6666
# hypervm runs as root only so vmexec can drop each VM to nobody; the server
# itself touches nothing but the socket and the code directory.
ENTRYPOINT ["/hypervm/hypervm", "-n", "32", "0.0.0.0:6666", "/hypervm/vmexec", \
            "-t", "30", "-c", "10", "-m", "512", "-p", "32", "-u", "nobody", \
            "/hypervm/vms", "/hypervm/code"]
