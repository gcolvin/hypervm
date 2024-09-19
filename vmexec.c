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
   "Usage: vmexec post_path\n";

// parse header by abusing regex -- not yet worth effort to fully comply with RFC
// * order doesn't matter, not even first line
// * whitespace doesn't matter
// * case doesn't matter
// * negative content length means read to EOF (for easier testing)
// * invalid fields might parse OK
// * either \n or \r\n end lines and empty line ends header

static const char regex_path[]   = "\nPOST +/([0-9a-zA-Z_-/]+)";
static const char regex_file[]   = "/([0-9a-zA-Z_]+) +HTTP/1.1((\r\n)|(\n))";
static const char regex_vm[]     = "\ncontent-type: +application/x-([0-9a-zA-Z_-]+)((\r\n)|(\n))";
static const char regex_length[] = "\ncontent-length: +([0-9-])+((\r\n)|(\n))((\r\n)|(\n))";

// should be more than enough. if not the post will fail with 400 Bad Request
static char header[4*FILENAME_MAX];

// fields are parsed as pointers into header content
static struct {
   const char *path;
   const char *file;
   const char *vm;
   const char *length;
} fields;

// find first match for regex in header, null terminate the match, and return its address
static const char* regex_match(const char* regex) {

   // compile and execute regular expressions
   regex_t fieldx;
   int err = regcomp(&fieldx, regex, REG_EXTENDED|REG_ICASE);
   if (!err) {
      regmatch_t match[4];
      int len = regexec(&fieldx, header, 3, match, 0);
      regfree(&fieldx);
      if (len != -1) {
         header[match[0].rm_eo] = 0;
         return header + match[0].rm_so;
      }
   }

   regmatch_t match[4];

   err = regcomp(&fieldx, regex, REG_EXTENDED|REG_ICASE);
   if (err) {
      HTTP("HTTP/1.1 400 Bad Request %d=%s\r\n\r\n");
      ERR("regex_match");
   }

   int len = regexec(&fieldx, header, 3, match, 0);
   regfree(&fieldx);
   if (len == -1) {
      HTTP("HTTP/1.1 400 Bad Request %d=%s\r\n\r\n");
      ERR("regex_match");
   }

   header[match[0].rm_eo] = 0;
   return header + match[0].rm_so;
}

// parse and null-terminate fields from header
static int parse_header()
{
   fields.path   = regex_match(regex_path);
   fields.file   = regex_match(regex_file);
   fields.vm     = regex_match(regex_vm);
   fields.length = regex_match(regex_length);
   return 0;
}

// names of the VM binary for execl(), and the message containing the code to run
static char vm_bin[FILENAME_MAX];
static char vm_code[FILENAME_MAX];

// copy message contents to source code file
static int copy_vm_code(const char* vm_path)
{
   snprintf(vm_bin, FILENAME_MAX, "./%s/%s", vm_path, fields.vm);
   snprintf(vm_code, FILENAME_MAX, "./%s/%s",fields.path, fields.file);
   int codefd = open(vm_code, O_WRONLY);
   if (codefd == -1)
      return codefd;
   return copy_file(STDIN_FILENO, codefd, atol(fields.length));
}

// parse header fields and copy code into paths for exec
// send appropriate HTTP responses for errors or success
static void post_message(const char* vm_path)
{
   errno = 0;
   if (read(STDIN_FILENO, header, sizeof(header)) == -1) {
      HTTP("HTTP/1.1 400 Bad Request %d=%s\r\n\r\n");
      ERR("read_header");
   }
   errno = 0;
   if (parse_header() == -1) {
      HTTP("HTTP/1.1 400 Bad Request %d=%s\r\n\r\n");
      ERR("parse_header");
   }
   errno = 0;
   if (copy_vm_code(vm_path) == -1) {
      HTTP("HTTP/1.1 404 Not Found %d=%s\r\n\r\n");
      ERR("copy_vm_code");
   }
   printf("HTTP/1.1 202 Accepted\r\n\r\n");
}

// forked by HyperVM to exec() code in specified VM
void vm_exec(const char* vm_path)
{
   // post message containing vm code to temporary file for exec by vm_bin
   post_message(vm_path);

   // keep your hands to yourself
   umask(S_IRWXU);

   // become VM process to exec code
   execl(vm_bin, fields.file, vm_code, (char*)NULL);

   // successful exec does not returm
   HTTP("HTTP/1.1 500 Internal Server Error");
   ERR("execl");
}

int main(int argc, char**argv)
{
   if (argc == 2) {
      vm_exec(argv[1]);
   } else {
      printf(USAGE);
      exit(EXIT_FAILURE);
   }
}
