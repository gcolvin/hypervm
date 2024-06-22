//
// Executes the <source code> in an HTTP POST message with the given <VM>.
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
##include "vmutils.h"

// parse header by abusing regex -- not yet worth effort to fully comply with RFC
// * field order matters
// * whitespace matters
// * case matters
// * some invalid names will parse OK
// * either \n or \r*\n end lines and empty line ends header
static const char regex_post[] =
   "POST +/([0-9a-zA-Z_-/]+)/([0-9a-zA-Z_]+) HTTP/1.1((\r\n)|(\n))"
   "Content-Type: application/x-([0-9a-zA-Z_-]+)((\r\n)|(\n))"
   "Content-Length: ([0-9])+((\r\n)|(\n))((\r\n)|(\n))";

// should be more than enough. if not the post will fail with 400 Bad Request
static const int MAX_HEADER = 4*FILENAME_MAX;

// fields are parsed as pointers into or copies of header content
struct header_fields {
   char *path;
   char *file;
   char *vm;
   char *length;
};
struct header_paths {
   char code_path[FILENAME_MAX];
   char vm_path[FILENAME_MAX];
   char vm_name[FILENAME_MAX];
};

// parse fields from header
static int parse_header(char header[MAX_HEADER], struct header_fields *fields)
{
   regex_t messagex;
   int err;
   err = regcomp(&messagex, regex_post, REG_EXTENDED);
   if (err)
      return 0;
   regmatch_t match[4];
   err = regexec(&messagex, header, 3, match, 0);
   regfree(&messagex);
   if (err)
      return 0;

   fields->path   = header + match[0].rm_so; header[match[0].rm_eo] = 0;
   fields->file   = header + match[1].rm_so; header[match[1].rm_eo] = 0;
   fields->vm     = header + match[2].rm_so; header[match[2].rm_eo] = 0;
   fields->length = header + match[3].rm_so; header[match[3].rm_eo] = 0;

   return 1;
}

// copy parsed message contents to paths and source code file
static int copy_code(const struct header_fields *fields, struct header_paths *paths)
{
   snprintf(paths->code_path, FILENAME_MAX, "%s/%s",fields->path, fields->file);
   snprintf(paths->vm_path, FILENAME_MAX, "%s",fields->vm);
   snprintf(paths->vm_name, FILENAME_MAX, "%s",fields->vm);
   int codefd = open(paths->code_path, O_WRONLY);
   if (codefd < 0)
      return codefd;
   return copy_file(STDIN_FILENO, codefd, atol(fields->length));
}

// parse message fields and copy code for execution
// send appropriate HTTP responses for errors or success
static void post_message(struct header_paths *paths)
{
   char header[MAX_HEADER];
   struct header_fields fields;

   if (read(STDIN_FILENO, header, MAX_HEADER) < 0) {
      printf("HTTP/1.1 400 Bad Request %s\r\n\r\n", strerror(errno));
      ERR("read_header");
   }
   if (parse_header(header, &fields) == 0) {
      printf("HTTP/1.1 400 Bad Request\r\n\r\n");
      ERR("parse_header");
   }
   if (copy_code(&fields, paths) == 0) {
      printf("HTTP/1.1 404 Not Found: %s\r\n\r\n", strerror(errno));
      ERR("copy_code");
   }
   printf("HTTP/1.1 202 Accepted\r\n\r\n");
}

// forked by HyperVM to exec() code in specified VM
int vm_exec()
{
   // prepare message for execution
   static struct header_paths paths;
   post_message(&paths);

   // become VM process to exec code
   execl(paths.vm_path, paths.vm_name, paths.code_path, NULL);

   // successful exec does not returm
   printf("HTTP/1.1 500 Internal Server Error: %s\r\n\r\n", strerror(errno));
   ERR("execl");
}

int main()
{
   return vm_exec();
}

