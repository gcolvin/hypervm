#include "vmutils.h"

int copy_file(int infd, int outfd)
{
   char buf[_SC_PAGESIZE];
   int nsend;
   for(int n=0;; n += nsend) {
      if ((nsend = read(infd, buf, sizeof buf)) < 0)
          ERR("copy_file read");
      OK("sendfd read");
      if (nsend == 0)
          return n;
      if (write(outfd, buf, nsend) < nsend)
          ERR("copy_file write");
      OK("sendfd write");
   }
   return 0;
}

char* read_line(FILE* fp, int max, char buf[max]) {
   int n = 0;
   for (; n < max; ++n) {
      int c = getc(fp);
      if (c == EOF) {
         buf[n] = 0;
         return NULL;
      }
      if (c == '\n')
         break;
      if (c == '\r')
         continue;
      buf[n] = c;
   }
   buf[n] = 0;
   return buf + n;
}
