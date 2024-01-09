# Hypervm

This directory contains a Makefile and a manifest template for running a simple
hypervm programs in Gramine.

# Building

## Building for Linux

Run `make` (non-debug) or `make DEBUG=1` (debug) in the directory.

## Building for SGX

Run `make SGX=1` (non-debug) or `make SGX=1 DEBUG=1` (debug) in the directory.

# Run Hello with Gramine

First, run a hypervm server.

Without SGX:
``` sh
gramine-direct hypervm vmpython 127.0.0.1 6666
```

With SGX:
``` sh
# in one shell
gramine-sqx hypervm vmpython 127.0.0.1 6666
```
Then, send a request for computation to the server:
``` sh
# in another shell
./vmclient 127.0.0.1 6666 < python/hello.py
```

## Requests

Messages begin with a short header giving the number of lines in code in the message.  The code is executed, and any input after the code is avalable to the code on stdin.  For example, here is the `hello.py` message:

```
# Language: Python3
# N-Lines: 1
#
print("Hello!")
```
