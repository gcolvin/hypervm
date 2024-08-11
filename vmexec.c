//
// Executes the <source code> in an HTTP POST message with the given <vm>.
//
// Request syntax:
//
//   POST <code-path> HTTP/1.1
//   [content-type: application/x-<vm>]
//   [content-length: <n code bytes>]
//
//   <source code bytes>
//
// Response:
//
//    HTTP/1.1 202 Accepted
//
// or an error message.
//
// HTTP messages required by the HyperVM are handled here.
//
#include "vmutils.h"

// parse header using regex
//   suport only fields we need
//   be a bit more lenient on case than rfc
//   be a bit stricter on names than posix
#define REGEX_POST "POST (.+) HTTP.+"
//#define REGEX_POST "POST +([0-9a-zA-Z_-/]+) +HTTP.+\n"
#define REGEX_TYPE "Content-Type: application/x-([0-9a-zA-Z_-]+)"
#define REGEX_LEN  "Content-Length: ([0-9]+)"
#define REGEX_END  "\n"

// more than enough. if not the post will fail with 400 Bad Request
#define MAX_LINE (2*FILENAME_MAX)

// fields are parsed as pointers into header lines
static struct header {
   char code_path[MAX_LINE];
   char vm_name[MAX_LINE];
   char content_length[MAX_LINE];
   char end[MAX_LINE];
} header;

static int match_line(char line[MAX_LINE], char match[MAX_LINE], const char regex[], int cflags)
{
OK("match_line(regex, line): match");
OK(regex);
OK(line);
   regex_t messagex;
   if (regcomp(&messagex, regex, REG_EXTENDED|cflags))
      return -1;
   regmatch_t matches[2];
   int miss = regexec(&messagex, line, 2, matches, 0);
   regfree(&messagex);
   if (miss)
      return 0;
   // copy first matched substring into zeroed output field
   int off = matches[1].rm_so;
   int n = matches[1].rm_eo - off;
   bzero(match, MAX_LINE);
   memcpy(match, line + off, n);
OK(match);
   return 1;
}

// parse fields from header
static int read_header(int fd)
{
   char line[MAX_LINE];

   // first line must be POST of code path
   if (read_line(fd, MAX_LINE, line) < 0)
      return -1;
   if (match_line(line, header.code_path, REGEX_POST, REG_ICASE) <= 0)
      return -1;

   // parse header until we have a vm name and content length or run out of lines.
   // convoluted logic here to say the terminator lines must come last and there
   // be only one of each vm_type and content_length fields otherwise
   int name = 0, len = 0, end = 0, deja = 0;
   for (;;) {

OK("...read line:");
      if (read_line(fd, MAX_LINE, line) <= 0)
         break;
OK(line);
OK("...");

OK("...match name:");
      name = match_line(line, header.vm_name, REGEX_TYPE, REG_ICASE);
      if (name < 0)
         return -1;
      if (name == 1)
         continue;

OK("...match length:");
      len = match_line(line, header.content_length, REGEX_LEN, REG_ICASE);
      if (len < 0)
         return -1;
      if (len == 1)
         continue;

OK("...match end:");
      end = match_line(line, 0, REGEX_END, REG_NOSUB);
      if (end < 0)
         return -1;
      if (end == 0) {
OK("end == 0");
if(name && len) OK("name && len");
if(deja) OK("deja");
         if (name && len)
            return -1;
         continue;
      }
      if (end == 1) {
OK("end == 1");
if(name && len) OK("name && len");
if(deja) OK("deja");
         if (name && len) {
            if (deja)
               return 1;
            deja = 1;
            continue;      // got one empty line, look for another
         } else
            return -1;
      }

      if (!(name | len | end))
{
   ERR("!(name | len | end)");
         return -1;

}
   }
   return -1;
}

// message contents is source code file
static int copy_code(int fd)
{
   int codefd = open(header.code_path, O_WRONLY);
   if (codefd < 0)
      return codefd;
   return copy_file(fd, codefd, atol(header.content_length));
}

// forked by HyperVM to exec() code in specified VM
int vm_exec()
{
   // parse message header and copy code for execution
   // send appropriate HTTP responses for errors or success
   if (read_header(STDIN_FILENO) < 0) {
      printf("HTTP/1.1 400 Bad Request\r\n\r\n");
      ERR("read_header");
   }
   if (copy_code(STDIN_FILENO) < 0) {
      printf("HTTP/1.1 404 Not Found: %s\r\n\r\n", strerror(errno));
      ERR("copy_code");
   }
   printf("HTTP/1.1 202 Accepted\r\n\r\n");

   // become VM process to exec code
   execl(header.vm_name, header.vm_name, header.code_path, NULL);

   // successful exec does not returm
   printf("HTTP/1.1 500 Internal Server Error: %s\r\n\r\n", strerror(errno));
   ERR("execl");
}

int main()
{
   return vm_exec();
}
