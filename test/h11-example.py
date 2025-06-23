import sys
import h11
import typing as t
import os # Needed for reading in chunks reliably

# Use a larger chunk size for reading from stdin
READ_CHUNK_SIZE = 4096

class ParsedHttpMessage:
    """A convenient structure to hold parsed HTTP message data."""
    def __init__(self):
        self.is_request: bool = False
        self.is_response: bool = False

        self.method: t.Optional[bytes] = None
        self.path: t.Optional[bytes] = None # Request only
        self.http_version: t.Optional[bytes] = None # e.g., b'1.1'

        self.status_code: t.Optional[int] = None # Response only
        self.reason_phrase: t.Optional[bytes] = None # Response only

        # h11 headers are a list of tuples (name, value), both bytes
        self.headers: t.List[t.Tuple[bytes, bytes]] = []
        self.body: bytes = b''
        self.message_complete: bool = False
        self.parsing_error: t.Optional[Exception] = None
        self.connection_state: t.Any = None # Store final h11 state

    def __repr__(self):
        status = "Complete" if self.message_complete else "Incomplete"
        if self.parsing_error:
            status = f"Error: {type(self.parsing_error).__name__}"

        if self.is_request:
            return (f"ParsedHttpMessage({status} Request: {self.method!r} {self.path!r} H{self.http_version!r}, "
                    f"headers={len(self.headers)} items, body_len={len(self.body)}, state={self.connection_state})")
        elif self.is_response:
            return (f"ParsedHttpMessage({status} Response: H{self.http_version!r} {self.status_code} {self.reason_phrase!r}, "
                    f"headers={len(self.headers)} items, body_len={len(self.body)}, state={self.connection_state})")
        else:
             return f"ParsedHttpMessage({status} Incomplete or unknown type, state={self.connection_state})"

    def get_header(self, name: str, default: t.Optional[str] = None) -> t.Optional[str]:
         """Case-insensitive header lookup, decodes name/value to string."""
         lower_name_bytes = name.lower().encode('latin-1')
         for key_bytes, value_bytes in self.headers:
             if key_bytes.lower() == lower_name_bytes:
                 # Decode headers using latin-1 as per RFC 7230
                 return value_bytes.decode('latin-1', errors='replace')
         return default


def parse_http_stream_with_h11(stdin_buffer: t.BinaryIO, is_request: bool = True):
    """
    Parses an HTTP message from a binary stream (like sys.stdin.buffer)
    using the h11 library, reading incrementally.

    Args:
        stdin_buffer: A binary file-like object to read from.
        is_request: Set to True if parsing a request, False for a response.
                    Determines the initial state of the h11 connection.

    Returns:
        A ParsedHttpMessage object, or None if a fundamental error occurred.
    """
    try:
        # h11 state machine needs to know if it's acting as a client or server
        # when receiving data. If you're piping a request *into* a script,
        # the script is acting like a server receiving a request.
        # If you're piping a raw response (e.g., from netcat -l), the script
        # is acting like a client receiving a response.
        our_role = h11.SERVER if is_request else h11.CLIENT
        conn = h11.Connection(our_role)
        parsed_message = ParsedHttpMessage()

        if is_request:
            parsed_message.is_request = True
        else:
            parsed_message.is_response = True

        # Main loop: process events and read data when needed
        while not parsed_message.message_complete and parsed_message.parsing_error is None:
            try:
                event = conn.next_event()
            except h11.H11Error as e:
                parsed_message.parsing_error = e
                parsed_message.connection_state = conn.our_state
                break # Exit loop on parsing error

            if event is h11.NEED_DATA:
                # h11 needs more data. Read from the input stream.
                try:
                    chunk = stdin_buffer.read(READ_CHUNK_SIZE)
                    if chunk:
                        conn.receive_data(chunk)
                    else:
                        # EOF reached on stdin. Tell h11 the input stream is finished.
                        conn.their_data_finished()
                except Exception as e:
                    # Handle potential errors during reading (less common with stdin but good practice)
                    parsed_message.parsing_error = e
                    parsed_message.connection_state = conn.our_state
                    break # Exit loop on read error


            elif isinstance(event, h11.Request):
                parsed_message.method = event.method
                parsed_message.path = event.target
                parsed_message.http_version = bytes(f"{event.http_version[0]}.{event.http_version[1]}", 'ascii')
                # Headers are also in the event itself for the initial line, but we collect them
                # from subsequent Headers events as well for robustness.

            elif isinstance(event, h11.Response):
                parsed_message.status_code = event.status_code
                parsed_message.reason_phrase = event.reason
                parsed_message.http_version = bytes(f"{event.http_version[0]}.{event.http_version[1]}", 'ascii')
                # Headers are also in the event itself for the initial line.

            elif isinstance(event, h11.Headers):
                 # This event contains headers after the initial Request/Response line.
                 # Appending works even if headers were partially in Request/Response event.
                 parsed_message.headers.extend(event.headers)

            elif isinstance(event, h11.Data):
                parsed_message.body += event.data

            elif isinstance(event, h11.EndOfMessage):
                parsed_message.message_complete = True
                parsed_message.connection_state = conn.our_state
                break # Message is complete, exit loop

            elif event is h11.PAUSED:
                 # This state occurs e.g. after parsing headers for an Upgrade request.
                 # For simple parsing, we might consider the message header-complete here,
                 # but the body might be missing depending on the protocol being upgraded to.
                 # For this simple example, if we hit PAUSED and message isn't complete,
                 # we'll treat it as potentially incomplete or an error state if input ends.
                 parsed_message.connection_state = conn.our_state
                 # Don't break immediately, let it hit NEED_DATA to potentially get EOF

            elif event is h11.ConnectionClosed:
                 # Peer closed the connection. This often signifies the end of the message
                 # (especially if Content-Length/chunking was absent).
                 parsed_message.message_complete = True # Assume complete on closure
                 parsed_message.connection_state = conn.our_state
                 break # Exit loop

            else:
                # Handle other potential events if necessary
                # print(f"Warning: Unhandled h11 event: {type(event).__name__}", file=sys.stderr)
                pass # Ignore other events for now

        # After the loop, check final state
        if not parsed_message.message_complete and parsed_message.parsing_error is None:
             # Loop ended without completion or explicit error,
             # usually means EOF was reached before message was complete
             parsed_message.parsing_error = ValueError("Input stream ended before message was complete")


        return parsed_message # Return the message structure (potentially incomplete/errored)

    except Exception as e:
        print(f"An unexpected error occurred during h11 streaming parsing: {e}", file=sys.stderr)
        # Return None or re-raise for critical errors
        return None


if __name__ == "__main__":
    print("Paste or pipe raw HTTP request or response data into standard input.")
    print("By default, it attempts to parse as a Request.")
    print("Press Ctrl+D (or Ctrl+Z on Windows) on an empty line when done.")
    print("-" * 20)

    # Simple argument handling to switch between request and response parsing
    parse_as_request = True
    if len(sys.argv) > 1 and sys.argv[1].lower() == 'response':
        parse_as_request = False
        print("Parsing as HTTP Response.")
    else:
         print("Parsing as HTTP Request (add 'response' argument to parse a response).")


    try:
        # Get the binary standard input buffer
        stdin_buffer = sys.stdin.buffer

        # Attempt to parse the message using h11 stream parsing
        message = parse_http_stream_with_h11(stdin_buffer, is_request=parse_as_request)

        if message:
            print("\n--- Parsed Message ---")
            print(message) # Uses the __repr__ to show status/state/error

            if message.parsing_error:
                 print(f"Parsing stopped due to error: {message.parsing_error}", file=sys.stderr)
                 print("-" * 20) # Add separator and exit if there was a parse error
                 sys.exit(1)


            # Print decoded versions of start line parts for readability
            if message.is_request:
                print(f"Method: {message.method.decode('ascii', errors='replace') if message.method else 'N/A'}")
                print(f"Path:   {message.path.decode('ascii', errors='replace') if message.path else 'N/A'}")
                print(f"Version:HTTP/{message.http_version.decode('ascii', errors='replace') if message.http_version else 'N/A'}")
            elif message.is_response:
                print(f"Version:HTTP/{message.http_version.decode('ascii', errors='replace') if message.http_version else 'N/A'}")
                print(f"Status Code: {message.status_code}")
                print(f"Reason: {message.reason_phrase.decode('latin-1', errors='replace') if message.reason_phrase else 'N/A'}")

            print("Headers:")
            if message.headers:
                for name_bytes, value_bytes in message.headers:
                    # Decode header names/values
                    name_str = name_bytes.decode('latin-1', errors='replace')
                    value_str = value_bytes.decode('latin-1', errors='replace')
                    print(f"  {name_str}: {value_str}")
            else:
                 print("  No headers.")

            print(f"Body ({len(message.body)} bytes):")
            # Print body preview (handle potential binary data)
            if message.body:
                try:
                    # Attempt UTF-8 decoding first, fall back to bytes repr
                    print(message.body.decode('utf-8', errors='replace'))
                except UnicodeDecodeError:
                    print(message.body) # Print raw bytes repr if not UTF-8
            else:
                print("  (No body)")

            print("----------------------")
        else:
             print("Failed to initialize parsing.") # Should not happen if no critical error occurs

    except KeyboardInterrupt:
        print("\nOperation cancelled.")
    except Exception as e:
        print(f"An error occurred: {e}", file=sys.stderr)
        sys.exit(1) # Exit with error code

    # Exit successfully if message was complete, or exit with error if incomplete without explicit parse error
    if message and message.message_complete:
         sys.exit(0)
    else:
         sys.exit(1)

