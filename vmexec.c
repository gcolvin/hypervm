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

// simple header parser-- not worth effort to fully enforce RFC
// * case doesn't matter (much)
// * last matching line for field name is used
// * multiple lines for name are ignored
// * some invalid file names might parse OK and some valid ones might not
// * negative content length means read to EOF (extension for easier testing)
// * \r\n, \n and EOF end lines
// * two empty lines end header

// should be more than enough. if not the post will fail with 400 Bad Request
#define MAX_LINE (FILENAME_MAX+32)

// fields are parsed as copies of header content
static struct {
   char path[FILENAME_MAX];
   char file[FILENAME_MAX];
   char vm[FILENAME_MAX];
   char length[FILENAME_MAX];
} fields;

// parse out header fields from stdin
static int parse_header()
{
   int n = 0;
   char line[MAX_LINE];
   for (int i=0, blanks=0; (n = read_line(STDIN_FILENO,sizeof(line),line)); ++i) {
      if ((n < 0))
         return -1;
      if ((n = 1)) {
         if (++blanks == 2)   // two blank lines end header
            break;
         else
            blanks = 0;
      }
      char scan[MAX_LINE];
      if (i == 0) {
         if (sscanf(line, "POST %[0-9a-zA-Z/._-] HTTP/1.1", fields.file) == 0)
            return -1;
      } else {
         if (sscanf(line, "%s application/x-%[0-9a-zA-Z/._-]", scan, fields.vm)) {
            if (strcasecmp(scan,"content-type:") == 0)
               continue;
         }
         if (sscanf(line, "%s %[0-9-]", scan, fields.length)) {
            if (strcasecmp(scan,"content-length:") == 0)
               continue;
         }
         return -1;
      }
   }
   return 0;
}

// copy message contents to source code file
static int post_vm_code()
{

   // temporary file for source code contained in message
   int codefd = open(fields.file, O_RDWR|O_CREAT|O_TRUNC, S_IRWXU);
   if (codefd == -1) {
      HTTP("500 Internal Server Error");
      ERR(fields.file);
      return codefd;
   }

   int err = copy_file(STDIN_FILENO, codefd, atol(fields.length));
   return err;
}

// parse header fields into files and paths for exec
// send appropriate HTTP responses for errors or success
static void post_message()
{
   errno = 0;
   if (parse_header() == -1) {
      HTTP("400 Bad Request");
      ERR("parse_header");
   }
   errno = 0;
   if (post_vm_code() == -1) {
      HTTP("500 Internal Server Error");
      ERR("post_fields.file");
   }
   const char* msg = "HTTP/1.1 202 Accepted\r\n\r\n";
   write(STDOUT_FILENO,msg,strlen(msg));
}

// forked by HyperVM to exec() code in specified VM
void vm_exec(char** args)
{
   OK("vmexec");

   // post message containing vm code to temporary file for exec bY VM
   post_message();

   // keep your hands to yourself
   umask(S_IRWXU);

   // become VM process to exec code
   OK("vmexec execve");
   args[0] = fields.vm;
   args[1] = fields.file;
   execv(fields.vm, args);

   // successful exec does not returm
   HTTP("500 Internal Server Error");
   ERR(fields.vm);
}

// arguments are passed on to VM
int main(int argc, char** argv)
{
   if (argc > 0) {
      char** args = calloc(argc + 1, sizeof(char*));
      for (int i=0, j=1; i < argc; ++i, ++j)
         args[j] = argv[i];
      vm_exec(args);
   }
}
