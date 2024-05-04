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
// * some invalid names might parse OK
// * both /n or /r/n end lines and two empty lines end header
// * Content-Length of -1 reads to end of input
static const char regex_post[] =
   "POST +/([0-9a-zA-Z_-/]+)/([0-9a-zA-Z_]+) HTTP/1.1\n"
   "content-type: application/x-([0-9a-zA-Z_]+)\n"
   "content-length: ([0-9])+\n"
   "\n"
   "\n";
static const char regex_put[] =[0-9a-zA-Z_]+
   "PUT +/([0-9a-zA-Z_-/]+)/([0-9a-zA-Z_]+) HTTP/1.1\n"
   "content-type: application/json\n"
   "content-length: ([0-9])+\n"
   "\n"
   "\n";

// three file names plus more than enough space for the rest
static const int MAX_HEADER = 3*FILENAME_MAX + 128;

// fields are parsed as pointers into or copies of header contents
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
static int parse_header(char header[MAX_HEADER], struct header_fields *fields, struct header_path *paths)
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

   snprintf(paths->code_path, FILENAME_MAX, "%s/%s",fields->path, fields->file);
   snprintf(paths->vm_path, FILENAME_MAX, "/hypercycle/bin/%s",fields->vm);   
   snprintf(paths->vm, FILENAME_MAX,%s",fields->vm);
   return 1;
}

// copy parsed message contents to rm_source code file
static int copy_code(const struct header_fields *fields, struct header_path *paths)
{
   int c = 0, n = 0, len = atoi(fields->length);
   FILE* code_file = fopen(paths->code_path,"w");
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
static void post_message(header_paths *paths)
{
   char header[MAX_HEADER];
   struct header_fields *fields;
   
   if (read_header(header) == 0) {
      printf("HTTP/1.1 400 Bad Request %s\r\n\r\n", strerror(errno));
      ERR("read_header");
   }
   if (parse_header(header, fields, paths) == 0) {
      printf("HTTP/1.1 400 Bad Request\r\n\r\n");
      ERR("parse_header");
   }
   if (copy_code(fields, paths) == 0) {
      printf("HTTP/1.1 404 Not Found: %s\r\n\r\n", strerror(errno));
      ERR("copy_code");
   }
   printf("HTTP/1.1 202 Accepted\r\n\r\n");
}

// exec() code in message on stdin with vm given on vm path
void vm_exec()
{
   struct header_paths paths;

   // prepare message for execution
   post_message(&paths);

// ??? CHANGE ... fork but NO exec ...
// this all becomes a library handling request/response loop
// callback replaces exec
// VMs link this library with themselves as callback ???

   // become VM process to exec code
//   execl(paths.vm_path, paths.vm, paths.code_path, NULL);

   // successful exec does not return
   printf("HTTP/1.1 500 Internal Server Error: %s\r\n\r\n", strerror(errno));
   ERR("execl");
}

main()
{
   vm_exec();
}

