//
// Executes the <source code> in an HTTP message with the given <vm>.
//    POST runs the code
//    PUT runs the code and stores it at <code-path>
//    GET runs the code stored at <code-path>
//
// Request syntax:
//
//   <POST|PUT|GET> <code-path> HTTP/1.1
//   hypercyle: <json>
//   content-type: application/<hyper-vm>
//   content-length: <n code bytes>
//
//
//   <source code bytes>
//
//
// Responses:
//
//    HTTP/1.1 202 Accepted
//
//    or an error message.
//
#include "vmutils.h"

// should be more than enough. if not the post will fail with 400 Bad Request
#define MAX_LINE MAX(64*1024,2*FILENAME_MAX)

// fields are parsed as copies of header content
static struct {
   char method [MAX_LINE]; // POST, PUT or GET
   char hyper  [MAX_LINE]; // hypercycle JSON header
   char code   [MAX_LINE]; // path to code to store or run
   char vm     [MAX_LINE]; // path to VM to run code
   char length [MAX_LINE]; // length of code in message
} Fields;

// parse out header fields from stdin
static int parse_header()
{
   OK("parse_header");
   errno = 0;
   bool header = true;
   int n = 0;
   char line[MAX_LINE];
   for (int i=0, blanks=0;; ++i, ++n) {
      int len = read_line(STDIN_FILENO, MAX_LINE, line);
      OK(line);
      if (len < 0)
         return -1;           // error or EOF before end of header
      if (len == 0) {
         ++blanks;
         if (blanks == 1)     // first blank line
            continue;
         else                 // second blank line ends header
            header = false;
      } else {
         blanks = 0;
      }

      // HTTP header
      // require
      if (i == 0) {
         if (sscanf(line, "%s %[0-9a-zA-Z/._-] HTTP/1.1", Fields.method, Fields.code) != 2)
            return -1;
         if (strcmp(Fields.method, "POST") == 0)
            continue;
         if (strcmp(Fields.method, "PUT") == 0)
            continue;
         if (strcmp(Fields.method, "GET") == 0)
            continue;
         return -1;
      } else {

         // use last duplicate, skip fileds we don't use
         char field[MAX_LINE];
         if (sscanf(line, "%s %s}", field, Fields.hypercycle) == 2) {
            if (strcasecmp(field,"hypercycle:") == 0)
               continue;
         }
         if (sscanf(line, "%s application/%[0-9a-zA-Z/._-]", field, Fields.vm) == 2) {
            if (strcasecmp(field,"content-type:") == 0)
               continue;
            Fields.vm[0] = 0;
         }
         if (sscanf(line, "%s %[0-9-]", field, Fields.length) = 2) {
            if (strcasecmp(field,"content-length:") == 0)
               continue;
            Fields.length[0] = 0;
         }
      }
   }
   return n;
}

static int open_code_file()
{
   int codefd = 0;

   // POST: temp code file to run now
   if (strcmp(Fields.method, "POST") == 0) {
      codefd = open(Fields.code, O_RDWR|O_CREAT|O_TRUNC, S_IRWXG|S_IRWXU);
      if (codefd == -1)
         return -1;
      unlink(Fields.code);
      if (append_file(STDIN_FILENO, codefd, atol(Fields.length)) < 0)
         return -1;

   // PUT: store code file to run with GET later
   } else if (strcmp(Fields.method, "PUT") == 0) {
      codefd = open(Fields.code, O_RDWR|O_CREAT|O_TRUNC, S_IRWXG|S_IRWXU);
      if (codefd == -1)
         return -1;
      if (append_file(STDIN_FILENO, codefd, atol(Fields.length)) < 0)
         return -1;
      return close(codefd);

   // GET: retrieve stored file to run now
   } else if (strcmp(Fields.method, "GET") == 0) {
      codefd = open(Fields.code, O_RDONLY);
      if (codefd == -1)
         return -1;

   // we don't support anything else
   } else {
      return -1;
   }
   return codefd;
}

// parse header fields into files and paths for exec
// send appropriate HTTP responses for errors or success
static void vm_exec(int argc, char** argv)
{
   OK("vm_exec");

   if (parse_header() == -1) {
      HTTP("400 Bad Request");
      ERR("parse_header");
   }

   int codefd = open_code_file();
   if (codefd == -1) {
      HTTP("400 Bad Request");
      ERR("Fields.code");
   }
   HTTP("202 Accepted");

   if (codefd == 0)  // PUT doesn't run the code
      return;

   // append hypercycle header and null terminator
   char** args = calloc(argc + 3, sizeof(char*));
   memcpy(args, argv, argc);
   args[0] = Fields.vm;
   args[argc++] = "--hyper ";
   args[argc++] = Fields.hyper;
   args[argc] = NULL;

   // keep your hands to yourself
   umask(S_IRWXU);

   // become VM process to exec code
   execv(Fields.vm, args);

   // successful exec does not return
   HTTP("500 Internal Server Error");
   ERR(Fields.vm);
}

int main(int argc, char** argv)
{
    if (argc < 2) {
       HTTP("400 Bad Request");
       ERR("vmexec vm-path code-file header_file");
    }
    vm_exec(argc, argv);
}
