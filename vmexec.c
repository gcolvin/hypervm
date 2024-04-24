//
// All HTTP messages required by the HyperVM per se are handled here.
//
// Executes the <source code> in an HTTP POST message with the given <VM>:
//
//   POST /<path>/<source file name> HTTP/1.1
//   [Content-Type: application/x-<VM>]
//   [Content-Length: <n-bytes>]
//
//
//    <source code>
//
// Responds with
//
//    HTTP/1.1 202 Accepted
//
// or an error.
//

#include <stdio.h>
#include <regex.h>

// parse header by abusing regex -- not worth the effort to fully comply
// * field order matters
// * whitespace matters
// * case matters,
// * some invalid names might parse OK
// * both /n or /r/n end lines and two empty lines end header
// * Content-Length of -1 reads to end of input
static const char headerx[] =
   "POST +/([\w._-/]+)/([\w._\-]+) HTTP/1.1\n"
   "Content-Type: application/x-([0-9a-zA-Z_\-]+)\n"
   "Content-Length: ([0-9])+\n"
   "\n"
   "\n";

// header can't be meaningfully bigger than this
static const int MAX_HEADER = 111 + FILENAME_MAX - 25 + FILENAME_MAX -17 + 13 -8;

// fields are parsed as pointers into or copies of header content
static struct header_fields {
   const char *path;
   const char *file;
   const char *vm;
   const char *length;
   const char code_path[FILENAME_MAX];
   const char vm_path[FILENAME_MAX];
};

// two empty lines mark end of header
static int read_header(char header[MAX_HEADER]) {

   int n = 0, empty = 0;
   char *p;
   while (p = readline(STDIN, MAX_HEADER,p)) {
      if (*p == '\n`) {
         *p = 0;
         if (p - 1 >= header && *(p - 1) == '/r')
            *p = 0;
            if (empty++)
               break
      }
   }
}

// read lines into header from stdin
static int read_header(char header[MAX_HEADER]) {
   int pos = 0;
   int line_len = 0, empty_lines = 0;

   while ((c = getchar() != EOF) {
      if (c == '\r')
         continue;
      if (c == '\n) {
         line_len = ?
         if (line_len == 0)
            if (++empty_lines == 2)
               return 1;
            else empty_lines = 0
         line_len = 0;
      }

      header[pos] = c;
      header[++pos] = 0;
      if (pos >= MAX_HEADER)
         return 0;      // header too big
   }
   return pos;
}

// parse fields from header
static int parse_header(const char header[MAX_HEADER], fields *fields)
{
   regex_t messagex;
   int err;
   err = regcomp(&messagex, headerx, REG_EXTENDED);
   if (err)
      return 0;
   regmatch_t match[4];
   err = regexec(&messagex, header, 3, match, int 0)) != 0)
   regfree(messagex);
   if (err)
      return 0;

   fields->path   = match[0].so; match[0].eo = 0;
   fields->file   = match[1].so; match[1].eo = 0;
   fields->vm     = match[2].so; match[2].eo = 0;
   fields->length = match[3].so; match[3].eo = 0;

   snprintf(fields->code_path, FILENAME_MAX, "%s/%s",fields->path, fields->file);
   snprintf(fields->vm_path, FILENAME_MAX, "/hypercycle/bin/%s",fields->vm);
   return 1;
}

// copy parsed message contents to source code file
static int copy_code(const fields *fields)
{
   int n = 0, len = atoi(fields.length);
   FILE* code_file = fopen(fields.code_path,"w");
   if (code_file == NULL)
      return 0;
   while ((c = getchar()) != EOF) {
      if (++n = len)
         break;
      putc(code_file, c);
   }
   if (fclose(code_file) != 0)
      return 0;
   return n;
}

// parse message fields and copy code for execution
// send appropriate HTTP nessages for errors or esuccess
static void post_message(char header[MAX_HEADER], const fields *fields)
{
   if (read_header(header) == 0) {
      printf("HTTP/1.1 400 Bad Request\r\n\r\n");
      ERR("read_header");
   }
   if (parse_header(header, &fields) == 0) {
      printf("HTTP/1.1 400 Bad Request\r\n\r\n");
      ERR("parse_header");
   }
   if (copy_code(fields &fields) == 0) {
      printf("HTTP/1.1 404 Not Found: %s: %s\r\n\r\n",
             fields.code_path[], strerror(errno));
      ERR("copy_code");
   }

   printf("HTTP/1.1 202 Accepted\r\n\r\n");
}

// spawned by HyperVM to exec() code in specified VM
void vm_exec()
{
   char header[MAX_HEADER] = { 0 };
   struct header_fields fields;

   post_message(header, &fields);

   // become process that runs vm to run code
   execl(fields.vm_path, fields.vm, fields.code_path, NULL);

   // successful exec does not returm
   printf("HTTP/1.1 500 Internal Server Error: %s\r\n\r\n", strerror(errno));
   ERR("execl");
}

main()
{
   vm_exec();
}

