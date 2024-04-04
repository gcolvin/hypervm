# The _HyperVM_

A _HyperVM_ is a server of _VMs_. A _HyperVM_ receives messages containing code and spawns _VMs_ to execute the code. _VMs_ for different languages are pluggable executables -- we plan to begin with python and rust.

The execution of a _VM_ is intended to be (reasonably) secure when embedded in a libOS, lifted into a trusted execution environment, and run on hypervisor.  We will begin with the Gramine libOs, SGX enclaves, and the KVM hypervisor.

To simplify a little, a _HyperVM_:
* Accepts connections from clients on a socket.
* Forks a child process to handle each connection.

The child process:
* Maps its connection to stdio such that
  * reading from stdin receives data from the socket and
  * writing to stdout sends data to the socket.
* Reads the headers of the first message.
* Copies the message content -- the source code for a program -- to the specied file.
* **Executes a _VM_** that can run programs of the s

The _HyperVM_ is indifferent to the language accepted by a _VM_ -- we plan to initially support the Python and Rust languages.

## HTTP Requests

A _HyperVM_ reads a client's first message, and `HTTP POST` from its socket and spawns a _VM_ to handle it. For example, the message
```
   POST /brain/trust/stupid.rs HTTP/1.1
   content-type: application/x-rust
   content-length: 48

   fn main() {
      println!("Am I stupid?");
   }
```
will cause the stupid code to be copied to the file `/brain/trust/stupid.rs` and executed by the `rust` _VM_.

## HTTP Responses

A _HyperVM_ will, just prior to executing a _VM_, respond with
```
   HTTP/1.1 202 Accepted
```
or an error code.  A _VM_ might add further responses.

## Virtual Machines

A _VM_ is a native executable that can execute the source code in an `HTTP POST` message. These executables may, e.g. interpret a python program directly, or compile a rust program to native code and run that.

When the _VM_ starts, the socket remains open and mapped to stdio until the _VM_ closes the socket or halts. Possible uses of the socket by a _VM_ include the following:
 * Receive and respond to further HTTP messages on the socket.
 * Write results to stdout for so long as there is data to read and process on stdin, then halt. Any number of data formats could be supported. This could be used for, e.g. preprocessing or postprocessing data for _AIMs_.
 * Any other protocol that can be implemented on sockets.

# Building and Testing

## Building for Linux

Run `make` (non-debug) or `make DEBUG=1` (debug) in this directory.

## Building for SGX

Run `make SGX=1` (non-debug) or `make SGX=1 DEBUG=1` (debug) in this directory.

## Testing Hello World with Gramine

First, run a hypervm server in a shell, with or without SGX. E.g.

With SGX:
```
   gramine-sqx hypervm vmpython 0.0.0.0 6666
```
Without SGX:
```
   gramine-direct hypervm vmpython 0.0.0.0 6666
```
Then, in another shell, send a request for computation to the server. E.g.
```
   ./vmclient 0.0.0.0 6666 < python/hello.py
```
