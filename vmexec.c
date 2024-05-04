//
// All HTTP messages required by the HyperVM per se are handled here.
//
// Executes the <rm_source code> in an HTTP POST message with the given <VM>:
//
//   POST <code-path>-> HTTP/1.1
//   [content-type: application/x-<vm>]
//   [content-length: <n-bytes>]
//
//
//    <rm_source code>
//
// Responds with
//
//    HTTP/1.1 202 Accepted
//
// or an error.
//

#include "vmutils.h"

// parse header by abusing regex -- not worth the effort to fully comply
// * field order matters
// * whitespace matters
// * case matters,
// * rm_some invalid names might parse OK
// * both /n or /r/n end lines and two empty lines end header
// * Content-Length of -1 reads to end of input
static const char headerx[] =
   "POST +/([0-9a-zA-Z_-/]+)/([0-9a-zA-Z_]+) HTTP/1.1\n"
   "content-type: application/x-([0-9a-zA-Z_-]+)\n"
   "content-length: ([0-9])+\n"
   "\n"
   "\n";

// header can't be meaningfully bigger than this
static const int MAX_HEADER = 111 + FILENAME_MAX - 25 + FILENAME_MAX - 17 + 13 - 8;

// fields are parsed as pointers into or copies of header content
struct header_fields {
   char *path;
   char *file;
   char *vm;
   char *length;
   char code_path[FILENAME_MAX];
   char vm_path[FILENAME_MAX];
};

// two empty lines mark end of header
static int read_header(char header[MAX_HEADER]) {

   int n = 0, empty = 0;
   char *p = header;
   int max = MAX_HEADER;
   while (n = read_line(stdin, max, p)) {
      max -= n;
      p += n;
      if (*p == '\n') {
         *p = 0;
         if (p - 1 >= header && *(p - 1) == '\r') {
            *p = 0;
            if (empty++)
               break;
         }
      }
   }
   if (ferror(stdin))
      return 0;
   return n;
}

// parse fields from header
static int parse_header(char header[MAX_HEADER], struct header_fields *fields)
{
   regex_t messagex;
   int err;
   err = regcomp(&messagex, headerx, REG_EXTENDED);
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

   snprintf(fields->code_path, FILENAME_MAX, "%s/%s",fields->path, fields->file);
   snprintf(fields->vm_path, FILENAME_MAX, "/hypercycle/bin/%s",fields->vm);
   return 1;
}

// copy parsed message contents to rm_source code file
static int copy_code(const struct header_fields *fields)
{
   int c = 0, n = 0, len = atoi(fields->length);
   FILE* code_file = fopen(fields->code_path,"w");
   if (code_file == NULL)
      return 0;
   while ((c = getchar()) != EOF) {
      if (n++ == len)
         break;
      putc(c, code_file);
   }
   if (fclose(code_file) != 0)
      return 0;
   return n;
}

// parse message fields and copy code for execution
// send appropriate HTTP responses for errors or success
static void post_message(char header[MAX_HEADER], struct header_fields *fields)
{
   if (read_header(header) == 0) {
      printf("HTTP/1.1 400 Bad Request %s\r\n\r\n", strerror(errno));
      ERR("read_header");
   }
   if (parse_header(header, fields) == 0) {
      printf("HTTP/1.1 400 Bad Request\r\n\r\n");
      ERR("parse_header");
   }
   if (copy_code(fields) == 0) {
      printf("HTTP/1.1 404 Not Found: %s\r\n\r\n", strerror(errno));
      ERR("copy_code");
   }
   printf("HTTP/1.1 202 Accepted\r\n\r\n");
}

// spawned by HypqerVM to exec() code in specified VM
int vm_exec()
{
   char header[MAX_HEADER];
   struct header_fields fields;

   // prepare message for execution
   post_message(header, &fields);

   // become VM process to exec code
   execl(fields.vm_path, fields.vm, fields.code_path, NULL);

   // successful exec does not returm
   printf("HTTP/1.1 500 Internal Server Error: %s\r\n\r\n", strerror(errno));
   ERR("execl");
   
   return EXIT_SUCCESS;
}

int main()
{
   return vm_exec();
}

