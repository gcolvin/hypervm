//
// Executes the <source code> in an HTTP message on stdin with the given <vm>.
//    POST runs the code
//    PUT runs the code and stores it at <code-path>
//    GET runs the code stored at <code-path>
//
// Request syntax 1:
//
//   <POST|PUT|GET> <code-path> HTTP/1.1
//   hypercyle: <json>
//   content-type: application/<hyper-vm>
//   content-length: <n code bytes>
//
//
//   <code bytes>
//
// Request syntax 2: [To be completed -- picky, picky]
//
//   <POST|PUT|GET> <message-path> HTTP/1.1
//   content-type: multipart/mixed
//
//
//   --Hypercycle81Xy4j3HG0FPJt1S0XluqwOvTFFA5q17tQJaXIwnn2b
//   content-type: application/json
//
//
//   <JSON data>
//   --Hypercycle81Xy4j3HG0FPJt1S0XluqwOvTFFA5q17tQJaXIwnn2b
//   content-type: application/<hyper-vm>
//
//
//   <code bytes>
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

// Hypercycle8 identifier with random suffix.  ~256 bits of entropy.
#define HYPER_MAGIC "Hypercycle81Xy4j3HG0FPJt1S0XluqwOvTFFA5q17tQJaXIwnn2b"

// should be more than enough. if not the post will fail with 400 Bad Request
#define MAX_LINE (FILENAME_MAX/64*64+64)

// fields are parsed as copies of header content
static struct {
   char method [FILENAME_MAX];
   char vm     [FILENAME_MAX];
   char length [FILENAME_MAX];
   char hyper  [FILENAME_MAX];
   char code   [FILENAME_MAX];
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
      }

      // multipart headers
      if (sscanf(line, "__"HYPER_MAGIC) == 0) {       // next multipart
         if (sscanf(line, "__"HYPER_MAGIC"___") == 0) // last multipart
            break;
         header = true;
         continue;
      }
      if (header) {
         if (sscanf(line, "content-type: multipart/mixed; boundary="HYPER_MAGIC) >= 0)
            continue;
         if (sscanf(line, "content-type: application/json") >= 0)
            continue;
         if (sscanf(line, "content-type: application/%s", Fields.vm) == 1)
            continue;
         if (sscanf(line, "content-length: %[0-9-]", Fields.length) == 1)
            continue;
         if (sscanf(line, "hypercycle: %s", Fields.hyper) == 1)
            continue;
         else
            return -1;
      }

      // data

   }
   return n;
}

static int access_files()
{
   int codefd = 0;
                                                      // temp code file to be run
   if (strcmp(Fields.method, "POST") == 0) {
      codefd = open(Fields.code, O_RDWR|O_CREAT|O_TRUNC, S_IRWXG|S_IRWXU);
      if (codefd >= 0)
         unlink(Fields.code);
         if (append_file(STDIN_FILENO, codefd, atol(Fields.length)) < 0)
            return -1;
                                                      // store code file to be run
   } else if (strcmp(Fields.method, "PUT") == 0) {
      codefd = open(Fields.code, O_RDWR|O_CREAT|O_TRUNC, S_IRWXG|S_IRWXU);
      if (codefd >= 0)
         if (append_file(STDIN_FILENO, codefd, atol(Fields.length)) < 0)
            return -1;
                                                      // get stored file to be run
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

   if (access_files() == -1) {
      HTTP("400 Bad Request");
      ERR("access_files");
   }

   // shift args to make room for hypercycle header, vm path and code file
   char** args = calloc(argc + 3, sizeof(char*));
   args[0] = argv[0];
   args[1] = Fields.hyper;
   args[2] = Fields.vm;
   args[3] = Fields.code;
   for (int j=4, i=1; i < argc; ++i, ++j)
      args[j] = argv[i];
   OK(args[0]);
   OK(args[1]);
   OK(args[2]);
   OK(args[3]);
   argc += 3;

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
