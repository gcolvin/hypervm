//
// Executes the <source code> in an HTTP message on stdin with the given <vm>.
//    POST runs the code
//    PUT runs the code and stores it at <code-path>
//    GET runs the code stored at <code-path>
//
// Request syntax:
//
//   <POST|PUT|GET> <code-path> HTTP/1.1
//   [content-type: application/x-<vm>]
//   [content-length: <n code bytes>]
//
//
//   --Hypercycle 8imd4j5ui4ld2dqzrvd287h39z0m4p1imd4j5ui4ldz
//   content-type: application/json
//
//
//   <JSON data>
//   --Hypercycle8imd4j5ui4ld2dqzrvd287h39z0m4p1imd4j5ui4ldz
//   content-type: application/hyper-<vm>
//
//
//   <source code bytes>
//
// Responses:
//
//    HTTP/1.1 202 Accepted
//
//    or an error message.
//
// HTTP messages required by the HyperVM are handled here.

//
#include "vmutils.h"

// should be more than enough. if not the post will fail with 400 Bad Request
#define MAX_LINE (FILENAME_MAX/64*64+64)

// fields are parsed as copies of header content
static struct {
   char method[FILENAME_MAX];
   char json[FILENAME_MAX];
   char code[FILENAME_MAX];
   char vm[FILENAME_MAX];
   char length[FILENAME_MAX];
} Fields;

// parse out header fields from stdin
static int parse_header()
{
   OK("parse_header");
   errno = 0;
   int n = 0;
   char line[MAX_LINE];
   for (int i=0, blanks=0;; ++i) {
      n = read_line(STDIN_FILENO, MAX_LINE, line);
      OK(line);
      if (n < 0)
         return -1;           // error or EOF before end of header
      if (n == 0) {
         ++blanks;
         if (blanks == 1)     // first blank line
            continue;
         else                 // second blank line ends header
            break;
      } else {
         blanks = 0;
      }
      char scan[MAX_LINE];
      if (i == 0) {
         if (sscanf(line, "%s %[0-9a-zA-Z/._-] HTTP/1.1", Fields.method, Fields.code) == 0)
            return -1;
         if (strcmp(Fields.method, "POST") == 0)
            continue;
         if (strcmp(Fields.method, "PUT") == 0)
            continue;
         if (strcmp(Fields.method, "GET") == 0)
            continue;
         return -1;
      } else if (i > 0) {
         if (Fields.vm[0] == 0)
            if (sscanf(line, "%s application/x-%[0-9a-zA-Z/._-]", scan, Fields.vm)) {
               if (strcasecmp(scan,"content-type:") == 0)
                  continue;
            }
         if (Fields.length[0] == 0)
            if (sscanf(line, "%s %[0-9-]", scan, Fields.length)) {
               if (strcasecmp(scan,"content-length:") == 0)
                  continue;
            }
         return -1;
      }
   }
   return 0;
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

   int jsonfd = 0, codefd = 0;
   if (strcmp(Fields.method, "POST") == 0) {

      // copy json data file, file is temporary
      jsonfd = open(Fields.json, O_RDWR|O_CREAT|O_TRUNC, S_IRWXG|S_IRWXU);
      parse_json();
      unlink(Fields.json);

      // copy code file to run, file is temporary
      codefd = open(Fields.code, O_RDWR|O_CREAT|O_TRUNC, S_IRWXG|S_IRWXU);
      if (codefd >= 0)
         if (append_file(STDIN_FILENO, codefd, atol(Fields.length)) < 0)
            ERR("post append_file");
         unlink(Fields.code);

   } else if (strcmp(Fields.method, "PUT") == 0) {

      // copy json data file, retain file
      jsonfd = open(Fields.json, O_RDWR|O_CREAT|O_TRUNC, S_IRWXG|S_IRWXU);
      parse_json();

      // copy code file to run, retain file
      codefd = open(Fields.code, O_RDWR|O_CREAT|O_TRUNC, S_IRWXG|S_IRWXU);
      if (codefd >= 0)
         if (append_file(STDIN_FILENO, codefd, atol(Fields.length)) < 0)
            ERR("put append_file");

   } else if (strcmp(Fields.method, "GET") == 0) {

      // file should already be there to get
      jsonfd = open(Fields.json, O_RDONLY);
      if (codefd == -1)
         ERR("get append_file");

      // code file should already be there to get
      codefd = open(Fields.code, O_RDONLY);
      if (codefd == -1)
         ERR("get append_file");

   } else {

      // we don't support anything else
      HTTP("400 Bad Request");
      ERR("parse_header");
   }
   if (codefd < 0) {
      HTTP("500 Internal Server Error");
      ERR(Fields.file);
   }

   // shift args to make room for vm path, json file and code file
   char** args = calloc(argc + 1, sizeof(char*));
   for (int i=1, j=3; i < argc; ++i, ++j) {
      argv[j] = argv[i];
   }
   args[0] = Fields.vm;
   args[1] = Fields.json;
   args[2] = Fields.code;

   // keep your hands to yourself
   umask(S_IRWXU);

   // become VM process to exec code
   OK("execve");
   OK(Fields.vm);
   OK(Fields.json);
   OK(Fields.code);
   execv(Fields.vm, args);

   // successful exec does not return
   HTTP("500 Internal Server Error");
   ERR(Fields.vm);
}

int main(int argc, char** argv)
{
//    if (argc < 2) {
//       HTTP("400 Bad Request");
//       ERR("vmexec arg<3");
//    }
    vm_exec(argc, argv);
}
