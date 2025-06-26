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
def http_read_message(input):

   message_line = input.readline()
   if not message_line:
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
      'message_line': message_line,
      'headers': headers,
      'body': body
   }

def http_write_message(out, message):
   out.write( message['message_line'])
   out.write message['headers'])
   out.write message['body'])

# process request, write to server and read response
def http_process_message(request, writefd, readfd, script):
   script = request['headers']['hypercycle']['python']
   if script:
      if not request = eval(script, request):
         return None
   http_write_message(writefd, request)
   return http_read_message(readfd)



