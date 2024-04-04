This directory contains a Makefile and a manifest template for running hypervm programs in Gramine.

# The HyperVM

HyperVMs are simple HTTP servers for VMs, and VMs are themselves simple TCP/IP servers.

To simplify a little, HyperVM servers:
* Accept socket connections from clients.
* Map each connection to stdio such that
* * reads from stdin receive data from the socket and
* * writes to stdout send data to the socket.
* Read source code from the newly connected socket and copy the code to a file.
* And spawn a VM process bound to that connection to execute that code.

The execution of the code is intended to be (reasonably) secure when embedded in a libOS, which itself is lifted into a trusted execution environment with SGX and run on a KVM hypervisor.

The HyperVM is indifferent to the language accepted by a VM -- we plan to intially support the Python and Rust languages.

## Requests and Responses

A HyperVM reads its client's HTTP PUT messages off of the socket and spawns new VMs to handle them.
```
   PUT /HyperVM/<language>/<path>/<source file> HTTP/1.1\r\n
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
The VM will be a native executable that will execute the `<source code>` in the PUT message.  It may be an interpreter like python or the native code output of a compiler like rust.

There must be a response on standard output starting with, at the least, an appropriate status line:
```
    HTTP-Version\ Status-Code\ Reason-Phrase\r\n
```

By default, the HyperVM will respond with the status code "202 Accepted" or an error just prior to starting the VM.  The socket then remains open and mapped to stdio until the VM closes the socket or halts.  Possible uses of the socket include the following:
 * Receive and respond to further HTTP messages on the socket.
 * Write results to stdout for so long as there is data to read on stdin, then halt.  Any number of data formats could be supported.
 * Accept new connections from other VMs and AIMs, and use stdin only for communicating with the client.  E.g. for logging and error reporting on stdout.

# Building

## Building for Linux

Run `make` (non-debug) or `make DEBUG=1` (debug) in this directory.

## Building for SGX

Run `make SGX=1` (non-debug) or `make SGX=1 DEBUG=1` (debug) in this directory.

# Testing Hello World with Gramine

First, run a hypervm server in a shell, with or without SGX.  E.g.

With SGX:
``` sh
gramine-sqx hypervm vmpython 0.0.0.0 6666
```
Without SGX:
``` sh
gramine-direct hypervm vmpython 0.0.0.0 6666
```

Then, in another send a request for computation to the server.  E.g.:
``` sh
# in another shell
./vmclient 0.0.0.0 6666 < python/hello.py
```
