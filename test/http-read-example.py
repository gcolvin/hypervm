import sys
import io
import typing as t

class SimpleHttpMessage:
    """A simple structure for parsed HTTP data."""
    def __init__(self):
        # Start line details
        self.method: t.Optional[str] = None      # Request only
        self.path: t.Optional[str] = None        # Request only
        self.status_code: t.Optional[int] = None # Response only
        self.reason: t.Optional[str] = None      # Response only
        self.version: t.Optional[str] = None     # e.g., 'HTTP/1.1'

        # Headers (case-insensitive dictionary)
        self.headers: t.Dict[str, str] = {}

        # Body (raw bytes)
        self.body: bytes = b''

        # Add attributes to indicate type for clarity
        self.is_request: bool = False
        self.is_response: bool = False

        self._raw_start_line: t.Optional[str] = None # For debugging

    def __repr__(self):
        parts = []
        if self.is_request:
            parts.append(f"Request: {self.method} {self.path} {self.version}")
        elif self.is_response:
            parts.append(f"Response: {self.version} {self.status_code} {self.reason}")
        else:
            parts.append("Unknown message type")

        parts.append(f"headers={len(self.headers)} items")
        parts.append(f"body_len={len(self.body)}")

        return f"SimpleHttpMessage({' '.join(parts)})"

    def get_header(self, name: str, default: t.Optional[str] = None) -> t.Optional[str]:
         """Case-insensitive header lookup."""
         return self.headers.get(name.lower(), default)


def parse_single_header_line(line_bytes: bytes) -> t.Optional[t.Tuple[str, str]]:
    """
    Parses a single raw HTTP header line (e.g., b'Content-Type: text/plain\\r\\n').

    Args:
        line_bytes: The byte string for a single header line, including the newline.

    Returns:
        A tuple (lowercase_name_str, value_str) on success, or None if the line
        is malformed or causes a decoding error. Prints a warning on failure.
    """
    # Headers are Name: Value. Split on the first colon.
    parts = line_bytes.split(b':', 1)
    if len(parts) == 2:
        try:
            # Decode header name and value using latin-1 as per HTTP
            name = parts[0].strip().decode('latin-1')
            value = parts[1].strip().decode('latin-1')
            # Return name in lowercase for case-insensitive storage/lookup
            return (name.lower(), value)
        except UnicodeDecodeError:
             print(f"Warning: Skipping header due to decoding error: {line_bytes!r}", file=sys.stderr)
             return None # Indicate parsing failed for this line
        except Exception as e:
            print(f"Warning: Skipping header due to parsing error ({type(e).__name__}): {line_bytes!r}", file=sys.stderr)
            return None # Indicate parsing failed
    else:
        # Handle malformed header lines (e.g., lines without a colon, or HTTP folding)
        # For simplicity, we warn and return None for anything not "Name: Value"
        print(f"Warning: Skipping malformed header line: {line_bytes!r}", file=sys.stderr)
        return None


def parse_http_stream_factored_headers(stream: t.BinaryIO) -> t.Optional[SimpleHttpMessage]:
    """
    Parses an HTTP message (request or response) from a binary stream
    by reading header lines incrementally and using a factored function
    to parse each line, then reading the rest as the body.

    Note: This handles reading and parsing headers line-by-line and separating
    the body, but it does NOT interpret Content-Length or Transfer-Encoding for
    the body. It reads everything after the header block as the body until EOF.

    Args:
        stream: A binary file-like object (like sys.stdin.buffer).

    Returns:
        A SimpleHttpMessage object if parsing is successful, otherwise None.
    """
    try:
        # 1. Read and parse the start line
        start_line_bytes = stream.readline()

        if not start_line_bytes or start_line_bytes == b'\r\n' or start_line_bytes == b'\n':
             # Handle empty input or immediate empty line (invalid HTTP)
             print("Error: Input is empty or missing start line.", file=sys.stderr)
             return None

        # Decode start line using latin-1 (common for HTTP headers/start lines)
        start_line = start_line_bytes.decode('latin-1').strip()

        parsed_message = SimpleHttpMessage()
        parsed_message._raw_start_line = start_line # Store raw line for debug

        # Parse the start line (same logic as before)
        parts = start_line.split(' ')

        if len(parts) >= 2 and parts[0].isupper():
             if len(parts) != 3: # Basic check for GET / HTTP/1.1 structure
                 print(f"Warning: Unusual request line format: {start_line}", file=sys.stderr)
                 parsed_message.method = parts[0] if len(parts) > 0 else None
                 parsed_message.path = parts[1] if len(parts) > 1 else None
                 parsed_message.version = parts[2] if len(parts) > 2 else None
             else:
                 parsed_message.method, parsed_message.path, parsed_message.version = parts
             parsed_message.is_request = True

        elif len(parts) >= 2 and parts[0].startswith('HTTP/'):
             if len(parts) < 2: # Need at least version and status code
                  print(f"Warning: Unusual response line format: {start_line}", file=sys.stderr)
                  parsed_message.version = parts[0] if len(parts) > 0 else None
                  try:
                      parsed_message.status_code = int(parts[1]) if len(parts) > 1 else None
                  except (ValueError, IndexError):
                       parsed_message.status_code = None
                  parsed_message.reason = ' '.join(parts[2:]) if len(parts) > 2 else None
             else:
                parsed_message.version = parts[0]
                try:
                    parsed_message.status_code = int(parts[1])
                except ValueError:
                    print(f"Error: Invalid status code in response line: {start_line}", file=sys.stderr)
                    return None
                parsed_message.reason = ' '.join(parts[2:])
             parsed_message.is_response = True

        else:
             print(f"Error: Could not identify start line as request or response: {start_line}", file=sys.stderr)
             return None


        # 2. Read header lines until the empty line (\r\n) and parse them
        headers_dict: t.Dict[str, str] = {}
        while True:
            header_line_bytes = stream.readline()

            if not header_line_bytes:
                # EOF reached before finding the empty header-terminating line
                print("Error: EOF reached before finding end of headers.", file=sys.stderr)
                # Populate headers found so far before returning None
                parsed_message.headers = headers_dict
                return parsed_message # Return partial message structure

            # Check for the empty line (either \r\n or just \n)
            if header_line_bytes == b'\r\n' or header_line_bytes == b'\n':
                break # Found the end of headers

            # Use the factored function to parse the line
            parsed_pair = parse_single_header_line(header_line_bytes)

            if parsed_pair:
                name, value = parsed_pair
                # Store the parsed header in the dictionary
                headers_dict[name] = value # Name is already lowercased by parse_single_header_line

        parsed_message.headers = headers_dict


        # 3. Read the rest of the stream as the body
        # Note: This reads until EOF. It does NOT respect Content-Length
        # or decode Transfer-Encoding.
        body_bytes = stream.read()
        parsed_message.body = body_bytes

        return parsed_message

    except Exception as e:
        # Catch any unexpected errors during the process
        print(f"An unexpected error occurred during parsing: {e}", file=sys.stderr)
        return None


if __name__ == "__main__":
    print("Paste or pipe a complete raw HTTP message (request or response) into standard input.")
    print("Headers will be read and parsed line by line using a factored function, then the remaining data as body.")
    print("Press Ctrl+D (or Ctrl+Z on Windows) on an empty line when done.")
    print("-" * 20)

    try:
        # Use sys.stdin.buffer for binary stream reading
        stdin_buffer = sys.stdin.buffer

        # Attempt to parse the message from the stream line-by-line
        message = parse_http_stream_factored_headers(stdin_buffer)

        if message:
            print("\n--- Parsed Message ---")
            print(message) # Uses the __repr__

            # Print specific details based on message type
            if message.is_request:
                print(f"Method: {message.method}")
                print(f"Path:   {message.path}")
            elif message.is_response:
                print(f"Status Code: {message.status_code}")
                print(f"Reason: {message.reason}")

            if message.version:
                 print(f"HTTP Version: {message.version}")

            print("Headers:")
            if message.headers:
                # Print headers from the dictionary (keys are lowercase)
                for name, value in message.headers.items():
                    print(f"  {name}: {value}")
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
            sys.exit(0) # Exit successfully

        else:
             print("\nFailed to parse the HTTP message.")
             sys.exit(1) # Exit with error code


    except KeyboardInterrupt:
        print("\nOperation cancelled.")
        sys.exit(1)
    except Exception as e:
        print(f"An error occurred: {e}", file=sys.stderr)
        sys.exit(1)
