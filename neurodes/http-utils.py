# IP and HTTP utilities

def vmconnect_local(pathname):
   sockfd = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
   sockfd.connect(pathname)
   return sockfd

def vmconnect_inet(address, port):
   sockfd = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
   sockfd.connect((address, port))
   return sockfd

#  too simple for the wild wild web but we are on a private subnet
def parse_request(input):

   request_line = input.readline()
   if not request_line:
      return None

   headers = {}
   while True:
      line = input.readline()
      if not line:
         break
      if line == '\r\n' or line == '\n':
         break
      key, value = line.split(':', 1)
      headers[key.strip().lower()] = value.strip()

   body = input.read(headers['content-length'])

   return {
      'request_line': request_line,
      'headers': headers,
      'body': body
   }

def write_request(f, request):
   request_line, method, path, http_version, headers, body = request
      f.write(request['request_line'])
      f.write(request['headers'])
      f.write(request['body'])

