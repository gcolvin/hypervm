# not comments on the wire
#PUT relay.py HTTP/1.1
#hypercycle: {}
#content-type: application/hyper-python


#
#  VM to loop processing HTTP requests and sending result to requested path
#
USAGE = "http-relay <path>|<d.d.d.d:port>]"

import sys
import http_utils

# read, process, and write request from stdin to fd
def http_relay(fd, script):
   request = parse_request(sys.stdin)
   if request:
      script = request['headers']['hypercycle']['python']
      if script:
         if not eval(script, request):
            return False
   write_request(fd, request)
   return True

try:
   # open socket
   if len(argv) < 2:
      print(USAGE)
      returh
   if (sscanf(argv[1], '$s:$d', address, port)
      sockfd = vmconnect_inet(address, port)
   elif (sscanf(argv[1], '$s', path)
      sockfd = vmconnect_local(path)
   else:
      sys.exit(USAGE)
   if not sockfd
      sys.exit("couldn't open socket")

   # loop processing HTTP requests
   while http_relay(sockfd, script):
      os.stdout.write('HTTP/1.1 200 OK\r\n\r\n')
      continue

except Exception as e:
   os.stdout.write('HTTP/1.1 500 Internal Server Error\r\n\r\n{str(e)}')
   os.stdout.write('HTTP/1.1 500 Internal Server Error\r\n\r\n{str(e)}')
   return False

