# The _HyperVM_

A _HyperVM_ is a server of _VMs_. A _HyperVM_ receives messages containing code and spawns _VMs_ to execute the code. _VMs_ for different languages and purposes are pluggable executables -- we are beginning with Python and Rust.

The execution of a _VM_ is intended to be (reasonably) secure when embedded in a libOS, lifted into a trusted execution environment, and run on a hypervisor.  We will begin with the Gramine libOS, SGX enclaves, and the KVM hypervisor, typically delivered as a Docker.

To simplify a little, a _HyperVM_:
* Accepts connections from clients on a socket.
* Forks a child process to handle each connection.

The child process:
* Maps its connected socket to stdio such that
  * reading from stdin receives data from the socket and
  * writing to stdout sends data to the socket.
* Reads the headers of the first message -- an `HTTP POST`.
* Copies the message content -- the source code for a program -- to the program file.
* Writes an HTTP Accepted response or an error message.
* Executes the program file as the _VM_ specified by the headers of the message.

## HTTP Requests

A _HyperVM_ reads a client's message from its socket, an `HTTP POST`, and spawns a _VM_ to handle its content based on the `Content-Type` field.  For example, the message
```
   POST /brain/trust/stupid.rs HTTP/1.1
   Content Type: application/x-hypvm-rust
   Content-Length: 43


   fn main() {
      println!("Am I stupid?");
   }
```
would cause the code for a very stupid brain to be copied to the file `/brain/trust/stupid.rs` and executed by _Hypercycle's_ `hypc-rust` VM.

## HTTP Responses

A _HyperVM_ will, prior to executing a _VM_, respond with
```
   HTTP/1.1 202 Accepted
```
or an error code.  A _VM_ might add further responses if the client is prepared to handle them.

## Virtual Machines

A _VM_ executes the source code file passed as its first argument and unlinks the file when it is done. A _VM_ may, e.g. pass the program to a Python interpreter, or compile a Rust program to native machine code and run that.

A _VM_ can link in any libraries it wants to expose to the source code, can preprocess the code before passing it to an interpreter or compiler, and can post-process the output of its execution.  E.g. we may want to validate that source code correctly uses a safe subset of a language, and may want to link in external libraries for cryptographic operations or  matrix algebra.

When the _VM_ starts, the socket that connected the client to the _HyperVM_ remains open, but connected to the _VM_ and mapped to stdio until the _VM_ closes the socket or halts. Possible uses of the socket by a _VM_ include the following:
 * Receive and respond to further HTTP messages on the socket.  E.g. for communicating with the node manager, or via the node manager with other nodes.
 * Write results to stdout for so long as there is data to read and process on stdin, then halt.  E.g. for preprocessing or postprocessing data on the wire.
 * Any other protocol that can be implemented on sockets.

# Building and Testing

## Building for Linux

Run `make` (non-debug) or `make DEBUG=1` (debug) in this directory.

## Building for SGX

Run `make SGX=0` or `make SGX=1 DEBUG=1`in this directory.

## Testing Hello World with Gramine

First, run a hypervm server in a shell, with or without SGX. E.g.

With SGX:
```
   gramine-sgx hypervm vmrust 0.0.0.0 6666
```
Without SGX:
```
   gramine-direct hypervm vmpython 0.0.0.0 6666
```
Then, in another shell, send a request for computation to the server. E.g.
```
   ./vmclient 0.0.0.0 6666 < python/hello.py
```
