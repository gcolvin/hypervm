//
// Executes the <source code> in an HTTP POST message with the given <vm>.
//
// Request syntax:
//
//   POST <code-path> HTTP/1.1
//   [content-type: application/x-<vm>]
//   [content-length: <n code bytes>]
//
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

// simple header parser-- nowhere worth the effort to fully implement RFC
// * path names restricted to [0-9a-zA-Z/._-]
// * \r\n, \n and EOF end lines
// * two empty lines end header
// * absent content length line means read to EOF

// should be more than enough. if not the post will fail with 400 Bad Request
#define MAX_LINE (FILENAME_MAX/64*64+64)

// fields are parsed as copies of header content
static struct {
   char method[FILENAME_MAX];
   char path[FILENAME_MAX];
   char file[FILENAME_MAX];
   char vm[FILENAME_MAX];
   char length[FILENAME_MAX];
} fields;

// parse out header fields from stdin
static int parse_header()
{
   errno = 0;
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
         if (sscanf(line, "%s %[0-9a-zA-Z/._-] HTTP/1.1", fields.method, fields.file) == 0)
            return -1;
         if (strcmp(fields.method, "POST") == 0)
            continue;
         if (strcmp(fields.method, "PUT") == 0)
            continue;
         if (strcmp(fields.method, "GET") == 0)
            continue;
         return -1;
      } else {
         if (fields.vm[0] == 0)
            if (sscanf(line, "%s application/x-%[0-9a-zA-Z/._-]", scan, fields.vm)) {
               if (strcasecmp(scan,"content-type:") == 0)
                  continue;
            }
         if (fields.length[0] == 0)
            if (sscanf(line, "%s %[0-9-]", scan, fields.length)) {
               if (strcasecmp(scan,"content-length:") == 0)
                  continue;
            }
         return -1;
      }
   }
   return 0;
}

// copy code in message to fields.file
int copy_code(bool is_temp)
{
   // file for source code contained in message
   int codefd = open(fields.file, O_RDWR|O_CREAT|O_TRUNC, S_IRWXU);
   if (codefd == -1) {
      HTTP("500 Internal Server Error");
      ERR(fields.file);
      return codefd;
   }
   // make it go away when program does
   if (is_temp)
      unlink(fields.file);

   int err = copy_file(STDIN_FILENO, codefd, atol(fields.length));
   return err;
}

// parse header fields into files and paths for exec
// send appropriate HTTP responses for errors or success
static void vm_exec(int argc, char** argv)
{
   if (parse_header() == -1) {
      HTTP("400 Bad Request");
      ERR("parse_header");
   }
   if (strcmp(fields.method, "POST") == 0) {
      copy_code(true);
   }
   if (strcmp(fields.method, "PUT") == 0) {
      copy_code(false);
   } else if (strcmp(fields.method, "GET") == 0) {
      // for GET the code is already there
   } else {
      // we don't support anything ekse
      HTTP("400 Bad Request");
      ERR("parse_header");
   }

   // shift args to make room for vm path and code file
   char** args = calloc(argc + 1, sizeof(char*));
   for (int i=1, j=2; i < argc; ++i, ++j) {
      argv[j] = argv[i];
   }
   args[0] = fields.vm;
   args[1] = fields.file;

   // keep your hands to yourself
   umask(S_IRWXU);

   // post message containing vm code to temporary file for exec bY VM
   post_message();

   // become VM process to exec code
   OK("vmexec execve");
   execv(fields.vm, args);

   // successful exec does not return
   HTTP("500 Internal Server Error");
   ERR(fields.vm);
}

int main(int argc, char** argv)
{
    if (argc < 2) {
       HTTP("400 Bad Request");
       ERR("vmexec arg<3");
    }
    vm_exec(argc, argv);
}
