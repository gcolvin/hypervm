# The _HyperVM_

The _HyperVM_ is a server of _VMs_. A _HyperVM_ receives messages containing code and spawns _VMs_ to execute the code. _VMs_ for different languages and purposes are pluggable executables -- we plan to begin with python and rust.

The execution of a _VM_ is intended to be (reasonably) secure when embedded in a libOS, lifted into a trusted execution environment, and run on a hypervisor.  We will begin with the Gramine libOs, SGX enclaves, and the KVM hypervisor.

To simplify a little, a _HyperVM_:
* Accepts connections from clients on a socket.
* Forks a child process to handle each connection.

The child process:
* Maps its connection to stdio such that
  * reading from stdin receives data from the socket and
  * writing to stdout sends data to the socket.
* Reads the header of the first message -- an `HTTP POST`.
* Copies the message content -- the source code for a program -- to the posted file.
* **Executes the _VM_** specified by the `content-type` header field to run the code.

## HTTP Requests

A _HyperVM_ reads a client's first message from its socket, an `HTTP POST`, and spawns a _VM_ to handle its content. For example, the message
```
   POST /brain/trust/stupid.rs HTTP/1.1
   content-type: application/x-rust
   content-length: 48

   fn main() {
      println!("Am I stupid?");
   }
```
would cause the code for a very stupid brain to be copied to the file `/brain/trust/stupid.rs` and executed by the `rust` _VM_.

## HTTP Responses

A _HyperVM_ will, just prior to executing a _VM_, respond with
```
   HTTP/1.1 202 Accepted
```
or an error code.  A _VM_ might add further responses.

## Virtual Machines

A _VM_ is a native executable that can execute the `source code` in an `HTTP POST` message. These executables may, e.g. interpret a python program directly, or compile a rust program to native code and run that.

A _VM_ can link in any libraries it wants to expose to the _source code_, can preprocess the code before passing it to an interpreter, and can post-process the output of its execution.  E.g. we may want to validate that `source code` correctly uses a safe subset of a language, and may want to link in libraries of carefully crafted code for critical operations.

When the _VM_ starts, the socket remains open and mapped to stdio until the _VM_ closes the socket or halts. Possible uses of the socket by a _VM_ include the following:
 * Receive and respond to further HTTP messages on the socket.  E.g. for communicating with the node manager.
 * Write results to stdout for so long as there is data to read and process on stdin, then halt.  E.g. for preprocessing or postprocessing data for _AIMs_.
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
, just prior to executing a _VM_, respond with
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
