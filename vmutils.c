#include "vmutils.h"

// copy max bytes of input to output, or tail if max is -1
// zero fill buffer on return
// return 0 on success or EOF, negative on failure
int copy_file(int infd, int outfd, long max)
{
   #ifdef PIPE_BUF
      #define BUF_SIZE PIPE_BUF
   #else
      #define BUF_SIZ 512
   #endif
   char buffer[BUF_SIZ];
   long ncopy = 0;
   int nread = 0, nwrit = 0;
   bzero(buffer, BUF_SIZ);
   for (; ncopy < max; ncopy += nwrit) {
      for (;;) {
         nread = read(infd, buffer, BUF_SIZ);
         if (nread < 0) {
            if (errno == EINTR)  // interrupted by signal, try again
               continue;
            bzero(buffer, BUF_SIZ);
            return -1;
         }
         break;
      }
      if (nread == 0)
          return ncopy;
      for (nwrit=0;;) {
         nwrit = write(outfd, buffer + nwrit, nread -= nwrit);
         if (nwrit < 0) {
            if (errno == EINTR) {
               nwrit = 0;
               continue;
            }
            bzero(buffer, BUF_SIZ);
            return -1;
         }
         if (nwrit < nread)
            continue;
      }
   }
   bzero(buffer, BUF_SIZ);
   return ncopy;
}

#include "vmutils.h"

// read line from file into buffer, very carefully:
//    input line is \n, \r\n or EOF termimated
//....must read one byte at a time so tail after terminator remains available
// on success:
//    buffer is zero filled after line to end of buffer
//    return line length (not including zero fill)
// on failure:
//    buffer is zero filled
//    return negative read error or 0 on buffer overflow
int read_line(int fd, int max, char buffer[max]) {
   int i = 0;
   bzero(buffer, max);
   for (;; ++i) {
      if (i == max) {         // buffer overflow
         bzero(buffer, max);
         return -1;
      }
      char c;
      int n = read(fd, &c, 1);
      if (n < 0) {
         if (errno == EINTR)  // interrupted by signal, try again
            continue;
         bzero(buffer, max);
         return n;
      }
      if (n == 0)
         return 0;            // EOF
      if (c == '\n')
         break;
      if (c == '\r')
         continue;
      buffer[i] = c;
   }
   return i + 1;
}
