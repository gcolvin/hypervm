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

static const char USAGE[] =
   "Usage: vmexec exec_path\n";

static char* exec_path;

// parse header by abusing regex -- not yet worth effort to fully comply with RFC
// * field order matters
// * whitespace doesn't matter
// * case doesn't matter
// * negative content length means read to EOF (for easier testing)
// * some invalid names will parse OK
// * either \n or \r\n end lines and empty line ends header
static const char regex_post[] =
   "POST +/([0-9a-zA-Z_-/]+)/([0-9a-zA-Z_]+) +HTTP/1.1((\r\n)|(\n))"
   "content-type: +application/x-([0-9a-zA-Z_-]+)((\r\n)|(\n))"
   "content-length: +([0-9]-)+((\r\n)|(\n))((\r\n)|(\n))";

// should be more than enough. if not the post will fail with 400 Bad Request
static char header[4*FILENAME_MAX];

// fields are parsed as pointers into header content
static struct {
   char *path;
   char *file;
   char *vm;
   char *length;
} fields;

static char vm_bin[FILENAME_MAX];
static char vm_code[FILENAME_MAX];

// parse and null-terminate fields from header
static int parse_header()
{
   regex_t messagex;
   int err;
   err = regcomp(&messagex, regex_post, REG_EXTENDED|REG_ICASE);
   if (err)
      return -1;
   regmatch_t match[4];
   err = regexec(&messagex, header, 3, match, 0);
   regfree(&messagex);
   if (err)
      return -1;

   fields.path   = header + match[0].rm_so; header[match[0].rm_eo] = 0;
   fields.file   = header + match[1].rm_so; header[match[1].rm_eo] = 0;
   fields.vm     = header + match[2].rm_so; header[match[2].rm_eo] = 0;
   fields.length = header + match[3].rm_so; header[match[3].rm_eo] = 0;

   return 0;
}

// copy message contents to source code file
static int copy_vm_code()
{
   snprintf(vm_bin, FILENAME_MAX, "./%s/%s", exec_path, fields.vm);
   snprintf(vm_code, FILENAME_MAX, "./%s/%s",fields.path, fields.file);
   int codefd = open(vm_code, O_WRONLY);
   if (codefd < 0)
      return codefd;
   return copy_file(STDIN_FILENO, codefd, atol(fields.length));
}

// parse header fields and copy code into paths for exec
// send appropriate HTTP responses for errors or success
static void post_message()
{
   errno = 0;
   if (read(STDIN_FILENO, header, sizeof(header)) == -1) {
      fprintf(stderr, "HTTP/1.1 400 Bad Request %d=%s\r\n\r\n",
               errno, strerror(errno));
      ERR("read_header");
   }
   errno = 0;
   if (parse_header() == -1) {
      fprintf(stderr, "HTTP/1.1 400 Bad Request %d=%s\r\n\r\n",
               errno, errno ? strerror(errno) : "");
   }
   errno = 0;
   if (copy_vm_code() == -1) {
      fprintf(stderr, "HTTP/1.1 404 Not Found %d=%s\r\n\r\n",
               errno, errno ? strerror(errno) : "");
      ERR("copy_vm_code");
   }
   printf("HTTP/1.1 202 Accepted\r\n\r\n");
}

// forked by HyperVM to exec() code in specified VM
void vm_exec()
{
   // post message containing vm code to temporary file for exec by vm_bin
   post_message();

   // keep your hands to yourself
   umask(S_IRWXU);

   // become VM process to exec code
   execl(fields.path, vm_bin, vm_code, (char*)NULL);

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
