#include "vmutils.h"

// copy max bytes of input file to output, or tail if max is -1
// return 0 on success or EOF, negative on failure
int copy_file(int infd, int outfd, long max)
{
   #ifdef PIPE_BUF
      #define BUF_SIZE PIPE_BUF
   #else
      #define BUF_SIZ 512
   #endif
   char buf[BUF_SIZ];
   int nsent = 0;
   for(long n=0; n < max; nsent += n) {
      if ((n = read(infd, buf, sizeof buf)) < 0)
          ERR("copy_file read");
      if (n == 0)
          return nsent;
      if (write(outfd, buf, n) < n)
          ERR("copy_file write");
   }
   return nsent;
}

#include "vmutils.h"

// read line from file into buffer
//    input line is null, \n, \r\n or EOF
//....must read one byte at a time so tail after terminator remains available
// replace terminator with null in buffer
// return 0 on success, negative on failure
int read_line(int fd, int max, char buffer[max]) {
   int i = 0, term = 0, n = 0;
   for (;; ++i) {
      if (i == max)
         return -1;
      n = read(fd, buffer+i, 1);
      if (n <= 0)
         break;
      int c = buffer[i];
      if (c == 0)
         break;
      if (c == '\n')
         break;
      if (c == '\r')
         continue;
      term = i;
   }
   buffer[term]= 0;
   return n;
}
