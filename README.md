This directory contains a Makefile and a manifest template for running hypervm programs in Gramine.

# The HyperVM

A HyperVM is a simple HTTP server for VMs.  HyperVMs will accept connections from clients and spawn new VM processes, which are themselves very simple TCP/IP servers. HyperVMs receive HTTP PUT messages and execute the contained source code.  They are intended to be secure in a trusted enviroment, and easily embedded in a libOS.

We will intially support the Python and Rust languages and the Gramine libOS.

## Requests and Responses

A HyperVM reads HTTP PUT messages off of a socket and spawns new VMs to handle them.
```
   PUT /HyperVM/<language>/<path>/<source> HTTP/1.1\r\n
   [content-length: <n>]\r\n
   \r\n
   <source code>
```
For example:
```
   PUT /HyperVM/rust/brain-trust/brain.rs  HTTP/1.1\r\n
   content-length: 1048576\r\n
   \r\n
   <source code>
```

The VM will be a native executable named <language>vm that will execute the <source code> in the PUT message.  It may be an interpreter like python or the native code output of the rust compiler.

The VM will respond on standard output with at least an appropriate status line:
```
    HTTP-Version\ Status-Code\ Reason-Phrase\r\n
```
The socket then remains open and mapped to stdio until the VM closes the socket or halts.  Uses of the socket include the following.  The client could ...

   * ... receive and respond to HTTP messages on the socket.
   * ... write results to stdout for so long as there is data to read on stdin, then halt.  Any number of data formats could be supported.
   * ... accept new connections from other machines, and use the socket only for logging and error reporting.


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
Then, send a request for computation to the server.  E.g.:
``` sh
# in another shell
./vmclient 127.0.0.1 6666 < python/hello.py
```
