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

// parse header using regex. be a bit more lenient than standard
static const char regex_post[] =
   "POST +/([0-9a-zA-Z_-/]+) +HTTP/1.1((\r\n)|(\n))";
static const char regex_type[] =
   "Content-Type: application/x-([0-9a-zA-Z_-]+)((\r\n)|(\n))";
static const char regex_length[] =
   "Content-Length: ([0-9])+((\r\n)|(\n))((\r\n)|(\n))";

// more than enough. if not the post will fail with 400 Bad Request
#define MAX_LINE (2*FILENAME_MAX)

// fields are parsed as pointers into header lines
static struct header_lines {
   char post[MAX_LINE];
   char type[MAX_LINE];
   char length[MAX_LINE];
} lines;
static struct header_fields {
   char *code_path;
   char *vm_name;
   char *content_length;
} fields;

static int parse_line(const char regex[], int cflags,
                      int max_line, char line[max_line],
                      int max_matches, regmatch_t matches[max_matches])
{
   OK(parse_line);
   regex_t messagex;
   int err = regcomp(&messagex, regex, REG_EXTENDED|cflags);
   if (err)
      return -1;
   int miss = regexec(&messagex, line, 3, matches, 0);
   regfree(&messagex);
   return !miss;
}

// parse fields from header
static int read_header()
{
   OK(read_header);
   regmatch_t matches[1];

   // first line is POST of code path
   if (read_line(STDIN_FILENO, MAX_LINE, lines.post) < 0)
      return -1;
   if (parse_line(regex_post, 0, MAX_LINE, lines.post, 1, matches) < 0)
      return -1;
   fields.code_path = lines.post + matches[0].rm_so;
   lines.post[matches[0].rm_eo] = 0;

   int match, n;
   while (!fields.vm_name || !fields.content_length) {
      n = read_line(STDIN_FILENO, MAX_LINE, lines.type);
      if (n == 0)
         return 0;
      if (n < 0)
         return n;
      if (!fields.vm_name) {
         match = parse_line(regex_type, REG_ICASE, MAX_LINE, lines.type, 1, matches);
         if (match < 0)
            return -1;
         if (match) {
            fields.vm_name = lines.type + matches[0].rm_so;
            lines.type[matches[0].rm_eo] = 0;
            continue;
         }
      }
      if (!fields.content_length) {
         match = parse_line(regex_length, REG_ICASE, MAX_LINE, lines.type, 1, matches);
         if (match < 0)
            return -1;
         if (match) {
            fields.content_length = lines.length + matches[0].rm_so;
            lines.length[matches[0].rm_eo] = 0;
            continue;
         }
      }
      return -1;
   }
   return 1;
}

// copy parsed message contents to paths and source code file
static int copy_code()
{
   OK(copy_code);
   int codefd = open(fields.code_path, O_WRONLY);
   if (codefd < 0)
      return codefd;
   return copy_file(STDIN_FILENO, codefd, atol(fields.content_length));
}

// parse message fields and copy code for execution
// send appropriate HTTP responses for errors or success
static void post_message()
{
   if (read_header() < 0) {
      printf("HTTP/1.1 400 Bad Request\r\n\r\n");
      ERR("read_header");
   }
   if (copy_code() < 0) {
      printf("HTTP/1.1 404 Not Found: %s\r\n\r\n", strerror(errno));
      ERR("copy_code");
   }
   printf("HTTP/1.1 202 Accepted\r\n\r\n");
}

// forked by HyperVM to exec() code in specified VM
int vm_exec()
{
   // prepare message for execution
   post_message();

   // become VM process to exec code
   execl(fields.vm_name, fields.vm_name, fields.code_path, NULL);

   // successful exec does not returm
   printf("HTTP/1.1 500 Internal Server Error: %s\r\n\r\n", strerror(errno));
   ERR("execl");
}

int main()
{
   return vm_exec();
}

