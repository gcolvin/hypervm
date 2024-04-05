char* readln(char* line) {
   int i = line ? strlen(line) : 0;
   char b=0, c=0;
   while ((c = getchar() != EOF) {
      int j = i + 1;
      line = realloc(line, j);
      if (line == 0)
         return 0;
      line[i] = c;
      line[j] = 0;
      i = j;
      if (c == '\n')
         if (b == '\r)
            break;
      b = c;
   }
   return line;
}
void writeln(const char* line)
{
   while (*line)
      putchar(*line++);
}
void freeln(char* line)
{
   free(line);
}
