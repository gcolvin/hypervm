# The _HyperVM_

A _HyperVM_ is not a _VM_.  It is a server of _VMs_.

A _HyperVM_ receives a message with embedded code from a client and spawns a _VM_ to execute the code. _VMs_ for different languages and purposes are easy to support -- we are beginning with Python and Rust.

The execution of a _VM_ is intended to be (reasonably) secure when embedded in a libOS, lifted into a trusted execution environment, and run on a hypervisor.  We will begin with the Gramine libOS, SGX enclaves, and the KVM hypervisor, typically delivered as a Docker.

To simplify a little, a _HyperVM_:
* Loops listening for connection requests.
* Accepts connections from clients on a socket.
* Creates a child process to handle each connection to a _VM_.

A child process:
* Maps its connected socket to `stdio` such that
  * reading from `stdin` receives data from the socket and
  * writing to `stdout` sends data to the socket.
* Reads the headers of the first message -- an `HTTP POST`.
* Prepares the message content -- the source code for a program -- for execution.
* Writes an `HTTP Accepted` response or an error message to the client.
* Becomes the _VM_ process specified by the `Content-Type` header, executing the code specified by the message content.

## HTTP Requests

To begin a session, a _HyperVM client_ sends a message to the _HyperVM_ on a connected socket:  an `HTTP 'POST', 'PUT', or 'GET'.  For example,
```
   POST /brain/trust/stupid HTTP/1.1
   content-type: multipart/mixed


   --Hypercycle81Xy4j3HG0FPJt1S0XluqwOvTFFA5q17tQJaXIwnn2b
   content-type: application/json


   {
      "from" : "xxx"
      "to" : "yyy"

   }
   --Hypercycle81Xy4j3HG0FPJt1S0XluqwOvTFFA5q17tQJaXIwnn2b
   Content-Type: application/hyper-rust

   fn main() {
      println!("Am I stupid?");
   }


```
would cause the code for a very stupid brain to be copied to the temporary file `/brain/trust/stupid.rs` and executed by _Hypercycle's_ `hyper-rust` VM.

## HTTP Responses

A _VM_ will, after a successful fork and just prior to executing the program, respond with
```
   HTTP/1.1 202 Accepted
```
or an error code.  A `202` here only means that the server has successfuly read and preprocessed the message and submitted the contained code for execution, _not_ that the code executed successfully, or at all.

## Virtual Machines

A _VM_ executes the temporary source code file passed as its first argument and unlinks that file when it is done. A _VM_ may, e.g. pass the program to a Python interpreter, or compile a Rust program to native machine code and run that.

A _VM_ can link in any libraries it wants to expose to the source code, can preprocess the code before passing it to an interpreter or compiler, and can post-process the output of its execution.  E.g. we may want to validate that Python source code correctly uses a safe subset of the language, or to link open-source C libraries for cryptographic operations to a Rust program.

When the _VM_ starts, the socket that connected the client to the _HyperVM_ remains open, connected to the _VM_ and mapped to `stdio`. It will remain connected until the client or _VM_ closes the socket or halts. Possible uses of the socket by a _VM_ include the following:
 * Receive and respond to further messages on the socket.  E.g. for communicating with the node manager, or via the node manager with other nodes.
 * Write results to `stdout` for so long as there is data to read and process on `stdin`, then halt.  E.g. for preprocessing or postprocessing data on the wire.
 * Any other protocol that can be implemented on sockets.

# Building and Testing

## Building for Linux

Run `make` (non-debug) or `make DEBUG=1` (debug) in this directory.

## Building for SGX

Run `make SGX=0` or `make SGX=1 DEBUG=1`in this directory.

## Testing Hello World

First, run a hypervm server in a shell. E.g.

### Without Gramine:
```
   hypervm vmpython 0.0.0.0 6666
```
### With Gramine:
```
   gramine-direct hypervm vmpython 0.0.0.0 6666
```
### With Gramine and SGX:
```
   gramine-direct hypervm vmpython 0.0.0.0 6666
   gramine-sgx hypervm vmpython 0.0.0.0 6666
```
Then, in another shell, send a request for computation to the server. E.g.
```
   ./vmclient 0.0.0.0 6666 < test/hello.py
```
