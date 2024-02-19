//
// VM constructor programs are passed to a hypervm to spawn
//  VM processes to execute the code in an HTTP PUT message:
//
//    GET ./<path>/<language>/<path>/<file> HTTP/1.1\r\n
//    [content-length: <n>]\r\n
//    \r\n
//    <source code>
//
// The VM must with an appropriate status line:
//
//     HTTP-Version\ Status-Code\ Reason-Phrase\r\n
//     <other fields>\r\n
//     \r\n
//     <message content>
//
// Requests are received and responses are sent with stdio.

#include <stdio.h>

struct message {
   char* langage;
   char* vm;
   FILE* source;
};

message parse_message() {

}

main()
{
   // parse message from stdin
   message msg = parse_message();

   // become program on path to execute file
   execl(msg.language, msg.vm, msg.source);
}
