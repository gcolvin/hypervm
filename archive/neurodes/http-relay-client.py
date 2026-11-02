# not comments on the wire
#  UT relay.py HTTP/1.1
#hypercycle: {}
#content-type: application/hyper-python


#
#  loop processing HTTP requests from stdin for message to server
#
#   the request may include a script, which is a python expression to run:
#
#     request = eval(script, request)
#
USAGE = "http-relay <path>|<d.d.d.d:port>]"

import http_utils

try:
   # open socket
   if len(argv) < 2:
      sys.exit(USAGE)
   if (sscanf(argv[1], '$s:$d', address, port)
      sockfd = vmconnect_inet(address, port)
   elif (sscanf(argv[1], '$s', path)
      sockfd = vmconnect_local(path)
   else:
      sys.exit(USAGE)
   if not sockfd
      raise Exception("connect to socket failed")
   readfd = dup(sockfd)
   writefd = dup(sockfd)
   close(sockfd);

   # loop processing HTTP requests
   while request = http_read_message(sys.stdin):
      script = request['headers']['hypercycle']['python']
      if script:
         if not request = eval(script, request):
            return None
      http_write_message(writefd, request)
      if response = http_read_message(readfd)
         http_write_message(sys.stdout, response)

except Exception as e:
   sys.stdout.write('HTTP/1.1 500 Internal Server Error\r\n\r\n{str(e)}')
   return False
