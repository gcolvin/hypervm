# IP and HTTP utilities

def vmconnect_local(pathname):
   sockfd = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
   sockfd.connect(pathname)
   return sockfd

def vmconnect_inet(address, port):
   sockfd = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
   sockfd.connect((address, port))
   return sockfd

def vmaccept_inet(address, ):
   sockfd = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
   sockfd.connect((address, port))
   return sockfd

# too simple for the wild wild web but we are on a private subnet
# can switch to more heavy-duty classes if needed
def http_read_message(input):

   method = input.readline()
   if not method:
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
      'method': method,
      'headers': headers,
      'body': body
   }

def http_write_message(out, message):
   out.write(message['method'])
   out.write(message['headers'])
   out.write(message['body'])


