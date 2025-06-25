# not comments on the wire
#PUT relay.py HTTP/1.1
#hypercycle: {}
#content-type: application/hyper-python


#
#  loop processing HTTP requests on stdin and sending result to requested address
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

   # loop processing HTTP requests
   while http_process_request(sys.stdin, sockfd):
      sys.stdout.write('HTTP/1.1 200 OK\r\n\r\n')
      continue

except Exception as e:
   sys.stdout.write('HTTP/1.1 500 Internal Server Error\r\n\r\n{str(e)}')
   return False

