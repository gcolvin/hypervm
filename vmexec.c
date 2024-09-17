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
//   suport only fields we need, in order
//   be a bit more lenient on case than rfc
//   be a bit stricter on names than posix
#define REGEX_POST "POST ([./0-9a-zA-Z_-]+) HTTP.+"
#define REGEX_TYPE "Content-Type: application/x-([0-9a-zA-Z_-]+)"
#define REGEX_LEN  "Content-Length: ([0-9]+)"

// more than enough. if not the post will fail with 400 Bad Request
#define MAX_LINE (2*FILENAME_MAX)

// fields are parsed as pointers into header lines
static struct header {
   char code_path[MAX_LINE];
   char vm_name[MAX_LINE];
   char content_length[MAX_LINE];
} header;

static int match_line(char line[MAX_LINE], char match[MAX_LINE], const char regex[], int cflags)
{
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
   return 1;
}

// parse fields from header
static int read_header(int fd)
{
   char line[MAX_LINE];

   // first line must be POST of code path
   if (read_line(fd, MAX_LINE, line) < 0)
      return -1;
   if (match_line(line, header.code_path, REGEX_POST, 0) <= 0)
      return -1;

   // remaining header lines in order
   if (read_line(fd, MAX_LINE, line) <= 0)
      return -1;
   if (match_line(line, header.vm_name, REGEX_TYPE, REG_ICASE) <= 0)
      return -1;
   if (read_line(fd, MAX_LINE, line) <= 0)
      return -1;
   if (match_line(line, header.content_length, REGEX_LEN, REG_ICASE) <= 0)
      return -1;

   // followed by two \n terminated lines
   if (read_line(fd, MAX_LINE, line) <= 0)
      return -1;
   if (line[0] == '\n') {
      if (read_line(fd, MAX_LINE, line) <= 0)
         return -1;
      if (line[0] == '\n')
         return 1;
   }
   return -1;
}

// copy message contents into temporary source code file
static int copy_code(int fd)
{
   char temp[] = ".XXXXXX";
   int len = strlen(header.code_path);
   if (len + sizeof temp >= MAX_LINE)
      return -1;
   memcpy(header.code_path + len, temp, sizeof temp);
   int codefd = mkstemp(header.code_path);
   if (codefd < 0) {
      WARN("mkstemp");
      return -1;
   }
   if (fchmod(codefd, S_IRWXU)) {
      WARN("fchmod");
      return -1;
   }
   return copy_file(fd, codefd, atol(header.content_length));
}

// forked by HyperVM to exec() code in specified VM
void vm_exec()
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

   // keep your hands to yourself
   umask(S_IRWXU);

   // become VM process to exec code
   execl(header.vm_name, header.vm_name, header.code_path, NULL);

   // successful exec does not returm
   printf("HTTP/1.1 500 Internal Server Error: %s\r\n\r\n", strerror(errno));
   ERR("execl");
}

int main(int argc, char**argv)
{
   if (argc == 2) {
      exec_path = argv[1];
      vm_exec();
   }
   printf(USAGE);
   exit(EXIT_FAILURE);
}
