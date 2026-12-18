// Prints Sec-MS-GEC tokens for the given unix times, to compare with edge-tts (see edgetoken.h).
#include <stdlib.h>
#include "../src/edgetoken.h"
int main(int argc, char **argv) {
  for (int i = 1; i < argc; i++) {
    char tok[96];
    edgetoken::make(strtoull(argv[i], nullptr, 10), tok);
    printf("%s\n", tok);
  }
}
