//
// Execute the code in an HTTP PUT message with approriate VM:
//
//    PUT /hypervm/<language>/<path>/<source name> HTTP/1.1\r\n
//    [content-length: <n>]\r\n
//    \r\n
//    <source code>
//
// The VM must respond with an appropriate status line:
//
//     <HTTP-Version>\ <Status-Code>\ <Reason-Phrase>\r\n
//     \r\n
//
// Requests are received and responses are sent via stdio, which
// will typically be duped to a socket.

#include <stdio.h>
#include <regex.h>

char* read_header() {
   char* lines = 0;
   while (lines = readln(lines)) {
      int i = strlen(lines);
      if (i == 2 || i > 2 && lines[i - 3] == 0)
         break;
   }
   return lines;
}

struct fields {
   const char *langage;
   const char *file;
   const char *length;
};

char* parse_header(fields *fields)
{
   const char* header = read_header();
   if (header == 0)
      return "read failed";

   regex messagex;
   const char pattern[] =
      "PUT /(\w+)/([\w._-]+)/([\w._-]+) HTTP/1.1\r\n"
      "content-length: ([0-9])+\r\n"
      "\r\n"
   if (regcomp(&messagex, pattern, REG_EXTENDED) ! = 0)
      return "regcomp failed";

   regmatch_t match[4];
   if (regexec(&messagex, header, 3, match, int 0) != 0)
      free(header);
      return "regexec failed";
   }

   fields->language = match[0].so; match[0].eo = 0;
   fields->path = match[1].so; match[1].eo = 0;
   fields->file = match[2].so; match[2].eo = 0;
   fields->length = match[3].so; match[3].eo = 0;

   free(header);
   return 0;
}

struct paths {
   char *vm_path;
   char *src_path;
}

char* get_paths(paths *paths, const fields *fields)
{
   int len_lang = strlen(header->language);
   int len_path = strlen(header->path);
   int len_file = strlen(header->file);

   int len_src_path = len_path + len_file + 1;
   paths.src_path = malloc(len_src_path);
   if (paths->src_path == 0)
      return "malloc failed";
   sprintf("/hypervm/%/%s",header->path, header->file);

   int len_vm_path = 9 + len_lang + 1 + len_lang + 3;
   paths->vm_path = malloc(len_vm_path);
   if (paths->vm_path == 0)
      return free(paths->src_path), "malloc failed";
   sprintf("/hypervm/%s/%svm",header->language, header->language);
   return 0;
}

main()
{
   // parse header paths from stdin
   fields fields;
   paths paths;
   char *err;
   err = parse_header(&fields);
   if (err) {
      printf("HTTP/1.1 400 %s\r\n\r\n", err);
      exit(1);
   }
   err = get_paths(&fields, &paths);
   if (err) {
      printf("HTTP/1.1 507 %s: %s\r\n\r\n", err, strerror(errno));
      exit(1);
   }

   // copy message contents to source code file
   FILE *out = fopen(paths->src_path,"rw");
   if (out = 0) {
      printf("HTTP/1.1 404 fopen(%s) failed: %s\r\n\r\n",
             paths->src_path, strerror(errno));
      exit(1);
   }
   int len = atoi(fields.length);
   for (i = 0; i < len && (c = getchar() != EOF); ++i)
      putc(out, c);
   if (fclose(paths.src_path)) {
      printf("HTTP/1.1 500 fclose(%s) failed: %s\r\n\r\n",
             paths->src_path, strerror(errno));
      exit(1);
   }
   printf("HTTP/1.1 202 Accepted\r\n\r\n");

   // become program on vm_path to execute code in file on src_path
   if (execl(paths.vm_path, fields.file, paths.src_path, NULL) == -1) {
      printf("HTTP/1.1 500 exec(%s) failed: %s\r\n\r\n",
             paths.vm_path, strerror(errno));
      exit(1);
   }
}
