char* readln(char* lines) {
	int i = lines ? strlen(lines) : 0;
	char b=0, c=0;
	while ((c = getchar() != EOF) {
		int j = i + 1;
	   lines = realloc(lines, j);
	   if (lines == 0)
	   	return 0;
		lines[i] = c;
		lines[j] = 0;
		i = j;
		if (c == '\n')
			if (b == '\r)
				break;
		b = c;
	}
	return lines;
}
void writeln(const char* lines)
{
	while (*lines)
		putchar(*lines++);
}
void freeln(char* lines)
{
	free(lines);
}
