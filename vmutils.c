#include "vmutils.h"

// ---- SHA-256 ----------------------------------------------------------------
// FIPS 180-4, written out plainly so hypervm needs no crypto library.

static const uint32_t K256[64] = {
   0x428a2f98,0x71374491,0xb5c0fbcf,0xe9b5dba5,0x3956c25b,0x59f111f1,0x923f82a4,0xab1c5ed5,
   0xd807aa98,0x12835b01,0x243185be,0x550c7dc3,0x72be5d74,0x80deb1fe,0x9bdc06a7,0xc19bf174,
   0xe49b69c1,0xefbe4786,0x0fc19dc6,0x240ca1cc,0x2de92c6f,0x4a7484aa,0x5cb0a9dc,0x76f988da,
   0x983e5152,0xa831c66d,0xb00327c8,0xbf597fc7,0xc6e00bf3,0xd5a79147,0x06ca6351,0x14292967,
   0x27b70a85,0x2e1b2138,0x4d2c6dfc,0x53380d13,0x650a7354,0x766a0abb,0x81c2c92e,0x92722c85,
   0xa2bfe8a1,0xa81a664b,0xc24b8b70,0xc76c51a3,0xd192e819,0xd6990624,0xf40e3585,0x106aa070,
   0x19a4c116,0x1e376c08,0x2748774c,0x34b0bcb5,0x391c0cb3,0x4ed8aa4a,0x5b9cca4f,0x682e6ff3,
   0x748f82ee,0x78a5636f,0x84c87814,0x8cc70208,0x90befffa,0xa4506ceb,0xbef9a3f7,0xc67178f2
};
#define ROTR(x,n) (((x) >> (n)) | ((x) << (32 - (n))))

static void sha256_block(uint32_t h[8], const unsigned char p[64])
{
   uint32_t w[64];
   for (int i = 0; i < 16; ++i)
      w[i] = (uint32_t)p[4*i] << 24 | (uint32_t)p[4*i+1] << 16 | (uint32_t)p[4*i+2] << 8 | p[4*i+3];
   for (int i = 16; i < 64; ++i) {
      uint32_t s0 = ROTR(w[i-15], 7) ^ ROTR(w[i-15], 18) ^ (w[i-15] >> 3);
      uint32_t s1 = ROTR(w[i-2], 17) ^ ROTR(w[i-2], 19) ^ (w[i-2] >> 10);
      w[i] = w[i-16] + s0 + w[i-7] + s1;
   }
   uint32_t a = h[0], b = h[1], c = h[2], d = h[3], e = h[4], f = h[5], g = h[6], hh = h[7];
   for (int i = 0; i < 64; ++i) {
      uint32_t S1 = ROTR(e, 6) ^ ROTR(e, 11) ^ ROTR(e, 25);
      uint32_t ch = (e & f) ^ (~e & g);
      uint32_t t1 = hh + S1 + ch + K256[i] + w[i];
      uint32_t S0 = ROTR(a, 2) ^ ROTR(a, 13) ^ ROTR(a, 22);
      uint32_t mj = (a & b) ^ (a & c) ^ (b & c);
      uint32_t t2 = S0 + mj;
      hh = g; g = f; f = e; e = d + t1; d = c; c = b; b = a; a = t1 + t2;
   }
   h[0] += a; h[1] += b; h[2] += c; h[3] += d; h[4] += e; h[5] += f; h[6] += g; h[7] += hh;
}

void sha256_init(sha256_t* c)
{
   static const uint32_t h0[8] = { 0x6a09e667,0xbb67ae85,0x3c6ef372,0xa54ff53a,
                                   0x510e527f,0x9b05688c,0x1f83d9ab,0x5be0cd19 };
   memcpy(c->h, h0, sizeof h0);
   c->len = 0; c->n = 0;
}

void sha256_update(sha256_t* c, const void* data, size_t n)
{
   const unsigned char* p = data;
   c->len += n;
   while (n > 0) {
      size_t k = 64 - c->n; if (k > n) k = n;
      memcpy(c->buf + c->n, p, k);
      c->n += k; p += k; n -= k;
      if (c->n == 64) { sha256_block(c->h, c->buf); c->n = 0; }
   }
}

void sha256_final(sha256_t* c, unsigned char out[32])
{
   uint64_t bits = c->len * 8;
   unsigned char pad = 0x80;
   sha256_update(c, &pad, 1);
   unsigned char zero = 0;
   while (c->n != 56) sha256_update(c, &zero, 1);
   unsigned char len[8];
   for (int i = 0; i < 8; ++i) len[i] = (unsigned char)(bits >> (56 - 8*i));
   sha256_update(c, len, 8);
   for (int i = 0; i < 8; ++i) {
      out[4*i] = (unsigned char)(c->h[i] >> 24); out[4*i+1] = (unsigned char)(c->h[i] >> 16);
      out[4*i+2] = (unsigned char)(c->h[i] >> 8); out[4*i+3] = (unsigned char)c->h[i];
   }
}

void sha256_hex(const unsigned char digest[32], char hex[65])
{
   static const char hx[] = "0123456789abcdef";
   for (int i = 0; i < 32; ++i) { hex[2*i] = hx[digest[i] >> 4]; hex[2*i+1] = hx[digest[i] & 15]; }
   hex[64] = 0;
}

// ---- I/O --------------------------------------------------------------------

// append max bytes from infd to end of outfd, or LONG_MAX if max is -1
// zero fill buffer on return
// return 0 on success or EOF, negative on failure
int append_file(int infd, int outfd, long max)
{
   return append_file_hash(infd, outfd, max, NULL);
}

// as append_file, also feeding every byte copied to hash when it is not NULL
int append_file_hash(int infd, int outfd, long max, sha256_t* hash)
{
   OK("append_file");
   char buffer[BUF_SIZ];
   memset(buffer, 0, BUF_SIZ);
   if (max == -1) max = LONG_MAX;
   const int buf_siz = MIN(max, BUF_SIZ);
   long ncopy = 0;
   int nread = 0, nbuff = 0, nwrit = 0;
   while (ncopy < max) {

      for (nbuff=0;;) {
         nread = read(infd, buffer + nbuff, buf_siz - nbuff);
         if (nread <= 0) {
            if (nread < 0) {
               if (errno == EINTR) { // interrupted by signal, try again
                  nread = 0;
                  continue;
               }
               memset(buffer, 0, BUF_SIZ);
               WARN("read");
               return -1;
            }
            break;
         }
         nbuff += nread;
      }
      nread = nbuff;
      if (nread == 0)   // EOF
         break;
      if (hash) sha256_update(hash, buffer, (size_t)nread);

      for (nwrit=0, nbuff=0; nread > 0; nread -= nwrit, nbuff += nwrit, ncopy += nwrit) {
         nwrit = write(outfd, buffer+nbuff, nread);
         if (nwrit < nread) {
            if (nwrit < 0) {
               if (errno == EINTR)  // interrupted by signal, try again
                  continue;
               memset(buffer, 0, BUF_SIZ);
               WARN("write");
               return -1;
            }
         }
      }
      fsync(outfd);
   }
   return ncopy;
}

// write all n bytes, retrying on partial writes and EINTR; 0 or -1
int write_all(int fd, const void* buf, size_t n)
{
   const char* p = buf;
   while (n > 0) {
      ssize_t k = write(fd, p, n);
      if (k < 0) {
         if (errno == EINTR) continue;
         return -1;
      }
      p += k; n -= (size_t)k;
   }
   return 0;
}

// read all and only line from file into buffer, very carefully:
//    input line is \r\n, \n, \0 or EOF terminated, terminator not included in line
//    must read one byte at a time so tail after terminator remains available
// on success:
//    buffer is zero filled after line to end of buffer
//    return line length (including first, terminating zero)
// on failure or EOF:
//    buffer is zero filled
//    return -1
// who knew it could be so difficult?
int read_char(int fd)
{
   for (;;) {
      char c;
      int n = read(fd, &c, 1);
      if (n < 0) {
         if (errno == EINTR)     // interrupted by signal, try again
            continue;
         return -1;
      }
      if (n == 0)                // EOF
         return -1;
      return c;
   }
}
int read_line(int fd, int max, char buffer[max])
{
   int i = 0, c = 0;
   memset(buffer, 0, max);
   for (;; ++i) {
      if (i == max - 1) {        // buffer overflow, leave room for terminator
         memset(buffer, 0, max);
         WARN("buffer overflow");
         return -1;
      }
      c = read_char(fd);
      if (c == -1)               // EOF or error
         return -1;
      if (c == '\n') {           // EOL
         buffer[i] = 0;
         if (i > 0)
            if (buffer[i-1] == '\r')
               buffer[--i] = 0;
         break;
      }
      buffer[i] = c;
  }
   return i;
}

// bind socket to local address and return descriptor
int bind_local(const char* pathname)
{
   // use local sockets -- this works only on same machine
   int sockfd;
   if ((sockfd = socket(AF_LOCAL, SOCK_STREAM, 0)) == -1)
      ERR("socket");

   // path must not be in use
   if (unlink(pathname) == -1 && errno != ENOENT)
      ERR("unlink");

   // initialize sockaddr with named path and bind to it
   struct sockaddr_un bind_addr;
   memset(&bind_addr, 0, sizeof(bind_addr));
   bind_addr.sun_family = AF_UNIX;

   strncpy(bind_addr.sun_path,
         pathname,
         sizeof(bind_addr.sun_path) - 1);

   if (bind(sockfd,
          (const struct sockaddr*)&bind_addr,
          sizeof(bind_addr)) == -1) {
      ERR("bind");
   }
   OK("bind");
   // connecting needs write permission on the socket file: programs the
   // node runs as another user must be able to reach the node's name
   if (chmod(pathname, 0666) == -1)
      WARN("chmod socket");

   return sockfd;
}

// bind socket to internet address and return descriptor
int bind_inet(const char* address, int port)
{
   // use internet sockets
   int sockfd;
   if ((sockfd = socket(AF_INET, SOCK_STREAM, 0)) == -1)
      ERR("socket");
   OK("socket");

   // initialize sockaddr with port and IP address
   struct sockaddr_in bind_addr;
   bind_addr.sin_family = AF_INET;
   bind_addr.sin_port = htons(port);
   if (inet_pton(AF_INET, address, &bind_addr.sin_addr) != 1)
      ERR("inet_pton");
   if (bind(sockfd, (struct sockaddr*)&bind_addr, sizeof(bind_addr)) == -1)
      ERR("bind");
   OK("bind");

   return sockfd;
}


////////////////////////
//
// smoke tests

#if 0
int main() {
   append_file(STDIN_FILENO, STDOUT_FILENO, -1);
}
#endif

#if 0
int main() {
   char buffer[BUF_SIZ];
   int n;
   while ((n = read_line(STDIN_FILENO, BUF_SIZ, buffer)) >= 0) {
      write(STDOUT_FILENO, buffer, n);
      write(STDOUT_FILENO, "\n", 1);
   }
}
#endif
