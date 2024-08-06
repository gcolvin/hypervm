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

// parse header using regex. be a bit more lenient on case than standard
#define REGEX_POST "POST +/([0-9a-zA-Z_-/]+) +HTTP/1.1\n"
#define REGEX_TYPE "Content-Type: application/x-([0-9a-zA-Z_-]+)\n"
#define REGEX_LEN  "Content-Length: ([0-9])+)\n"
#define REGEX_END  "\n"

// more than enough. if not the post will fail with 400 Bad Request
#define MAX_LINE (2*FILENAME_MAX)

// fields are parsed as pointers into header lines
static struct header {
   struct lines {
      char post[MAX_LINE];
      char type[MAX_LINE];
      char length[MAX_LINE];
   } lines;
   struct fields {
      char *code_path;
      char *vm_name;
      char *content_length;
   } fields;
} header;

static int parse_line(const char regex[], int cflags,
                      int max_line, char line[max_line],
                      int max_matches, regmatch_t matches[max_matches],
                      char** ppfield, char* pline)
{
   OK("parse_line");
   regex_t messagex;
   if (regcomp(&messagex, regex, REG_EXTENDED|cflags))
      return -1;
   int miss = regexec(&messagex, line, 3, matches, 0);
   regfree(&messagex);
   if (miss)
      return -1;
   if (ppfield && *ppfield && pline) {
      *ppfield = pline + matches[1].rm_so;
      pline[matches[1].rm_eo] = 0;
   }
   return 0;
}

// parse fields from header
static int read_header()
{
   OK("read_header");
   regmatch_t matches[2];

   // first line is POST of code path
   if (read_line(STDIN_FILENO, MAX_LINE, header.lines.post) < 0)
      return -1;
   if (parse_line(REGEX_POST, MAX_LINE, REG_ICASE, header.lines.post,
                  2, matches, &header.fields.code_path, header.lines.post) < 0)
      return -1;

   // parse header until we have a vm name and content length or run out of lines
   // error id don't match sny of those patterns
   while (read_line(STDIN_FILENO, MAX_LINE, header.lines.type) > 0) {
      if (!header.fields.vm_name) {
         if (parse_line(REGEX_POST, MAX_LINE, REG_ICASE, header.lines.post,
                        2, matches, &header.fields.vm_name, header.lines.type) < 0)
            return -1;
         continue;
      }
      if (!header.fields.content_length) {
         if (parse_line(REGEX_LEN, REG_ICASE, MAX_LINE, header.lines.type,
                        2, matches, &header.fields.content_length, header.lines.type) < 0)
            return -1;
         continue;
      }
      if (header.fields.vm_name && header.fields.content_length) {
         if (parse_line(REGEX_END, 0, MAX_LINE, header.lines.length, 2, matches, 0, 0) < 0)
            return -1;
      }
      return -1;
   }
   return -1;
}

// message contents source code file
static int copy_code()
{
   OK("copy_code");
   int codefd = open(header.fields.code_path, O_WRONLY);
   if (codefd < 0)
      return codefd;
   return copy_file(STDIN_FILENO, codefd, atol(header.fields.content_length));
}

// forked by HyperVM to exec() code in specified VM
int vm_exec()
{
   // parse message header.fields and copy code for execution
   // send appropriate HTTP responses for errors or success
   if (read_header() < 0) {
      printf("HTTP/1.1 400 Bad Request\r\n\r\n");
      ERR("read_header");
   }
   if (copy_code() < 0) {
      printf("HTTP/1.1 404 Not Found: %s\r\n\r\n", strerror(errno));
      ERR("copy_code");
   }
   printf("HTTP/1.1 202 Accepted\r\n\r\n");

   // become VM process to exec code
   execl(header.fields.vm_name, header.fields.vm_name, header.fields.code_path, NULL);

   // successful exec does not returm
   printf("HTTP/1.1 500 Internal Server Error: %s\r\n\r\n", strerror(errno));
   ERR("execl");
}

int main()
{
   return vm_exec();
}

